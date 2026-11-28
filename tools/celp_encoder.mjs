/* futel's CELP encoder (src/celp.h has the format and the decoder), and src/kit.h's kit image.
 *
 * One implementation for both places a kit is made: tools/celp_kit.mjs runs it under Node to build
 * the firmware's built-in kit and the talking clock's words, and the dashboard runs it in the
 * browser on people's own samples. It has no dependencies and touches nothing outside itself.
 *
 *   import { prepare, encodeRecording, assembleKit } from "./celp_encoder.mjs";
 *   const x = prepare(samples, rate);          // one recording: to 8kHz, peak-normalized, faded out
 *   const frames = encodeRecording(x);         // its 26-byte frames, as celp.h plays them
 *   const { image } = assembleKit([{ frames, length: x.length, names: ["hello"] }, ...]);
 *                                              // the 16 keys: the PO's kit area's header and frames
 *
 * Each 20ms frame has ten reflection coefficients (the vocal tract, found by the autocorrelation
 * method on the plain signal) and four 5ms pieces. Each piece is found by analysis-by-synthesis,
 * through a filter that weights the error the way ears do: first the pitch codebook (the
 * excitation one lag back, 20-147 samples, times a gain of 0-1.4), then one vector from a fixed
 * codebook of 512 sparse ones (ten pulses each) times a signed gain on a log scale. The excitation
 * through the filter is the speech.
 *
 * The tables here (the codebook, the coefficient and gain scales, the vowels) are the codec: the
 * firmware's decoder is built with them (celp_kit.mjs writes them into src/celp_kit.h), so
 * changing any of them means a firmware update, and old kits won't sound right on it.
 */

export const RATE = 8000;
export const FRAME = 160;
export const SUB = 40;
export const SUBS = FRAME / SUB;
export const ORDER = 10;
export const FRAME_BYTES = ORDER + 4 * SUBS; /* celp_frame_t */
const GAMMA = 0.8; /* the error weighting: 1/A(z/0.8) */
const LAG_MIN = 20, LAG_MAX = 147;
const LAGS = LAG_MAX - LAG_MIN + 1;
const GA_LEVELS = 16, GA_TOP = 1.4;
const GC_LEVELS = 16, GC_STEP_DB = 4.0; /* magnitudes, from the top down */
export const BOOK_SIZE = 512;
export const PULSES = 10;
export const PEAK = 0.85; /* of full scale, for the speech going in */
const TOP = PEAK * 4; /* the pulse gains' top: fixed, so every kit shares celp.h's tables */

export const KIT_MAGIC = 0x314b4f50; /* "POK1", src/kit.h's */
export const KIT_SOUNDS = 16;
export const KIT_NAME = 24;
export const KIT_HEADER = 656;
export const KIT_AREA_BYTES = 80 * 1024; /* the PO's kit area (Makefile's KIT_KB) */
export const KIT_AREA = 0x1f000; /* where it is on the 256K units: PO33 and PO24 */

/* F1-F4 of typical adult vowels, the order celp.h's CELP_VOWEL_* go in */
export const VOWELS = [
  ["ah", [750, 1200, 2500, 3300]],
  ["ee", [300, 2300, 3000, 3500]],
  ["eh", [550, 1800, 2500, 3300]],
  ["oo", [320, 850, 2400, 3300]],
  ["er", [490, 1350, 1690, 3300]], /* r-coloured: F3 pulled down near F2 */
];
/* Real poles for the voice's slope, which the speech's own filters carry: without them, morphing
 * toward a vowel takes away the low end. */
const VOWEL_TILT = [0.9, 0.5];

/* The fixed codebook: ten pulses a vector, each a place (0-39) and 0x80 for a negative one. Made
 * once by the Python encoder this replaced (numpy's default_rng(1016)); every vector has ten
 * distinct places, each pulse +-1/sqrt(10), so unit energy. */
const BOOK_B64 =
  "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" +
  "iQuMkRMbJaY=";

