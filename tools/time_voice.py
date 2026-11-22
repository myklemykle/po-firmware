#!/usr/bin/env python3
"""Generate src/time_voice.h: the talking clock's recordings, from samples/time pieces/.

    tools/time_voice.py                    write the header
    tools/time_voice.py 12:05:30 out.wav   hear how futel would say a time, without the PO

Each clip is decoded with ffmpeg to 8kHz mono, trimmed of silence at both ends, brought to a
common loudness and stored as 4-bit IMA ADPCM, half the size of the 8-bit PCM the drum kit uses.

Numbers come in two inflections: neutral (rising, the files ending in _ and the "Neutral
Inflection" digits) and falling (the rest). tv_neutral[n] and tv_falling[n] give the clip for the
number n, or TV_NONE.

Needs ffmpeg on PATH. Deterministic for a given ffmpeg, so the header only changes when this or
a recording does.
"""
import array
import glob
import math
import os
import subprocess
import sys

RATE = 8000
HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "samples", "time pieces")
SAMPLES = os.path.join(HERE, "..", "samples")
OUT = os.path.join(HERE, "..", "src", "time_voice.h")

SILENCE = 0.02  # of full scale: below this counts as silence when trimming
MARGIN = 0.008  # seconds kept before the first and after the last sound above SILENCE
FADE = 0.004  # seconds of fade at each trimmed end, so cuts don't click
TARGET_RMS = 0.16  # of full scale, over the sounding part
PEAK_MAX = 0.97
GAP = 0.04  # seconds of silence between words: futel's TV_GAP_SAMPLES
BEEP = 0.5  # seconds, for the preview: futel's TALK_BEEP_SAMPLES
MARK_EVERY = 128  # samples between restart points, for the clips futel plays backwards

STEP_TABLE = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408,
    449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767,
]
INDEX_TABLE = [-1, -1, -1, -1, 2, 4, 6, 8]


def decode(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"],
                         check=True, capture_output=True).stdout
    a = array.array("h")
    a.frombytes(raw)
    if sys.byteorder != "little":
        a.byteswap()
    return [v / 32768 for v in a]


USED = set()


def find(pattern):
    hits = sorted(glob.glob(os.path.join(SRC, pattern)))
    assert len(hits) == 1, f"{pattern}: {len(hits)} matches in {SRC}"
    USED.add(os.path.basename(hits[0]))
    return hits[0]


def excerpt(name, start, end):
    """Part of a longer recording in samples/, from start to end seconds."""
    USED.add(name)
    x = decode(os.path.join(SAMPLES, name))
    return x[int(start * RATE):int(end * RATE)]


def trim(x, keep_end=False):
    loud = [i for i, v in enumerate(x) if abs(v) > SILENCE]
    m = int(MARGIN * RATE)
    start = max(0, loud[0] - m)
    end = len(x) if keep_end else min(len(x), loud[-1] + m)
    x = x[start:end]
    f = int(FADE * RATE)
    for i in range(min(f, len(x))):
        x[i] *= i / f
        if not keep_end:
            x[-1 - i] *= i / f
    return x


def normalize(x):
    sounding = [v for v in x if abs(v) > SILENCE] or x
    rms = math.sqrt(sum(v * v for v in sounding) / len(sounding))
    peak = max(abs(v) for v in x)
    gain = min(TARGET_RMS / rms, PEAK_MAX / peak)
    return [v * gain for v in x]


def adpcm(x, marks=None):
    """IMA ADPCM, two samples a byte, low nibble first. Starts from 0 at index 0. Appends the
    decoder's state before every MARK_EVERY'th sample to marks, if given."""
    pred, index, out, nib = 0, 0, bytearray(), []
    for i, v in enumerate(x):
        if marks is not None and i % MARK_EVERY == 0:
            marks.append((pred, index))
        s = max(-32768, min(32767, int(round(v * 32767))))
        step = STEP_TABLE[index]
        diff = s - pred
        code = 0
        if diff < 0:
            code = 8
            diff = -diff
        delta = step >> 3
        if diff >= step:
            code |= 4
            diff -= step
            delta += step
        step >>= 1
        if diff >= step:
            code |= 2
            diff -= step
            delta += step
        step >>= 1
        if diff >= step:
            code |= 1
            delta += step
        pred = pred - delta if code & 8 else pred + delta
        pred = max(-32768, min(32767, pred))
        index = max(0, min(88, index + INDEX_TABLE[code & 7]))
        nib.append(code)
    if len(nib) % 2:
        nib.append(0)
    for i in range(0, len(nib), 2):
        out.append(nib[i] | nib[i + 1] << 4)
    return bytes(out)


