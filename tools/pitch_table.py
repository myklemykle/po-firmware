#!/usr/bin/env python3
"""Generate src/pitch_table.h: Q16 ratios of 2^(d/127) for d = -127..127, one octave each way."""
import sys

values = [round(65536 * 2 ** (d / 127)) for d in range(-127, 128)]
out = ["/* Generated: pitch ratios in Q16 for deviations -127 to +127, one octave at each extreme.",
       " * Index with deviation + 127. */",
       "static const uint32_t pitch_ratio[255] = {"]
for i in range(0, len(values), 10):
    out.append("  " + ", ".join(str(v) for v in values[i:i + 10]) + ",")
out.append("};")
sys.stdout.write("\n".join(out) + "\n")
