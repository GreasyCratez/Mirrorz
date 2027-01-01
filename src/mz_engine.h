// mz_engine.h - the sound inside Mirrorz: one voice goes up, its reflection goes down. No host code here, so the
// tests can run it alone.
//
// input -> pre-emphasis --+------------------------------------------------- dry ------------------+
//                         +-> Low Keep split -> [to 32.768 kHz] -> delay line, two read heads      |
//                         |                      per voice (upper, lower) -> Voices, Width        |
//                         |                      -> [back to the host rate] -> 3rd-order low-pass -+-> Mix -> de-emphasis
//                         +-> envelope detector (pushes the two voices apart on the attack)
//
// The pitch shifter is primitive on purpose: a short line read by a ramp, a second head half a ramp later that
// covers the jump, the two faded in step with the ramp. No splice search, no phase alignment: the lag, the comb
// against the dry and the flutter of the crossfade are the sound.
//
// MIT, (c) 2026 GreasyCratez.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mz {

constexpr float kDspRate = 32768;
constexpr float kPi = 3.14159265f;

inline float clampf(float x, float lo, float hi) { return x < hi ? (x > lo ? x : lo) : hi; }   // a NaN becomes hi
inline float finite0(float x) { return std::fabs(x) < 64.f ? x : 0.f; }                        // NaN, inf and nonsense: silence
// the output stage: nothing changes below .95 (or below the dry input, if that is louder); above it bends, never past 1
inline float ceiling(float x, float dryIn)
{
    const float a = std::fabs(x), knee = clampf(std::fabs(dryIn), .95f, .999f), room = 1 - knee;
    if (a <= knee) return x;
    const float o = (a - knee) / room;
    return std::copysign(knee + room * (o / (1 + o)), x);
}
inline float soft(float x) { const float a = clampf(x, -3, 3); return a * (27 + a * a) / (27 + 9 * a * a); }

constexpr float kWetTrim = .9f;              // the voices sit 0.9 dB under unity, so that Mix never adds loudness

enum Mode { Detune, Flutter, Shift };
enum Bits { Full, Eight, Five };

struct Settings                      // plain values, filled in once per block by the plugin
{
    float level = 1;
    float mix = .5f, amount = .34f, voices = .5f, animate = 0;       // 0..1
    int mode = Detune;
    bool on = true, hold = false, shiftFree = false;
    float attack = .5f, release = .5f, senseDb = 0, glide = 0;       // ours; these defaults are the plain pedal
    float width = 0, lowKeep = 0, tone = .5f;
    // bends, 0..1
    float blind = 0, stuck = 0, crack = 0, starve = 0, flip = 0, loop = 0;
    int bits = Full;
};

// Shift: 13 equal zones of the knob, 0..12 semitones, with a little hysteresis so a knob on an edge does not chatter.
inline int zoneOf(float v) { return std::max(0, std::min(12, int(v * 13))); }
inline int zoneHeld(float v, int was)
{
    const float h = .006f;
    if (was >= 0 && v >= was / 13.f - h && v < (was + 1) / 13.f + h) return was;
    return zoneOf(v);
}

// ---------------------------------------------------------------------------------------------------------------
// Band-limited rate change: a windowed sinc, tabulated in 64 phases, read with linear interpolation between them.
// ---------------------------------------------------------------------------------------------------------------
template <int N>
struct Sinc
{
    static constexpr int kPhases = 64;
    float t[kPhases + 1][N];
    void design(double cutoff)                    // cutoff in cycles per input sample (< 0.5)
    {
        for (int p = 0; p <= kPhases; ++p)
        {
            double sum = 0;
            for (int i = 0; i < N; ++i)
            {
                const double x = i - (N / 2 - 1) - double(p) / kPhases;          // distance from the wanted point
                const double a = 2 * 3.141592653589793 * cutoff * x;
                const double s = std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
                const double w = (x + N / 2) / N;                                // 0..1 across the kernel
                const double win = w <= 0 || w >= 1 ? 0 : .42 - .5 * std::cos(2 * 3.141592653589793 * w) + .08 * std::cos(4 * 3.141592653589793 * w);
                t[p][i] = float(s * win);
                sum += s * win;
            }
            for (int i = 0; i < N; ++i) t[p][i] = float(t[p][i] / sum);
        }
    }
    // ring: power-of-two buffer written twice (i and i + size), so a run of N never wraps. base = first tap.
    float at(const float* ring, unsigned base, unsigned mask, float frac) const
    {
        const float f = frac * kPhases;
        int p = int(f);
        if (p >= kPhases) p = kPhases - 1;
        const float k = f - p;
        const float* r = ring + (base & mask);
        float a = 0, b = 0;
        for (int i = 0; i < N; ++i) { a += r[i] * t[p][i]; b += r[i] * t[p + 1][i]; }
        return a + (b - a) * k;
    }
};