def adpcm_decode(data, n):
    """What futel does, to check the encoder and to preview with."""
    pred, index, out = 0, 0, []
    for k in range(n):
        code = data[k >> 1] >> 4 if k & 1 else data[k >> 1] & 15
        step = STEP_TABLE[index]
        delta = step >> 3
        if code & 4:
            delta += step
        if code & 2:
            delta += step >> 1
        if code & 1:
            delta += step >> 2
        pred = max(-32768, min(32767, pred - delta if code & 8 else pred + delta))
        index = max(0, min(88, index + INDEX_TABLE[code & 7]))
        out.append(pred)
    return out


def sequence(names, neutral, falling, hours, minutes, seconds):
    """The words for a time, as (clip, seconds of silence after), at the shortest: futel's
    talk_build. futel then stretches the gaps, and past a point slows the words, to land the beep
    on its ten-second mark. The beep is three DTMF keys at once, which futel makes itself."""
    n = lambda v: names[neutral[v]]
    f = lambda v: names[falling[v]]
    words = ["INTRO", n(hours % 12 or 12)]
    if minutes == 0:
        words += ["OCLOCK"]
    elif minutes < 10:
        words += ["N0", f(minutes)]  # "oh"
    elif minutes < 20 or minutes % 10 == 0:
        words += [f(minutes)]
    else:
        words += [n(minutes - minutes % 10), f(minutes % 10)]
    out = [(w, GAP) for w in words]
    if seconds == 0:
        out += [("EXACTLY", GAP)]
    else:
        out += [("AND", "half"), (n(seconds), GAP), ("SECONDS", GAP)]
    return out


