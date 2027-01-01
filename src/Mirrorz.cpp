// Mirrorz - one voice goes up, its reflection goes down by the same interval. The sound is made in mz_engine.h; this
// file is the front panel: parameters and programs.
//
// input -> pre-emphasis -> dry  +  (short delay line, two heads, two mirrored voices -> low-pass) -> Mix -> de-emphasis
//          envelope of the playing (or a random wobble) bends the two voices apart
//
// MIT, (c) 2026 GreasyCratez.
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "mz_engine.h"

#include <atomic>
#include <cstdio>
#include <initializer_list>
#include <utility>

namespace {
// Order and ids are permanent once released.
enum P { pLevel, pMix, pAmount, pMode, pVoices, pAnimate, pOn, pAttack, pRelease, pSense, pGlide, pWidth, pLowKeep, pTone, pHold, pShiftFree,
         bBlind, bStuck, bCrack, bStarve, bFlip, bLoop, bBits, bBend, kCount };
}

class Mirrorz : public mpc::Plugin
{
    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "Mirrorz"; i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('M', 'r', 'r', 'z');
        i.version = 1020; i.isInstrument = false;
        i.numInputs = i.numOutputs = 2; i.tailSamples = 44100;
        return i;
    }

    mz::Engine engine;
    float last[kCount]{};
    bool first = true;
    std::atomic<int> zoneNow{-1};               // the Shift step being played: the screen shows the same one

