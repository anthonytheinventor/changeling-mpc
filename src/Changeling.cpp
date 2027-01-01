// Changeling - a two-channel analog-style filter for the MPC, by anthonytheinventor
//
// Signal flow, for each channel (channel 1 = left, channel 2 = right):
//
//   input -> Drive -> four-pole low-pass (Cutoff, Reso) -> volume stage (VCA) -> Mix -> Output
//     |                        ^                                ^
//     +-> envelope (Sens, Attack, Release, Env or Gate) --------+---- Env Sweep sets how far it moves the filter
//         LFO (Rate or Beat, Wave, Depth, LFO To) --------------+
//
// Stereo Link: both channels use channel 1's settings and follow the same envelope.
// LFO Link: channel 2 follows channel 1's LFO, the same way (Normal) or mirrored (Invert).
// The filter always runs at 4x the sample rate. The sound engine is in changeling_dsp.h.
#include "mpc_plugin.h"
#include "changeling_dsp.h"

#include <chrono>
#include <condition_variable>
#include <initializer_list>
#include <mutex>
#include <thread>
#include <utility>

using namespace mpc;

namespace {
// The order is permanent once projects use the plugin. New parameters go at the end.
enum ParamIndex {
    kOutput = 0, kDrive, kMix, kLink,
    kCut1, kRes1, kSweep1, kSens1, kAtt1, kRel1, kRate1, kDepth1, kMode1, kWave1, kDest1, kVca1,
    kCut2, kRes2, kSweep2, kSens2, kAtt2, kRel2, kRate2, kDepth2, kMode2, kWave2, kDest2, kVca2,
    kLfoLink, kSync, kBeat1, kBeat2,
    kMeterF1, kMeterF2, kMeterE1, kMeterE2,      // read-only: where each filter and envelope is now, for the screen
    kNumParams
};
constexpr int kStride = kCut2 - kCut1, kNumMeters = 4, kStillLooks = 10;
const char* const kBeatNames[] = {"4 Bars", "2 Bars", "1 Bar", "1/2", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32"};
const float kBeats[] = {16.f, 8.f, 4.f, 2.f, 1.5f, 1.f, 2.f / 3.f, .75f, .5f, 1.f / 3.f, .375f, .25f, 1.f / 6.f, .125f};
enum Beat { b4Bars, b2Bars, b1Bar, b2, b4D, b4, b4T, b8D, b8, b8T, b16D, b16, b16T, b32 };
enum { kEnv, kGate }; enum { kTri, kSquare, kUp, kDown }; enum { kToVca, kToBoth, kToVcf }; enum { kFree, kNormal, kInvert };
} // namespace

class Changeling : public Plugin
{
public:
    Changeling() : Plugin(makeInfo())
    {
        addParam(floatParam("output", "Output", -24.f, 12.f, 0.f, "", 1));
        addParam(floatParam("drive", "Drive", -12.f, 12.f, 0.f, "", 1));       // 0 = normal level
        addParam(floatParam("mix", "Mix", 0.f, 100.f, 100.f, "", 0));
        addParam(boolParam("link", "Stereo Link", true));
        for (int ch = 1; ch <= 2; ch++) {
            const std::string n = std::to_string(ch);
            auto knob = [&](const char* id, const char* name, float lo, float hi, float def) { addParam(floatParam((id + n).c_str(), (std::string(name) + " " + n).c_str(), lo, hi, def, "", 2)); };
            auto pick = [&](const char* id, const char* name, std::vector<std::string> c, int def) { addParam(choiceParam((id + n).c_str(), (std::string(name) + " " + n).c_str(), std::move(c), def)); };
            knob("cutoff", "Cutoff", 0, 10, 3.2f); knob("reso", "Reso", 0, 10, 5.5f); knob("sweep", "Env Sweep", -5, 5, 1.8f); knob("sens", "Sens", 0, 10, 5.f);
            knob("attack", "Attack", 0, 10, 0); knob("release", "Release", 0, 10, 1.5f); knob("rate", "LFO Rate", 0, 10, 7); knob("depth", "LFO Depth", 0, 10, 0);
            pick("mode", "Env Mode", {"Env", "Gate"}, 0); pick("wave", "LFO Wave", {"Tri", "Square", "Up", "Down"}, 0); pick("dest", "LFO To", {"VCA", "Both", "VCF"}, 2);
            addParam(boolParam(("vca" + n).c_str(), ("VCA " + n).c_str(), false));
        }
        addParam(choiceParam("lfolink", "LFO Link", {"Off", "Normal", "Invert"}, 0));
        addParam(boolParam("sync", "Tempo Sync", false));
        const std::vector<std::string> beats(std::begin(kBeatNames), std::end(kBeatNames));
        addParam(choiceParam("beat1", "Beat 1", beats, b4)); addParam(choiceParam("beat2", "Beat 2", beats, b4));
        const char* ids[] = {"filtpos1", "filtpos2", "envpos1", "envpos2"}; const char* names[] = {"Filter Pos 1", "Filter Pos 2", "Env Level 1", "Env Level 2"};
        for (int i = 0; i < kNumMeters; i++) { Param p = floatParam(ids[i], names[i], 0.f, 1.f, 0.f, "", 2); p.automatable = false; addParam(p); }
        addPrograms();
#ifndef CHG_NO_THREAD       // define it to build without the meter thread
        // A small thread reports the meters to the host.
        try { thread_ = std::thread(&Changeling::meterMain, this); } catch (...) { mpc::log("Changeling: no meter thread; the sound is the same"); }
#endif
    }
    ~Changeling() override
    {
        { std::lock_guard<std::mutex> l(quitMutex_); quit_ = true; }
        quitCv_.notify_all(); if (thread_.joinable()) thread_.join();
    }

