#!/usr/bin/env python3
"""Generate src/celp_kit.h: futel's B kit and the talking clock's clips as CELP (see src/celp.h for
the format and decoder).

    python3 tools/celp_kit.py > src/celp_kit.h      (needs numpy, scipy, and ffmpeg for the clips)
    CELP_REF=out.f32 ...                            also writes the float decode, to check celp.h by
    KIT_BIN=kit.bin ...                             also writes the kit as src/kit.h's image, for the
                                                    PO's kit area (the PI's poflash, at KIT_AREA)

The header holds the clock's words as their own timeline and the kit as celp_default_kit, which
futel plays when its kit area hasn't a good one.

The timeline starts with the same 8kHz kit as drum_kit.py builds from the same recordings, so
drum_kit.h's starts, ends, groups and trims all still apply: only its samples are replaced. After it
come time_voice.py's clips, each from the start of a frame with a silent frame after, and
celp_clip_from[] says where each begins; time_voice.h has their lengths. Each 20ms frame has ten reflection coefficients (the vocal
tract, found by the autocorrelation method on the plain signal) and four 5ms pieces. Each piece is
found by analysis-by-synthesis, through a filter that weights the error the way ears do: first the
pitch codebook (the excitation one lag back, 20-147 samples, times a gain of 0-1.4), then one
vector from a fixed codebook of 512 sparse ones (ten pulses each) times a signed gain on a log
scale. The excitation through the filter is the speech.
"""
import math
import os
import struct
import sys
import zlib

import numpy as np
from scipy.signal import lfilter, lfiltic

sys.path.insert(0, os.path.dirname(__file__))
import drum_kit  # noqa: E402
import time_voice  # noqa: E402

RATE = 8000
FRAME = 160
SUB = 40
SUBS = FRAME // SUB
ORDER = 10
GAMMA = 0.8               # the error weighting: 1/A(z/0.8)
LAG_MIN, LAG_MAX = 20, 147
GA_LEVELS, GA_TOP = 16, 1.4
GC_LEVELS, GC_STEP_DB = 16, 4.0  # magnitudes, from the top down
BOOK_SIZE, PULSES = 512, 10
PEAK = 0.85               # of full scale, for the speech going in
TOP = PEAK * 4            # the pulse gains' top: fixed, so every kit shares celp.h's tables
KIT_MAGIC = 0x314b4f50    # src/kit.h's
KIT_NAME = 24
VOWELS = {  # F1-F4 of typical adult vowels, the order celp.h's CELP_VOWEL_* go in
    "ah": (750, 1200, 2500, 3300), "ee": (300, 2300, 3000, 3500),
    "eh": (550, 1800, 2500, 3300), "oo": (320, 850, 2400, 3300),
    "er": (490, 1350, 1690, 3300),  # r-coloured: F3 pulled down near F2
}
VOWEL_TILT = (0.9, 0.5)  # real poles for the voice's slope, which the speech's own filters carry:
                         # without them, morphing toward a vowel takes away the low end


def timeline():
    """drum_kit.py's recordings, end to end at 8kHz, as floats: normalized and faded the same way;
    and each key's name, start, end and group (its recording) along it."""
    out, at = [], 0
    names, starts, ends, lo, hi = ([None] * 16 for _ in range(5))
    for path, first, out_rate, cuts, *keep in drum_kit.RECORDINGS:
        assert out_rate == RATE, "CELP needs every recording at 8kHz"
        x, rate = drum_kit.load_wav(os.path.join(drum_kit.SAMPLES, path))
        begin, end = keep[0] if keep else (0, len(x))
        x = x[begin:end]
        x = np.array(drum_kit.resample(x, rate, RATE) if rate != RATE else x)
        fade = int(0.003 * RATE)
        x = x / (np.max(np.abs(x)) or 1.0) * np.minimum(1.0, (len(x) - np.arange(len(x))) / fade)
        edges = [at] + [at + round((c - begin) * RATE / rate) for c in cuts] + [at + len(x)]
        for z in range(len(cuts) + 1):
            k = first + z
            names[k] = os.path.splitext(path)[0] + (" %d" % (z + 1) if cuts else "")
            starts[k], ends[k], lo[k], hi[k] = edges[z], edges[z + 1], at, at + len(x)
        out.append(x)
        at += len(x)
    covered = sum(len(r[3]) + 1 for r in drum_kit.RECORDINGS)
    assert covered == len(drum_kit.SOUNDS), "CELP needs every key to be a recording"
    return np.concatenate(out), (names, starts, ends, lo, hi)