struct Ring                                       // 128 samples, mirrored
{
    static constexpr unsigned kSize = 128, kMask = kSize - 1;
    float d[2 * kSize];
    unsigned w = 0;
    void clear() { std::fill(d, d + 2 * kSize, 0.f); w = 0; }
    void push(float x) { d[w & kMask] = d[(w & kMask) + kSize] = x; ++w; }
};

// First-order shelf used as pre-emphasis, and its exact inverse as de-emphasis: together they are a wire.
struct Emphasis
{
    float b0 = 1, b1 = 0, a1 = 0;
    void design(float zeroHz, float poleHz, float sr)          // unity at DC, pole/zero above
    {
        const float kz = std::tan(kPi * zeroHz / sr), kp = std::tan(kPi * poleHz / sr);
        const float g = kp / kz, z = (kz - 1) / (kz + 1), p = (kp - 1) / (kp + 1);
        // H = g (1 + z q) / (1 + p q), q = one sample of delay
        b0 = g * (1 + kz) / (1 + kp); b1 = b0 * z; a1 = p;
    }
    struct State { float x = 0, y = 0; };
    float pre(State& s, float x) const { const float y = b0 * x + b1 * s.x - a1 * s.y; s.x = x; s.y = y; return y; }
    float de(State& s, float x) const { const float y = (x + a1 * s.x - b1 * s.y) / b0; s.x = x; s.y = y; return y; }
};

struct LowPass3                                   // 3rd-order Butterworth: one pole and one pole pair (Q = 1)
{
    float g1 = 0, b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    void design(float hz, float sr)
    {
        const float k = std::tan(kPi * clampf(hz, 20, sr * .45f) / sr);
        g1 = k / (1 + k);
        const float n = 1 / (1 + k + k * k);
        b0 = k * k * n; b1 = 2 * b0; b2 = b0; a1 = 2 * (k * k - 1) * n; a2 = (1 - k + k * k) * n;
    }
    struct State { float s = 0, z1 = 0, z2 = 0; };
    float run(State& st, float x) const
    {
        const float v = (x - st.s) * g1, y1 = v + st.s;
        st.s = y1 + v;
        const float y = b0 * y1 + st.z1;
        st.z1 = b1 * y1 - a1 * y + st.z2;
        st.z2 = b2 * y1 - a2 * y;
        return y;
    }
};

// ---------------------------------------------------------------------------------------------------------------
class Engine
{
public:
    static constexpr int kMaxWindow = 4096;
    static constexpr int kDefaultWindow = 2048;          // samples at 32.768 kHz: why, in docs/DESIGN.md
    static constexpr int kCtl = 32;                      // host samples between control updates
    static constexpr float kReconHz = 7200;
    static constexpr float kEmphZero = 1500, kEmphPole = 4800;          // about +10 dB at the top

    // window: the length of the ramp in samples (the tests try several; the plugin uses the default)
    explicit Engine(int window = kDefaultWindow) : win(std::max(256, std::min(kMaxWindow, window))) {}