/* ---- the tables ---- */

/* Python's round(): halves to the even neighbour, which numpy's round agrees with. */
export function rint(x) {
  const f = Math.floor(x), d = x - f;
  return d > 0.5 ? f + 1 : d < 0.5 ? f : f % 2 === 0 ? f : f + 1;
}

/* Reflection coefficients as int8 indexes on an arcsine scale, fine where they're near +-1. */
export const K_TABLE = new Int32Array(256); /* index + 128 -> Q15 */
for (let i = 0; i < 256; i++) {
  K_TABLE[i] = rint(Math.sin((Math.max(-127, Math.min(127, i - 128)) / 127) * Math.PI / 2) * 32767);
}

export const GA_TABLE = new Int32Array(GA_LEVELS); /* Q14 */
export const GC_TABLE = new Int32Array(GC_LEVELS); /* Q15 pulse heights: the gain times 1/sqrt(10) */
for (let i = 0; i < GA_LEVELS; i++) GA_TABLE[i] = rint(i / (GA_LEVELS - 1) * GA_TOP * 16384);
for (let i = 0; i < GC_LEVELS; i++) {
  GC_TABLE[i] = rint(TOP * 10 ** (-i * GC_STEP_DB / 20) / Math.sqrt(PULSES) * 32768);
}

/* The codebook as celp.h holds it (BOOK), and as places and signs. */
export const BOOK = Uint8Array.from(atob(BOOK_B64), (c) => c.charCodeAt(0));
const PLACES = new Int32Array(BOOK_SIZE * PULSES);
const SIGNS = new Int32Array(BOOK_SIZE * PULSES);
for (let i = 0; i < BOOK_SIZE * PULSES; i++) {
  PLACES[i] = BOOK[i] & 0x7f;
  SIGNS[i] = BOOK[i] & 0x80 ? -1 : 1;
}

function aToK(a) {
  a = Array.from(a);
  const k = new Array(a.length - 1).fill(0);
  for (let i = a.length - 1; i > 0; i--) {
    const ki = Math.max(-0.999, Math.min(0.999, a[i]));
    k[i - 1] = ki;
    const next = [];
    for (let j = 0; j < i; j++) next.push((a[j] - ki * a[i - j]) / (1 - ki * ki));
    a = next;
  }
  return k;
}

/* Each vowel as reflection coefficients, Q15: its formants as pole pairs, and the tilt. */
export const VOWEL_K = VOWELS.map(([, formants]) => {
  const bandwidths = [80, 100, 140, 200];
  let poly = [[1, 0]]; /* complex coefficients, highest power first, as numpy's poly */
  const poles = VOWEL_TILT.map((p) => [p, 0]);
  formants.forEach((f, i) => {
    const r = Math.exp(-Math.PI * bandwidths[i] / RATE), w = 2 * Math.PI * f / RATE;
    poles.push([r * Math.cos(w), r * Math.sin(w)], [r * Math.cos(w), -r * Math.sin(w)]);
  });
  for (const [pr, pi] of poles) { /* times (z - pole) */
    const next = poly.map(([re, im]) => [re, im]).concat([[0, 0]]);
    for (let j = 0; j < poly.length; j++) {
      const [re, im] = poly[j];
      next[j + 1][0] -= re * pr - im * pi;
      next[j + 1][1] -= re * pi + im * pr;
    }
    poly = next;
  }
  return aToK(poly.map(([re]) => re)).map((v) => rint(v * 32767));
});

/* ---- analysis ---- */

function levinson(r, k) {
  const a = new Float64Array(ORDER + 1);
  a[0] = 1;
  let err = r[0];
  for (let i = 1; i <= ORDER; i++) {
    let acc = 0;
    for (let j = 1; j < i; j++) acc += a[j] * r[i - j];
    acc = r[i] + acc;
    const ki = err > 0 ? -acc / err : 0;
    k[i - 1] = ki;
    const old = a.slice();
    for (let j = 1; j < i; j++) a[j] = old[j] + ki * old[i - j];
    a[i] = ki;
    err *= 1 - ki * ki;
  }
}