    void prepare(double, int) override {}
    void reset() override { eng_.reset(); }
    void parameterChanged(int i, float) override { if (i < kMeterF1) touched_.store(true, std::memory_order_relaxed); }

    void process(ProcessContext& ctx) override
    {
        const int n = ctx.numFrames; if (n <= 0 || ctx.numInputs < 1 || ctx.inputs == nullptr || ctx.inputs[0] == nullptr || ctx.outputs[0] == nullptr) return;
        const float* inR = ctx.numInputs > 1 && ctx.inputs[1] != nullptr ? ctx.inputs[1] : ctx.inputs[0];
        float* outR = ctx.numOutputs > 1 && ctx.outputs[1] != nullptr ? ctx.outputs[1] : ctx.outputs[0];
        updateTargets(ctx.transport);
        eng_.process(ctx.inputs[0], inR, ctx.outputs[0], outR, n, t_);
        for (int l = 0; l < 2; l++) { meter_[l].store(eng_.meterO[l], std::memory_order_relaxed); raise(meter_[2 + l], eng_.meterE[l]); }
        running_.store(true, std::memory_order_relaxed);
    }

    bool formatValue(int i, float v, std::string& out) override
    {
        char b[32]; const int k = i >= kCut2 && i < kLfoLink ? i - kStride : i;
        auto hz = [&](float f) { if (f >= 1000.f) std::snprintf(b, sizeof b, f >= 9995.f ? "%.1f kHz" : "%.2f kHz", f / 1000.f); else std::snprintf(b, sizeof b, f < 10.f ? "%.2f Hz" : f < 100.f ? "%.1f Hz" : "%.0f Hz", f); };
        auto sec = [&](float s) { if (s >= .9995f) std::snprintf(b, sizeof b, "%.2f s", s); else std::snprintf(b, sizeof b, s < .00995f ? "%.1f ms" : "%.0f ms", s * 1000.f); };
        switch (k) {
            case kOutput: case kDrive: std::snprintf(b, sizeof b, "%+.1f dB", v == 0.f ? 0.f : v); break;
            case kMix: std::snprintf(b, sizeof b, "%.0f %%", v); break;
            case kCut1: hz(chg::cutoffHz(v)); break;
            case kRes1: case kSens1: case kDepth1: std::snprintf(b, sizeof b, "%.0f %%", v * 10.f); break;
            case kSweep1: { const float o = chg::kSweepOct * v / 5.f; std::snprintf(b, sizeof b, "%+.1f oct", std::fabs(o) < .05f ? 0.f : o); break; }
            case kAtt1: sec(chg::attackTau(v) * 3.912f); break;       // to 98 %
            case kRel1: sec(chg::releaseTau(v) * 2.303f); break;      // to a tenth
            case kRate1: hz(chg::lfoHz(v)); break;
            default: return false;
        }
        out = b; return true;
    }

private:
    static PluginInfo makeInfo()
    {
        PluginInfo i; i.name = "Changeling"; i.vendor = "anthonytheinventor"; i.uniqueId = MPC_FOURCC('A','s','n','d'); i.version = 1000;
        i.isInstrument = false; i.numInputs = 2; i.numOutputs = 2; i.latencySamples = chg::Engine::kLatency; i.tailSamples = 0; return i;
    }