def kit_image(frames, layout):
    """src/kit.h's layout: the header, then the frames, as bytes."""
    names, starts, ends, lo, hi = layout
    body = b"".join(struct.pack("<10b", *k) + b"".join(struct.pack("<BBH", *s) for s in subs) for k, subs in frames)
    kit_id = zlib.crc32(struct.pack("<64I", *(starts + ends + lo + hi)) + body)
    kit_id = (kit_id ^ (kit_id >> 16)) & 0xffff or 1
    rest = struct.pack("<HH", kit_id, len(frames)) + struct.pack("<64I", *(starts + ends + lo + hi))
    rest += b"".join(n.encode()[:KIT_NAME - 1].ljust(KIT_NAME, b"\0") for n in names) + body
    head = struct.pack("<II", KIT_MAGIC, 12 + len(rest))
    return head + struct.pack("<I", zlib.crc32(rest)) + rest, kit_id


def with_clips(kit):
    """The kit, then each clip on a frame boundary with a silent frame after: the timeline, and where
    each clip starts on it."""
    clips, *_ = time_voice.build()
    assert time_voice.RATE == RATE
    parts, at, starts = [kit], len(kit), []
    for _, x in clips:
        pad = -at % FRAME + FRAME
        parts.append(np.zeros(pad))
        at += pad
        starts.append(at)
        parts.append(np.array(x))
        at += len(x)
    parts.append(np.zeros(-at % FRAME + FRAME))
    return np.concatenate(parts), starts


def levinson(r):
    a = np.zeros(ORDER + 1)
    a[0] = 1
    k = np.zeros(ORDER)
    err = r[0]
    for i in range(1, ORDER + 1):
        acc = r[i] + np.dot(a[1:i], r[i - 1:0:-1])
        ki = -acc / err if err > 0 else 0
        k[i - 1] = ki
        a[1:i] = a[1:i] + ki * a[i - 1:0:-1]
        a[i] = ki
        err *= 1 - ki * ki
    return k, err


def k_index(k):
    """Reflection coefficients as int8 indexes on an arcsine scale, fine where they're near +-1."""
    return np.round(np.arcsin(np.clip(k, -0.999, 0.999)) / (np.pi / 2) * 127).astype(int)


def k_table():
    return [round(math.sin(max(-127, min(127, i - 128)) / 127 * math.pi / 2) * 32767) for i in range(256)]


def codebook():
    """Ten pulses a vector, at distinct places, each +-1/sqrt(10): every vector has unit energy."""
    rng = np.random.default_rng(1016)
    places = np.array([np.sort(rng.choice(SUB, PULSES, replace=False)) for _ in range(BOOK_SIZE)])
    signs = rng.choice([-1, 1], size=(BOOK_SIZE, PULSES))
    vectors = np.zeros((BOOK_SIZE, SUB))
    for i in range(BOOK_SIZE):
        vectors[i, places[i]] = signs[i] / math.sqrt(PULSES)
    return places, signs, vectors


def k_to_a(k):
    a = np.array([1.0])
    for ki in k:
        a = np.concatenate([a, [0.0]]) + ki * np.concatenate([[0.0], a[::-1]])
    return a


def a_to_k(a):
    a = np.array(a, float)
    k = np.zeros(len(a) - 1)
    for i in range(len(a) - 1, 0, -1):
        k[i - 1] = np.clip(a[i], -0.999, 0.999)
        a = (a[:i] - k[i - 1] * a[i:0:-1]) / (1 - k[i - 1] ** 2)
    return k