/* Quantized reflection coefficients per frame, as int8 indexes: frames x ORDER. */
export function analyse(x) {
  const frames = Math.floor(x.length / FRAME);
  const winLen = FRAME * 3 / 2;
  const window = new Float64Array(winLen);
  for (let n = 0; n < winLen; n++) window[n] = 0.54 - 0.46 * Math.cos(2 * Math.PI * n / (winLen - 1));
  const lagWindow = new Float64Array(ORDER + 1);
  for (let i = 0; i <= ORDER; i++) lagWindow[i] = Math.exp(-0.5 * (2 * Math.PI * 60 * i / RATE) ** 2);
  const kq = new Int8Array(frames * ORDER);
  const seg = new Float64Array(winLen), r = new Float64Array(ORDER + 1), k = new Float64Array(ORDER);
  for (let n = 0; n < frames; n++) {
    const c = n * FRAME + FRAME / 2, from = Math.max(0, c - winLen / 2);
    for (let i = 0; i < winLen; i++) seg[i] = (from + i < x.length ? x[from + i] : 0) * window[i];
    for (let lag = 0; lag <= ORDER; lag++) {
      let acc = 0;
      for (let i = 0; i + lag < winLen; i++) acc += seg[i] * seg[i + lag];
      r[lag] = acc;
    }
    r[0] *= 1.0001;
    for (let i = 0; i <= ORDER; i++) r[i] *= lagWindow[i];
    if (r[0] < 1e-9) continue;
    levinson(r, k);
    for (let i = 0; i < ORDER; i++) {
      const v = Math.max(-0.999, Math.min(0.999, k[i]));
      kq[n * ORDER + i] = Math.max(-127, Math.min(127, rint(Math.asin(v) / (Math.PI / 2) * 127)));
    }
  }
  return kq;
}

const WEIGHTS = [3, 1, 1, 3]; /* eighths toward the frame before (pieces 0-1) or after (2-3) */

/* A piece's coefficients, Q15, exactly as celp.h works them out. */
function pieceK(kq, frames, idx, out) {
  const n = Math.floor(idx / SUBS), s = idx % SUBS;
  const other = Math.min(Math.max(s < 2 ? n - 1 : n + 1, 0), frames - 1);
  for (let i = 0; i < ORDER; i++) {
    const a = K_TABLE[kq[n * ORDER + i] + 128], b = K_TABLE[kq[other * ORDER + i] + 128];
    out[i] = a + (((b - a) * WEIGHTS[s]) >> 3);
  }
}

/* The direct-form polynomial for reflection coefficients k (floats). */
function kToA(k, a) {
  a.fill(0);
  a[0] = 1;
  const t = new Float64Array(ORDER + 1);
  for (let m = 1; m <= ORDER; m++) {
    t.set(a);
    for (let j = 1; j < m; j++) a[j] = t[j] + k[m - 1] * t[m - j];
    a[m] = k[m - 1];
  }
}

/* A piece's excitation in celp.h's integers (Q15): the pitch codebook, rounded, plus the pulses,
 * clamped to 16 bits. hist is the last LAG_MAX samples. */
function excitation(hist, lag, gi, ci, sign, mi, e) {
  const ga = GA_TABLE[gi], gc = GC_TABLE[mi] * sign;
  for (let n = 0; n < SUB; n++) {
    const v = hist[LAG_MAX - lag + (lag < SUB ? n % lag : n)];
    e[n] = (ga * v + 8192) >> 14;
  }
  for (let p = 0; p < PULSES; p++) e[PLACES[ci * PULSES + p]] += gc * SIGNS[ci * PULSES + p];
  for (let n = 0; n < SUB; n++) e[n] = Math.max(-32768, Math.min(32767, e[n]));
}