def main():
    clips = []  # (name, samples)

    def add(name, x):
        clips.append((name, normalize(x)))
        return len(clips) - 1

    add("INTRO", trim(decode(find("atthetonethetimewillbe.wav"))))
    add("AND", trim(decode(find("and.wav"))))
    add("SECONDS", trim(decode(find("seconds.wav"))))
    add("OCLOCK", trim(decode(find("o'clock.wav"))))
    exactly = add("EXACTLY", trim(decode(find("exactly.wav"))))

    neutral, falling = {}, {}
    for d in range(10):
        neutral[d] = add(f"N{d}", trim(decode(find(f"{d} Neutral Inflection*"))))
        if d:  # no number ends in a falling "oh"
            falling[d] = add(f"F{d}", trim(decode(find(f"{d} Falling Inflection*"))))
    for n in (10, 11, 12, 20, 30, 40, 50):
        neutral[n] = add(f"N{n}", trim(decode(find(f"{n}_.mp3"))))
    for n in list(range(10, 20)) + [20, 30, 40, 50]:
        falling[n] = add(f"F{n}", trim(decode(find(f"{n}.mp3"))))

    # futel's effects 1 and 2 on B: the clip each key says instead of its sample. 1: the key's
    # number, odd ones rising where there's a rising recording.
    phrases = [
        add("DIAL1", trim(decode(find("dial 1.wav")))),
        add("HANGUP", trim(excerpt("please hang up and try again.wav", 0.27, 0.62))),
        add("TRYAGAIN", trim(excerpt("please hang up and try again.wav", 0.78, 1.60))),
        add("PARTY", trim(decode(find("partytime.wav")))),
    ]
    fx = [[neutral.get(n) if n % 2 and n in neutral else falling[n] for n in range(1, 17)],
          [falling[n] for n in (17, 18, 19, 20, 30, 40, 50)] + [exactly]
          + phrases]
    fx[1] += [None] * (16 - len(fx[1]))

    data, lines = bytearray(), []
    offsets, marks, first_mark = [], [], []
    backwards = {c for row in fx for c in row if c is not None}  # futel's effects 3 and 4
    for i, (name, x) in enumerate(clips):
        offsets.append((len(data), len(x)))
        first_mark.append(len(marks) if i in backwards else None)
        data += adpcm(x, marks if i in backwards else None)
    check = adpcm_decode(data[offsets[-1][0]:], offsets[-1][1]) if first_mark[-1] is not None else []
    for k in range(1, len(check) // MARK_EVERY):  # each mark restarts decoding where it says
        assert marks[first_mark[-1] + k][0] == check[k * MARK_EVERY - 1]

    if len(sys.argv) == 3 and sys.argv[1].count(":") == 2:  # preview: HH:MM:SS out.wav
        import wave
        h, m, sec = (int(v) for v in sys.argv[1].split(":"))
        names = [name for name, _ in clips]
        pcm = []
        for word, gap in sequence(names, neutral, falling, h, m, sec):
            i = names.index(word)
            o, count = offsets[i]
            if gap == "half":  # half the word's own length, as before the seconds
                gap = count / 2 / RATE
            pcm += adpcm_decode(data[o:], count) + [0] * int(gap * RATE)
        import random
        low, high = (697, 770, 852, 941), (1209, 1336, 1477, 1633)
        keys = [random.randrange(16) for _ in range(3)]
        for i in range(int(BEEP * RATE)):
            t = i / RATE
            v = sum(math.sin(2 * math.pi * low[k // 4] * t) + math.sin(2 * math.pi * high[k % 4] * t) for k in keys)
            pcm.append(int(v * 32767 / 6))
        with wave.open(sys.argv[2], "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(array.array("h", pcm).tobytes())
        print(f"{sys.argv[2]}: {len(pcm) / RATE:.2f}s")
        return

    lines += [
        "// Generated by tools/time_voice.py from samples/time pieces/: the talking clock's",
        "// recordings, 8kHz IMA ADPCM, two samples a byte, low nibble first, each from 0 at index 0.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define TV_RATE {RATE}",
        "#define TV_NONE 0xFF",
        f"#define TV_GAP_SAMPLES {int(GAP * RATE)} /* between words */",
        f"#define TV_CLIPS {len(clips)}",
        f"#define TV_MARK_EVERY {MARK_EVERY} /* samples between restart points */",
        "#define TV_NO_MARKS 0xFFFF",
        "enum {",
    ]
    lines += [f"\tTV_{name} = {i}," for i, (name, _) in enumerate(clips)]
    lines += ["};", "", "/* Each clip's offset in tv_data, in bytes, its length, in samples, and its first restart",
              " * point in tv_mark_*, or TV_NO_MARKS. Restart point k is the decoder's predictor and index",
              " * before sample k * TV_MARK_EVERY. */",
              "static const struct { uint32_t offset; uint16_t samples, marks; } tv_clip[TV_CLIPS] = {"]
    lines += [f"\t{{ {o}, {n}, {'TV_NO_MARKS' if m is None else m} }}, /* {name}: {n / RATE:.3f}s */"
              for (o, n), (name, _), m in zip(offsets, clips, first_mark)]
    lines += ["};", "", f"static const int16_t tv_mark_predictor[{len(marks)}] = {{"]
    for i in range(0, len(marks), 12):
        lines.append("\t" + " ".join(f"{p}," for p, _ in marks[i:i + 12]))
    lines += ["};", f"static const uint8_t tv_mark_index[{len(marks)}] = {{"]
    for i in range(0, len(marks), 24):
        lines.append("\t" + " ".join(f"{x}," for _, x in marks[i:i + 24]))
    lines += ["};", ""]
    for label, table in (("neutral", neutral), ("falling", falling)):
        row = [str(table.get(n, "TV_NONE")) for n in range(51)]
        lines.append(f"static const uint8_t tv_{label}[51] = {{")
        for i in range(0, 51, 10):
            lines.append("\t" + " ".join(f"{v}," for v in row[i:i + 10]))
        lines += ["};", ""]
    lines.append("/* What each key says under futel's effects 1 and 2, or TV_NONE. */")
    lines.append("static const uint8_t tv_fx[2][16] = {")
    for row in fx:
        lines.append("\t{ " + " ".join(f"{'TV_NONE' if v is None else v}," for v in row) + " },")
    lines += ["};", ""]
    lines.append("static const int16_t tv_step[89] = {")
    for i in range(0, 89, 12):
        lines.append("\t" + " ".join(f"{v}," for v in STEP_TABLE[i:i + 12]))
    lines += ["};", f"static const int8_t tv_index[8] = {{ {', '.join(map(str, INDEX_TABLE))} }};", ""]
    lines.append(f"static const uint8_t tv_data[{len(data)}] = {{")
    for i in range(0, len(data), 16):
        lines.append("\t" + " ".join(f"0x{b:02x}," for b in data[i:i + 16]))
    lines += ["};", ""]
    open(OUT, "w").write("\n".join(lines))
    total = sum(n for _, n in offsets)
    print(f"{len(clips)} clips, {total / RATE:.2f}s, {len(data)} bytes, {len(marks)} restart points")
    unused = sorted(f for f in os.listdir(SRC) if f not in USED and not f.startswith("."))
    if unused:
        print("unused: " + "\n        ".join(unused))


if __name__ == "__main__":
    main()
