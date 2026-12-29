// The front panel and the programs: value texts, Bend off, and the eight starting points played through the
// plugin itself. With an argument, every program is also rendered to WAV files there.
#include "../src/Mirrorz.cpp"
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
using V = std::vector<float>;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
static const float sr = 44100;
struct Out { V l, r, up, down; };
static Out play(Mirrorz& g, const V& x)
{
    g.prepare(sr, 128); g.reset();
    Out o; o.l = x; o.r = x;
    for (size_t at = 0; at < x.size(); at += 128)
    {
        const int n = int(std::min<size_t>(128, x.size() - at));
        const float* in[] = {&x[at], &x[at]}; float* out[] = {&o.l[at], &o.r[at]};
        mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = c.numOutputs = 2; c.numFrames = n; c.sampleRate = sr;
        g.process(c);
    }
    return o;
}
static std::string text(Mirrorz& g, int i) { std::string s; if (!g.formatValue(i, g.get(i), s)) s = "-"; return s; }
static int program(Mirrorz& g, const char* name) { for (int i = 0; i < g.numPrograms(); i++) if (std::string(g.programName(i)) == name) { g.setProgram(i); return i; } check(false, name); return -1; }
static float rms(const V& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += double(x[i]) * x[i]; return float(std::sqrt(s / double(b - a))); }
static float amp(const V& x, float f, size_t a, size_t b)
{
    double c = 0, s = 0, w = 0;
    for (size_t i = a; i < b; i++) { const double h = .5 - .5 * std::cos(6.283185307 * double(i - a) / double(b - a)), p = 6.283185307 * f * double(i) / sr; c += h * x[i] * std::cos(p); s += h * x[i] * std::sin(p); w += h; }
    return float(2 * std::sqrt(c * c + s * s) / w);
}
static float band(const V& x, float f, float half, size_t a, size_t b) { double s = 0; for (float g = f - half; g <= f + half; g += 1) { const float m = amp(x, g, a, b); s += double(m) * m; } return float(std::sqrt(s / 1.5)); }
static float db(float v) { return 20 * std::log10(std::max(v, 1e-9f)); }

// ---- material of our own making ----
static uint32_t q = 11;
static float noise() { q = q * 1664525u + 1013904223u; return (q >> 8) / 8388608.f - 1; }
static void add(V& x, float at, float len, std::function<float(float)> f) { for (size_t i = size_t(at * sr); i < x.size() && i < size_t((at + len) * sr); i++) x[i] += f(i / sr - at); }
static void kick(V& x, float at) { add(x, at, .5f, [](float t) { return .55f * std::sin(6.2831853f * (48 * t + 3.2f * (1 - std::exp(-t * 34)))) * std::exp(-t * 8); }); }
static void snare(V& x, float at) { add(x, at, .3f, [](float t) { return (.3f * noise() + .25f * std::sin(6.2831853f * 186 * t)) * std::exp(-t * 18); }); }
static void hat(V& x, float at) { add(x, at, .08f, [](float t) { return .12f * noise() * std::exp(-t * 90); }); }
static void note(V& x, float at, float len, float f, float a) { add(x, at, len, [=](float t) { float y = 0; for (int h = 1; h < 9; h++) y += std::sin(6.2831853f * f * h * t) / (h * h) * std::exp(-t * (1.2f + h)); return a * y * std::min(1.f, t / .004f) * std::min(1.f, (len - t) / .02f); }); }
static V drums() { V x(size_t(8 * sr), 0.f); for (int b = 0; b < 4; b++) { const float t = b * 2.f; kick(x, t); kick(x, t + .75f); snare(x, t + .5f); snare(x, t + 1.5f); for (int i = 0; i < 8; i++) hat(x, t + i * .25f); } return x; }
static V chords() { V x(size_t(9 * sr), 0.f); const float c[4][4] = {{220, 261.6f, 329.6f, 392}, {174.6f, 220, 261.6f, 329.6f}, {196, 246.9f, 293.7f, 370}, {164.8f, 207.7f, 246.9f, 329.6f}}; for (int k = 0; k < 4; k++) for (int n = 0; n < 4; n++) note(x, k * 2.f + n * .012f, 1.9f, c[k][n], .12f); return x; }
static V bass() { V x(size_t(8 * sr), 0.f); const float f[] = {55, 55, 82.4f, 65.4f, 73.4f, 55, 98, 82.4f}; for (int i = 0; i < 16; i++) note(x, i * .5f, .46f, f[i % 8], .4f); return x; }
static V boom808() { V x(size_t(8 * sr), 0.f); for (int i = 0; i < 4; i++) add(x, i * 2.f, 1.8f, [](float t) { return .5f * std::sin(6.2831853f * (43.6f * t + 2.f * (1 - std::exp(-t * 20)))) * std::exp(-t * 1.6f) * std::min(1.f, t / .002f); }); return x; }

