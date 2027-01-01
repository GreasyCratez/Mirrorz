// Mirrorz engine tests: python tools/run_tests.py. Prints what it measures and fails on what must hold.
#include "../src/mz_engine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <vector>
using namespace mz;
using V = std::vector<float>;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
static const float sr = 48000;
struct Out { V l, r, env, st, lfo; };
static Out run(Engine& e, const Settings& s, const V& l, const V& r, int block = 128, std::function<void(size_t, Settings&)> move = nullptr)
{
    Out o; o.l.resize(l.size()); o.r.resize(l.size());
    Settings now = s;
    for (size_t at = 0; at < l.size(); at += size_t(block))
    {
        const int n = int(std::min(l.size() - at, size_t(block)));
        if (move) move(at, now);
        e.process(now, &l[at], &r[at], &o.l[at], &o.r[at], n);
        o.env.push_back(e.envelope()); o.st.push_back(e.semitonesUp()); o.lfo.push_back(e.flutter());
    }
    return o;
}
static float rms(const V& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += double(x[i]) * x[i]; return float(std::sqrt(s / double(b - a))); }
static float db(float x) { return 20 * std::log10(std::max(x, 1e-12f)); }
static float amp(const V& x, float f, size_t a, size_t b)
{
    double c = 0, s = 0, w = 0;
    for (size_t i = a; i < b; i++) { const double h = .5 - .5 * std::cos(6.283185307 * double(i - a) / double(b - a)), p = 6.283185307 * f * double(i) / sr; c += h * x[i] * std::cos(p); s += h * x[i] * std::sin(p); w += h; }
    return float(2 * std::sqrt(c * c + s * s) / w);
}
static V tone(float f, float a, float sec) { V x(size_t(sec * sr)); for (size_t i = 0; i < x.size(); i++) x[i] = a * std::sin(float(6.283185307 * f * i / sr)); return x; }
// the commonest cycle length -> frequency: the flat parts of the crossfade give it exactly, the faded parts scatter
static float medianHz(const V& x, size_t a, size_t b)
{
    std::vector<double> per; double last = -1;
    for (size_t i = a + 1; i < b; i++) if (x[i - 1] < 0 && x[i] >= 0) { const double t = i - 1 + x[i - 1] / double(x[i - 1] - x[i]); if (last > 0) per.push_back(t - last); last = t; }
    if (per.size() < 8) return 0;
    std::sort(per.begin(), per.end());
    const size_t n = per.size() / 5; size_t best = 0;
    for (size_t i = 0; i + n < per.size(); i++) if (per[i + n] - per[i] < per[best + n] - per[best]) best = i;
    double sum = 0; for (size_t i = best; i <= best + n; i++) sum += per[i];
    return float(sr * (n + 1) / sum);
}
// everything within 70 Hz of f: a shifted tone is a comb of lines round its pitch, not one line
static float band(const V& x, float f, size_t a, size_t b) { double s = 0; for (float g = f - 70; g <= f + 70; g += 1) { const float m = amp(x, g, a, b); s += double(m) * m; } return float(std::sqrt(s / 1.5)); }
static Settings wetOnly() { Settings s; s.mix = 1; s.animate = 0; s.amount = 0; s.voices = 1; return s; }
// a struck drum: a falling sine and a burst of noise
static V drum(float total, float level, float at)
{
    V x(size_t(total * sr), 0.f); uint32_t q = 5; double ph = 0;
    for (size_t i = size_t(at * sr); i < x.size(); i++)
    {
        const float t = (i - at * sr) / sr; q = q * 1664525u + 1013904223u;
        ph += (55 + 120 * std::exp(-t * 30)) / sr;
        x[i] = level * (std::sin(float(6.283185307 * ph)) * std::exp(-t * 9) + .5f * ((q >> 8) / 8388608.f - 1) * std::exp(-t * 60));
    }
    return x;
}