def analyse(x):
    """Quantized reflection coefficients per frame, as int8 indexes (k_index)."""
    frames = len(x) // FRAME
    win_len = int(FRAME * 1.5)
    window = np.hamming(win_len)
    kq = np.zeros((frames, ORDER), dtype=int)
    for n in range(frames):
        c = n * FRAME + FRAME // 2
        seg = x[max(0, c - win_len // 2):][:win_len]
        seg = np.pad(seg, (0, win_len - len(seg))) * window
        r = np.correlate(seg, seg, "full")[win_len - 1:win_len + ORDER].copy()
        r[0] *= 1.0001
        r *= np.exp(-0.5 * (2 * np.pi * 60 * np.arange(ORDER + 1) / RATE) ** 2)
        if r[0] < 1e-9:
            continue
        k, _ = levinson(r)
        kq[n] = np.clip(k_index(k), -127, 127)
    return kq


K_TABLE = np.array(k_table())  # Q15
WEIGHTS = (3, 1, 1, 3)  # eighths toward the frame before (pieces 0-1) or after (2-3)


def piece_k(kq, idx):
    """A piece's coefficients, Q15, exactly as celp.h works them out."""
    n, s = divmod(idx, SUBS)
    other = n - 1 if s < 2 else n + 1
    other = min(max(other, 0), len(kq) - 1)
    a = K_TABLE[kq[n] + 128]
    b = K_TABLE[kq[other] + 128]
    return a + (((b - a) * WEIGHTS[s]) >> 3)


def gain_tables(top):
    ga = [round(i / (GA_LEVELS - 1) * GA_TOP * 16384) for i in range(GA_LEVELS)]  # Q14
    # Q15 pulse heights: the gain times a pulse's 1/sqrt(10)
    gc = [round(top * 10 ** (-i * GC_STEP_DB / 20) / math.sqrt(PULSES) * 32768) for i in range(GC_LEVELS)]
    return ga, gc


def encode(x, kq, places, signs, vectors, ga_table, gc_table):
    """Per piece: (lag, ga index, codebook index, sign, gc index). Uses the quantized gains, and
    the excitation as celp.h will hold it (Q15, rounded to 16 bits), so the pitch codebook the
    decoder copies from matches the one searched here."""
    pieces = len(kq) * SUBS
    hist = np.zeros(LAG_MAX)
    out = []
    sw_in = np.zeros(ORDER)
    sw_out = np.zeros(ORDER)
    wsyn = np.zeros(ORDER)
    gpow = GAMMA ** np.arange(ORDER + 1)
    lags = np.arange(LAG_MIN, LAG_MAX + 1)
    ga_values = np.array(ga_table) / 16384
    pulse_values = np.array(gc_table) / 32768 * math.sqrt(PULSES)  # back to the gain itself
    eye = np.eye(1, SUB, 0)[0]
    for idx in range(pieces):
        a = k_to_a(piece_k(kq, idx) / 32768)
        ag = a * gpow
        seg = x[idx * SUB:(idx + 1) * SUB]
        sw, _ = lfilter(a, ag, seg, zi=lfiltic(a, ag, sw_out, sw_in))
        sw_in = np.concatenate([seg[::-1], sw_in])[:ORDER]
        sw_out = np.concatenate([sw[::-1], sw_out])[:ORDER]
        zir, _ = lfilter([1.0], ag, np.zeros(SUB), zi=lfiltic([1.0], ag, wsyn))
        t = sw - zir
        h = lfilter([1.0], ag, eye)
        H = np.array([np.concatenate([np.zeros(i), h[:SUB - i]]) for i in range(SUB)]).T
        V = np.zeros((SUB, len(lags)))
        for j, L in enumerate(lags):
            past = hist[-L:]
            V[:, j] = np.resize(past, SUB) if L < SUB else past[:SUB]
        Y = H @ V
        num = t @ Y
        den = np.einsum("ij,ij->j", Y, Y) + 1e-12
        j = int(np.argmax(np.where(num > 0, num * num / den, 0)))
        gi = int(np.argmin(np.abs(ga_values - max(0.0, num[j] / den[j]))))
        t = t - ga_values[gi] * Y[:, j]
        Yc = H @ vectors.T
        num = t @ Yc
        den = np.einsum("ij,ij->j", Yc, Yc) + 1e-12
        ci = int(np.argmax(num * num / den))
        g = num[ci] / den[ci]
        mi = int(np.argmin(np.abs(np.log(np.maximum(abs(g), 1e-9)) - np.log(pulse_values))))
        sign = 1 if g >= 0 else -1
        e = excitation(np.round(hist * 32768).astype(np.int64), j + LAG_MIN, gi, ci, sign, mi, places, signs,
                       ga_table, gc_table) / 32768
        hist = np.concatenate([hist, e])[-LAG_MAX:]
        wy, _ = lfilter([1.0], ag, e, zi=lfiltic([1.0], ag, wsyn))
        wsyn = np.concatenate([wy[::-1], wsyn])[:ORDER]
        out.append((int(lags[j]), gi, ci, sign, mi))
        if idx % 2000 == 0:
            sys.stderr.write(f"  piece {idx} of {pieces}\n")
    return out


def excitation(hist, lag, gi, ci, sign, mi, places, signs, ga_table, gc_table):
    """A piece's excitation in celp.h's integers (Q15): the pitch codebook, rounded, plus the
    pulses, clamped to 16 bits. hist is the last LAG_MAX samples, as ints."""
    past = hist[-lag:]
    v = np.resize(past, SUB) if lag < SUB else past[:SUB]
    e = (ga_table[gi] * v + 8192) >> 14
    for p, s in zip(places[ci], signs[ci]):
        e[p] += gc_table[mi] * s * sign
    return np.clip(e, -32768, 32767)


def decode(kq, pieces, places, signs, ga_table, gc_table):
    """The float model of celp.h's plain decode: the excitation, and the speech."""
    hist = np.zeros(LAG_MAX)
    exc = np.zeros(len(pieces) * SUB)
    y = np.zeros(len(pieces) * SUB)
    past = np.zeros(ORDER)
    for idx, (lag, gi, ci, sign, mi) in enumerate(pieces):
        e = excitation(np.round(hist * 32768).astype(np.int64), lag, gi, ci, sign, mi, places, signs,
                       ga_table, gc_table) / 32768
        hist = np.concatenate([hist, e])[-LAG_MAX:]
        exc[idx * SUB:(idx + 1) * SUB] = e
        a = k_to_a(piece_k(kq, idx) / 32768)
        out, _ = lfilter([1.0], a, e, zi=lfiltic([1.0], a, past))
        past = np.concatenate([out[::-1], past])[:ORDER]
        y[idx * SUB:(idx + 1) * SUB] = out
    return exc, y


def vowel_k(formants, bandwidths=(80, 100, 140, 200)):
    poles = list(VOWEL_TILT)
    for f, bw in zip(formants, bandwidths):
        r = math.exp(-math.pi * bw / RATE)
        poles += [r * np.exp(2j * np.pi * f / RATE), r * np.exp(-2j * np.pi * f / RATE)]
    return a_to_k(np.real(np.poly(poles)))


def main():
    kit, layout = timeline()
    x, clip_from = with_clips(kit)
    x = x * PEAK
    x = np.pad(x, (0, -len(x) % FRAME))
    kq = analyse(x)
    places, signs, vectors = codebook()
    assert np.max(np.abs(x)) <= PEAK + 1e-9
    ga_table, gc_table = gain_tables(TOP)
    pieces = encode(x, kq, places, signs, vectors, ga_table, gc_table)
    exc, y = decode(kq, pieces, places, signs, ga_table, gc_table)
    seg = lambda s: np.sum(s.reshape(-1, SUB) ** 2, axis=1)  # noqa: E731
    snr = 10 * np.log10(np.sum(x ** 2) / max(np.sum((x - y) ** 2), 1e-12))
    sys.stderr.write("excitation peak %.2f, speech peak %.2f, SNR %.1fdB\n" % (np.max(np.abs(exc)), np.max(np.abs(y)), snr))
    assert np.max(np.abs(exc)) < 0.95, "the excitation would clip its 16 bits"
    if os.environ.get("CELP_REF"):
        y.astype("<f4").tofile(os.environ["CELP_REF"])

    # The average vowel, for exaggerating and neutralizing: loud voiced pieces' coefficients.
    energy = seg(x)
    voiced = np.array([ga_table[p[1]] / 16384 > 0.6 for p in pieces]) & (energy > np.percentile(energy, 60))
    mean_k = np.mean([piece_k(kq, i) for i in np.nonzero(voiced)[0]], axis=0)

    frames = len(kq)
    words = []
    for n in range(frames):
        subs = []
        for s in range(SUBS):
            lag, gi, ci, sign, mi = pieces[n * SUBS + s]
            subs.append((lag, gi << 4 | mi, ci | (0x8000 if sign < 0 else 0)))
        words.append((list(kq[n]), subs))
    # The kit and the clock's clips are timelines of their own; the clips start after the kit's
    # frames and a silent one, so nothing carries over.
    kit_frames = clip_from[0] // FRAME
    image, kit_id = kit_image(words[:kit_frames], layout)
    if os.environ.get("KIT_BIN"):
        open(os.environ["KIT_BIN"], "wb").write(image)
    clip_words = words[kit_frames:]
    names, starts, ends, lo, hi = layout
    lines = ["/* Generated by tools/celp_kit.py: the talking clock's words and the built-in kit as CELP",
             " * (celp.h, kit.h). */",
             "#include \"celp.h\"",
             "#include \"kit.h\"",
             "#define CELP_CLIP_FRAMES %d" % len(clip_words),
             "#define CELP_CLIPS %d /* time_voice.h's */" % len(clip_from),
             "static const uint32_t celp_clip_from[CELP_CLIPS] = {",
             "  " + ", ".join(str(v - kit_frames * FRAME) for v in clip_from) + ",",
             "};",
             "const int16_t celp_k_table[256] = {"]
    for i in range(0, 256, 16):
        lines.append("  " + ", ".join(str(v) for v in K_TABLE[i:i + 16]) + ",")
    lines += ["};",
              "const uint16_t celp_ga_table[16] = { %s };" % ", ".join(str(v) for v in ga_table),
              "const uint16_t celp_gc_table[16] = { %s };" % ", ".join(str(v) for v in gc_table),
              "const int16_t celp_vowel_k[CELP_VOWELS][CELP_ORDER] = {"]
    for name, f in VOWELS.items():
        lines.append("  { %s }, /* %s */" % (", ".join(str(int(round(v * 32767))) for v in vowel_k(f)), name))
    lines += ["};",
              "const int16_t celp_mean_k[CELP_ORDER] = { %s };" % ", ".join(str(int(round(v))) for v in mean_k),
              "const uint8_t celp_book[CELP_BOOK][CELP_PULSES] = { /* place, and 0x80 for a negative pulse */"]
    for i in range(BOOK_SIZE):
        lines.append("  { %s }," % ", ".join(str(int(p) | (0x80 if s < 0 else 0)) for p, s in zip(places[i], signs[i])))
    def frame_lines(ws):
        return ["  { { %s }, { %s } }," % (", ".join(str(v) for v in k), ", ".join("{ %d, %d, %d }" % s for s in subs))
                for k, subs in ws]
    lines += ["};", "static const celp_frame_t celp_clip_frames[CELP_CLIP_FRAMES] = {"]
    lines += frame_lines(clip_words)
    lines += ["};",
              "/* The kit futel plays without one in its flash area: %s */" % ", ".join(names),
              "static const struct {",
              "  kit_header_t h;",
              "  celp_frame_t f[%d];" % kit_frames,
              "} celp_default_kit = {",
              "  { KIT_MAGIC, %d, 0x%08xU, 0x%04xU, %d," % (len(image), struct.unpack("<I", image[8:12])[0], kit_id, kit_frames)]
    for arr in (starts, ends, lo, hi):
        lines.append("    { %s }," % ", ".join(str(v) for v in arr))
    lines.append("    { %s } }," % ", ".join('"%s"' % n.encode()[:KIT_NAME - 1].decode("utf-8", "ignore").replace('"', '\\"') for n in names))
    lines += ["  {"] + ["  " + l for l in frame_lines(words[:kit_frames])] + ["  }", "};"]
    sys.stdout.write("\n".join(lines) + "\n")
    sys.stderr.write("%d frames (%.1fs, %.1fs of it the kit), %d bytes\n"
                     % (frames, len(x) / RATE, len(kit) / RATE, frames * (ORDER + 4 * SUBS)))


if __name__ == "__main__":
    main()