public:
    Mirrorz() : mpc::Plugin(infoForHost())
    {
        addParam(mpc::floatParam("level", "Level", -24, 12, 0, "", 1));            // the whole pedal; harmless when the host nudges it
        addParam(mpc::intParam("mix", "Mix", 0, 100, 45, ""));                      // 0 = dry only, 100 = voices only
        addParam(mpc::intParam("amount", "Amount", 0, 100, 40, ""));                // the interval, mirrored
        addParam(mpc::choiceParam("mode", "Mode", {"Detune", "Flutter", "Shift"}, 0));
        addParam(mpc::intParam("voices", "Voices", 0, 100, 50, ""));                // 0 = lower only, 100 = upper only
        addParam(mpc::intParam("animate", "Animate", 0, 100, 38, ""));              // envelope (Flutter: the random wobble)
        addParam(mpc::boolParam("on", "Engage", true));
        addParam(mpc::intParam("attack", "Attack", 0, 100, 50, ""));                // ours, 50 = the plain pedal
        addParam(mpc::intParam("release", "Release", 0, 100, 50, ""));
        addParam(mpc::intParam("sense", "Sense", -12, 12, 0, ""));                  // trims the threshold, dB
        addParam(mpc::intParam("glide", "Glide", 0, 100, 0, ""));                   // between Shift steps
        addParam(mpc::intParam("width", "Width", 0, 100, 0, ""));
        addParam(mpc::intParam("low_keep", "Low Keep", 0, 100, 0, ""));             // lows stay unshifted
        addParam(mpc::intParam("tone", "Tone", 0, 100, 50, ""));
        addParam(mpc::boolParam("hold", "Hold", false));                             // freezes the voices (0.4 s goes round) and their push; the dry sound plays on
        addParam(mpc::boolParam("shift_free", "Shift Free", false));                    // Shift: no semitone steps
        addParam(mpc::intParam("b_blind", "Blind", 0, 100, 0, ""));                 // the covering head fades out
        addParam(mpc::intParam("b_stuck", "Stuck", 0, 100, 0, ""));                 // the ramp sticks
        addParam(mpc::intParam("b_crack", "Crack", 0, 100, 0, ""));                 // one mirror cracked
        addParam(mpc::intParam("b_starve", "Starve", 0, 100, 0, ""));               // the clock starved
        addParam(mpc::intParam("b_flip", "Flip", 0, 100, 0, ""));                   // envelope upside down
        addParam(mpc::intParam("b_loop", "Loop", 0, 100, 0, ""));                   // the voices fed back into the line
        addParam(mpc::choiceParam("b_bits", "Bits", {"Full", "8", "5"}, 0));
        addParam(mpc::boolParam("b_bend", "Bend", false));
        programs();
    }

    void prepare(double rate, int) override { engine.prepare(float(rate > 0 ? rate : 44100)); first = true; }
    void reset() override { engine.reset(); first = true; }

    // what the tests look at: where a voice is (0 = upper, 1 = lower), in semitones
    float voice(int k) const { return k == 0 ? engine.semitonesUp() : engine.semitonesDown(); }

    bool formatValue(int i, float v, std::string& out) override
    {
        char s[32];
        const int iv = int(std::lround(v));
        const float x = v * .01f;
        if (i == pLevel) std::snprintf(s, sizeof s, v > .04f ? "+%.1f dB" : v < -.04f ? "%.1f dB" : "0.0 dB", double(v));
        else if (i == pAmount)
        {
            if (getInt(pMode) != mz::Shift) std::snprintf(s, sizeof s, "%d ct", iv);
            else if (get(pShiftFree) > .5f) std::snprintf(s, sizeof s, "%.2f st", double(x * 12));
            else std::snprintf(s, sizeof s, "%d st", mz::zoneHeld(x, zoneNow.load(std::memory_order_relaxed)));
        }
        else if (i == pVoices)
        {
            if (iv == 50) std::snprintf(s, sizeof s, "Both");
            else if (iv > 50) std::snprintf(s, sizeof s, iv == 100 ? "Upper" : "Up %d %%", (iv - 50) * 2);
            else std::snprintf(s, sizeof s, iv == 0 ? "Lower" : "Low %d %%", (50 - iv) * 2);
        }
        else if (i == pSense) std::snprintf(s, sizeof s, iv > 0 ? "+%d dB" : "%d dB", iv);
        else if (i == pLowKeep) { if (iv == 0) std::snprintf(s, sizeof s, "Off"); else std::snprintf(s, sizeof s, "%d Hz", int(60 * std::pow(10.f, x) + .5f)); }
        else if (i == pTone) { if (iv == 50) std::snprintf(s, sizeof s, "Flat"); else std::snprintf(s, sizeof s, iv < 50 ? "Dark %d" : "Bright %d", std::abs(iv - 50) * 2); }
        else if (i == pMode || i == pOn || i == pHold || i == pShiftFree || i == bBits || i == bBend) return false;
        else std::snprintf(s, sizeof s, "%d %%", iv);
        out = s; return true;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1 || !ctx.outputs) return;
        float t[kCount];
        for (int i = 0; i < kCount; i++) t[i] = get(i);
        if (!first)
        {
            int moved = 0;
            for (int i = 0; i < kCount; i++) moved += t[i] != last[i];
            if (moved >= 4) engine.snap();                          // a program, not a hand: no glide
        }
        std::copy(t, t + kCount, last);
        first = false;

        mz::Settings s;
        s.level = std::pow(10.f, t[pLevel] * .05f);
        s.mix = t[pMix] * .01f; s.amount = t[pAmount] * .01f; s.voices = t[pVoices] * .01f; s.animate = t[pAnimate] * .01f;
        s.mode = int(t[pMode] + .5f); s.on = t[pOn] > .5f; s.hold = t[pHold] > .5f; s.shiftFree = t[pShiftFree] > .5f;
        s.attack = t[pAttack] * .01f; s.release = t[pRelease] * .01f; s.senseDb = t[pSense]; s.glide = t[pGlide] * .01f;
        s.width = t[pWidth] * .01f; s.lowKeep = t[pLowKeep] * .01f; s.tone = t[pTone] * .01f;
        if (t[bBend] > .5f)
        {
            s.blind = t[bBlind] * .01f; s.stuck = t[bStuck] * .01f; s.crack = t[bCrack] * .01f; s.starve = t[bStarve] * .01f;
            s.flip = t[bFlip] * .01f; s.loop = t[bLoop] * .01f; s.bits = int(t[bBits] + .5f);
        }
        zoneNow.store(mz::zoneHeld(s.amount, zoneNow.load(std::memory_order_relaxed)), std::memory_order_relaxed);

        // In-place buffers are fine: every frame is read before it is written. Missing channels get a scratch block.
        const float* in[2] = {nullptr, nullptr};
        for (int c = 0; c < 2; c++) if (ctx.inputs && ctx.numInputs > 0) in[c] = ctx.inputs[std::min(c, ctx.numInputs - 1)];
        float zero[64], spare[64];
        for (int at = 0; at < n;)
        {
            const int m = std::min(n - at, 64);
            if (!in[0] || !in[1]) std::fill(zero, zero + m, 0.f);
            engine.process(s, in[0] ? in[0] + at : zero, in[1] ? in[1] + at : zero, ctx.outputs[0] + at,
                           ctx.numOutputs > 1 && ctx.outputs[1] ? ctx.outputs[1] + at : spare, m);
            at += m;
        }
    }