/* Speech (floats, at most PEAK, a whole number of frames) to frames. progress(done, total), if
 * given, is called now and then. Returns { frames: Uint8Array of FRAME_BYTES each }. */
export function encode(x, progress) {
  if (x.length % FRAME) throw new Error("encode wants a whole number of frames");
  const kq = analyse(x);
  const frames = kq.length / ORDER, pieces = frames * SUBS;
  const hist = new Int32Array(LAG_MAX);
  const out = new Uint8Array(frames * FRAME_BYTES);
  const swIn = new Float64Array(ORDER), swOut = new Float64Array(ORDER), wsyn = new Float64Array(ORDER);
  const gpow = new Float64Array(ORDER + 1);
  for (let i = 0; i <= ORDER; i++) gpow[i] = GAMMA ** i;
  const gaValues = Array.from(GA_TABLE, (v) => v / 16384);
  const logPulse = Array.from(GC_TABLE, (v) => Math.log(v / 32768 * Math.sqrt(PULSES)));
  const pulse = 1 / Math.sqrt(PULSES);
  const kq15 = new Int32Array(ORDER), kf = new Float64Array(ORDER);
  const a = new Float64Array(ORDER + 1), ag = new Float64Array(ORDER + 1);
  const sw = new Float64Array(SUB), t = new Float64Array(SUB), h = new Float64Array(SUB);
  const v = new Float64Array(SUB), y = new Float64Array(SUB), best = new Float64Array(SUB);
  const e = new Int32Array(SUB), ef = new Float64Array(SUB);

  /* out = the filter b(z)/a(z) over input, given its past inputs and outputs (newest first),
   * which it then updates */
  const filter = (b, a, input, pastIn, pastOut, result) => {
    for (let n = 0; n < SUB; n++) {
      let acc = 0;
      if (b) {
        acc = b[0] * input[n];
        for (let i = 1; i <= ORDER; i++) acc += b[i] * (n - i >= 0 ? input[n - i] : pastIn[i - n - 1]);
      } else {
        acc = input ? input[n] : 0;
      }
      for (let i = 1; i <= ORDER; i++) acc -= a[i] * (n - i >= 0 ? result[n - i] : pastOut[i - n - 1]);
      result[n] = acc;
    }
  };
  const shift = (past, recent) => { /* newest first, ORDER of them */
    const all = Array.from(recent).reverse().concat(Array.from(past));
    for (let i = 0; i < ORDER; i++) past[i] = all[i];
  };
  /* y = h (the weighted synthesis filter's impulse response) over v */
  const convolve = (v, y) => {
    for (let n = 0; n < SUB; n++) {
      let acc = 0;
      for (let m = 0; m <= n; m++) acc += h[n - m] * v[m];
      y[n] = acc;
    }
  };

  for (let idx = 0; idx < pieces; idx++) {
    pieceK(kq, frames, idx, kq15);
    for (let i = 0; i < ORDER; i++) kf[i] = kq15[i] / 32768;
    kToA(kf, a);
    for (let i = 0; i <= ORDER; i++) ag[i] = a[i] * gpow[i];
    const seg = x.subarray(idx * SUB, (idx + 1) * SUB);
    /* the target: the speech through the weighting filter, less what the synthesis filter's
     * memory will ring on with */
    filter(a, ag, seg, swIn, swOut, sw);
    shift(swIn, seg);
    shift(swOut, sw);
    filter(null, ag, null, null, wsyn, t);
    for (let n = 0; n < SUB; n++) t[n] = sw[n] - t[n];
    for (let n = 0; n < SUB; n++) { /* impulse response */
      let acc = n === 0 ? 1 : 0;
      for (let i = 1; i <= Math.min(n, ORDER); i++) acc -= ag[i] * h[n - i];
      h[n] = acc;
    }

    /* the pitch codebook */
    let bestScore = -1, bj = 0, bnum = 0, bden = 1;
    for (let j = 0; j < LAGS; j++) {
      const lag = LAG_MIN + j;
      for (let n = 0; n < SUB; n++) v[n] = hist[LAG_MAX - lag + (lag < SUB ? n % lag : n)] / 32768;
      convolve(v, y);
      let num = 0, den = 0;
      for (let n = 0; n < SUB; n++) { num += t[n] * y[n]; den += y[n] * y[n]; }
      den += 1e-12;
      const score = num > 0 ? num * num / den : 0;
      if (score > bestScore) {
        bestScore = score; bj = j; bnum = num; bden = den;
        best.set(y);
      }
    }
    const want = Math.max(0, bnum / bden);
    let gi = 0;
    for (let i = 1; i < GA_LEVELS; i++) if (Math.abs(gaValues[i] - want) < Math.abs(gaValues[gi] - want)) gi = i;
    for (let n = 0; n < SUB; n++) t[n] -= gaValues[gi] * best[n];

    /* the fixed codebook: each vector through the filter is its pulses' shifted responses */
    bestScore = -1;
    let ci = 0, cnum = 0, cden = 1;
    for (let c = 0; c < BOOK_SIZE; c++) {
      y.fill(0);
      for (let p = 0; p < PULSES; p++) {
        const at = PLACES[c * PULSES + p], g = SIGNS[c * PULSES + p] * pulse;
        for (let n = at; n < SUB; n++) y[n] += g * h[n - at];
      }
      let num = 0, den = 0;
      for (let n = 0; n < SUB; n++) { num += t[n] * y[n]; den += y[n] * y[n]; }
      den += 1e-12;
      const score = num * num / den;
      if (score > bestScore) { bestScore = score; ci = c; cnum = num; cden = den; }
    }
    const g = cnum / cden;
    const lg = Math.log(Math.max(Math.abs(g), 1e-9));
    let mi = 0;
    for (let i = 1; i < GC_LEVELS; i++) if (Math.abs(lg - logPulse[i]) < Math.abs(lg - logPulse[mi])) mi = i;
    const sign = g >= 0 ? 1 : -1;

    excitation(hist, LAG_MIN + bj, gi, ci, sign, mi, e);
    hist.copyWithin(0, SUB);
    hist.set(e, LAG_MAX - SUB);
    for (let n = 0; n < SUB; n++) ef[n] = e[n] / 32768;
    filter(null, ag, ef, null, wsyn, y);
    shift(wsyn, y);

    const f = Math.floor(idx / SUBS), s = idx % SUBS, o = f * FRAME_BYTES + ORDER + s * 4;
    out[o] = LAG_MIN + bj;
    out[o + 1] = gi << 4 | mi;
    const code = ci | (sign < 0 ? 0x8000 : 0);
    out[o + 2] = code & 0xff;
    out[o + 3] = code >> 8;
    if (progress && idx % 500 === 0) progress(idx, pieces);
  }
  for (let f = 0; f < frames; f++) {
    for (let i = 0; i < ORDER; i++) out[f * FRAME_BYTES + i] = kq[f * ORDER + i] & 0xff;
  }
  if (progress) progress(pieces, pieces);
  return { frames: out };
}