    // Parameters to engine values, once per block. The slow curves update only when a setting changes.
    void updateTargets(const Transport& tr)
    {
        bool same = fresh_; for (int i = 0; i < kMeterF1; i++) { const float x = getNormalised(i); same &= x == seen_[i]; seen_[i] = x; }
        if (!same) {
            fresh_ = true; const bool link = getBool(kLink); auto db = [](float d) { return std::pow(10.f, d * .05f); };
            t_.link = link; t_.drive = db(get(kDrive)); t_.out = db(get(kOutput)); t_.mix = get(kMix) * .01f;
            const int ll = getInt(kLfoLink); t_.lfoLink = link || ll != kFree; t_.lfoInvert = ll == kInvert;
            for (int l = 0; l < 2; l++) {
                const int o = l == 1 && !link ? kStride : 0;
                t_.oct[l] = chg::kCutOct * get(kCut1 + o) * .1f; t_.res[l] = chg::kResMax * get(kRes1 + o) * .1f; t_.sweep[l] = chg::kSweepOct * get(kSweep1 + o) * .2f;
                t_.sens[l] = chg::kSensMax * chg::logPot(get(kSens1 + o));
                t_.ka[l] = 1.f - std::exp(-1.f / (chg::attackTau(get(kAtt1 + o)) * 44100.f)); t_.kr[l] = 1.f - std::exp(-1.f / (chg::releaseTau(get(kRel1 + o)) * 44100.f));
                const float d = get(kDepth1 + o) * .1f; const int to = getInt(kDest1 + o); t_.depthF[l] = to != kToVca ? chg::kLfoOct * d : 0.f; t_.depthA[l] = to != kToVcf ? d : 0.f;
                t_.gate[l] = getInt(kMode1 + o) == kGate; t_.shape[l] = getInt(kWave1 + o); t_.vca[l] = getBool(kVca1 + o) ? 1.f : 0.f;
                freeInc_[l] = chg::lfoHz(get(kRate1 + o)) / 44100.f; beats_[l] = kBeats[getInt(link ? kBeat1 : kBeat1 + l)];
            }
            sync_ = getBool(kSync);
        }
        for (int l = 0; l < 2; l++) {
            t_.inc[l] = freeInc_[l];
            if (!sync_) continue;
            const double bpm = tr.tempoValid && tr.bpm > 1. ? tr.bpm : 120.; t_.inc[l] = (float)(bpm / 60. / beats_[l] / 44100.);
            if (tr.playing && tr.ppqValid) { const double p = tr.ppqPos / beats_[l]; eng_.phase[l] = (uint32_t)((p - std::floor(p)) * 4294967296.); }
        }
    }

    // ----- meters ------------------------------------------------------------------------------
    static void raise(std::atomic<float>& m, float v) { if (v > m.load(std::memory_order_relaxed)) m.store(v, std::memory_order_relaxed); }   // keeps short peaks
    // Up to 50 times a second, tell the MPC where the filters and envelopes are. The filter positions glide in steps
    // of one screen pixel. While a setting changes, and for 300 ms after, the thread stores the positions and asks
    // for a redraw 15 times a second.
    void meterMain()
    {
        using Clock = std::chrono::steady_clock; using Ms = std::chrono::milliseconds;
        float pos[2] = {0.f, 0.f}; int shown[kNumMeters] = {-1, -1, -1, -1}, still = kStillLooks; bool unshown = false;
        Clock::time_point hold = Clock::now(), redraw = hold;
        for (;;) {
            { std::unique_lock<std::mutex> l(quitMutex_); if (quitCv_.wait_for(l, Ms(20), [this] { return quit_; })) return; }
            still = running_.exchange(false, std::memory_order_relaxed) ? 0 : std::min(still + 1, kStillLooks);
            if (still == kStillLooks) continue;       // no audio for a while
            const Clock::time_point now = Clock::now();
            if (touched_.exchange(false, std::memory_order_relaxed)) hold = now + Ms(300);
            for (int i = 0; i < kNumMeters; i++) {
                float v; int steps;
                if (i < 2) { const float to = clamp(meter_[i].load(std::memory_order_relaxed), 0.f, 1.f); pos[i] = shown[i] < 0 ? to : pos[i] + .5f * (to - pos[i]); v = pos[i]; steps = 1280; }
                else { v = clamp(meter_[i].exchange(0.f, std::memory_order_relaxed), 0.f, 1.f); steps = 16; }
                const int s = (int)std::lround(v * (float)steps);
                if (s == shown[i]) continue;
                shown[i] = s; setNormalised(kMeterF1 + i, (float)s / (float)steps);
                if (now < hold || unshown || touched_.load(std::memory_order_relaxed)) unshown = true; else notifyHostParameterChanged(kMeterF1 + i);
            }
            if (unshown && now >= redraw) { unshown = false; redraw = now + Ms(55); requestDisplayUpdate(); }
        }
    }

    // ----- built-in programs ---------------------------------------------------------------------
    // Channel 2 copies channel 1's settings unless it has its own.
    void addPrograms()
    {
        std::vector<float> d; for (int i = 0; i < kMeterF1; i++) d.push_back(param(i).def);
        auto add = [&](const char* name, std::initializer_list<std::pair<int, float>> s) {
            std::vector<float> v = d;
            for (auto& x : s) if (x.first >= kCut1 && x.first < kCut2) v[(size_t)(x.first + kStride)] = x.second; else if (x.first == kBeat1) v[kBeat2] = x.second;
            for (auto& x : s) v[(size_t)x.first] = x.second;
            addProgram(name, v);
        };
        #include "presets.inc"
    }

    chg::Engine eng_; chg::Targets t_{}; float seen_[kMeterF1] = {}; bool fresh_ = false, sync_ = false; float freeInc_[2] = {}, beats_[2] = {1.f, 1.f};
    std::atomic<float> meter_[kNumMeters] = {}; std::atomic<bool> touched_{false}, running_{false};
    std::thread thread_; std::mutex quitMutex_; std::condition_variable quitCv_; bool quit_ = false;
};

MPC_PLUGIN_ENTRY(Changeling)
