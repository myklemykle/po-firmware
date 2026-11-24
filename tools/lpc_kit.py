#!/usr/bin/env python3
"""Generate src/lpc_kit.h: futel's B kit and the talking clock's clips as LPC frames (see src/lpc.h
for the format and decoder).

    python3 tools/lpc_kit.py > src/lpc_kit.h      (needs numpy, scipy, and ffmpeg for the clips)

The timeline starts with the same 8kHz kit as drum_kit.py builds from the same recordings, so
drum_kit.h's starts, ends, groups and trims all still apply: only its samples are replaced. After it
come time_voice.py's clips, each from the start of a frame and with a silent frame after, and
lpc_clip_from[] says where each begins; time_voice.h has their lengths. Every 20ms frame holds ten
reflection coefficients, a loudness, a pitch (0 for a hiss) and a voicing (how much is buzz rather
than breath), found by the autocorrelation method on pre-emphasized audio, with a clipped-
autocorrelation pitch tracker and the signal's periodicity at the pitch found. Levels are set so the
decoder's loudest moment comes near full scale, by running a model of it here.
"""
import math
import os
import sys
import zlib

import numpy as np
from scipy.signal import butter, lfilter

sys.path.insert(0, os.path.dirname(__file__))
import drum_kit  # noqa: E402
import time_voice  # noqa: E402

RATE = 8000
FRAME = 160
ORDER = 10
PRE = 0.9375
GAIN_STEP_DB = 0.375  # 255 steps: 95dB
PEAK = 0.85           # of full scale, for the loudest decoded moment (the upsampler lifts it a little)
PITCH_MIN, PITCH_MAX = 60, 400  # Hz
VOICING_FLOOR, VOICING_FULL = 0.25, 0.8  # periodicity at which a voiced frame is all breath, all buzz
# For listening tests only: LPC_NO_MIX=1 for voiced frames all buzz.
NO_MIX = os.environ.get("LPC_NO_MIX") == "1"


def timeline():
    """drum_kit.py's recordings, end to end at 8kHz, as floats: normalized and faded the same way."""
    out, length = [], 0
    for path, first, out_rate, cuts, *keep in drum_kit.RECORDINGS:
        assert out_rate == RATE, "LPC needs every recording at 8kHz"
        x, rate = drum_kit.load_wav(os.path.join(drum_kit.SAMPLES, path))
        begin, end = keep[0] if keep else (0, len(x))
        x = x[begin:end]
        x = np.array(drum_kit.resample(x, rate, RATE) if rate != RATE else x)
        fade = int(0.003 * RATE)
        x = x / (np.max(np.abs(x)) or 1.0) * np.minimum(1.0, (len(x) - np.arange(len(x))) / fade)
        out.append(x)
        length += len(x)
    covered = sum(len(r[3]) + 1 for r in drum_kit.RECORDINGS)
    assert covered == len(drum_kit.SOUNDS), "LPC needs every key to be a recording"
    return np.concatenate(out)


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