/* The float model of celp.h's plain decode (no postfilter) of frames: the speech. */
export function decode(bytes) {
  const frames = bytes.length / FRAME_BYTES;
  const kq = new Int8Array(frames * ORDER), choices = new Int32Array(frames * SUBS * 5);
  for (let f = 0; f < frames; f++) {
    for (let i = 0; i < ORDER; i++) kq[f * ORDER + i] = (bytes[f * FRAME_BYTES + i] << 24) >> 24;
    for (let s = 0; s < SUBS; s++) {
      const o = f * FRAME_BYTES + ORDER + 4 * s, code = bytes[o + 2] | bytes[o + 3] << 8;
      choices.set([bytes[o], bytes[o + 1] >> 4, code & 0x1ff, code & 0x8000 ? -1 : 1, bytes[o + 1] & 15], (f * SUBS + s) * 5);
    }
  }
  const pieces = frames * SUBS;
  const hist = new Int32Array(LAG_MAX), e = new Int32Array(SUB);
  const y = new Float64Array(pieces * SUB), past = new Float64Array(ORDER);
  const kq15 = new Int32Array(ORDER), kf = new Float64Array(ORDER), a = new Float64Array(ORDER + 1);
  for (let idx = 0; idx < pieces; idx++) {
    const [lag, gi, ci, sign, mi] = choices.subarray(idx * 5, idx * 5 + 5);
    excitation(hist, lag, gi, ci, sign, mi, e);
    hist.copyWithin(0, SUB);
    hist.set(e, LAG_MAX - SUB);
    pieceK(kq, frames, idx, kq15);
    for (let i = 0; i < ORDER; i++) kf[i] = kq15[i] / 32768;
    kToA(kf, a);
    const base = idx * SUB;
    for (let n = 0; n < SUB; n++) {
      let acc = e[n] / 32768;
      for (let i = 1; i <= ORDER; i++) acc -= a[i] * (n - i >= 0 ? y[base + n - i] : past[i - n - 1]);
      y[base + n] = acc;
    }
    for (let i = 0; i < ORDER; i++) past[i] = y[base + SUB - 1 - i];
  }
  return y;
}