private:
    using Set = std::initializer_list<std::pair<int, float>>;
    void prog(const char* name, Set set)
    {
        std::vector<float> v = {0, 45, 40, 0, 50, 38, 1, 50, 50, 0, 0, 0, 0, 50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        for (auto& p : set) v[(size_t)p.first] = p.second;
        addProgram(name, v);
    }

    void programs()
    {
        using namespace mz;
        prog("Init", {});
        // eight classic starting points
        prog("Silvered Glass", {{pMix, 36}, {pAmount, 34}, {pVoices, 50}, {pAnimate, 0}});
        prog("Funhouse Floor", {{pMix, 36}, {pAmount, 0}, {pVoices, 57}, {pAnimate, 64}});
        prog("Warped Pane", {{pMode, Flutter}, {pMix, 100}, {pAmount, 0}, {pVoices, 100}, {pAnimate, 61}});
        prog("Fourth Wall", {{pMode, Shift}, {pMix, 34}, {pAmount, 46}, {pVoices, 50}, {pAnimate, 0}});
        prog("Sagging Image", {{pMix, 98}, {pAmount, 2}, {pVoices, 3}, {pAnimate, 37}});
        prog("Slow Dance Hall", {{pMode, Shift}, {pMix, 36}, {pAmount, 100}, {pVoices, 50}, {pAnimate, 29}});
        prog("Leaning Twin", {{pMix, 82}, {pAmount, 0}, {pVoices, 100}, {pAnimate, 69}});
        prog("Falling Chandelier", {{pLevel, -0.6f}, {pMix, 100}, {pAmount, 100}, {pVoices, 0}, {pAnimate, 100}});
        // ours
        prog("Wide Parlour", {{pMix, 42}, {pAmount, 18}, {pAnimate, 0}, {pWidth, 100}});
        prog("Rhodes Vanity", {{pMode, Flutter}, {pMix, 46}, {pAmount, 12}, {pAnimate, 34}, {pWidth, 80}, {pTone, 42}});
        prog("Tape Room", {{pMode, Flutter}, {pMix, 62}, {pAmount, 6}, {pAnimate, 46}, {pTone, 30}, {pWidth, 40}});
        prog("Dusty Keys", {{pMix, 50}, {pAmount, 26}, {pAnimate, 22}, {pTone, 34}, {pLowKeep, 30}});
        prog("Snare Ripple", {{pMix, 40}, {pAmount, 8}, {pAnimate, 58}, {pRelease, 34}, {pLowKeep, 40}});
        prog("Kick Bender", {{pMix, 44}, {pAmount, 0}, {pAnimate, 74}, {pVoices, 20}, {pAttack, 30}, {pRelease, 58}});
        prog("Octave Twins", {{pMode, Shift}, {pMix, 40}, {pAmount, 100}, {pAnimate, 0}, {pWidth, 90}, {pLowKeep, 45}});
        prog("Fifth Gallery", {{pMode, Shift}, {pMix, 42}, {pAmount, 58}, {pAnimate, 0}, {pWidth, 75}});
        prog("Minor Corridor", {{pMode, Shift}, {pMix, 46}, {pAmount, 25}, {pAnimate, 18}, {pWidth, 60}, {pTone, 40}});
        prog("Tritone Trapdoor", {{pMode, Shift}, {pMix, 52}, {pAmount, 50}, {pAnimate, 44}, {pVoices, 40}, {pGlide, 30}});
        prog("Half Step Hex", {{pMode, Shift}, {pMix, 55}, {pAmount, 12}, {pAnimate, 0}, {pWidth, 50}});
        prog("Upstairs Choir", {{pMode, Shift}, {pMix, 48}, {pAmount, 62}, {pVoices, 100}, {pAnimate, 0}, {pLowKeep, 35}, {pTone, 60}});
        prog("Cellar Double", {{pMode, Shift}, {pMix, 50}, {pAmount, 100}, {pVoices, 0}, {pAnimate, 0}, {pTone, 38}});
        prog("Seasick Carousel", {{pMode, Flutter}, {pMix, 100}, {pAmount, 0}, {pVoices, 0}, {pAnimate, 84}});
        prog("Cassette Ghosts", {{pMode, Flutter}, {pMix, 58}, {pAmount, 62}, {pAnimate, 72}, {pWidth, 70}, {pTone, 36}});
        prog("Slide Under", {{pMode, Shift}, {pMix, 100}, {pAmount, 16}, {pVoices, 8}, {pAnimate, 55}, {pGlide, 70}, {pRelease, 70}});
        prog("Glass Pad", {{pMix, 54}, {pAmount, 58}, {pAnimate, 0}, {pWidth, 100}, {pTone, 62}, {pLowKeep, 25}});
        prog("Crowded Mirrors", {{pMode, Shift}, {pMix, 50}, {pAmount, 85}, {pAnimate, 66}, {pWidth, 80}});
        // bent
        prog("Bent: Missing Pane", {{bBend, 1}, {bBlind, 85}, {pMode, Shift}, {pAmount, 58}, {pAnimate, 0}, {pMix, 55}, {pWidth, 60}});
        prog("Bent: Jammed Turnstile", {{bBend, 1}, {bStuck, 75}, {bStarve, 25}, {pAmount, 80}, {pAnimate, 55}, {pMix, 60}});
        prog("Bent: Cracked Looking", {{bBend, 1}, {bCrack, 80}, {bBits, Eight}, {pMode, Shift}, {pAmount, 40}, {pAnimate, 30}, {pMix, 52}});
        prog("Bent: Endless Hall", {{bBend, 1}, {bLoop, 72}, {bFlip, 60}, {pMode, Shift}, {pAmount, 100}, {pVoices, 72}, {pAnimate, 35}, {pMix, 46}});
    }
};
GC_PLUGIN_ENTRY(Mirrorz)
