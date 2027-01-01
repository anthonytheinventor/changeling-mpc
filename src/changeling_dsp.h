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
#if defined(__arm__) && !defined(CHG_STEP_IN_CPP)      // 32-bit ARM solves the filter in assembly; CHG_STEP_IN_CPP selects the C++ below
  #include <cstddef>
  #include "filter_step.h"
  #define CHG_ASM 1
#endif

namespace chg {

static const double kPi = 3.14159265358979323846;
typedef float f2 __attribute__((vector_size(8)));    // left, right
typedef float f4 __attribute__((vector_size(16)));   // two values for left and right
typedef int32_t i2 __attribute__((vector_size(8)));
typedef int32_t i4 __attribute__((vector_size(16)));
typedef uint32_t u2 __attribute__((vector_size(8)));

static inline i2 sp2i(bool on) { return i2{-(int)on, -(int)on}; }
static inline bool moves(float c, float d) { return c + d != c; }
static inline bool moves(f2 c, f2 d) { const i2 m = c + d != c; return (m[0] | m[1]) != 0; }
static inline f2 pairSum(f2 a) { return __builtin_shufflevector(a, a, 0, 0) + __builtin_shufflevector(a, a, 1, 1); }
static inline f2 sp(float v) { return f2{v, v}; }
static inline f4 sp4(float v) { return f4{v, v, v, v}; }
static inline f4 cat(f2 a, f2 b) { return __builtin_shufflevector(a, b, 0, 1, 2, 3); }
static inline f2 lo(f4 a) { return __builtin_shufflevector(a, a, 0, 1); }
static inline f2 hi(f4 a) { return __builtin_shufflevector(a, a, 2, 3); }
static inline f4 swap2(f4 a) { return __builtin_shufflevector(a, a, 2, 3, 0, 1); }
static inline f4 dup2(f2 a) { return __builtin_shufflevector(a, a, 0, 1, 0, 1); }
static inline f4 load4(const f2* p) { f4 r; std::memcpy(&r, p, sizeof r); return r; }
static inline void store4(f2* p, f4 v) { std::memcpy(p, &v, sizeof v); }
template <class F, class I> static inline F pick(I mask, F a, F b) { return (F)((mask & (I)a) | (~mask & (I)b)); }     // a where the mask is set, else b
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
static inline void loads(const f2* p, f4 (&r)[4]) { const float32x4x4_t v = vld1q_f32_x4((const float*)p); for (int i = 0; i < 4; i++) r[i] = (f4)v.val[i]; }
static inline void loads(const f2* p, f4 (&r)[3]) { const float32x4x3_t v = vld1q_f32_x3((const float*)p); for (int i = 0; i < 3; i++) r[i] = (f4)v.val[i]; }
static inline void stores(f2* p, const f4 (&r)[4]) { const float32x4x4_t v = {{(float32x4_t)r[0], (float32x4_t)r[1], (float32x4_t)r[2], (float32x4_t)r[3]}}; vst1q_f32_x4((float*)p, v); }
static inline f4 fma4(f4 a, f4 b, f4 c) { return (f4)vfmaq_f32((float32x4_t)a, (float32x4_t)b, (float32x4_t)c); }      // a + b * c
#else
static inline f2 vmin(f2 a, f2 b) { return f2{std::min(a[0], b[0]), std::min(a[1], b[1])}; }
static inline f2 vmax(f2 a, f2 b) { return f2{std::max(a[0], b[0]), std::max(a[1], b[1])}; }
static inline f2 vabs2(f2 a) { return f2{std::fabs(a[0]), std::fabs(a[1])}; }
static inline f4 clamp4(f4 x, float m) { for (int i = 0; i < 4; i++) x[i] = std::min(m, std::max(-m, x[i])); return x; }
static inline f4 inv(f4 d) { return 1.0f / d; }
static inline f2 inv(f2 d) { return 1.0f / d; }
template <int K> static inline void loads(const f2* p, f4 (&r)[K]) { std::memcpy(r, p, sizeof r); }
static inline void stores(f2* p, const f4 (&r)[4]) { std::memcpy(p, r, sizeof r); }
static inline f4 fma4(f4 a, f4 b, f4 c) { return a + b * c; }
#endif

// tanh as a rational function that reaches exactly 1 at its limit; within 0.001 everywhere
static const float kThMax = 3.6467f;
static inline f4 th(f4 x) { x = clamp4(x, kThMax); const f4 q = x * x; return x * (945.f + q * (105.f + q)) * inv(945.f + q * (420.f + q * 15.f)); }
static inline f2 th(f2 x) { x = vmin(sp(kThMax), vmax(sp(-kThMax), x)); const f2 q = x * x; return x * (945.f + q * (105.f + q)) * inv(945.f + q * (420.f + q * 15.f)); }
static inline f4 exp2f4(f4 x) {     // 2^x for x in 0..20, about 1e-6 relative
    const i4 i = __builtin_convertvector(x, i4); const f4 f = x - __builtin_convertvector(i, f4); const f4 u = (f4)((i + 127) << 23);
    f4 y = fma4(sp4(.00133335581f), f, sp4(.000154035304f)); y = fma4(sp4(.00961812911f), f, y); y = fma4(sp4(.0555041087f), f, y);
    y = fma4(sp4(.240226507f), f, y); y = fma4(sp4(.693147181f), f, y); return u * fma4(sp4(1.f), f, y);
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
static const int kChunk = 32;         // the engine works through each block in chunks of this many frames
static const int kAhead = 2;          // frames the assembly resamples ahead of the filter, and behind it
template <int H, int N> struct Line {       // H past values, then room for one chunk of new ones
    f2 v[H + N + 8];                // a little spare room for shift()
    void clear() { std::memset(v, 0, sizeof v); }
    f2* in() { return v + H; }
    void shift(int n) { for (int i = 0; i < H; i += 8) { f4 t[4]; loads(v + n + i, t); stores(v + i, t); } }      // up to 7 values too many, all in the spare room
};
template <int M, int N> struct HalfBand {     // M is even; N = most input pairs per call
    f4 h[M / 2];                      // the taps beside the center, outermost first, two per vector; the center is 1/2
    Line<2 * M - 1, N> up; Line<kAhead + 2 * M - 1, N> dn; Line<kAhead + M - 1, N> mid;      // dn and mid keep kAhead values more than the sum needs
    HalfBand() {
        auto bessel = [](double x) { double s = 1, t = 1; for (int i = 1; i < 40; i++) { t *= x / (2 * i); s += t * t; } return s; };
        const double beta = 8.0, c = 2 * M - 1; double sum = 0, v[M];
        for (int i = 0; i < M; i++) {
            const double d = c - 2 * i, w = d / (c + 1); v[i] = std::sin(kPi * d / 2) / (kPi * d) * bessel(beta * std::sqrt(1 - w * w)) / bessel(beta); sum += 2 * v[i];
        }
        for (int i = 0; i < M; i += 2) { const float a = (float)(v[i] * .5 / sum), b = (float)(v[i + 1] * .5 / sum); h[i / 2] = f4{a, a, b, b}; }
        clear();
    }
    void clear() { up.clear(); dn.clear(); mid.clear(); }
    static inline f2 sides(const f2* p, const f4* h) {      // sum of h[i] * (p[i] + p[2M-1-i])
        const int K = M % 8 == 0 ? 4 : 3; static_assert(M % (2 * K) == 0, "groups of four or three vectors"); f4 s = sp4(0.f);
        #pragma clang loop unroll(full)
        for (int i = 0; i < M; i += 2 * K) { f4 a[K], b[K]; loads(p + i, a); loads(p + 2 * M - 2 * K - i, b); for (int j = 0; j < K; j++) s += (a[j] + swap2(b[K - 1 - j])) * h[i / 2 + j]; }
        return lo(s) + hi(s);
    }
    inline void up1(f2* y, int i, const f4* t) const { const f2 s = sides(up.v + i, t); y[2 * i] = s + s; y[2 * i + 1] = up.v[i + M]; }
    inline f2 dn1(int i, const f4* t) const { const f2 m = mid.v[kAhead + i]; return m * .5f + sides(dn.v + kAhead + i, t); }
    // n values in up.in() become 2n values in y
    __attribute__((noinline)) void upsample(f2* y, int n) {
        f4 t[M / 2]; std::memcpy(t, h, sizeof t);
        for (int i = 0; i < n; i++) up1(y, i, t);
        up.shift(n);
    }
    // 2n values in y become n values in x
    __attribute__((noinline)) void downsample(const f2* y, f2* x, int n) {
        f4 t[M / 2]; std::memcpy(t, h, sizeof t); f2 *a = mid.in(), *b = dn.in();
        for (int i = 0; i < n; i++) { a[i] = y[2 * i]; b[i] = y[2 * i + 1]; x[i] = dn1(i, t); }
        mid.shift(n); dn.shift(n);
    }
};

// ---- the four-pole filter: one trapezoidal step at the 4x rate, one Newton pass --------------------
// Each step solves the circuit where the last slopes lead, then corrects the result. The new
// slopes follow from the step itself (new = old + old slope + new slope).
// Vectors of four hold stages 1 and 3, or stages 2 and 4.
struct Filter {
    f4 xa, xb, da, db;                     // capacitor voltages, and their half-step slopes at the previous sample
    f2 last, res;                          // the output, one 4x sample late: the whole delay is 36 samples; the resonance now
    f4 G; f2 dres, spare[3];               // the cutoff now: stages 1 and 2, then 3 and 4; the resonance's change per frame
    // constants for the assembly, in the order tools/make_step.py lists them
    alignas(16) f2 k[26], a[4], taps1[8], taps2[4];
    void clear() { xa = xb = da = db = G = sp4(0.f); last = res = dres = sp(0.f); }
    inline f2 step(f2 u, f2 k, f4 AC, f4 BD) {
        const f4 za = xa + da + da, zb = xb + db + db; const f2 z0 = lo(za), z2 = hi(za), z1 = lo(zb), z3 = hi(zb);     // where the last slopes lead
        const f2 y4 = z3 * .1f, tq = th(y4 * (1.f / kLimQ));       // the resonance takes the four-pole output only
        const f4 p = th(cat(u + z1 * .1f - z0 - k * tq * kLimQ, (z1 + z3) * .1f - z2) * (1.f / kLim1)), q = th(za * (1.f / kLim2));
        const f4 fp = AC * p, fq = BD * q, gp = AC - fp * p, gq = BD - fq * q;
        const f4 fa = fp * kLim1, fb = fq * kLim2; const f2 kg = k - k * tq * tq;
        const f4 gm = gp * .1f, g1p = 1.f + gp; const f2 B = lo(gq), D = hi(gq), m = lo(gm), qn = m * kg, v = hi(gm);
        const f4 ga = fa - da, gb = -db - fb; const f2 g0 = lo(ga), g1 = lo(gb), g2 = hi(ga), g3 = hi(gb);
        const f2 P = hi(g1p) + v * D, K = g2 + v * (g1 + g3), L = v * B, qD = qn * D, N = P * (lo(g1p) + m * B) + qD * L;
        const f4 iv = inv(cat(N, P));
        const f2 s0 = (P * (g0 + m * g1 - qn * g3) + qD * K) * lo(iv), s2 = (K - L * s0) * hi(iv);
        const f4 sa = cat(s0, s2), sb = gb - gq * sa;
        xa = za + sa; xb = zb + sb; da += sa; db += sb;
        const f2 o = last; last = hi(xb) * .1f; return o;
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
    // the envelope, the volume stage and the smoothing: everything that moves from frame to frame ahead of the filter
    struct Control { f2 v, l1, l2, env, slewO, slewA; i2 open; };
    HalfBand<16, kChunk> s1; HalfBand<6, 2 * kChunk> s2; Filter flt;
    Line<kLatency, kChunk> dry, gains; Line<kPreDelay, kChunk + 2> octs;       // delays that keep dry, cutoff and volume in step
    Control s; u2 phase; uint32_t rng;       // phase: one LFO cycle is 2^32; a float loses speed at slow rates
    Targets c, d; bool first; int quiet, zeros; float meterO[2], meterE[2];      // c: the smoothed settings; d: their change per frame
    float ki, ks, g, R, dv, top, root1, r2, toP; int glideN; float glide; f2 top2, peakOut;
    Engine() {
        const float fs = 44100.f; top = std::log2(kFcMax / kFcMin);
        ki = 1.f - std::exp(-1.f / (kInteg * fs)); g = std::tan((float)kPi * kSmoothHz / fs); R = 1.f / kSmoothQ; dv = 1.f / (1.f + g * (g + R)); ks = 1.f - std::exp(-1.f / (.0005f * fs));
        root1 = std::sqrt(10.f * kC1 * kC2); r2 = std::sqrt(kC1 * kC2 / (kC3 * kC4));     // section 2 runs this much higher
        const float a0 = root1 / kC1, a1 = root1 / kC2, a2 = root1 / kC3, a3 = root1 / kC4; flt.a[0] = sp(a0); flt.a[1] = sp(a1); flt.a[2] = sp(a2); flt.a[3] = sp(a3);
        const float h = .5f / (4.f * 44100.f), kw = 2.f * (float)kPi * h * kRootRef / root1; toP = kw * kFcMin;
        const float k[26] = {1.f / kLimQ, kThMax, -kThMax, 945.f, 105.f, 420.f, 15.f, .1f, kLimQ, 1.f / kLim1, 1.f / kLim2, kLim1, kLim2, 1.f, .25f, .5f,
                             .000154035304f, .00133335581f, .00961812911f, .0555041087f, .240226507f, .693147181f, 0.f, toP, r2, 6.f};
        for (int i = 0; i < 26; i++) flt.k[i] = sp(k[i]);
        flt.k[22] = (f2)i2{127, 127};
        for (int i = 0; i < 8; i++) flt.taps1[i] = f2{s1.h[i][0], s1.h[i][2]};
        for (int i = 0; i < 3; i++) flt.taps2[i] = f2{s2.h[i][0], s2.h[i][2]}; flt.taps2[3] = sp(0.f);
        glideN = 0; glide = 0.f; reset();
    }
    void reset() {
        s1.clear(); s2.clear(); flt.clear(); dry.clear(); octs.clear(); gains.clear();
        s.v = s.l1 = s.l2 = s.env = s.slewO = s.slewA = sp(0.f); s.open = i2{0, 0}; phase = u2{0, 0}; rng = 1; first = true; quiet = zeros = 0;
        meterO[0] = meterO[1] = meterE[0] = meterE[1] = 0;
    }

    // Envelope, LFO, cutoff and volume for n frames already in dry.in()
    template <bool Moving, bool Lfo, bool Gate> void control(const Targets& t, int n) {
        Control k = s; f2 tp = top2; u2 ph = phase;
        f2 oct = c.oct, sweep = c.sweep, sens = c.sens, depthF = c.depthF, depthA = c.depthA, vca = c.vca;
        const f2 ka = {t.ka[0], t.ka[1]}, kr = {t.kr[0], t.kr[1]}, zero = sp(0.f), one = sp(1.f), hiO = sp(top); const float g = this->g, R = this->R, dv = this->dv, ki = this->ki, ks = this->ks;
        const i2 link = sp2i(t.link), gates = {-(int)t.gate[0], -(int)t.gate[1]}, follow = sp2i(t.lfoLink), flip = t.lfoInvert ? i2{0, INT32_MIN} : i2{0, 0};
        const i2 tri = {-(t.shape[0] == 0), -(t.shape[1] == 0)}, sq = {-(t.shape[0] == 1), -(t.shape[1] == 1)}, down = {t.shape[0] == 3 ? INT32_MIN : 0, t.shape[1] == 3 ? INT32_MIN : 0};
        const u2 inc = {(uint32_t)(t.inc[0] * 4294967296.f), (uint32_t)(t.inc[1] * 4294967296.f)};
        const f2* x = dry.in(); f2 *oo = octs.in(), *og = gains.in();
        for (int i = 0; i < n; i++) {
            // rectifier and integrator, 12 dB/oct low-pass, clip or gate, attack and release
            const f2 ax = vabs2(x[i]), key = pick(link, pairSum(ax) * .5f, ax);
            k.v += (sens * key - k.v) * ki;
            const f2 hp = (k.v - k.l1 * (R + g) - k.l2) * dv, bp = hp * g + k.l1, lp = bp * g + k.l2; k.l1 = hp * g + bp; k.l2 = bp * g + lp;
            f2 tg = vmin(one, vmax(zero, lp)), L = zero;
            if (Gate) { k.open = (tg > kGateOn) | (k.open & ~(tg < kGateOff)); tg = pick(gates, (f2)(k.open & (i2)one), tg); }
            if (Lfo) {
                const f2 p = __builtin_convertvector(ph, f2) * 2.3283064e-10f, q = p + .25f, q1 = pick((i2)(q >= 1.f), q - 1.f, q); ph += inc;
                const f2 saw = 2.f * p - 1.f, tr = 1.f - 4.f * vabs2(q1 - .5f), sr = pick((i2)(p < .5f), one, -one);
                L = (f2)((i2)pick(tri, tr, pick(sq, sr, saw)) ^ down);
                L = pick(follow, (f2)((i2)__builtin_shufflevector(L, L, 0, 0) ^ flip), L);
            }
            const f2 e = tg - k.env; k.env += vmax(e, zero) * ka + vmin(e, zero) * kr;
            // cutoff in octaves above kFcMin, and the volume stage's gain
            k.slewO += (vmin(hiO, vmax(zero, oct + sweep * k.env + depthF * L)) - k.slewO) * ks;
            const f2 am = vmin(one, vmax(zero, k.env + depthA * (L + 1.f) * .5f));
            k.slewA += (1.f + vca * (am - 1.f) - k.slewA) * ks;
            oo[i] = k.slewO; og[i] = k.slewA; tp = vmax(tp, k.env);
            if (Moving) { oct += d.oct; sweep += d.sweep; sens += d.sens; depthF += d.depthF; depthA += d.depthA; vca += d.vca; }
        }
        s = k; top2 = tp; phase = ph;
        if (Moving) { c.oct = oct; c.sweep = sweep; c.sens = sens; c.depthF = depthF; c.depthA = depthA; c.vca = vca; }
    }

    // Cutoff for frames i and i+1: tan(p) in w, and tan(p r2) / r2 behind it, as fractions
    inline void cutoff(f4* w, int i) const {
        const f4 f = exp2f4(load4(octs.v + i)), p = f * toP, q = p * r2, pp = p * p, qq = q * q;
        w[i / 2] = p * (15.f - pp) * inv(15.f - pp * 6.f); w[kChunk / 2 + 1 + i / 2] = p * (15.f - qq) * inv(15.f - qq * 6.f);
    }
    // The filter itself: 4n values in y, with the cutoff gliding to a new value every frame
    __attribute__((noinline)) void solve(f2* yy, const f2* t1, const f2* t2, int n) {
        Filter fl = flt; const f4 aAC = cat(fl.a[0], fl.a[2]), aBD = cat(fl.a[1], fl.a[3]);
        for (int i = 0; i < n; i++) {
            const f4 dg = (cat(t1[i], t2[i]) - fl.G) * .25f;
            for (int j = 0; j < 4; j++) { fl.G += dg; *yy = fl.step(*yy, fl.res, fl.G * aAC, fl.G * aBD); yy++; }
            fl.res += fl.dres;
        }
        flt = fl;
    }
    inline void noise(f2* y) {      // the circuit's own noise starts the oscillation: one frame of it
        const float hiss = .8e-6f * 4.6566129e-10f;
        for (int i = 0; i < 4; i++) { rng = rng * 1664525u + 1013904223u; const float e = (float)(int32_t)rng * hiss; rng = rng * 1664525u + 1013904223u; y[i] += f2{e, (float)(int32_t)rng * hiss}; }
    }
#if CHG_ASM
    // The same work as the C++ branch in filter(), one frame per pass. Each pass solves the filter for frame i, and
    // resamples for frames i+2 and i+1 on the way up and i-1 and i-2 on the way down, with the cutoff for frame i+2,
    // while the filter's results settle.
    // The passes start with the first two frames resampled, and leave the last two to finish.
    __attribute__((noinline)) void assembly(f2* y, f2* wet, f4* cut, int n, bool sing) {
        static_assert(offsetof(Filter, last) == 64 && offsetof(Filter, G) == 80 && offsetof(Filter, dres) == 96 && offsetof(Filter, k) == 128, "tools/make_step.py uses these offsets");
        static_assert(offsetof(Filter, a) == 336 && offsetof(Filter, taps1) == 368 && offsetof(Filter, taps2) == 432 && kChunk == 32 && kAhead == 2, "tools/make_step.py uses these offsets");
        const f2 *u1 = s1.up.v, *m2 = s2.mid.v, *d2 = s2.dn.v; f2 *u2 = s2.up.v, *d1 = s1.dn.v, *m1 = s1.mid.v, *w = wet - 2, *t = (f2*)cut; const f2* o = octs.v; const Filter* s = &flt;
        cutoff(cut, 0); for (int i = 0; i < 2; i++) s1.up1(s2.up.in(), i, s1.h);
        for (int i = 0; i < 2; i++) s2.up1(y, i, s2.h);
        if (sing) noise(y);
        for (int i = 0; i < n; i++) {
            __asm__ volatile(CHG_STEP : : [s] "r"(s), [u1] "r"(u1), [u2] "r"(u2), [d1] "r"(d1), [d2] "r"(d2), [m1] "r"(m1), [m2] "r"(m2), [y] "r"(y), [t] "r"(t), [w] "r"(w), [o] "r"(o)
                : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15", "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23",
                  "d24", "d25", "d26", "d27", "d28", "d29", "d30", "d31", "memory");
            y += 4; if (sing && i + 1 < n) noise(y);
            u1++; d1++; m1++; w++; t++; o++; u2 += 2; d2 += 2; m2 += 2;
        }
        s1.mid.in()[n - 1] = s2.dn1(2 * n - 2, s2.h); s1.dn.in()[n - 1] = s2.dn1(2 * n - 1, s2.h);
        for (int i = std::max(0, n - 2); i < n; i++) wet[i] = s1.dn1(i, s1.h);
        s1.up.shift(n); s2.up.shift(2 * n); s1.dn.shift(n); s1.mid.shift(n); s2.dn.shift(2 * n); s2.mid.shift(2 * n);
    }
#endif
    // The filter at 4x: n frames from dry.in() to wet
    void filter(f2* wet, int n, bool sing) {
        f2 y[4 * (kChunk + kAhead)]; f4 w1[2 * (kChunk / 2 + 1)];
        const f2* x = dry.in(); f2* u = s1.up.in(); const float drive0 = c.drive; const bool ramp = c.drive + d.drive != c.drive;
        for (int i = 0; i < n; i++) { u[i] = x[i] * (kFullScaleV * c.drive); c.drive += d.drive; }
        flt.res = c.res; flt.dres = d.res;
#if CHG_ASM
        assembly(y, wet, w1, n, sing);
#else
        f2 z[2 * kChunk]; s1.upsample(s2.up.in(), n); s2.upsample(y, 2 * n);
        if (sing) for (int i = 0; i < n; i++) noise(y + 4 * i);
        for (int i = 0; i < n; i += 2) cutoff(w1, i);
        solve(y, (const f2*)w1, (const f2*)(w1 + kChunk / 2 + 1), n); s2.downsample(y, z, 2 * n); s1.downsample(z, wet, n);
#endif
        c.res = flt.res;
        f2 pk = peakOut; float dr = drive0, back = 1.f / (kFullScaleV * dr);
        for (int i = 0; i < n; i++) { wet[i] = wet[i] * back; pk = vmax(pk, vabs2(wet[i])); if (ramp) { dr += d.drive; back = 1.f / (kFullScaleV * dr); } }
        peakOut = pk;
    }
    // True when the envelope and the smoothing have settled on silence: another frame leaves them as they are
    bool settled(const Targets& t, bool gateOn) {
        const Control was = s; dry.in()[0] = sp(0.f); if (gateOn) control<false, false, true>(t, 1); else control<false, false, false>(t, 1);
        if (std::memcmp(&was, &s, sizeof s) == 0) return true;
        s = was; top2 = sp(0.f); return false;
    }
    template <class F> static inline F blend(F wet, F gain, F dry, float mix, float out) { return (wet * gain * mix + dry * (1.f - mix)) * out + 1e-18f - 1e-18f; }      // the last two clear denormals

    void process(const float* inL, const float* inR, float* outL, float* outR, int n, const Targets& t) {
        if (first) { c = t; first = false; for (auto& o : octs.v) o = vmin(sp(top), vmax(sp(0.f), t.oct)); s.slewO = octs.v[0]; s.slewA = 1.f - t.vca; for (auto& a : gains.v) a = s.slewA; }
        // knob movements: a 10 ms glide, straight across the block
        if (n != glideN) { glideN = n; const float rn = 1.f / (float)n; glide = (1.f - std::exp(-(float)n / (44100.f * .01f))) * rn; }
        bool moving = false;
        #define CHG_RAMP(x) d.x = (t.x - c.x) * glide; moving |= moves(c.x, d.x);
        CHG_RAMP(oct) CHG_RAMP(sweep) CHG_RAMP(sens) CHG_RAMP(depthF) CHG_RAMP(depthA) CHG_RAMP(vca)
        const bool ctl = moving; CHG_RAMP(res) CHG_RAMP(drive) CHG_RAMP(mix) CHG_RAMP(out)
        #undef CHG_RAMP
        const bool sing = std::max(std::max(c.res[0], c.res[1]), std::max(t.res[0], t.res[1])) > 1.8f;     // whistles from 1.98
        f2 sum = sp(0.f); for (int i = 0; i < n; i++) sum += vabs2(f2{inL[i], inR[i]});
        const bool bad = !(sum[0] + sum[1] < 1000.f); const float peakIn = sum[0] + sum[1];     // absurdly loud or not a number: look at each sample
        const bool lfoOn = std::max(std::max(c.depthF[0] + c.depthA[0], c.depthF[1] + c.depthA[1]), std::max(t.depthF[0] + t.depthA[0], t.depthF[1] + t.depthA[1])) > 0.f;
        const bool gateOn = t.gate[0] || t.gate[1];
        const bool sleeping = quiet > 8192 && !sing && peakIn < 1e-7f;      // silence in, silence out: skip the filter until sound returns
        peakOut = top2 = sp(0.f);
        const bool rest = sleeping && peakIn == 0.f && zeros >= kLatency && !moving && !lfoOn && settled(t, gateOn);
        if (rest) {      // nothing moves and nothing sounds
            std::memset(outL, 0, (size_t)n * sizeof(float)); std::memset(outR, 0, (size_t)n * sizeof(float));
            for (int at = 0; at < n; at += kChunk) {
                const int m = std::min(kChunk, n - at); f2 *oo = octs.in(), *og = gains.in();
                for (int i = 0; i < m; i++) { oo[i] = s.slewO; og[i] = s.slewA; }
                octs.shift(m); gains.shift(m);
            }
        } else for (int at = 0; at < n; at += kChunk) {
            const int m = std::min(kChunk, n - at); f2* x = dry.in(); f2 room[kAhead + kChunk], *wet = room + kAhead;
            for (int i = 0; i < m; i++) x[i] = f2{inL[at + i], inR[at + i]};
            if (bad) for (int i = 0; i < m; i++) for (int l = 0; l < 2; l++) if (!(std::fabs(x[i][l]) < 16.f)) x[i][l] = 0.f;      // bad input: silence instead of a stuck filter
            if (ctl) { if (lfoOn) { if (gateOn) control<true, true, true>(t, m); else control<true, true, false>(t, m); } else if (gateOn) control<true, false, true>(t, m); else control<true, false, false>(t, m); }
            else if (lfoOn) { if (gateOn) control<false, true, true>(t, m); else control<false, true, false>(t, m); } else if (gateOn) control<false, false, true>(t, m); else control<false, false, false>(t, m);
            if (!sleeping) filter(wet, m, sing); else { std::memset(room, 0, sizeof room); for (int i = 0; i < m; i++) { c.res += d.res; c.drive += d.drive; } }
            float mix = c.mix, out = c.out; const bool still = !moves(mix, d.mix) && !moves(out, d.out); int i = 0;
            if (still) for (; i + 1 < m; i += 2) {
                const f4 y = blend(load4(wet + i), load4(gains.v + i), load4(dry.v + i), mix, out), z = __builtin_shufflevector(y, y, 0, 2, 1, 3); const f2 l = lo(z), r = hi(z);
                std::memcpy(outL + at + i, &l, sizeof l); std::memcpy(outR + at + i, &r, sizeof r);
            }
            for (; i < m; i++) { const f2 y = blend(wet[i], gains.v[i], dry.v[i], mix, out); outL[at + i] = y[0]; outR[at + i] = y[1]; mix += d.mix; out += d.out; }
            if (!still) { c.mix = mix; c.out = out; }
            dry.shift(m); gains.shift(m); octs.shift(m);
        }
        if (!lfoOn) phase += u2{(uint32_t)(t.inc[0] * 4294967296.f), (uint32_t)(t.inc[1] * 4294967296.f)} * (uint32_t)n;
        for (int l = 0; l < 2; l++) { meterO[l] = s.slewO[l] / top; meterE[l] = top2[l]; }
        zeros = peakIn == 0.f ? std::min(zeros + n, 1 << 20) : 0;
        quiet = (peakIn < 1e-7f && peakOut[0] < 2e-6f && peakOut[1] < 2e-6f) ? std::min(quiet + n, 1 << 20) : 0;
    }
};
} // namespace chg