/* ---- recordings and kits ---- */

/* Windowed sinc, low-passed below the lower of the two Nyquists. */
export function resample(x, rate, outRate) {
  const ratio = outRate / rate;
  const cutoff = 0.45 * Math.min(1.0, ratio); /* in cycles per source sample */
  const taps = 16;
  const out = new Float64Array(Math.floor(x.length * ratio));
  for (let j = 0; j < out.length; j++) {
    const t = j / ratio, centre = Math.floor(t);
    let acc = 0;
    for (let k = Math.max(0, centre - taps + 1); k < Math.min(x.length, centre + taps + 1); k++) {
      const d = t - k;
      const sinc = d === 0 ? 2 * cutoff : Math.sin(2 * Math.PI * cutoff * d) / (Math.PI * d);
      const window = Math.abs(d) < taps ? 0.5 + 0.5 * Math.cos(Math.PI * d / taps) : 0;
      acc += x[k] * sinc * window;
    }
    out[j] = acc;
  }
  return out;
}

/* One recording as a kit holds it: at 8kHz, its peak at full scale, and faded over its last 3ms
 * so it ends without a click. */
export function prepare(x, rate) {
  x = rate === RATE ? Float64Array.from(x) : resample(x, rate, RATE);
  let peak = 0;
  for (const v of x) peak = Math.max(peak, Math.abs(v));
  peak = peak || 1;
  const fade = Math.floor(0.003 * RATE);
  for (let i = 0; i < x.length; i++) x[i] = x[i] / peak * Math.min(1, (x.length - i) / fade);
  return x;
}

/* One recording, prepare()'d, as the kit holds it: at PEAK, padded to whole frames, then a silent
 * frame so whatever plays past its end is quiet. Each is encoded on its own, starting from silence,
 * so a kit's recordings can be rearranged, and kept when others change, without encoding them
 * again. Returns its frames. */
export function encodeRecording(x, progress) {
  const frames = Math.ceil(x.length / FRAME) + 1;
  const padded = new Float64Array(frames * FRAME);
  for (let i = 0; i < x.length; i++) padded[i] = x[i] * PEAK;
  return encode(padded, progress).frames;
}

/* A kit from recordings, in key order: { frames (encodeRecording's), length (its samples, before
 * the padding), names (one for each key it covers), cuts (where one key ends and the next starts,
 * in its samples: one fewer than its names), and offset (where in its first frame it starts, if not
 * at 0: splitKit's, for kits made otherwise) }, or { empty: true } for a key with nothing on it.
 * Between them they cover the 16 keys. Each key can be trimmed across its whole recording.
 * Returns kitImage's { image, id } and the layout. */