int main()
{
    Engine e; e.prepare(sr);

    std::printf("shift: both voices in all 13 zones (500 Hz, error in cents)\n");
    {
        const V x = tone(500, .1f, 4);
        float worst = 0;
        for (int z = 0; z < 13; z++)
        {
            std::printf("  zone %2d:", z);
            for (int voice = 1; voice >= 0; voice--)
            {
                Settings s = wetOnly(); s.mode = Shift; s.amount = (z + .5f) / 13; s.voices = float(voice);
                e.prepare(sr); Out o = run(e, s, x, x);
                const float want = 500 * std::pow(2.f, (voice ? z : -z) / 12.f), got = medianHz(o.l, size_t(sr), x.size());
                const float c = 1200 * std::log2(got / want); worst = std::max(worst, std::fabs(c));
                std::printf("  %s %7.1f Hz (%+5.1f c)", voice ? "up" : "down", got, c);
            }
            std::printf("\n");
        }
        check(worst < 6, "every zone within 6 cents, both voices");
        check(zoneOf(.46f) == 5 && zoneOf(1) == 12 && zoneOf(0) == 0 && zoneOf(.5f) == 6, "46 % is the perfect fourth, noon the tritone");
        check(zoneHeld(5 / 13.f - .004f, 5) == 5 && zoneHeld(5 / 13.f - .008f, 5) == 4 && zoneHeld(6 / 13.f + .004f, 5) == 5, "hysteresis of 0.6 % of travel");
    }

    std::printf("detune: range\n");
    {
        const V x = tone(2000, .1f, 6);
        for (float a : {0.f, .34f, .5f, 1.f})
        {
            std::printf("  Amount %3.0f:", a * 100);
            float err = 0;
            for (int voice = 1; voice >= 0; voice--)
            {
                Settings s = wetOnly(); s.amount = a; s.voices = float(voice);
                e.prepare(sr); Out o = run(e, s, x, x);
                const float c = 1200 * std::log2(medianHz(o.l, size_t(sr), x.size()) / 2000);
                std::printf("  %+6.1f c", c); err = std::max(err, std::fabs(c - (voice ? 100 : -100) * a));
            }
            std::printf("\n");
            check(err < 4, "as set, mirrored");
        }
    }

    std::printf("window: lag, flutter (octave up), flutter rate at a half step, 80 Hz\n");
    for (int w : {1024, 2048, 4096})
    {
        Engine z(w);
        V x(size_t(1.f * sr), 0.f); for (int i = 0; i < 48; i++) x[9600 + i] = .3f * std::sin(kPi * i / 48);
        Settings s = wetOnly(); z.prepare(sr); Out o = run(z, s, x, x);
        size_t k = 9600; for (size_t i = 9600; i < x.size(); i++) if (std::fabs(o.l[i]) > std::fabs(o.l[k])) k = i;
        const float lag = (float(k) - 9624) / sr * 1000;
        std::printf("  %4d: lag %5.1f ms |", w, lag);
        for (float f : {80.f, 110.f, 1000.f})
        {
            const V t = tone(f, .1f, 6); Settings u = wetOnly(); u.mode = Shift; u.amount = 1; z.prepare(sr); Out p = run(z, u, t, t);
            // envelope in windows of one cycle of the shifted tone (at least 10 ms)
            const size_t n = size_t(std::max(.01f, 1 / (f * 2)) * sr); float lo = 1e9f, hi = 0;
            for (size_t i = size_t(sr); i + n < t.size(); i += n / 2) { const float a = rms(p.l, i, i + n); lo = std::min(lo, a); hi = std::max(hi, a); }
            std::printf(" %4.0f Hz: depth %4.1f dB |", f, db(hi / std::max(lo, 1e-6f)));
        }
        double mean = 0; int cnt = 0;
        for (float f = 70; f < 1200; f *= 1.09f)
        { const V t = tone(f, .1f, 3); Settings u = wetOnly(); u.mode = Shift; u.amount = 7.5f / 13; z.prepare(sr); Out p = run(z, u, t, t);
          const size_t n = 960; double m = 0, q = 0; int k = 0; for (size_t i = size_t(sr); i + n < t.size(); i += n / 2) { const double a = rms(p.l, i, i + n); m += a; q += a * a; k++; }
          m /= k; mean += std::sqrt(std::max(0., q / k - m * m)) / m; cnt++; }
        std::printf(" level unsteadiness over 70..1200 Hz (fifth up): %.0f %% |", mean / cnt * 100);
        std::printf(" rate: %.1f Hz at the octave, %.2f Hz at a half step\n", 2 * 1.f * kDspRate / w, 2 * (std::pow(2.f, 1 / 12.f) - 1) * kDspRate / w);
        if (w == 2048) check(lag > 25 && lag < 40, "2048: lag 25..40 ms");
    }

    std::printf("flutter of the crossfade at 2048, measured (200 Hz, octave up: level over time)\n");
    {
        const V t = tone(400, .1f, 5); Settings u = wetOnly(); u.mode = Shift; u.amount = 1; e.prepare(sr); Out p = run(e, u, t, t);
        V env; for (size_t i = size_t(sr); i + 240 < t.size(); i += 48) env.push_back(rms(p.l, i, i + 240));
        double mean = 0; for (float v : env) mean += v; mean /= env.size();
        float best = 0, bf = 0; for (float f = 2; f < 60; f += .25f) { double c = 0, s = 0; for (size_t i = 0; i < env.size(); i++) { const double a = 6.283185307 * f * i * .001; c += (env[i] - mean) * std::cos(a); s += (env[i] - mean) * std::sin(a); } const float m = float(std::sqrt(c * c + s * s)); if (m > best) { best = m; bf = f; } }
        std::printf("  strongest flutter %.2f Hz\n", bf); check(std::fabs(bf - 32) < 1.5f, "two crossfades per ramp: 32 Hz at the octave");
    }

    std::printf("dry: Mix 0, gain 20 Hz .. 18 kHz\n");
    {
        float worst = 0;
        for (float f : {20.f, 60.f, 250.f, 1000.f, 2500.f, 5000.f, 10000.f, 18000.f})
        { const V x = tone(f, .2f, 1); Settings s; s.mix = 0; s.animate = .5f; e.prepare(sr); Out o = run(e, s, x, x); const float g = db(amp(o.l, f, 24000, x.size()) / amp(x, f, 24000, x.size())); worst = std::max(worst, std::fabs(g)); std::printf("  %.0f: %+.3f", f, g); }
        std::printf("\n"); check(worst < .1f, "dry flat within 0.1 dB");
    }

    std::printf("low-pass: the filter alone, and the whole wet path (unison)\n");
    {
        LowPass3 lp; lp.design(Engine::kReconHz, sr);
        auto g = [&](float f) { LowPass3::State st; V x = tone(f, 1, .5f); for (float& v : x) v = lp.run(st, v); return db(amp(x, f, 4800, x.size())); };
        std::printf("  filter: 1k %+.1f, 7.2k %+.1f, 14.4k %+.1f, 19k %+.1f dB\n", g(1000), g(7200), g(14400), g(19000));
        check(std::fabs(g(7200) + 3) < .3f && g(14400) - g(7200) < -16, "3rd order: -3 dB at 7.2 kHz, about -18 dB an octave up");
        std::printf("  wet path:");
        for (float f : {100.f, 1000.f, 4000.f, 7000.f, 10000.f, 14000.f})
        { const V x = tone(f, .1f, 2); Settings s = wetOnly(); e.prepare(sr); Out o = run(e, s, x, x); std::printf("  %.0f: %+.1f", f, db(rms(o.l, size_t(sr), x.size()) / rms(x, size_t(sr), x.size()))); }
        std::printf("\n");
    }

    std::printf("envelope: threshold, rise and fall (Detune)\n");
    {
        for (float an : {.2f, .5f, 1.f})
        {
            float thr = 0;
            for (float level = -60; level <= 0; level += 1)
            { const V x = tone(300, std::pow(10.f, level / 20), .6f); Settings s; s.animate = an; e.prepare(sr); Out o = run(e, s, x, x); if (o.env.back() > 0) { thr = level; break; } }
            std::printf("  Animate %3.0f: a 300 Hz tone starts to bend at %.0f dBFS\n", an * 100, thr);
        }
        const V x = drum(3, .5f, .5f); Settings s; s.animate = .64f; s.amount = 0; e.prepare(sr); Out o = run(e, s, x, x, 48);
        size_t pk = 0; for (size_t i = 0; i < o.env.size(); i++) if (o.env[i] > o.env[pk]) pk = i;
        size_t up = pk; while (up > 500 && o.env[up] > .1f * o.env[pk]) up--;
        size_t dn = pk; while (dn + 1 < o.env.size() && o.env[dn] > .1f * o.env[pk]) dn++;
        std::printf("  drum hit: push %.2f, peak %.0f ms after the hit (rise %.0f ms), back under a tenth after %.0f ms; %.1f st at the peak\n", o.env[pk], pk - 500.0, double(pk - up), double(dn - pk), o.st[pk]);
        check(o.env[pk] > .6f && pk - 500 < 40 && dn - pk > 80 && dn - pk < 700 && o.env[499] == 0, "up at once, back within 0.7 s, nothing before the hit");
        for (float an : {0.f, .37f, .64f, .69f, 1.f})
        { Settings u; u.animate = an; u.amount = 0; e.prepare(sr); Out p = run(e, u, x, x, 48); float m = 0; for (float v : p.st) m = std::max(m, v);
          u.mode = Shift; e.prepare(sr); Out q = run(e, u, x, x, 48); float n = 0; for (float v : q.st) n = std::max(n, v);
          std::printf("  Animate %3.0f: largest bend, Detune %.2f st, Shift %.2f st\n", an * 100, m, n); if (an == 0) check(m == 0 && n == 0, "Animate 0: no bend"); else check(n < m, "Shift bends less"); }
        Settings h; h.animate = .7f; h.amount = 0; e.prepare(sr); Out p = run(e, h, x, x, 48, [](size_t at, Settings& z) { z.hold = at >= size_t(.53f * sr); });
        check(p.env[700] > .2f && p.env[2000] >= p.env[700] && p.env.back() == p.env[2000], "Hold after a hit: the push stays");
        e.prepare(sr); p = run(e, h, x, x, 48, [](size_t at, Settings& z) { z.hold = at < size_t(2.5f * sr); });
        const size_t late = size_t(p.env.size() - 60);
        std::printf("  Hold before the first hit: push %.2f after 0.4 s of rest, %.2f after the hit, %.2f long after\n", p.env[400], p.env[700], p.env[late]);
        check(p.env[400] == 0 && p.env[700] > .2f && p.env[1400] >= p.env[700], "Hold pressed in silence: the next hit is held");
        h.flip = 1; e.prepare(sr); p = run(e, h, x, x, 48, [](size_t, Settings& z) { z.hold = true; });
        check(p.env[1400] <= p.env[700] && p.env[1400] < .8f, "Flip: held just the same, upside down");
    }

    std::printf("Hold: the voices freeze\n");
    for (float rate : {44100.f, 48000.f})
    {
        // a note that ends at 2 s; Hold from 1.5 s to 6 s; another note, 620 Hz, plays from 4 s to 5 s
        const size_t n = size_t(9 * rate); V x(n, 0.f);
        for (size_t i = 0; i < n; i++) { const float t = i / rate; if (t < 2) x[i] = .3f * std::sin(6.2831853f * 330 * t) * std::min(1.f, (2 - t) / .01f); else if (t > 4 && t < 5) x[i] = .3f * std::sin(6.2831853f * 620 * t) * std::min({1.f, (t - 4) / .01f, (5 - t) / .01f}); }
        for (int mode : {Detune, Flutter, Shift})
        {
            Out o[2];
            for (int h : {0, 1}) { Settings s = wetOnly(); s.mode = mode; s.amount = .4f; s.animate = .38f; Engine z; z.prepare(rate); o[h].l = x; o[h].r = x;
                for (size_t at = 0; at + 128 <= n; at += 128) { s.hold = h && at >= size_t(1.5f * rate) && at < size_t(6 * rate); z.process(s, &x[at], &x[at], &o[h].l[at], &o[h].r[at], 128); } }
            auto lev = [&](const V& v, float a, float b) { return rms(v, size_t(a * rate), size_t(b * rate)); };
            auto jump = [&](const V& v, float a, float b) { float m = 0; for (size_t i = size_t(a * rate); i < size_t(b * rate); i++) m = std::max(m, std::fabs(v[i + 1] - 2 * v[i] + v[i - 1])); return m; };
            const float live = lev(o[0].l, .5f, 1.4f), off = lev(o[0].l, 2.6f, 3.9f), kept = lev(o[1].l, 2.6f, 3.9f), later = lev(o[1].l, 5.2f, 5.9f), gone = lev(o[1].l, 6.5f, 8.5f);
            std::printf("  %.0f Hz, mode %d: playing %.4f; note over: %.6f without Hold, %.4f with, %.4f 3 s later; %.6f after letting go; roughest %.4f playing, %.4f held, %.4f at release\n", rate, mode, live, off, kept, later, gone, jump(o[0].l, .5f, 1.4f), jump(o[1].l, 1.45f, 5.9f), jump(o[1].l, 5.95f, 6.4f));
            check(off < 1e-4f && kept > .5f * live && kept < 1.5f * live, "the sound stays when the note is over");
            check(later > .8f * kept && later < 1.25f * kept, "it neither fades nor grows, and new notes do not get in");
            check(gone < 1e-4f, "it ends when Hold goes off");
            check(jump(o[1].l, 1.45f, 6.4f) < 1.7f * jump(o[0].l, .5f, 1.4f), "no click going in, round the loop, or going out");
        }
        // pressed in silence, then one short hit
        V y(n, 0.f); for (size_t i = size_t(1 * rate); i < size_t(1.1f * rate); i++) y[i] = .4f * std::sin(6.2831853f * 220 * (i / rate)) * std::sin(3.14159f * (i / rate - 1) / .1f);
        Settings s = wetOnly(); s.hold = true; s.amount = .3f; Engine z; z.prepare(rate); V a = y, b = y; z.process(s, y.data(), y.data(), a.data(), b.data(), int(n));
        check(rms(a, size_t(5 * rate), size_t(8 * rate)) > .01f && z.holding(), "pressed in silence: the next hit is caught and repeats");
    }

    std::printf("flutter: statistics over 120 s\n");
    {
        for (float an : {0.f, .34f, .61f, 1.f})
        {
            V x(size_t(120 * sr), 0.f); Settings s; s.mode = Flutter; s.animate = an; e.prepare(sr); Out o = run(e, s, x, x, 480);       // one value every 10 ms
            double mean = 0, sq = 0; float lo = 9, hi = -9; int still = 0, longest = 0;
            for (size_t i = 0; i < o.lfo.size(); i++) { const float v = o.lfo[i]; mean += v; sq += v * v; lo = std::min(lo, v); hi = std::max(hi, v); if (i && std::fabs(v - o.lfo[i - 1]) < .002f) longest = std::max(longest, ++still); else still = 0; }
            mean /= o.lfo.size(); sq = sq / o.lfo.size() - mean * mean;
            float worst = 0; const size_t N = o.lfo.size() - 3000;
            for (size_t lag = 100; lag < 3000; lag++) { double c = 0; for (size_t i = 0; i < N; i += 1) c += (o.lfo[i] - mean) * (o.lfo[i + lag] - mean); worst = std::max(worst, float(c / N / sq)); }
            float m = 0; for (float v : o.st) m = std::max(m, std::fabs(v - s.amount));
            std::printf("  Animate %3.0f: range %+.2f..%+.2f, spread %.2f, longest still %d ms, most alike with itself 1..30 s later %.2f, bend up to %.2f st\n", an * 100, lo, hi, std::sqrt(sq), longest * 10, worst, m);
            if (an > 0) check(longest < 60 && worst < .35f && lo < -.4f && hi > .4f, "never stuck, never periodic");      // at 0 it moves nothing
        }
    }

    std::printf("voices, width, mono\n");
    {
        const V x = tone(440, .2f, 2);
        Settings s; s.mix = 1; s.mode = Shift; s.amount = .46f; e.prepare(sr); Out a = run(e, s, x, x);
        s.width = 1; e.prepare(sr); Out b = run(e, s, x, x);
        float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max(m, std::fabs((a.l[i] + a.r[i]) - 1.41421356f * (b.l[i] + b.r[i])));
        const float up = 440 * std::pow(2.f, 5 / 12.f), dn = 440 * std::pow(2.f, -5 / 12.f);
        std::printf("  mono sum at Width 100 against Width 0, less the 3 dB, voices only: difference %.6f; Width 100: left up %.1f down %.1f dB, right up %.1f down %.1f dB\n", m, db(band(b.l, up, 24000, x.size())), db(band(b.l, dn, 24000, x.size())), db(band(b.r, up, 24000, x.size())), db(band(b.r, dn, 24000, x.size())));
        check(m < 1e-4f, "Width: a mono mix holds the same voices, 3 dB down");
        s.width = 0; s.mix = 1;
        for (float v : {0.f, .5f, 1.f}) { s.voices = v; e.prepare(sr); Out o = run(e, s, x, x); const float u = db(band(o.l, up, 24000, x.size())), d = db(band(o.l, dn, 24000, x.size())); std::printf("  Voices %3.0f: upper %.1f dB, lower %.1f dB\n", v * 100, u, d); if (v == 0) check(d - u > 25, "0: lower only"); if (v == 1) check(u - d > 25, "100: upper only"); }
        const V lows = tone(80, .2f, 2); Settings k = wetOnly(); k.mode = Shift; k.amount = 1; k.lowKeep = .8f; e.prepare(sr); Out o = run(e, k, lows, lows);
        std::printf("  Low Keep 80 at 80 Hz, octave up: at 80 Hz %.1f dB, at 160 Hz %.1f dB\n", db(band(o.l, 80, 24000, lows.size()) / .2f), db(band(o.l, 160, 24000, lows.size()) / .2f));
        check(band(o.l, 80, 24000, lows.size()) > 2 * band(o.l, 160, 24000, lows.size()), "Low Keep leaves the lows where they are");
    }

    std::printf("our own controls, and the two ends of Mix\n");
    {
        const V x = drum(3, .5f, .5f);
        auto times = [&](Settings s, double& rise, double& fall)
        { e.prepare(sr); Out o = run(e, s, x, x, 48); size_t pk = 0; for (size_t i = 0; i < o.env.size(); i++) if (o.env[i] > o.env[pk]) pk = i;
          size_t a = 500; while (a < o.env.size() && o.env[a] < .9f * o.env[pk]) a++; size_t b = pk; while (b + 1 < o.env.size() && o.env[b] > .1f * o.env[pk]) b++; rise = double(a) - 500; fall = double(b) - pk; };
        Settings s; s.animate = .6f; double r0, f0, r1, f1, r2, f2;
        s.attack = 0; times(s, r0, f0); s.attack = 1; times(s, r1, f1); s.attack = .5f; s.release = 0; times(s, r2, f2);
        double r3, f3; s.release = 1; times(s, r3, f3);
        std::printf("  Attack 0 / 100: 90 %% of the push after %.0f / %.0f ms; Release 0 / 100: gone after %.0f / %.0f ms\n", r0, r1, f2, f3);
        check(r1 > r0 + 8 && f3 > 2 * f2, "Attack and Release do what they say");
        auto thr = [&](float sense) { for (float level = -70; level <= 0; level += 1) { const V t = tone(300, std::pow(10.f, level / 20), .6f); Settings u; u.animate = .5f; u.senseDb = sense; e.prepare(sr); Out o = run(e, u, t, t); if (o.env.back() > 0) return level; } return 0.f; };
        const float a = thr(-12), b = thr(0), c = thr(12);
        std::printf("  Sense -12 / 0 / +12: starts at %.0f / %.0f / %.0f dBFS\n", a, b, c); check(b - a == 12 && c - b == 12, "Sense moves the threshold by its dB");
        const V t = tone(300, .1f, 3);
        Settings g = wetOnly(); g.mode = Shift; g.amount = 0; g.glide = 1; e.prepare(sr); Out o = run(e, g, t, t, 48, [](size_t at, Settings& z) { z.amount = at < 4800 ? 0 : 1; });
        std::printf("  Glide 100, unison to octave: %.1f st after 50 ms, %.1f after 1 s\n", o.st[150], o.st[1100]); check(o.st[150] < 4 && o.st[1100] > 10, "Glide slides between steps");
        g.glide = 0; g.shiftFree = true; g.amount = .3f; e.prepare(sr); o = run(e, g, t, t); check(std::fabs(o.st.back() - 3.6f) < .01f, "Shift Free: Shift off the semitone steps");
        for (float tn : {0.f, .5f, 1.f}) { float l[2]; int k = 0; for (float f : {200.f, 5000.f}) { const V v = tone(f, .1f, 2); Settings u = wetOnly(); u.tone = tn; e.prepare(sr); Out p = run(e, u, v, v); l[k++] = db(rms(p.l, size_t(sr), v.size()) / rms(v, size_t(sr), v.size())); } std::printf("  Tone %3.0f: 200 Hz %+.1f dB, 5 kHz %+.1f dB\n", tn * 100, l[0], l[1]); }
        V imp(size_t(sr), 0.f); imp[4800] = .5f; Settings w = wetOnly(); e.prepare(sr); Out p = run(e, w, imp, imp); float early = 0; for (size_t i = 4800; i < 4800 + 480; i++) early = std::max(early, std::fabs(p.l[i])); check(early < 1e-3f, "Mix 100: nothing of the dry is left");
    }

    std::printf("bypass, blocks, bends\n");
    {
        const V x = drum(2, .6f, .1f), z = tone(331, .3f, 2);
        Settings s; s.on = false; s.animate = .5f; e.prepare(sr); Out o = run(e, s, x, z); float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max({m, std::fabs(o.l[i] - x[i]), std::fabs(o.r[i] - z[i])}); check(m == 0, "Engage off: the input, bit for bit");
        s.on = true; s.mix = .6f; s.mode = Flutter; s.width = .5f; e.prepare(sr); Out a = run(e, s, x, z, 512); e.prepare(sr); Out b = run(e, s, x, z, 37); m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max(m, std::fabs(a.l[i] - b.l[i])); check(m < 1e-6f, "block size does not change the sound");
        for (int k = 0; k < 7; k++)
        {
            Settings p; p.mix = .7f; p.mode = Shift; p.amount = .58f; p.animate = .4f; e.prepare(sr); Out base = run(e, p, x, z);
            const char* n = "";
            switch (k) { case 0: p.blind = 1; n = "Blind"; break; case 1: p.stuck = 1; n = "Stuck"; break; case 2: p.crack = 1; n = "Crack"; break; case 3: p.starve = 1; n = "Starve"; break; case 4: p.flip = 1; n = "Flip"; break; case 5: p.loop = 1; n = "Loop"; break; default: p.bits = Five; n = "Bits"; }
            e.prepare(sr); Out q = run(e, p, x, z); float d = 0, pk = 0; for (size_t i = 0; i < x.size(); i++) { d = std::max(d, std::fabs(q.l[i] - base.l[i])); pk = std::max(pk, std::fabs(q.l[i])); }
            std::printf("  %-6s changes the sound by up to %.3f, peak %.2f\n", n, d, pk); check(d > .02f && pk < 2, n);
        }
    }

    std::printf("clicks: things turned while a soft sine plays (largest second difference against standing still)\n");
    {
        const V x = tone(200, .2f, 4);
        auto rough = [&](std::function<void(size_t, Settings&)> mv) { Settings s; s.mix = .5f; s.amount = .3f; e.prepare(sr); Out o = run(e, s, x, x, 128, mv); float m = 0; for (size_t i = size_t(sr); i < size_t(3.8f * sr); i++) m = std::max(m, std::fabs(o.l[i] - 2 * o.l[i - 1] + o.l[i - 2])); return m; };
        const float base = rough(nullptr);
        auto step = [&](const char* n, std::function<void(Settings&, int)> f) { const float m = rough([&](size_t at, Settings& s) { f(s, int(at / 12000)); }); std::printf("  %-9s x%.1f\n", n, m / base); check(m < 12 * base, n); };
        step("mode", [](Settings& s, int k) { s.mode = k % 3; });
        step("amount", [](Settings& s, int k) { s.amount = k & 1; s.mode = Shift; });
        step("voices", [](Settings& s, int k) { s.voices = k & 1; }); step("mix", [](Settings& s, int k) { s.mix = k & 1; }); step("engage", [](Settings& s, int k) { s.on = k & 1; });
        step("width", [](Settings& s, int k) { s.width = k & 1; }); step("tone", [](Settings& s, int k) { s.tone = k & 1; }); step("lowkeep", [](Settings& s, int k) { s.lowKeep = (k & 1) * .7f; });
    }

    std::printf("anything at all, at five sample rates; then silence\n");
    {
        uint32_t q = 7; auto rnd = [&] { q = q * 1664525u + 1013904223u; return (q >> 8) / 16777216.f; };
        float worst = 0, tail = 0; bool fine = true;
        for (float rate : {22050.f, 44100.f, 48000.f, 96000.f, 192000.f})
        {
            Engine z; z.prepare(rate); Settings s; V l(256), r(256), a(256), b(256);
            for (int k = 0; k < 2500; k++)
            {
                if (k % 7 == 0) { s = Settings(); s.mix = rnd(); s.amount = rnd(); s.voices = rnd(); s.animate = rnd(); s.mode = int(rnd() * 3); s.hold = rnd() > .8f; s.shiftFree = rnd() > .5f; s.attack = rnd(); s.release = rnd(); s.senseDb = rnd() * 24 - 12; s.glide = rnd(); s.width = rnd(); s.lowKeep = rnd(); s.tone = rnd(); s.blind = rnd(); s.stuck = rnd(); s.crack = rnd(); s.starve = rnd(); s.flip = rnd(); s.loop = rnd(); s.bits = int(rnd() * 3); if (rnd() > .5f) z.snap(); }
                for (int i = 0; i < 256; i++) { l[i] = (rnd() * 2 - 1) * (k % 50 == 0 ? 8.f : .7f); r[i] = k % 91 == 0 && i == 3 ? NAN : l[i] * .5f; }
                z.process(s, l.data(), r.data(), a.data(), b.data(), 256);
                for (int i = 0; i < 256; i++) { fine = fine && std::isfinite(a[i]) && std::isfinite(b[i]); if (k % 50 > 3) worst = std::max(worst, std::fabs(a[i])); }
            }
            s.hold = false; s.loop = 1; s.mix = 1; s.blind = s.stuck = 0; std::fill(l.begin(), l.end(), 0.f);
            for (int k = 0; k < int(8 * rate / 256); k++) z.process(s, l.data(), l.data(), a.data(), b.data(), 256);
            for (float v : a) tail = std::max(tail, std::fabs(v));
        }
        std::printf("  loudest %.2f, 8 s after the input stopped (Loop full) %.6f\n", worst, tail);
        check(fine && worst < 12, "always finite and bounded"); check(tail < .002f, "it ends");
    }

    std::printf("cpu (this PC, best of 5, 48 kHz stereo, 128-frame blocks)\n");
    {
        const V x = drum(20, .5f, .1f);
        double best = 1e9;
        for (int k = 0; k < 5; k++)
        { Settings s; s.mix = .5f; s.animate = 1; s.width = 1; s.lowKeep = .5f; s.tone = .2f; s.mode = Shift; s.amount = .9f; e.prepare(sr); const auto a = std::chrono::steady_clock::now(); run(e, s, x, x); best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count()); }
        std::printf("  %.3f %% of one core\n", best / 20 * 100); check(best / 20 < .02, "under 2 %");
    }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