    void prepare(float rate)
    {
        sr = clampf(rate, 8000, 192000);
        for (int c = 0; c < 2; ++c) line[c].assign(kSize, 0.f);
        step = kDspRate / sr;
        ratioBack = sr / kDspRate;
        const float low = std::min(sr, kDspRate);
        down.design(double(.45f * low / sr));
        up.design(double(.45f * low / kDspRate));
        emph.design(kEmphZero, std::min(kEmphPole, sr * .4f), sr);
        lp.design(kReconHz, sr);
        smoothK = 1 - std::exp(-1 / (.012f * sr));
        ratioK = 1 - std::exp(-1 / (.0006f * kDspRate));
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            if (!line[c].empty()) std::fill(line[c].begin(), line[c].end(), 0.f);
            inRing[c].clear(); outRing[c].clear(); preS[c] = {}; deS[c] = {}; lpS[c] = {}; keep[c] = 0; toneS[c] = 0; fb[c] = 0; held[c] = 0;
        }
        w = 0; acc = 0; ctl = 0; ph[0] = ph[1] = .5f;
        env = 0; envOut = 0; raw = 0;
        lfoPh = 0; lfoFrom = 0; lfoTo = 0; lfo = 0; lfo1 = 0; seed = 0x9e3779b9u;
        stuckPh = 0; stuckNow = false; stuckSeed = 0x1234567u;
        rat[0] = rat[1] = tgt[0] = tgt[1] = 1;
        st = 0; zone = -1; shiftSt = 0; holdCount = 0;
        caught = false; frozen = 0; heard = 0; quiet = kLoop;
        first = true;
    }

    void snap() { first = true; zone = -1; ctl = 0; }            // a program, not a hand: go straight there

    // what the tests and nothing else look at
    float envelope() const { return envOut; }
    bool holding() const { return caught; }
    float flutter() const { return lfo; }
    float semitonesUp() const { return 12 * std::log2(tgt[0]); }
    float semitonesDown() const { return 12 * std::log2(tgt[1]); }

    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const float m = clampf(s.mix, 0, 1), v = clampf(s.voices, 0, 1);
        const float dryT = m >= 1 ? 0 : std::cos(m * kPi * .5f), wetT = m <= 0 ? 0 : std::sin(m * kPi * .5f) * kWetTrim;
        const float loT = v >= 1 ? 0 : std::cos(v * kPi * .5f) * (1 - .85f * s.crack), upT = v <= 0 ? 0 : std::sin(v * kPi * .5f);
        const float onT = s.on ? 1.f : 0.f;
        const float width = clampf(s.width, 0, 1);
        // Low Keep: below this frequency the sound is not shifted (0 = off)
        const float keepHz = s.lowKeep > .005f ? 60 * std::pow(10.f, s.lowKeep) : 0;      // 60..600 Hz
        const float keepGT = 1 - std::exp(-2 * kPi * (keepHz > 0 ? keepHz : 60.f) / sr), keepT = keepHz > 0 ? 1.f : 0.f;
        // Tone: below the middle a low-pass closes, above it the top of the voices is lifted
        const float tone = clampf(s.tone, 0, 1);
        const float toneG = tone < .5f ? 1 - std::exp(-2 * kPi * 600 * std::pow(20.f, tone * 2) / sr) : 1 - std::exp(-2 * kPi * 2500 / sr);
        const float toneDark = tone < .495f ? 1.f : 0.f, toneLift = tone > .505f ? (tone - .5f) * 2.4f : 0.f;
        if (first)
        {
            dry = dryT; wet = wetT; gu = upT; gd = loT; on = onT; wd = width; lv = s.level;
            keepG = keepGT; keepAmt = keepT; toneK = toneG; dark = toneDark; lift = toneLift;
        }

        for (int i = 0; i < n; ++i)
        {
            const float xl = inL[i], xr = inR[i];
            const float cl = finite0(xl), cr = finite0(xr);
            dry += (dryT - dry) * smoothK; wet += (wetT - wet) * smoothK; gu += (upT - gu) * smoothK; gd += (loT - gd) * smoothK;
            on += (onT - on) * smoothK; wd += (width - wd) * smoothK; lv += (s.level - lv) * smoothK;
            if (std::fabs(onT - on) < 1e-4f) on = onT;

            keepG += (keepGT - keepG) * smoothK; keepAmt += (keepT - keepAmt) * smoothK; toneK += (toneG - toneK) * smoothK;
            dark += (toneDark - dark) * smoothK; lift += (toneLift - lift) * smoothK;
            if (keepAmt < 1e-4f && keepT == 0) keepAmt = 0;

            const float p[2] = {emph.pre(preS[0], cl), emph.pre(preS[1], cr)};

            // ---- the detector (hears the emphasised signal: snappier, and bass thumps push it less) ----
            const float a = std::max(std::fabs(p[0]), std::fabs(p[1]));
            raw = a > raw ? a : raw * rawFall;
            if (--ctl <= 0) { ctl = kCtl; control(s); }
            env += (raw - env) * (raw > env ? atkK : relK);

            // ---- into the 32.768 kHz world ----
            float send[2];
            for (int c = 0; c < 2; ++c)
            {
                keep[c] += (p[c] - keep[c]) * keepG;
                send[c] = p[c] - keepAmt * keep[c];
                inRing[c].push(send[c]);
            }
            acc += step;
            while (acc >= 1)
            {
                acc -= 1;
                const float back = acc * ratioBack;                     // how long ago this DSP instant was, in host samples
                const int whole = int(back) + 1;
                const float frac = whole - back;
                const unsigned base = inRing[0].w - 1u - unsigned(whole) - (kDown / 2 - 1);
                float x[2] = {down.at(inRing[0].d, base - kDown / 2, Ring::kMask, frac), down.at(inRing[1].d, base - kDown / 2, Ring::kMask, frac)};
                float y[2];
                voices(s, x, y);
                outRing[0].push(y[0]); outRing[1].push(y[1]);
            }

            // ---- and back ----
            const unsigned ob = outRing[0].w - kUp;
            float out[2];
            for (int c = 0; c < 2; ++c)
            {
                float y = up.at(outRing[c].d, ob, Ring::kMask, acc);
                y = lp.run(lpS[c], y);
                toneS[c] += (y - toneS[c]) * toneK;
                y += dark * (toneS[c] - y) + lift * (y - toneS[c]);
                y += keepAmt * keep[c];                                 // the lows go round the shifter, not through it
                const float mixed = dry * p[c] + wet * y;
                out[c] = ceiling(emph.de(deS[c], mixed) * lv, c == 0 ? cl : cr);
                if (!(std::fabs(out[c]) < 64.f)) { out[c] = 0; deS[c] = {}; lpS[c] = {}; }
            }
            if (on >= 1) { outL[i] = out[0]; outR[i] = out[1]; }
            else if (on <= 0) { outL[i] = xl; outR[i] = xr; }            // bypass: the input, bit for bit
            else { outL[i] = xl + (out[0] - xl) * on; outR[i] = xr + (out[1] - xr) * on; }
        }
        first = false;
    }