def pitch_track(x, frames):
    b, a = butter(4, 900 / (RATE / 2))
    lp = lfilter(b, a, x)
    win = int(0.04 * RATE)
    lags = np.arange(RATE // PITCH_MAX, RATE // PITCH_MIN)
    out = []
    for n in range(frames):
        c = n * FRAME + FRAME // 2
        seg = lp[max(0, c - win // 2):c + win // 2]
        if len(seg) < win or np.sqrt(np.mean(seg ** 2)) < 0.01:
            out.append(0)
            continue
        clip = 0.6 * np.max(np.abs(seg))
        s = np.where(seg > clip, seg - clip, np.where(seg < -clip, seg + clip, 0))
        r = np.correlate(s, s, "full")[len(s) - 1:]
        if r[0] <= 0:
            out.append(0)
            continue
        rl = r[lags] / r[0]
        best = np.argmax(rl)
        out.append(int(lags[best]) if rl[best] > 0.3 else 0)
    p = np.array(out)
    smooth = p.copy()  # median of three, so a lone wrong frame doesn't warble
    for i in range(1, len(p) - 1):
        trio = p[i - 1:i + 2]
        if np.all(trio):
            smooth[i] = int(np.median(trio))
    return smooth


def voicing(x, periods):
    """How much of each voiced frame is buzz: the periodicity of the plain signal at the pitch found,
    from all breath at VOICING_FLOOR to all buzz at VOICING_FULL, as the square root of the share of
    power (so the decoder can scale levels by it), 0-255."""
    win = int(0.04 * RATE)
    out = np.zeros(len(periods), dtype=int)
    for n, p in enumerate(periods):
        if not p:
            continue
        if NO_MIX:
            out[n] = 255
            continue
        c = n * FRAME + FRAME // 2
        seg = x[max(0, c - win // 2):c + win // 2]
        a, b = seg[:-p], seg[p:]
        r = np.dot(a, b) / (math.sqrt(np.dot(a, a) * np.dot(b, b)) or 1)
        share = min(1.0, max(0.1, (r - VOICING_FLOOR) / (VOICING_FULL - VOICING_FLOOR)))
        out[n] = round(math.sqrt(share) * 255)
    return out


def analyse(x):
    frames = (len(x) + FRAME - 1) // FRAME
    pre = lfilter([1, -PRE], [1], x)
    win_len = int(FRAME * 1.5)
    window = np.hamming(win_len)
    periods = pitch_track(x, frames)
    ks, gains = np.zeros((frames, ORDER)), np.zeros(frames)
    for n in range(frames):
        c = n * FRAME + FRAME // 2
        seg = pre[max(0, c - win_len // 2):][:win_len]
        seg = np.pad(seg, (0, win_len - len(seg))) * window
        r = np.correlate(seg, seg, "full")[win_len - 1:win_len + ORDER]
        r[0] *= 1.0001
        r *= np.exp(-0.5 * (2 * np.pi * 60 * np.arange(ORDER + 1) / RATE) ** 2)  # lag window
        if r[0] < 1e-9:
            continue
        ks[n], err = levinson(r)
        gains[n] = math.sqrt(max(err, 0) / np.sum(window ** 2))
    return ks, gains, periods, voicing(x, periods)


def k_index(k):
    return np.round(np.arcsin(np.clip(k, -0.999, 0.999)) / (np.pi / 2) * 127).astype(int)


def k_table():
    return [round(math.sin(max(-127, min(127, i - 128)) / 127 * math.pi / 2) * 32767) for i in range(256)]


def decode_model(kq, gains, periods, voiced, length):
    """lpc.h's decoder in floating point, at 8kHz, for the levels: returns the output."""
    kt = np.array(k_table()) / 32768
    frames = len(gains)
    out = np.zeros(length)
    b = np.zeros(ORDER + 1)
    emph, phase, rng = 0.0, 1e9, np.random.default_rng(1)
    for t in range(length):
        q = max(0, t - FRAME // 2) // (FRAME // 4)
        n, w = min(q // 4, frames - 1), (q % 4) / 4
        m = min(n + 1, frames - 1)
        k = kt[kq[n] + 128] * (1 - w) + kt[kq[m] + 128] * w
        g = gains[n] * (1 - w) + gains[m] * w
        if periods[n] and periods[m]:
            p = periods[n] * (1 - w) + periods[m] * w
        else:
            p = periods[n] or periods[m]
        v = (voiced[n] * (1 - w) + voiced[m] * w) / 255
        e = 0.0
        if p:
            phase += 1
            if phase >= p:
                phase = 0 if phase >= 2 * p else phase - p
                e = g * math.sqrt(int(p)) * v
        e += g * math.sqrt(3) * (math.sqrt(max(0.0, 1 - v * v)) if p else 1) * rng.uniform(-1, 1)
        f = e
        for j in range(ORDER - 1, -1, -1):
            f -= k[j] * b[j]
            b[j + 1] = b[j] + k[j] * f
        b[0] = f
        emph = f + PRE * emph
        out[t] = emph
    return out


def main():
    kit = timeline()
    x, clip_from = with_clips(kit)
    ks, gains, periods, voiced = analyse(x)
    kq = np.clip(k_index(ks), -127, 127)
    # Levels: decode with the true gains, then scale them all so the loudest moment is PEAK.
    y = decode_model(kq, gains, periods, voiced, len(x))
    gains *= PEAK / max(np.max(np.abs(y)), 1e-9)
    top = max(np.max(gains), 1e-9)
    gq = np.where(gains < top * 10 ** (-254 * GAIN_STEP_DB / 20), 0,
                  np.clip(np.round(255 + 20 * np.log10(np.maximum(gains, 1e-12) / top) / GAIN_STEP_DB), 1, 255)).astype(int)
    gain_table = [0] + [round(4096 * top * 10 ** ((q - 255) * GAIN_STEP_DB / 20)) for q in range(1, 256)]
    assert max(gain_table) * math.sqrt(RATE // PITCH_MIN) < 32767, "pulses would clip"
    periods = np.clip(periods, 0, 255).astype(int)

    frames = len(gq)
    data = []
    for n in range(frames):
        data.append(list(kq[n]) + [int(gq[n]), int(periods[n]), int(voiced[n])])
    kit_id = zlib.crc32(bytes((v & 0xff) for row in data for v in row))
    lines = ["/* Generated by tools/lpc_kit.py: drum_kit.h's timeline as LPC frames (lpc.h). */",
             "#include \"lpc.h\"",
             "#define LPC_FRAMES %d" % frames,
             "#define LPC_KIT_ID 0x%04xU" % ((kit_id ^ (kit_id >> 16)) & 0xffff or 1),
             "#define LPC_CLIPS %d /* time_voice.h's, after the kit */" % len(clip_from),
             "static const uint32_t lpc_clip_from[LPC_CLIPS] = {",
             "  " + ", ".join(str(v) for v in clip_from) + ",",
             "};",
             "const int16_t lpc_k_table[256] = {"]
    kt = k_table()
    for i in range(0, 256, 16):
        lines.append("  " + ", ".join(str(v) for v in kt[i:i + 16]) + ",")
    lines += ["};", "const uint16_t lpc_gain_table[256] = {"]
    for i in range(0, 256, 16):
        lines.append("  " + ", ".join(str(v) for v in gain_table[i:i + 16]) + ",")
    lines += ["};", "static const lpc_frame_t lpc_frames[LPC_FRAMES] = {"]
    for row in data:
        lines.append("  { { %s }, %d, %d, %d }," % (", ".join(str(v) for v in row[:ORDER]), *row[ORDER:]))
    lines.append("};")
    sys.stdout.write("\n".join(lines) + "\n")
    voiced_share = np.count_nonzero(periods) / frames
    sys.stderr.write("%d frames (%.1fs, %.1fs of it the kit), %d bytes, %.0f%% voiced\n"
                     % (frames, len(x) / RATE, len(kit) / RATE, frames * (ORDER + 3), voiced_share * 100))


if __name__ == "__main__":
    main()
