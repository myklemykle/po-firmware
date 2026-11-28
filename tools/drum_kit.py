#!/usr/bin/env python3
"""Generate src/drum_kit.h: futel's sample player kit.

Keys 1-4 are zones of "welcome to futel", 5-12 of "if you'd like to make a call" and 13-16 of
"you are too late", each recording stored once. The synthesized drums below fill any key no
recording covers. 8-bit signed PCM, each recording at its own rate: 8kHz for telephone sounds,
or half the audio rate (23437.5 Hz) for hi-fi ones. Each is normalized and faded out at the end; playback fades in and out wherever a sound is trimmed to start or stop. Deterministic, so the header only changes when this or the recording does.
"""
import math
import os
import random
import struct
import sys
import wave
import zlib

RATE = 46875 / 2  # the hi-fi rate, and the synthesized drums'
PHONE = 8000  # telephone quality
OUTPUT_RATE = 46875
rng = random.Random(24)


def n(seconds):
    return int(seconds * RATE)


def env(i, decay):
    return math.exp(-i / (decay * RATE))


def sweep(f0, f1, glide, length, decay):
    out, phase = [], 0.0
    for i in range(n(length)):
        f = f1 + (f0 - f1) * math.exp(-i / (glide * RATE))
        phase += 2 * math.pi * f / RATE
        out.append(math.sin(phase) * env(i, decay))
    return out


def noise(length):
    return [rng.uniform(-1, 1) for _ in range(n(length))]


def highpass(x, cutoff):
    a = 1 / (1 + 2 * math.pi * cutoff / RATE)
    out, y, prev = [], 0.0, 0.0
    for v in x:
        y = a * (y + v - prev)
        prev = v
        out.append(y)
    return out


def bandpass(x, centre, q):
    """State variable filter, band output."""
    f = 2 * math.sin(math.pi * centre / RATE)
    low = band = 0.0
    out = []
    for v in x:
        low += f * band
        high = v - low - band / q
        band += f * high
        out.append(band)
    return out


def shape(x, decay, attack=0.0):
    out = []
    for i, v in enumerate(x):
        a = min(1.0, i / (attack * RATE)) if attack else 1.0
        out.append(v * a * env(i, decay))
    return out


def mix(*parts):
    length = max(len(p) for p in parts)
    return [sum(p[i] * w for p, w in zip(parts, [1] * len(parts)) if i < len(p)) for i in range(length)]


def metal(length, base):
    """Six detuned squares, the 808 way to a cymbal."""
    ratios = [1.0, 1.4471, 1.6170, 1.9265, 2.5028, 2.6637]
    phases = [0.0] * 6
    out = []
    for _ in range(n(length)):
        s = 0.0
        for k, r in enumerate(ratios):
            phases[k] = (phases[k] + base * r / RATE) % 1.0
            s += 1.0 if phases[k] < 0.5 else -1.0
        out.append(s / 6)
    return out


def scaled(x, w):
    return [v * w for v in x]


def kick():
    body = sweep(160, 45, 0.04, 0.30, 0.12)
    click = shape(highpass(noise(0.01), 2000), 0.002)
    return mix(body, scaled(click, 0.5))


def kick2():
    return [math.tanh(2.5 * v) for v in sweep(220, 55, 0.025, 0.22, 0.07)]


def snare():
    tone = mix(sweep(190, 180, 0.05, 0.12, 0.05), scaled(sweep(330, 320, 0.05, 0.12, 0.04), 0.6))
    rattle = shape(highpass(noise(0.20), 1500), 0.06)
    return mix(scaled(tone, 0.7), rattle)


def snare2():
    tone = sweep(260, 240, 0.05, 0.08, 0.03)
    rattle = shape(highpass(noise(0.14), 3000), 0.035)
    return mix(scaled(tone, 0.5), rattle)


def clap():
    burst = bandpass(noise(0.25), 1200, 2.0)
    out = []
    for i, v in enumerate(burst):
        t = i / RATE
        if t < 0.03:
            a = math.exp(-((t % 0.01) / 0.003))
        else:
            a = math.exp(-(t - 0.03) / 0.06)
        out.append(v * a)
    return out


