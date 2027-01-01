#!/usr/bin/env python3
"""make_step.py <step.txt>: writes one frame of the filter for 32-bit ARM, as input for order.py from the
mpc-plugin-optimize skill, which makes src/filter_step.h:
    python3 tools/make_step.py step.txt
    python3 order.py step.txt --name CHG_STEP --reload 40 --seconds 70 --seed 5 -o src/filter_step.h

The block solves four filter steps for frame i. The resampling for the frames around it shares the block:
    the cutoff for frame i+2, s1.upsample for frame i+2, s2.upsample for frame i+1, s2.downsample for frame i-1, s1.downsample for frame i-2
Engine::filter in changeling_dsp.h holds the same calculations in C++. Change both together.
Pointers: s = Filter; u1 u2 d1 d2 m1 m2 = the delay lines at frame i; y = filter input; t = cutoffs; o = octaves; w = output."""
import sys

K = ['1/LimQ', 'th', '-th', '945', '105', '420', '15', '.1', 'LimQ', '1/Lim1', '1/Lim2', 'Lim1', 'Lim2', '1', '.25', '.5',
     'e6', 'e5', 'e4', 'e3', 'e2', 'e1', '127', 'Hz', 'r2', '6']     # Filter::k, in this order; e1 to e6: exp2f4; 127 is an integer
KAT, TAPS1 = 128, 128 + 8 * len(K) + 32; ACAT = 128 + 8 * len(K); TAPS2 = TAPS1 + 64
names = {k: 'c%d' % i for i, k in enumerate(K)}
def c(k): return names[k]
def at(k): return '[$s, #%d]' % (KAT + 8 * K.index(k))
step, work, head = [], [], []

def tanh(o, n, x):       # x is scaled already
    e = lambda s: '%s_%s' % (n, s)
    o += ['vmax.f32 %s, %s, %s' % (e('a'), x, c('-th')), 'vmin.f32 %s, %s, %s' % (e('x'), e('a'), c('th')), 'vmul.f32 %s, %s, %s' % (e('q'), e('x'), e('x')),
          'vldr %s, %s' % (e('d1'), at('420')), 'vmla.f32 %s, %s, %s' % (e('d1'), e('q'), c('15')), 'vldr %s, %s' % (e('d'), at('945')), 'vmla.f32 %s, %s, %s' % (e('d'), e('q'), e('d1')),
          'vadd.f32 %s, %s, %s' % (e('n1'), e('q'), c('105')), 'vldr %s, %s' % (e('n'), at('945')), 'vmla.f32 %s, %s, %s' % (e('n'), e('q'), e('n1')), 'vmul.f32 %s, %s, %s' % (e('xn'), e('x'), e('n'))]
    recip(o, e('i'), e('d')); o.append('vmul.f32 %s, %s, %s' % (n, e('xn'), e('i')))
def recip(o, r, d):
    o += ['vrecpe.f32 %s_0, %s' % (r, d), 'vrecps.f32 %s_1, %s, %s_0' % (r, d, r), 'vmul.f32 %s_2, %s_0, %s_1' % (r, r, r), 'vrecps.f32 %s_3, %s, %s_2' % (r, d, r), 'vmul.f32 %s, %s_2, %s_3' % (r, r, r)]

STATE = dict(x0=0, x2=8, x1=16, x3=24, d0=32, d2=40, d1=48, d3=56, last=64)
for k in K:
    if k not in ('945', '420', 'e6', 'e5', 'e4', 'e3', 'e2', 'e1', '127', 'Hz', 'r2', '6'): head.append('vldr %s, %s' % (c(k), at(k)))
for n, o in STATE.items(): head.append('vldr %s, [$s, #%d]' % (n, o))
head += ['vldr res, [$s, #72]', 'vldr G1, [$s, #80]', 'vldr G2, [$s, #88]', 'vldr dres, [$s, #96]', 'vldr t1, [$t]', 'vldr t2, [$t, #272]',
         'vsub.f32 e1, t1, G1', 'vsub.f32 e2, t2, G2', 'vmul.f32 e1, e1, %s' % c('.25'), 'vmul.f32 e2, e2, %s' % c('.25')]
