// changeling_dsp.h - the sound engine: two filter channels side by side, one per vector lane (left, right).
//
// The filter follows the SSM2045 chip model of github.com/Tuth/ssm2045-chip (MIT, see LICENSE-ssm2045.txt).
// The envelope is a rectifier, a smoothing filter, and an attack and release stage.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
  #include <arm_neon.h>
  #define CHG_NEON 1
#endif

namespace chg {

static const double kPi = 3.14159265358979323846;
typedef float f2 __attribute__((vector_size(8)));    // left, right
typedef float f4 __attribute__((vector_size(16)));   // two values for left and right
typedef int32_t i2 __attribute__((vector_size(8)));

static inline f2 sp(float v) { return f2{v, v}; }
static inline f4 sp4(float v) { return f4{v, v, v, v}; }
static inline f4 cat(f2 a, f2 b) { return __builtin_shufflevector(a, b, 0, 1, 2, 3); }
static inline f2 lo(f4 a) { return __builtin_shufflevector(a, a, 0, 1); }
static inline f2 hi(f4 a) { return __builtin_shufflevector(a, a, 2, 3); }
static inline f4 load4(const f2* p) { f4 r; std::memcpy(&r, p, sizeof r); return r; }
#if CHG_NEON
static inline f2 vmin(f2 a, f2 b) { return (f2)vmin_f32((float32x2_t)a, (float32x2_t)b); }
static inline f2 vmax(f2 a, f2 b) { return (f2)vmax_f32((float32x2_t)a, (float32x2_t)b); }
static inline f2 vabs2(f2 a) { return (f2)vabs_f32((float32x2_t)a); }
static inline f4 clamp4(f4 x, float m) { return (f4)vminq_f32(vmaxq_f32((float32x4_t)x, vdupq_n_f32(-m)), vdupq_n_f32(m)); }
static inline f4 inv(f4 d) {      // reciprocal: an estimate and two refinement steps
    float32x4_t x = (float32x4_t)d, r = vrecpeq_f32(x); r = vmulq_f32(r, vrecpsq_f32(x, r)); return (f4)vmulq_f32(r, vrecpsq_f32(x, r));
}
static inline f2 inv(f2 d) {
    float32x2_t x = (float32x2_t)d, r = vrecpe_f32(x); r = vmul_f32(r, vrecps_f32(x, r)); return (f2)vmul_f32(r, vrecps_f32(x, r));
}
#else
static inline f2 vmin(f2 a, f2 b) { return f2{std::min(a[0], b[0]), std::min(a[1], b[1])}; }
static inline f2 vmax(f2 a, f2 b) { return f2{std::max(a[0], b[0]), std::max(a[1], b[1])}; }
static inline f2 vabs2(f2 a) { return f2{std::fabs(a[0]), std::fabs(a[1])}; }
static inline f4 clamp4(f4 x, float m) { for (int i = 0; i < 4; i++) x[i] = std::min(m, std::max(-m, x[i])); return x; }
static inline f4 inv(f4 d) { return 1.0f / d; }
static inline f2 inv(f2 d) { return 1.0f / d; }
#endif

// tanh as a rational function that reaches exactly 1 at its limit; within 0.001 everywhere
static const float kThMax = 3.6467f;
static inline f4 th(f4 x) { x = clamp4(x, kThMax); const f4 q = x * x; return x * (945.f + q * (105.f + q)) * inv(945.f + q * (420.f + q * 15.f)); }
static inline f2 th(f2 x) { x = vmin(sp(kThMax), vmax(sp(-kThMax), x)); const f2 q = x * x; return x * (945.f + q * (105.f + q)) * inv(945.f + q * (420.f + q * 15.f)); }
static inline float exp2f1(float x) {     // 2^x for x in 0..20, about 1e-6 relative
    const int i = (int)x; const float f = x - (float)i; union { int32_t n; float v; } u; u.n = (i + 127) << 23;
    return u.v * (1.f + f * (.693147181f + f * (.240226507f + f * (.0555041087f + f * (.00961812911f + f * (.00133335581f + f * .000154035304f))))));
}

// ---- circuit values -------------------------------------------------------------------------------
static const float kC1 = 10e-9f, kC2 = 2.02e-9f, kC3 = 8.77e-9f, kC4 = .548e-9f;   // filter capacitors: only their ratios matter
static const float kRootRef = 1.18587648e-8f;                                    // makes "cutoff in Hz" the point where the filter is 3 dB down
static const float kLim1 = .0712f, kLim2 = .0765f, kLimQ = .0904f;              // volts where the stages and the resonance feedback saturate
static const float kFullScaleV = .349f;       // volts at the filter for a full-scale sample: only its ratio to the limits matters
static const float kFcMin = 26.7f, kFcMax = 20000.f, kCutOct = 11.6f;             // Cutoff knob: lowest Hz, octaves of travel
static const float kSweepOct = 13.1f, kLfoOct = 4.f, kResMax = 2.263f;           // octaves at full sweep and full LFO depth; resonance at full
static const float kSensMax = 46.f, kInteg = .0059f, kMid = .097f, kMidRate = .10f, kRMin = 2e3f;   // envelope gain and smoothing; knob curves; smallest resistance
static const float kCap = .47e-6f, kAttPot = 1e6f, kRelPot = 4.7e6f;             // attack and release: capacitor and pots
static const float kSmoothHz = 71.533f, kSmoothQ = .74162f, kGateOn = .5f, kGateOff = .35f;

static const float kLfoMin = .03f, kLfoMax = 30.f;                                // Hz

static inline float logPot(float k, float mid = kMid) {     // a logarithmic pot, k = 0..10
    const float r = 1.f / mid - 1.f, b = r * r; return (std::pow(b, k * .1f) - 1.f) / (b - 1.f);
}
static inline float lfoHz(float k) { const float r0 = kLfoMin / (kLfoMax - kLfoMin); return kLfoMin * (1.f + r0) / (logPot(10.f - k, kMidRate) + r0); }
static inline float attackTau(float k) { return (kRMin + kAttPot * logPot(k)) * kCap; }
static inline float releaseTau(float k) { return (kRMin + kRelPot * logPot(k)) * kCap; }
static inline float cutoffHz(float k) { return std::min(kFcMax, kFcMin * std::pow(2.f, kCutOct * k * .1f)); }

// ---- 2x resampling: half-band filters of 4M-1 taps, both channels at once ---------------------------
template <int M> struct HalfBand {     // M is even
    f4 h[M / 2];                      // the taps beside the center, outermost first, two per vector; the center is 1/2
    f2 up[4 * M], dn[4 * M], mid[M]; int iu = 0, id = 0, im = 0;
    HalfBand() {
        auto bessel = [](double x) { double s = 1, t = 1; for (int i = 1; i < 40; i++) { t *= x / (2 * i); s += t * t; } return s; };
        const double beta = 8.0, c = 2 * M - 1; double sum = 0, v[M];
        for (int i = 0; i < M; i++) {
            const double d = c - 2 * i, w = d / (c + 1); v[i] = std::sin(kPi * d / 2) / (kPi * d) * bessel(beta * std::sqrt(1 - w * w)) / bessel(beta); sum += 2 * v[i];
        }
        for (int i = 0; i < M; i += 2) { const float a = (float)(v[i] * .5 / sum), b = (float)(v[i + 1] * .5 / sum); h[i / 2] = f4{a, a, b, b}; }
        clear();
    }
    void clear() { std::memset(up, 0, sizeof up); std::memset(dn, 0, sizeof dn); std::memset(mid, 0, sizeof mid); iu = id = im = 0; }
    inline f2 sides(const f2* p) const {      // sum of h[i] * (p[i] + p[2M-1-i])
        f4 s = sp4(0.f);
        for (int i = 0; i < M; i += 2) { const f4 a = load4(p + i), b = load4(p + 2 * M - 2 - i); s += (a + __builtin_shufflevector(b, b, 2, 3, 0, 1)) * h[i / 2]; }
        return lo(s) + hi(s);
    }
    inline void upsample(f2 x, f2& a, f2& b) {
        iu = iu == 0 ? 2 * M - 1 : iu - 1; up[iu] = up[iu + 2 * M] = x; const f2 s = sides(up + iu); a = s + s; b = up[iu + M - 1];
    }
    inline f2 downsample(f2 a, f2 b) {         // a, then b half a step later
        id = id == 0 ? 2 * M - 1 : id - 1; dn[id] = dn[id + 2 * M] = b;
        const f2 m = mid[im]; mid[im] = a; im = im + 1 == M - 1 ? 0 : im + 1;      // the center tap: a, M-1 steps ago
        return m * .5f + sides(dn + id);
    }
};

// ---- the four-pole filter: one trapezoidal step at the 4x rate, one Newton pass --------------------
// Each step solves the circuit where the last slopes lead, then corrects the result. The new
// slopes follow from the step itself (new = old + old slope + new slope).
struct Filter {
    f2 x0, x1, x2, x3, d0, d1, d2, d3;     // capacitor voltages, and their half-step slopes at the previous sample
    f2 last;                               // the output, one 4x sample late: the whole delay is 36 samples
    void clear() { last = x0 = x1 = x2 = x3 = d0 = d1 = d2 = d3 = sp(0.f); }
    inline f2 step(f2 u, f2 k, f2 a0, f2 a1, f2 a2, f2 a3) {
        const f2 z0 = x0 + d0 + d0, z1 = x1 + d1 + d1, z2 = x2 + d2 + d2, z3 = x3 + d3 + d3;   // where the last slopes lead
        const f2 y4 = z3 * .1f, tq = th(y4 * (1.f / kLimQ));       // the resonance takes the four-pole output only
        const f4 p = th(cat(u + z1 * .1f - z0 - k * tq * kLimQ, (z1 + z3) * .1f - z2) * (1.f / kLim1)), q = th(cat(z0, z2) * (1.f / kLim2));
        const f4 AC = cat(a0, a2), BD = cat(a1, a3), fp = AC * p, fq = BD * q, gp = AC - fp * p, gq = BD - fq * q;
        const f4 f02 = fp * kLim1, f13 = fq * kLim2; const f2 kg = k - k * tq * tq;
        const f2 A = lo(gp), B = lo(gq), C = hi(gp), D = hi(gq);
        const f2 m = A * .1f, qn = m * kg, v = C * .1f;
        const f2 g0 = lo(f02) - d0, g1 = -d1 - lo(f13), g2 = hi(f02) - d2, g3 = -d3 - hi(f13);
        const f2 P = 1.f + C + v * D, K = g2 + v * (g1 + g3), L = v * B, qD = qn * D, N = P * (1.f + A + m * B) + qD * L;
        const f4 iv = inv(cat(N, P));
        const f2 s0 = (P * (g0 + m * g1 - qn * g3) + qD * K) * lo(iv), s1 = g1 - B * s0, s2 = (K - L * s0) * hi(iv), s3 = g3 - D * s2;
        x0 = z0 + s0; x1 = z1 + s1; x2 = z2 + s2; x3 = z3 + s3; d0 += s0; d1 += s1; d2 += s2; d3 += s3;
        const f2 o = last; last = x3 * .1f; return o;
    }
};

// Everything the sample loop reads, set once per block. Lane 0 = channel 1 (left), lane 1 = channel 2 (right).
struct Targets {
    f2 oct, sweep, res, sens, depthF, depthA, vca;   // smoothed: octaves, octaves, resonance, gain, octaves, 0..1, 0..1
    float drive, mix, out;                           // smoothed gains
    float ka[2], kr[2], inc[2]; int shape[2]; bool gate[2]; bool link, lfoLink, lfoInvert;
};

struct Engine {
    static const int kLatency = 36, kPreDelay = 18;
    HalfBand<16> s1; HalfBand<6> s2; Filter flt;
    f2 dry[64], octs[32], gains[64]; int w = 0;                     // rings that keep dry, cutoff and volume in step
    f2 G1, G2, v, l1, l2, env, slewO, slewA; bool open[2]; uint32_t phase[2]; uint32_t rng;       // phase: one LFO cycle is 2^32; a float loses speed at slow rates
    Targets c; bool first; int quiet; float meterO[2], meterE[2];
    Engine() { reset(); }
    void reset() {
        s1.clear(); s2.clear(); flt.clear(); w = 0; std::memset(dry, 0, sizeof dry); std::memset(octs, 0, sizeof octs); std::memset(gains, 0, sizeof gains);
        G1 = G2 = v = l1 = l2 = env = slewO = slewA = sp(0.f); open[0] = open[1] = false; phase[0] = phase[1] = 0; rng = 1; first = true; quiet = 0;
        meterO[0] = meterO[1] = meterE[0] = meterE[1] = 0;
    }
    static inline float shapeOf(int s, float p) {
        switch (s) { case 0: { float q = p + .25f; if (q >= 1.f) q -= 1.f; return 1.f - 4.f * std::fabs(q - .5f); }
                     case 1: return p < .5f ? 1.f : -1.f; case 2: return 2.f * p - 1.f; default: return 1.f - 2.f * p; }
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n, const Targets& t) {
        const float fs = 44100.f, top = std::log2(kFcMax / kFcMin);
        if (first) { c = t; first = false; for (auto& o : octs) o = vmin(sp(top), vmax(sp(0.f), t.oct)); slewO = octs[0]; slewA = 1.f - t.vca; for (auto& g : gains) g = slewA; }
        // knob movements: a 10 ms glide, straight across the block
        const float gl = 1.f - std::exp(-(float)n / (fs * .01f)), rn = 1.f / (float)n;
        #define CHG_RAMP(T, x) T x = c.x; const T x##D = (t.x - c.x) * (gl * rn)
        CHG_RAMP(f2, oct); CHG_RAMP(f2, sweep); CHG_RAMP(f2, res); CHG_RAMP(f2, sens); CHG_RAMP(f2, depthF); CHG_RAMP(f2, depthA); CHG_RAMP(f2, vca);
        CHG_RAMP(float, drive); CHG_RAMP(float, mix); CHG_RAMP(float, out);
        const float ki = 1.f - std::exp(-1.f / (kInteg * fs)), g = std::tan((float)kPi * kSmoothHz / fs), R = 1.f / kSmoothQ, dv = 1.f / (1.f + g * (g + R));
        const float ks = 1.f - std::exp(-1.f / (.0005f * fs));
        const f2 ka = {t.ka[0], t.ka[1]}, kr = {t.kr[0], t.kr[1]};
        const float root1 = std::sqrt(10.f * kC1 * kC2), r2 = std::sqrt(kC1 * kC2 / (kC3 * kC4));     // section 2 runs this much higher
        const float h = .5f / (4.f * fs), kw = 2.f * (float)kPi * h * kRootRef / root1;
        const float a0 = root1 / kC1, a1 = root1 / kC2, a2 = root1 / kC3, a3 = root1 / kC4;
        const bool sing = std::max(std::max(c.res[0], c.res[1]), std::max(t.res[0], t.res[1])) > 1.8f;     // whistles from 1.98
        const float hiss = sing ? .8e-6f * 4.6566129e-10f : 0.f;    // the circuit's own noise starts the oscillation
        f2 peakOut = sp(0.f), sum = sp(0.f);
        for (int i = 0; i < n; i++) { const f2 a = vabs2(f2{inL[i], inR[i]}); sum += a; }
        const bool bad = !(sum[0] + sum[1] < 1000.f); const float peakIn = sum[0] + sum[1];     // absurdly loud or not a number: look at each sample
        const bool lfoOn = std::max(std::max(c.depthF[0] + c.depthA[0], c.depthF[1] + c.depthA[1]), std::max(t.depthF[0] + t.depthA[0], t.depthF[1] + t.depthA[1])) > 0.f;
        const uint32_t inc[2] = {(uint32_t)(t.inc[0] * 4294967296.f), (uint32_t)(t.inc[1] * 4294967296.f)};
        f2 top2 = sp(0.f);
        const bool gateOn = t.gate[0] || t.gate[1];
        const bool sleeping = quiet > 8192 && !sing && peakIn < 1e-7f;      // silence in, silence out: skip the filter until sound returns
        for (int i = 0; i < n; i++) {
            f2 x = {inL[i], inR[i]};
            if (bad) for (int l = 0; l < 2; l++) if (!(std::fabs(x[l]) < 16.f)) x[l] = 0.f;      // bad input: silence instead of a stuck filter
            const f2 ax = vabs2(x);
            // envelope: rectifier and integrator, 12 dB/oct low-pass, clip or gate, attack and release
            const f2 key = t.link ? sp((ax[0] + ax[1]) * .5f) : ax;
            v += (sens * key - v) * ki;
            const f2 hp = (v - l1 * (R + g) - l2) * dv, bp = hp * g + l1, lp = bp * g + l2; l1 = hp * g + bp; l2 = bp * g + lp;
            f2 tg = vmin(sp(1.f), vmax(sp(0.f), lp)), L = sp(0.f);
            if (gateOn) for (int l = 0; l < 2; l++) {
                if (tg[l] > kGateOn) open[l] = true; else if (tg[l] < kGateOff) open[l] = false;
                if (t.gate[l]) tg[l] = open[l] ? 1.f : 0.f;
            }
            if (lfoOn) {
                for (int l = 0; l < 2; l++) { L[l] = shapeOf(t.shape[l], (float)phase[l] * 2.3283064e-10f); phase[l] += inc[l]; }
                if (t.lfoLink) L[1] = t.lfoInvert ? -L[0] : L[0];
            }
            const f2 d = tg - env; env += vmax(d, sp(0.f)) * ka + vmin(d, sp(0.f)) * kr;
            // cutoff in octaves above kFcMin, and the volume stage's gain
            slewO += (vmin(sp(top), vmax(sp(0.f), oct + sweep * env + depthF * L)) - slewO) * ks;
            const f2 am = vmin(sp(1.f), vmax(sp(0.f), env + depthA * (L + 1.f) * .5f));
            slewA += (1.f + vca * (am - 1.f) - slewA) * ks;
            w = (w + 1) & 63; dry[w] = x; octs[w & 31] = slewO; gains[w] = slewA;
            top2 = vmax(top2, env);
            f2 wet = sp(0.f);
            if (!sleeping) {
                const f2 o = octs[(w - kPreDelay) & 31], f = {exp2f1(o[0]), exp2f1(o[1])};
                const f2 p = f * (kw * kFcMin), q = p * r2, pp = p * p, qq = q * q;           // tan(p), and tan(p r2) / r2, as fractions
                const f4 tn = cat(p * (15.f - pp), p * (15.f - qq)) * inv(cat(15.f - pp * 6.f, 15.f - qq * 6.f));
                const f2 g1 = (lo(tn) - G1) * .25f, g2 = (hi(tn) - G2) * .25f;
                f2 a, b, y[4]; const f2 u = x * (kFullScaleV * drive);
                s1.upsample(u, a, b); s2.upsample(a, y[0], y[1]); s2.upsample(b, y[2], y[3]);
                for (int j = 0; j < 4; j++) {
                    G1 += g1; G2 += g2; f2 z = y[j];
                    if (hiss != 0.f) { rng = rng * 1664525u + 1013904223u; const float e = (float)(int32_t)rng * hiss; rng = rng * 1664525u + 1013904223u; z += f2{e, (float)(int32_t)rng * hiss}; }
                    y[j] = flt.step(z, res, G1 * a0, G1 * a1, G2 * a2, G2 * a3);
                }
                const f2 e = s2.downsample(y[0], y[1]), e2 = s2.downsample(y[2], y[3]);
                wet = s1.downsample(e, e2) * (1.f / (kFullScaleV * drive));
                peakOut = vmax(peakOut, vabs2(wet));
            }
            const f2 yy = (wet * gains[(w - kLatency) & 63] * mix + dry[(w - kLatency) & 63] * (1.f - mix)) * out + 1e-18f - 1e-18f;      // the last two clear denormals
            outL[i] = yy[0]; outR[i] = yy[1];
            oct += octD; sweep += sweepD; res += resD; sens += sensD; depthF += depthFD; depthA += depthAD; vca += vcaD; drive += driveD; mix += mixD; out += outD;
        }
        #undef CHG_RAMP
        c.oct = oct; c.sweep = sweep; c.res = res; c.sens = sens; c.depthF = depthF; c.depthA = depthA; c.vca = vca; c.drive = drive; c.mix = mix; c.out = out;
        for (int l = 0; l < 2; l++) { meterO[l] = slewO[l] / top; meterE[l] = top2[l]; if (!lfoOn) phase[l] += inc[l] * (uint32_t)n; }
        quiet = (peakIn < 1e-7f && peakOut[0] < 2e-6f && peakOut[1] < 2e-6f) ? std::min(quiet + n, 1 << 20) : 0;
    }
};
} // namespace chg