static void wav(const std::string& path, const Out& o)
{
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const uint32_t n = uint32_t(o.l.size()), bytes = n * 4, rate = uint32_t(sr), br = rate * 4, sz = 36 + bytes, fmt = 16; const uint16_t one = 1, two = 2, al = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&sz, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmt, 4, 1, f); std::fwrite(&one, 2, 1, f); std::fwrite(&two, 2, 1, f); std::fwrite(&rate, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&al, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) for (float v : {o.l[i], o.r[i]}) { const int16_t s = int16_t(std::max(-1.f, std::min(1.f, v)) * 32767); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    Mirrorz g;
    std::printf("value texts\n");
    g.set(pMode, 2);
    for (int z = 0; z < 13; z++) { g.set(pAmount, std::floor((z + .5f) * 100 / 13)); if (text(g, pAmount) != std::to_string(z) + " st") { check(false, "Shift shows its step"); break; } if (z == 12) check(true, "Shift shows 0 .. 12 st"); }
    g.set(pMode, 0); g.set(pAmount, 34); check(text(g, pAmount) == "34 ct", "Detune shows cents");

    std::printf("Bend off\n");
    { Mirrorz a, b; const V x = chords(); for (int i = bBlind; i <= bLoop; i++) b.set(i, 100); b.set(bBits, 2); const Out p = play(a, x), r = play(b, x); float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max(m, std::fabs(p.l[i] - r.l[i])); check(m == 0, "with Bend off the bends change nothing, bit for bit"); }

    std::printf("the eight starting points, played through the plugin\n");
    // a plucked note at 330 Hz, held quiet, then struck: the voices are read before, on and after the hit
    V x(size_t(3 * sr), 0.f);
    add(x, 0, 3, [](float t) { return (t < 1 ? .006f : .006f + .5f * std::exp(-(t - 1) * 2.5f)) * std::sin(6.2831853f * 330 * t); });
    const char* names[8] = {"Silvered Glass", "Funhouse Floor", "Warped Pane", "Fourth Wall", "Sagging Image", "Slow Dance Hall", "Leaning Twin", "Falling Chandelier"};
    for (const char* n : names)
    {
        program(g, n); g.prepare(sr, 128); g.reset();
        float upHi = -99, dnLo = 99, upRest = 0, dnRest = 0, upLo = 99;
        V y = x;
        for (size_t at = 0; at + 128 <= x.size(); at += 128)
        {
            const float* in[] = {&x[at], &x[at]}; float spare[128]; float* out[] = {&y[at], spare};
            mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = c.numOutputs = 2; c.numFrames = 128; c.sampleRate = sr;
            g.process(c);
            const float u = g.voice(0), d = g.voice(1);
            if (at == size_t(.9f * sr) / 128 * 128) { upRest = u; dnRest = d; }
            if (at > size_t(.2f * sr)) { upHi = std::max(upHi, u); upLo = std::min(upLo, u); dnLo = std::min(dnLo, d); }
        }
        std::printf("  %-18s mix %3d, voices %3d: at rest %+.2f / %+.2f st, furthest %+.2f / %+.2f st\n", n, int(g.get(pMix)), int(g.get(pVoices)), upRest, dnRest, upHi, dnLo);
        const std::string s = n;
        if (s == "Silvered Glass") check(std::fabs(upHi - .34f) < .01f && std::fabs(dnLo + .34f) < .01f, "a still, mirrored detune of 34 cents");
        if (s == "Funhouse Floor") check(upRest < .05f && upHi > 1.5f && upHi < 5, "unison at rest, pushed apart by a hit");
        if (s == "Warped Pane") check(upHi - upLo > .5f && upHi - upLo < 2.5f, "vibrato: the upper voice alone, wobbling both ways");
        if (s == "Fourth Wall") check(std::fabs(upRest - 5) < .01f && std::fabs(dnRest + 5) < .01f, "a fourth up and a fourth down");
        if (s == "Sagging Image") check(dnRest > -.05f && dnLo < -.2f && dnLo > -1, "subtle downward tracking on the lower voice");
        if (s == "Slow Dance Hall") check(std::fabs(upRest - 12) < .01f && upHi > 12.02f, "octaves that lean on the attack");
        if (s == "Leaning Twin") check(upRest < .05f && upHi > 2, "the upper voice alone bends up and comes back");
        if (s == "Falling Chandelier") check(dnLo < -12, "a dive of more than an octave");
    }
    if (argc > 1)
    {
        const std::string dir = argv[1];
        const V mats[4] = {drums(), chords(), bass(), boom808()};
        const char* mn[4] = {"drums", "chords", "bass", "808"};
        std::printf("programs on our own material: RMS against dry, peak\n");
        for (int i = 0; i < g.numPrograms(); i++)
        {
            g.setProgram(i);
            std::printf("  %2d %-24s", i, g.programName(i));
            for (int m = 0; m < 4; m++) { const Out o = play(g, mats[m]); float pk = 0; for (float v : o.l) pk = std::max(pk, std::fabs(v)); for (float v : o.r) pk = std::max(pk, std::fabs(v)); std::printf(" %s %+5.1f/%.2f", mn[m], db(rms(o.l, 0, o.l.size()) / rms(mats[m], 0, mats[m].size())), pk);
                if (i == 0 || i == 2 || i == 8 || i == 9) wav(dir + "/" + std::to_string(i) + "-" + mn[m] + ".wav", o); }
            std::printf("\n");
        }
    }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