export function assembleKit(recordings) {
  const layout = { names: [], starts: [], ends: [], lo: [], hi: [] };
  const blocks = [];
  let at = 0; /* in frames */
  let silent = null; /* where the empty keys point: one silent frame, after everything else */
  const empties = [];
  for (const r of recordings) {
    if (r.empty) {
      empties.push(layout.names.length);
      for (const f of ["names", "starts", "ends", "lo", "hi"]) layout[f].push(f === "names" ? "" : 0);
      continue;
    }
    const cuts = r.cuts || [];
    if (r.names.length !== cuts.length + 1) throw new Error("a recording has one more key than cuts");
    const base = at * FRAME, lo = base + (r.offset || 0), edges = [lo, ...cuts.map((c) => base + c), base + r.length];
    if (r.length > r.frames.length / FRAME_BYTES * FRAME) throw new Error("a recording is longer than its frames");
    r.names.forEach((name, z) => {
      if (!(edges[z] < edges[z + 1])) throw new Error(`${name}: empty, or its cuts out of order`);
      layout.names.push(name);
      layout.starts.push(edges[z]);
      layout.ends.push(edges[z + 1]);
      layout.lo.push(lo);
      layout.hi.push(base + r.length);
    });
    blocks.push(r.frames);
    at += r.frames.length / FRAME_BYTES;
  }
  if (layout.names.length !== KIT_SOUNDS) throw new Error(`a kit has ${KIT_SOUNDS} keys, not ${layout.names.length}`);
  if (empties.length) {
    silent = SILENT_FRAMES;
    for (const k of empties) {
      layout.starts[k] = layout.lo[k] = at * FRAME;
      layout.ends[k] = layout.hi[k] = at * FRAME + FRAME;
    }
    blocks.push(silent);
  }
  const frames = new Uint8Array(blocks.reduce((n, b) => n + b.length, 0));
  let o = 0;
  for (const b of blocks) {
    frames.set(b, o);
    o += b.length;
  }
  return { ...kitImage(frames, layout), layout };
}

/* The other way: a kit read back (readKit's) as assembleKit's recordings. A run of keys sharing
 * one recording (the same lo and hi) is one recording; a key with no name is empty. */
export function splitKit(kit) {
  const out = [];
  const count = kit.frames.length / FRAME_BYTES;
  for (let k = 0; k < KIT_SOUNDS; ) {
    if (!kit.names[k]) {
      out.push({ empty: true });
      k++;
      continue;
    }
    let n = 1;
    while (k + n < KIT_SOUNDS && kit.names[k + n] && kit.lo[k + n] === kit.lo[k] && kit.hi[k + n] === kit.hi[k]) n++;
    const lo = kit.lo[k], hi = kit.hi[k];
    const first = Math.floor(lo / FRAME), last = Math.min(count, Math.ceil(hi / FRAME) + 1);
    out.push({
      frames: kit.frames.slice(first * FRAME_BYTES, last * FRAME_BYTES),
      length: hi - first * FRAME,
      offset: lo - first * FRAME, /* where it starts in its first frame: 0 in kits made here */
      names: kit.names.slice(k, k + n),
      cuts: kit.starts.slice(k + 1, k + n).map((s) => s - first * FRAME),
    });
    k += n;
  }
  return out;
}

/* A silent frame, as encodeRecording makes it: for the empty keys to point at. */
const SILENT_FRAMES = encode(new Float64Array(FRAME)).frames;

/* How many seconds of sound fit the kit area. */
export const KIT_SECONDS = Math.floor((KIT_AREA_BYTES - KIT_HEADER) / FRAME_BYTES - 1) * FRAME / RATE;

/* A name as the kit holds it: UTF-8, cut to fit with its NUL, and not mid-character. */
export function nameBytes(name) {
  const b = new TextEncoder().encode(name);
  let n = Math.min(b.length, KIT_NAME - 1);
  while (n > 0 && n < b.length && (b[n] & 0xc0) === 0x80) n--;
  return b.subarray(0, n);
}