def rim():
    return mix(sweep(1700, 1700, 1, 0.05, 0.008), scaled(sweep(820, 820, 1, 0.05, 0.012), 0.6))


def hat(length, decay):
    return shape(highpass(mix(scaled(metal(length, 420), 0.7), scaled(noise(length), 0.5)), 6000), decay)


def tom(f):
    body = sweep(f * 1.35, f, 0.05, 0.22, 0.09)
    skin = shape(bandpass(noise(0.05), f * 4, 1.5), 0.01)
    return mix(body, scaled(skin, 0.4))


def cowbell():
    squares = mix(*(scaled(sweep_square(f, 0.20), 0.5) for f in (540, 800)))
    return shape(bandpass(squares, 800, 3.0), 0.07)


def sweep_square(f, length):
    return [1.0 if (i * f / RATE) % 1.0 < 0.5 else -1.0 for i in range(n(length))]


def clave():
    return sweep(2500, 2500, 1, 0.05, 0.012)


def shaker():
    return shape(highpass(noise(0.10), 5000), 0.03, attack=0.02)


def crash():
    return shape(highpass(mix(scaled(metal(0.45, 300), 0.6), noise(0.45)), 4000), 0.18)


def zap():
    return sweep(2400, 90, 0.03, 0.14, 0.06)


# Laid out like the DTMF keypad's rows: kicks and snares, hands and rims, hats, toms and bits.
SOUNDS = [
    ("kick", kick), ("kick 2", kick2), ("snare", snare), ("snare 2", snare2),
    ("clap", clap), ("rim", rim), ("closed hat", lambda: hat(0.06, 0.015)), ("open hat", lambda: hat(0.30, 0.10)),
    ("low tom", lambda: tom(95)), ("mid tom", lambda: tom(135)), ("high tom", lambda: tom(185)), ("cowbell", cowbell),
    ("clave", clave), ("shaker", shaker), ("crash", crash), ("zap", zap),
]