head += ['vldr a%d, [$s, #%d]' % (i, ACAT + 8 * i) for i in range(4)]
for j in range(4):
    o = step; p = 's%d_' % j
    def f(op, d, *a): o.append('%s %s, %s' % (op, d, ', '.join(a)))
    mul, add, sub, mla, mls = ('vmul.f32', 'vadd.f32', 'vsub.f32', 'vmla.f32', 'vmls.f32')
    f(add, 'G1', 'G1', 'e1'); f(add, 'G2', 'G2', 'e2')
    for n, g, a in (('A', 'G1', 'a0'), ('B', 'G1', 'a1'), ('C', 'G2', 'a2'), ('D', 'G2', 'a3')): f(mul, p + n, g, a)
    for i in range(4): f(add, p + 'y%d' % i, 'x%d' % i, 'd%d' % i); f(add, p + 'z%d' % i, p + 'y%d' % i, 'd%d' % i)
    z = [p + 'z%d' % i for i in range(4)]
    f(mul, p + 'y4', z[3], c('.1')); f(mul, p + 'yq', p + 'y4', c('1/LimQ')); tanh(o, p + 'tq', p + 'yq')
    f(mul, p + 'q0a', z[0], c('1/Lim2')); f(mul, p + 'q2a', z[2], c('1/Lim2')); tanh(o, p + 'q0', p + 'q0a'); tanh(o, p + 'q2', p + 'q2a')
    f(add, p + 'z13', z[1], z[3]); f(mul, p + 'zm', p + 'z13', c('.1')); f(sub, p + 'zn', p + 'zm', z[2]); f(mul, p + 'p2a', p + 'zn', c('1/Lim1')); tanh(o, p + 'p2', p + 'p2a')
    f('vldr', p + 'u', '[$y, #%d]' % (8 * j)); f(mla, p + 'u', z[1], c('.1')); f(sub, p + 'u', p + 'u', z[0])
    f(mul, p + 'kt', 'res', p + 'tq'); f(mul, p + 'kv', p + 'kt', c('LimQ')); f(sub, p + 'pa', p + 'u', p + 'kv'); f(mul, p + 'p0a', p + 'pa', c('1/Lim1')); tanh(o, p + 'p0', p + 'p0a')
    for n, a, t, l in (('0', 'A', 'p0', 'Lim1'), ('1', 'B', 'q0', 'Lim2'), ('2', 'C', 'p2', 'Lim1'), ('3', 'D', 'q2', 'Lim2')):      # current, its slope against voltage
        f(mul, p + 'f' + n, p + a, p + t); f(mul, p + 'v' + n, p + 'f' + n, c(l)); f(mls, p + a, p + 'f' + n, p + t)
    f('vmov', p + 'kg', 'res'); f(mls, p + 'kg', p + 'kt', p + 'tq')
    A, B, C, D = (p + x for x in 'ABCD')
    f(mul, p + 'm', A, c('.1')); f(mul, p + 'v', C, c('.1')); f(add, p + 'A1', A, c('1')); f(add, p + 'P', C, c('1')); f(mul, p + 'qn', p + 'm', p + 'kg')
    f(sub, p + 'g0', p + 'v0', 'd0'); f(sub, p + 'g2', p + 'v2', 'd2'); f(add, p + 'h1', 'd1', p + 'v1'); f(add, p + 'h3', 'd3', p + 'v3')       # h1, h3: g1 and g3 negated
    f(mla, p + 'P', p + 'v', D); f(add, p + 'h13', p + 'h1', p + 'h3'); f(mls, p + 'g2', p + 'v', p + 'h13'); f(mul, p + 'L', p + 'v', B); f(mul, p + 'qD', p + 'qn', D)
    f(mla, p + 'A1', p + 'm', B); f(mul, p + 'N', p + 'P', p + 'A1'); f(mla, p + 'N', p + 'qD', p + 'L')
    recip(o, p + 'iP', p + 'P'); recip(o, p + 'iN', p + 'N')
    f(mls, p + 'g0', p + 'm', p + 'h1'); f(mla, p + 'g0', p + 'qn', p + 'h3'); f(mul, p + 's0', p + 'P', p + 'g0'); f(mla, p + 's0', p + 'qD', p + 'g2'); f(mul, p + 'S0', p + 's0', p + 'iN')
    f(mls, p + 'g2', p + 'L', p + 'S0'); f(mul, p + 'S2', p + 'g2', p + 'iP'); f(mla, p + 'h1', B, p + 'S0'); f(mla, p + 'h3', D, p + 'S2')
    f(add, 'x0', z[0], p + 'S0'); f(add, 'x2', z[2], p + 'S2'); f(sub, 'x1', z[1], p + 'h1'); f(sub, 'x3', z[3], p + 'h3')
    f(add, 'd0', 'd0', p + 'S0'); f(add, 'd2', 'd2', p + 'S2'); f(sub, 'd1', 'd1', p + 'h1'); f(sub, 'd3', 'd3', p + 'h3')
    f('vstr', 'last', '[$%s, #%d]' % (('m2', 8 * (7 + j // 2)) if j % 2 == 0 else ('d2', 8 * (13 + j // 2)))); f(mul, 'last', 'x3', c('.1'))
tail = ['vadd.f32 res, res, dres', 'vstr res, [$s, #72]', 'vstr G1, [$s, #80]', 'vstr G2, [$s, #88]'] + ['vstr %s, [$s, #%d]' % x for x in STATE.items()]

def sides(o, n, ptr, first, m, taps):       # the sum beside the center: values first .. first+2m-1 of ptr
    for i in range(m):
        o.append('vldr %s_a%d, [$%s, #%d]' % (n, i, ptr, 8 * (first + i))); o.append('vldr %s_b%d, [$%s, #%d]' % (n, i, ptr, 8 * (first + 2 * m - 1 - i)))
        o.append('vadd.f32 %s_a%d, %s_a%d, %s_b%d' % (n, i, n, i, n, i))
        o.append('%s.f32 %s_s%d, %s_a%d, %s%d[%d]' % ('vmul' if i < 2 else 'vmla', n, i % 2, n, i, taps, i // 2, i % 2))
    o.append('vadd.f32 %s, %s_s0, %s_s1' % (n, n, n))
o = work
o += ['vldr j%d, [$s, #%d]' % (i, TAPS2 + 8 * i) for i in range(3)]
for m in range(2):       # s2.upsample for frame i+1
    sides(o, 'U%d' % m, 'u2', 2 + m, 6, 'j'); o += ['vadd.f32 U%d, U%d, U%d' % (m, m, m), 'vstr U%d, [$y, #%d]' % (m, 8 * (4 + 2 * m)), 'vldr U%dc, [$u2, #%d]' % (m, 8 * (2 + m + 6)), 'vstr U%dc, [$y, #%d]' % (m, 8 * (5 + 2 * m))]
for m in range(2):       # s2.downsample for frame i-1; the delay lines of the downsamplers start two values early
    sides(o, 'V%d' % m, 'd2', m, 6, 'j'); o += ['vldr V%dc, [$m2, #%d]' % (m, 8 * m), 'vmla.f32 V%d, V%dc, %s' % (m, m, c('.5')), 'vstr V%d, [$%s, #%d]' % ((m, 'm1', 8 * 16) if m == 0 else (m, 'd1', 8 * 32))]
o += ['vldr i%d, [$s, #%d]' % (i, TAPS1 + 8 * i) for i in range(8)]
sides(o, 'W', 'u1', 2, 16, 'i'); o += ['vadd.f32 W, W, W', 'vstr W, [$u2, #%d]' % (8 * 15), 'vldr Wc, [$u1, #%d]' % (8 * 18), 'vstr Wc, [$u2, #%d]' % (8 * 16)]     # s1.upsample for frame i+2
sides(o, 'X', 'd1', 0, 16, 'i'); o += ['vldr Xc, [$m1]', 'vmla.f32 X, Xc, %s' % c('.5'), 'vstr X, [$w]']      # s1.downsample for frame i-2
# cutoff for frame i+2: 2^octave, then tan(p) and tan(p r2) / r2 as fractions
o += ['vldr O, [$o, #16]', 'vcvt.s32.f32 Oi, O', 'vcvt.f32.s32 Of, Oi', 'vsub.f32 O, O, Of', 'vldr Oc, ' + at('127'), 'vadd.i32 Oi, Oi, Oc', 'vshl.i32 Oi, Oi, #23', 'vldr E6, ' + at('e6'), 'vldr E5, ' + at('e5'), 'vfma.f32 E5, O, E6']
for i in (4, 3, 2, 1): o += ['vldr E%d, %s' % (i, at('e%d' % i)), 'vfma.f32 E%d, O, E%d' % (i, i + 1)]
o += ['vldr E0, ' + at('1'), 'vfma.f32 E0, O, E1', 'vmul.f32 E, Oi, E0', 'vldr Hz, ' + at('Hz'), 'vmul.f32 p, E, Hz', 'vldr ratio, ' + at('r2'), 'vmul.f32 pq, p, ratio', 'vldr six, ' + at('6')]
for n, v, to in (('T1', 'p', 16), ('T2', 'pq', 272 + 16)):
    o += ['vmul.f32 %s_q, %s, %s' % (n, v, v), 'vsub.f32 %s_n, %s, %s_q' % (n, c('15'), n), 'vldr %s_d, %s' % (n, at('15')), 'vmls.f32 %s_d, %s_q, six' % (n, n), 'vmul.f32 %s_n, p, %s_n' % (n, n)]
    recip(o, n + '_i', n + '_d'); o += ['vmul.f32 %s, %s_n, %s_i' % (n, n, n), 'vstr %s, [$t, #%d]' % (n, to)]
# spread the resampling evenly between the filter's instructions: a fair starting order for the search
mix, a = [], 0
for i, l in enumerate(step):
    mix.append(l); b = (i + 1) * len(work) // len(step); mix += work[a:b]; a = b
text = ['; written by make_step.py', '@apart s u1 u2 d1 d2 m1 m2 y t w o'] + head + mix + tail
open(sys.argv[1], 'w', newline='\n').write('\n'.join(text) + '\n'); print(len(head) + len(mix) + len(tail), 'instructions,', len(step) // 4, 'per step,', len(work), 'around it')