/* The names of the keys a recording called title covers: itself on one key, numbered on more, cut
 * short to leave room for the number. */
export function keyNames(title, keys) {
  if (keys === 1) return [title];
  return Array.from({ length: keys }, (_, z) => {
    const number = ` ${z + 1}`;
    let short = title;
    while (new TextEncoder().encode(short + number).length > KIT_NAME - 1) short = short.slice(0, -1);
    return short.trimEnd() + number;
  });
}

/* And the title back from them. */
export function titleOf(names) {
  return names.length > 1 ? names[0].replace(/ 1$/, "") : names[0];
}

/* CRC-32, as zlib's crc32() and kit.h's kit_crc32(). */
const CRC_TABLE = new Uint32Array(256);
for (let n = 0; n < 256; n++) {
  let c = n;
  for (let b = 0; b < 8; b++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  CRC_TABLE[n] = c >>> 0;
}
export function crc32(bytes, crc = 0) {
  crc = ~crc >>> 0;
  for (let i = 0; i < bytes.length; i++) crc = CRC_TABLE[(crc ^ bytes[i]) & 0xff] ^ (crc >>> 8);
  return ~crc >>> 0;
}

/* src/kit.h's image: the header, then the frames. layout has 16 of each: names (strings), starts,
 * ends, lo and hi (the reach of each sound's trims), all in 8kHz samples along the timeline.
 * Returns { image: Uint8Array, id }. */
export function kitImage(frames, layout) {
  const { names, starts, ends, lo, hi } = layout;
  const count = frames.length / FRAME_BYTES;
  const bytes = KIT_HEADER + frames.length;
  const image = new Uint8Array(bytes);
  const view = new DataView(image.buffer);
  const windows = [...starts, ...ends, ...lo, ...hi];
  if (windows.length !== 4 * KIT_SOUNDS) throw new Error("a kit has 16 sounds");
  windows.forEach((w, i) => view.setUint32(16 + 4 * i, w, true));
  names.forEach((n, i) => image.set(nameBytes(n), 272 + KIT_NAME * i));
  image.set(frames, KIT_HEADER);
  let id = crc32(frames, crc32(image.subarray(16, 272)));
  id = (id ^ (id >>> 16)) & 0xffff || 1;
  view.setUint32(0, KIT_MAGIC, true);
  view.setUint32(4, bytes, true);
  view.setUint16(12, id, true);
  view.setUint16(14, count, true);
  view.setUint32(8, crc32(image.subarray(12)), true);
  return { image, id };
}

/* The reverse, for a kit read back: null if it isn't a whole, unbroken one (kit.h's kit_valid). */
export function readKit(image) {
  if (image.length < KIT_HEADER) return null;
  const view = new DataView(image.buffer, image.byteOffset, image.byteLength);
  const bytes = view.getUint32(4, true), count = view.getUint16(14, true);
  if (view.getUint32(0, true) !== KIT_MAGIC || bytes > image.length || bytes !== KIT_HEADER + count * FRAME_BYTES ||
      view.getUint16(12, true) === 0 || crc32(image.subarray(12, bytes)) !== view.getUint32(8, true)) {
    return null;
  }
  const u32 = (i) => view.getUint32(16 + 4 * i, true);
  const dec = new TextDecoder();
  const field = (f) => Array.from({ length: KIT_SOUNDS }, (_, s) => u32(f * KIT_SOUNDS + s));
  return {
    id: view.getUint16(12, true),
    frames: image.slice(KIT_HEADER, bytes),
    names: Array.from({ length: KIT_SOUNDS }, (_, s) =>
      dec.decode(image.subarray(272 + KIT_NAME * s, 272 + KIT_NAME * (s + 1))).replace(/\0.*$/s, "")),
    starts: field(0), ends: field(1), lo: field(2), hi: field(3),
  };
}