def load_wav(path):
    """Mono or first channel, 16-bit, as floats."""
    with wave.open(path) as w:
        assert w.getsampwidth() == 2, "16-bit WAVs only"
        frames = w.readframes(w.getnframes())
        channels, rate = w.getnchannels(), w.getframerate()
    x = struct.unpack("<%dh" % (len(frames) // 2), frames)[::channels]
    return [v / 32768 for v in x], rate


def resample(x, rate, out_rate):
    """Windowed sinc, low-passed below the lower of the two Nyquists."""
    ratio = out_rate / rate
    cutoff = 0.45 * min(1.0, ratio)  # in cycles per source sample
    taps = 16
    out = []
    for j in range(int(len(x) * ratio)):
        t = j / ratio
        centre = int(t)
        acc = 0.0
        for k in range(centre - taps + 1, centre + taps + 1):
            if 0 <= k < len(x):
                d = t - k
                sinc = 2 * cutoff if d == 0 else math.sin(2 * math.pi * cutoff * d) / (math.pi * d)
                window = 0.5 + 0.5 * math.cos(math.pi * d / taps) if abs(d) < taps else 0.0
                acc += x[k] * sinc * window
        out.append(acc)
    return out


# Recordings cut into zones on consecutive keys, at their quietest zero crossings between words
# (in source samples). The zones are windows onto one continuous copy, so trimming can reach into
# the neighbours. The call recording is the whole sentence; "please hang up and try again.wav" is
# the same audio as its second half, so it isn't stored twice.
SAMPLES = os.path.join(os.path.dirname(__file__), "..", "samples")
RECORDINGS = [
    # file, first key (from 0), rate to store at, cuts: one fewer than its zones, and optionally
    # the part to keep
    ("welcome to futel.wav", 0, PHONE, []),
    # if you'd like to make a call / please hang up and try again
    ("if youd like to make a call.wav", 1, PHONE, [77649]),
    # without the lead-in silence or the click at the end
    ("you are too late.wav", 3, PHONE, [], (9956, 43371)),
    ("we're sorry.wav", 4, PHONE, []),
    ("your call did not go through.wav", 5, PHONE, []),
    ("will you please hang up.wav", 6, PHONE, []),
    ("what is my number.wav", 7, PHONE, []),
    ("this is a recording.wav", 8, PHONE, []),
    ("please make a note of it.wav", 9, PHONE, []),
    ("I read you.wav", 10, PHONE, []),
    ("In New York City.wav", 11, PHONE, []),
    ("this mission is too important.wav", 12, PHONE, []),
    ("bass.wav", 13, PHONE, []),
    ("groovy_17.wav", 14, PHONE, [], (2100, 25137)),  # without the lead-in silence
    ("groovy_18.wav", 15, PHONE, []),
]


def finish(x, rate=RATE):
    peak = max(abs(v) for v in x) or 1.0
    fade = int(0.003 * rate)
    out = []
    for i, v in enumerate(x):
        a = min(1.0, (len(x) - i) / fade)
        out.append(max(-127, min(127, round(v / peak * a * 127))))
    return out


def main():
    data = []

    names = [None] * len(SOUNDS)
    starts, ends, group_lo, group_hi = ([0] * len(SOUNDS) for _ in range(4))
    rates = [RATE] * len(SOUNDS)
    for path, first, out_rate, cuts, *keep in RECORDINGS:
        x, rate = load_wav(os.path.join(SAMPLES, path))
        begin, end = keep[0] if keep else (0, len(x))
        x = x[begin:end]
        lo = len(data)
        data.extend(finish(resample(x, rate, out_rate) if rate != out_rate else x, out_rate))
        edges = [lo] + [lo + round((c - begin) * out_rate / rate) for c in cuts] + [len(data)]
        for z in range(len(cuts) + 1):
            k = first + z
            starts[k], ends[k], group_lo[k], group_hi[k] = edges[z], edges[z + 1], lo, len(data)
            rates[k] = out_rate
            names[k] = "%s %d" % (os.path.splitext(path)[0], z + 1)

    for k, (name, make) in enumerate(SOUNDS):
        if names[k] is not None:
            continue
        lo = len(data)
        data.extend(finish(make()))
        starts[k], ends[k], group_lo[k], group_hi[k] = lo, len(data), lo, len(data)
        names[k] = name

    def array(kind, name, values, per_line=16):
        out = ["static const %s %s[KIT_SOUNDS] = {" % (kind, name)]
        for i in range(0, len(values), per_line):
            out.append("  " + ", ".join(str(v) for v in values[i:i + per_line]) + ",")
        return out + ["};"]

    # Saved trims belong to this exact kit: a different one gets a different id.
    kit_id = zlib.crc32(struct.pack("<%db" % len(data), *data)
                        + struct.pack("<%dI" % (5 * len(names)), *(starts + ends + group_lo + group_hi
                                                                     + [int(r * 2) for r in rates])))
    lines = ["/* Generated by tools/drum_kit.py, 8-bit. Each sound plays kit_start to kit_end by default,",
             " * and can be trimmed anywhere within its group: a recording's zones share one copy of it.",
             " * kit_rate is each sound's sample rate in Hz; kit_step is that in source samples per",
             " * output sample, Q16. */",
             "#define KIT_SOUNDS %d" % len(names),
             "#define KIT_ID 0x%04xU /* changes whenever the kit does */" % ((kit_id ^ (kit_id >> 16)) & 0xffff or 1),
             "/* " + ", ".join(names) + " */"]
    lines += array("uint16_t", "kit_rate", [int(r) for r in rates])
    lines += array("uint32_t", "kit_step", [round(r * 65536 / OUTPUT_RATE) for r in rates])
    lines += array("uint32_t", "kit_start", starts)
    lines += array("uint32_t", "kit_end", ends)
    lines += array("uint32_t", "kit_group_lo", group_lo)
    lines += array("uint32_t", "kit_group_hi", group_hi)
    lines.append("static const int8_t kit_data[%d] = {" % len(data))
    for i in range(0, len(data), 20):
        lines.append("  " + ", ".join(str(v) for v in data[i:i + 20]) + ",")
    lines.append("};")
    sys.stdout.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