private:
    static constexpr int kDown = 32, kUp = 24;
    static constexpr unsigned kSize = 16384, kMask = kSize - 1;
    static constexpr int kLoop = 13104, kSeam = 2048;         // Hold: 0.4 s goes round, 62 ms of crossfade (at 32.768 kHz)

    float rnd(uint32_t& q) { q ^= q << 13; q ^= q >> 17; q ^= q << 5; return (q >> 8) * (1.f / 16777216.f); }

    // Every kCtl samples: where the two voices should be, in semitones.
    void control(const Settings& s)
    {
        const float dt = kCtl / sr;
        const float an = clampf(s.animate, 0, 1), amt = clampf(s.amount, 0, 1);
        rawFall = std::exp(-1 / (.004f * sr));                                     // bridges a cycle of low notes
        const float atk = .0005f * std::pow(120.f, clampf(s.attack, 0, 1));        // 0.5 .. 60 ms, 5.5 at the middle
        const float rel = .018f * std::pow(50.f, clampf(s.release, 0, 1));         // 18 ms .. 0.9 s, 127 at the middle
        atkK = 1 - std::exp(-1 / (atk * sr));
        relK = 1 - std::exp(-1 / (rel * sr));

        // threshold falls as Animate rises; from the threshold to 24 dB above it the push grows from none to all
        const float thr = -30 - 12 * an + clampf(s.senseDb, -12, 12);
        const float db = 20 * std::log10(env + 1e-9f);
        float e = clampf((db - thr) / 24, 0, 1);
        // at the very top the detector stops being polite: the raw ripple of the signal shakes the pitch
        const float wild = clampf((an - .8f) * 5, 0, 1);
        if (wild > 0 && e > 0) e = clampf(e + wild * .35f * (clampf((20 * std::log10(raw + 1e-9f) - thr) / 24, 0, 1) - e) * 2.f, 0, 1);
        if (s.flip > 0) e += s.flip * ((1 - e) - e);                               // bend: envelope upside down
        // Hold keeps the push with the sound: until the sound is caught a bigger one still gets in, then it stands still.
        const float rest = clampf(s.flip, 0, 1);                                   // where the push sits in silence
        if (!s.hold) envOut = an > 0 ? e : 0;
        else if (!caught && an > 0 && std::fabs(e - rest) > std::fabs(envOut - rest)) envOut = e;

        // Flutter: a smoothed sample-and-hold whose own output speeds and slows its clock
        if (!s.hold)
        {
            const float rate = (1.0f + 6.0f * an) * (1 + .75f * lfo);
            lfoPh += std::max(.15f, rate) * dt;
            if (lfoPh >= 1)
            {
                lfoPh -= std::floor(lfoPh);
                lfoFrom = lfoTo;
                const float r = rnd(seed) * 2 - 1;
                lfoTo = r * (.35f + .65f * std::fabs(r));
                if (std::fabs(lfoTo - lfoFrom) < .25f) lfoTo = lfoFrom > 0 ? lfoFrom - .6f : lfoFrom + .6f;
            }
            const float k = 1 - std::exp(-dt * std::max(1.4f, rate) * 3.f);
            lfo1 += (lfoTo - lfo1) * k;
            lfo += (lfo1 - lfo) * k;
        }

        float semis;
        if (s.mode == Shift)
        {
            float want;
            if (s.shiftFree) { want = amt * 12; zone = -1; }
            else { zone = zoneHeld(amt, zone); want = float(zone); }
            if (first || s.glide <= 0) shiftSt = want;
            else shiftSt += (want - shiftSt) * (1 - std::exp(-dt / (.4f * s.glide * s.glide + .002f)));
            semis = shiftSt + 14 * an * an * an * an * envOut;
        }
        else
        {
            shiftSt = amt;
            semis = amt;                                                           // 0..1 semitone each way
            if (s.mode == Detune) semis += 18 * an * an * an * an * envOut;
            else semis += 1.5f * an * an * lfo;                                    // may cross unison and swap the voices
        }
        st = semis;
        float upSt = semis, dnSt = -semis;
        if (s.crack > 0) dnSt = -semis * (1 + .6f * s.crack) + .8f * s.crack;      // the cracked mirror reflects crooked
        if (s.starve > 0) { const float droop = 2.5f * s.starve * clampf(env * 3, 0, 1); upSt -= droop; dnSt -= droop; }
        tgt[0] = std::pow(2.f, clampf(upSt, -30, 30) / 12);
        tgt[1] = std::pow(2.f, clampf(dnSt, -30, 30) / 12);
        if (first) { rat[0] = tgt[0]; rat[1] = tgt[1]; }

        // bend: the ramp sticks now and then
        stuckPh += dt * 7;
        if (stuckPh >= 1) { stuckPh -= 1; stuckNow = rnd(stuckSeed) < s.stuck * .85f; }
        if (s.stuck <= 0) stuckNow = false;
    }

    // One sample at 32.768 kHz: write the line, read it with two heads per voice.
    void voices(const Settings& s, const float x[2], float y[2])
    {
        // Hold freezes what the voices read: the last 0.4 s goes round in the line. Pressed in silence, or right after a note
        // began, it waits until there are 0.4 s with sound in them.
        quiet = std::max(std::fabs(x[0]), std::fabs(x[1])) > .002f ? 0 : std::min(quiet + 1, kLoop);
        heard = quiet >= kLoop ? 0 : std::min(heard + 1, kLoop);
        if (!s.hold) caught = false;
        else if (heard >= kLoop) caught = true;
        frozen = clampf(frozen + (caught ? 1.f : -1.f) / kSeam, 0, 1);
        for (int c = 0; c < 2; ++c)
        {
            float in = x[c];
            if (s.loop > 0) in = soft(in + .72f * s.loop * fb[c]);
            if (s.bits != Full) { const float q = s.bits == Eight ? 64.f : 10.f; in = std::floor(in * q + .5f) / q; }
            // the input fades into the start of the loop, so the seam is smooth and is part of the loop from then on
            line[c][w & kMask] = frozen > 0 ? in + (line[c][(w - unsigned(kLoop)) & kMask] - in) * frozen : in;
        }
        float v[2][2];                                    // [voice][channel]
        for (int k = 0; k < 2; ++k)
        {
            rat[k] += (tgt[k] - rat[k]) * ratioK;
            if (!stuckNow)
            {
                ph[k] += (1 - rat[k]) / win;              // the delay grows when reading slower, shrinks when faster
                if (ph[k] >= 1) ph[k] -= 1;
                else if (ph[k] < 0) ph[k] += 1;
            }
            const float other = ph[k] < .5f ? ph[k] + .5f : ph[k] - .5f;
            // the crossfade: each head alone for a quarter of the ramp, shared for the rest (the two always add to 1)
            const float tri = 1 - std::fabs(2 * ph[k] - 1);
            const float g1 = clampf(2 * tri - .5f, 0, 1), g2 = (1 - g1) * (1 - s.blind);
            const float d1 = 4 + ph[k] * win, d2 = 4 + other * win;
            for (int c = 0; c < 2; ++c) v[k][c] = g1 * tap(c, d1) + g2 * tap(c, d2);
        }
        ++w;
        float o[2];
        const float even = 1 / std::sqrt(1 + wd * wd);
        for (int c = 0; c < 2; ++c)
        {
            const float side = c == 0 ? wd : -wd;          // upper to the left, lower to the right, at the same total power
            o[c] = v[0][c] * gu * (1 + side) + v[1][c] * gd * (1 - side);
            o[c] *= even;
            fb[c] = s.loop > 0 ? .5f * (v[0][c] + v[1][c]) : 0.f;
        }
        if (s.starve > 0)                                  // bend: the clock starved, the output held for a few ticks
        {
            if (--holdCount <= 0) { holdCount = 1 + int(s.starve * 7); held[0] = o[0]; held[1] = o[1]; }
            o[0] = held[0]; o[1] = held[1];
        }
        y[0] = o[0]; y[1] = o[1];
    }

    float tap(int c, float d) const
    {
        const unsigned di = unsigned(d);
        const float f = d - float(di);
        const float a = line[c][(w - di) & kMask], b = line[c][(w - di - 1) & kMask];
        return a + (b - a) * f;
    }

    const int win;
    float sr = 44100, step = 1, ratioBack = 1, smoothK = .01f, ratioK = .05f;
    Sinc<kDown> down;
    Sinc<kUp> up;
    Emphasis emph;
    LowPass3 lp;
    std::vector<float> line[2];
    Ring inRing[2], outRing[2];
    Emphasis::State preS[2], deS[2];
    LowPass3::State lpS[2];
    float keep[2]{}, toneS[2]{}, fb[2]{}, held[2]{};
    unsigned w = 0;
    float acc = 0;
    int ctl = 0, holdCount = 0, heard = 0, quiet = kLoop;
    bool caught = false;
    float frozen = 0;
    float ph[2] = {.5f, .5f}, rat[2] = {1, 1}, tgt[2] = {1, 1};
    float env = 0, envOut = 0, raw = 0, rawFall = .99f, atkK = .1f, relK = .001f;
    float lfoPh = 0, lfoFrom = 0, lfoTo = 0, lfo = 0, lfo1 = 0, stuckPh = 0, st = 0, shiftSt = 0;
    uint32_t seed = 1, stuckSeed = 1;
    bool stuckNow = false, first = true;
    int zone = -1;
    float dry = 1, wet = 0, gu = 0, gd = 0, on = 1, wd = 0, lv = 1, keepG = .01f, keepAmt = 0, toneK = .3f, dark = 0, lift = 0;
};

}  // namespace mz
