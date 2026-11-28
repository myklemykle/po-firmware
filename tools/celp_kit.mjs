#!/usr/bin/env node
/* Generate src/celp_kit.h: futel's built-in B kit and the talking clock's words as CELP, with the
 * codec's tables, all from tools/celp_encoder.mjs (which the dashboard runs too).
 *
 *   node tools/celp_kit.mjs                 write src/celp_kit.h (needs python3 and ffmpeg, for
 *                                           tools/time_voice.py's clips)
 *   node tools/celp_kit.mjs --bin kit.bin   also write the kit as src/kit.h's image, for the PO's
 *                                           kit area (the PI's poflash, at KIT_AREA)
 *   node tools/celp_kit.mjs --ref out.f32   also write the float decode of the kit and then the
 *                                           clips, for tools/celp_render.c's check of celp.h
 *
 * The kit is samples/kit.json's recordings, each encoded on its own as the dashboard does
 * (celp_encoder.mjs's encodeRecording and assembleKit). The clock's words are time_voice.py's clips,
 * on a timeline of their own, and celp_clip_from[] says where on it each clip begins (on a frame,
 * with a silent frame before the next); time_voice.h has their lengths.
 */
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import * as celp from "./celp_encoder.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.join(HERE, "..");
const SAMPLES = path.join(ROOT, "samples");
const OUT = path.join(ROOT, "src", "celp_kit.h");
const { FRAME, ORDER, SUBS, FRAME_BYTES } = celp;

const args = process.argv.slice(2);
const option = (name) => {
  const i = args.indexOf(name);
  return i >= 0 ? args[i + 1] : null;
};

/* A WAV's first channel, 16-bit, as floats; and its rate. */
function loadWav(file) {
  const b = fs.readFileSync(file);
  if (b.toString("latin1", 0, 4) !== "RIFF" || b.toString("latin1", 8, 12) !== "WAVE") throw new Error(`${file}: not a WAV`);
  let fmt = null;
  for (let at = 12; at + 8 <= b.length; ) {
    const id = b.toString("latin1", at, at + 4), size = b.readUInt32LE(at + 4), body = at + 8;
    if (id === "fmt ") {
      fmt = { channels: b.readUInt16LE(body + 2), rate: b.readUInt32LE(body + 4), bits: b.readUInt16LE(body + 14) };
    } else if (id === "data") {
      if (!fmt || fmt.bits !== 16) throw new Error(`${file}: 16-bit WAVs only`);
      const n = Math.floor(Math.min(size, b.length - body) / 2 / fmt.channels);
      const x = new Float64Array(n);
      for (let i = 0; i < n; i++) x[i] = b.readInt16LE(body + 2 * i * fmt.channels) / 32768;
      return { x, rate: fmt.rate };
    }
    at = body + size + (size & 1);
  }
  throw new Error(`${file}: no audio`);
}

function kitRecordings() {
  const { recordings } = JSON.parse(fs.readFileSync(path.join(SAMPLES, "kit.json"), "utf8"));
  return recordings.map(({ file, cuts = [], keep }) => {
    const { x, rate } = loadWav(path.join(SAMPLES, file));
    const [begin, end] = keep || [0, x.length];
    const base = file.replace(/\.[^.]*$/, "");
    const prepared = celp.prepare(x.subarray(begin, end), rate);
    return {
      x: prepared,
      length: prepared.length,
      names: cuts.length ? [...cuts, 0].map((_, z) => `${base} ${z + 1}`) : [base],
      cuts: cuts.map((c) => celp.rint((c - begin) * celp.RATE / rate)),
    };
  });
}

/* time_voice.py's clips, on a timeline of their own: each from the start of a frame with a silent
 * frame after; and where each starts. */
function clipTimeline() {
  const tmp = path.join(fs.mkdtempSync(path.join(os.tmpdir(), "celp_kit-")), "clips.bin");
  execFileSync("python3", [path.join(HERE, "time_voice.py"), "--clips", tmp], { stdio: ["ignore", "ignore", "inherit"] });
  const b = fs.readFileSync(tmp);
  fs.rmSync(path.dirname(tmp), { recursive: true });
  const clips = [];
  for (let at = 4, c = 0; c < b.readUInt32LE(0); c++) {
    const n = b.readUInt32LE(at);
    clips.push(new Float64Array(b.buffer.slice(b.byteOffset + at + 4, b.byteOffset + at + 4 + 8 * n)));
    at += 4 + 8 * n;
  }
  const from = [];
  let at = 0;
  for (const x of clips) {
    if (from.length) at += ((-at % FRAME) + FRAME) % FRAME + FRAME;
    from.push(at);
    at += x.length;
  }
  at += ((-at % FRAME) + FRAME) % FRAME + FRAME;
  const x = new Float64Array(at);
  clips.forEach((c, i) => c.forEach((v, n) => { x[from[i] + n] = v * celp.PEAK; }));
  return { x, from };
}

const progress = (what) => (done, total) => {
  if (done % 2000 === 0 || done === total) process.stderr.write(`  ${what}: piece ${done} of ${total}\n`);
};

function snr(x, y) {
  let sx = 0, se = 0;
  for (let i = 0; i < x.length; i++) {
    sx += x[i] * x[i];
    se += (x[i] - y[i]) ** 2;
  }
  return 10 * Math.log10(sx / Math.max(se, 1e-12));
}

function frameLines(frames) {
  const lines = [];
  for (let f = 0; f < frames.length / FRAME_BYTES; f++) {
    const b = frames.subarray(f * FRAME_BYTES, (f + 1) * FRAME_BYTES);
    const k = Array.from(b.subarray(0, ORDER), (v) => (v << 24) >> 24);
    const subs = [];
    for (let s = 0; s < SUBS; s++) {
      const o = ORDER + 4 * s;
      subs.push(`{ ${b[o]}, ${b[o + 1]}, ${b[o + 2] | b[o + 3] << 8} }`);
    }
    lines.push(`  { { ${k.join(", ")} }, { ${subs.join(", ")} } },`);
  }
  return lines;
}

function main() {
  const recordings = kitRecordings();
  for (const r of recordings) {
    r.frames = celp.encodeRecording(r.x);
    process.stderr.write(`  ${r.names[0]}: ${r.frames.length / FRAME_BYTES} frames\n`);
  }
  const clips = clipTimeline();
  const clipCode = celp.encode(clips.x, progress("clips"));
  const { image, id, layout } = celp.assembleKit(recordings);
  const kitFrames = image.subarray(celp.KIT_HEADER);
  const kitX = new Float64Array(kitFrames.length / FRAME_BYTES * FRAME); /* what went in, where it went */
  let key = 0;
  for (const r of recordings) {
    r.x.forEach((v, n) => { kitX[layout.lo[key] + n] = v * celp.PEAK; });
    key += r.names.length;
  }
  const kitY = celp.decode(kitFrames), clipY = celp.decode(clipCode.frames);
  let peak = 0;
  for (const y of [kitY, clipY]) for (const v of y) peak = Math.max(peak, Math.abs(v));
  process.stderr.write(`speech peak ${peak.toFixed(2)}, SNR ${snr(kitX, kitY).toFixed(1)}dB the kit, ` +
                       `${snr(clips.x, clipY).toFixed(1)}dB the clips\n`);
  if (option("--ref")) {
    const ref = new Float32Array(kitY.length + clipY.length);
    ref.set(kitY);
    ref.set(clipY, kitY.length);
    fs.writeFileSync(option("--ref"), Buffer.from(ref.buffer));
  }
  if (option("--bin")) fs.writeFileSync(option("--bin"), image);
  const view = new DataView(image.buffer);
  const kitCount = kitFrames.length / FRAME_BYTES, clipCount = clipCode.frames.length / FRAME_BYTES;
  const { names, starts, ends, lo, hi } = layout;
  const cName = (n) => `"${new TextDecoder().decode(celp.nameBytes(n)).replace(/["\\]/g, "\\$&")}"`;
  const hex = (v, w) => "0x" + v.toString(16).padStart(w, "0") + "U";

  const lines = [
    "/* Generated by tools/celp_kit.mjs: the talking clock's words and the built-in kit as CELP",
    " * (celp.h, kit.h), and the codec's tables (tools/celp_encoder.mjs). */",
    '#include "celp.h"',
    '#include "kit.h"',
    `#define CELP_CLIP_FRAMES ${clipCount}`,
    `#define CELP_CLIPS ${clips.from.length} /* time_voice.h's */`,
    "static const uint32_t celp_clip_from[CELP_CLIPS] = {",
    `  ${clips.from.join(", ")},`,
    "};",
    "const int16_t celp_k_table[256] = {",
  ];
  for (let i = 0; i < 256; i += 16) lines.push(`  ${Array.from(celp.K_TABLE.subarray(i, i + 16)).join(", ")},`);
  lines.push(
    "};",
    `const uint16_t celp_ga_table[16] = { ${celp.GA_TABLE.join(", ")} };`,
    `const uint16_t celp_gc_table[16] = { ${celp.GC_TABLE.join(", ")} };`,
    "const int16_t celp_vowel_k[CELP_VOWELS][CELP_ORDER] = {",
    ...celp.VOWEL_K.map((k, i) => `  { ${k.join(", ")} }, /* ${celp.VOWELS[i][0]} */`),
    "};",
    "const uint8_t celp_book[CELP_BOOK][CELP_PULSES] = { /* place, and 0x80 for a negative pulse */",
  );
  for (let i = 0; i < celp.BOOK_SIZE; i++) {
    lines.push(`  { ${Array.from(celp.BOOK.subarray(i * celp.PULSES, (i + 1) * celp.PULSES)).join(", ")} },`);
  }
  lines.push("};", "static const celp_frame_t celp_clip_frames[CELP_CLIP_FRAMES] = {", ...frameLines(clipCode.frames));
  lines.push(
    "};",
    `/* The kit futel plays without one in its flash area: ${names.join(", ")} */`,
    "static const struct {",
    "  kit_header_t h;",
    `  celp_frame_t f[${kitCount}];`,
    "} celp_default_kit = {",
    `  { KIT_MAGIC, ${image.length}, ${hex(view.getUint32(8, true), 8)}, ${hex(id, 4)}, ${kitCount},`,
    ...[starts, ends, lo, hi].map((a) => `    { ${a.join(", ")} },`),
    `    { ${names.map(cName).join(", ")} } },`,
    "  {",
    ...frameLines(kitFrames).map((l) => "  " + l),
    "  }",
    "};",
  );
  fs.writeFileSync(OUT, lines.join("\n") + "\n");
  process.stderr.write(`kit: ${kitCount} frames, ${(kitCount * FRAME / celp.RATE).toFixed(1)}s, ${image.length} bytes ` +
                       `of the kit area's ${celp.KIT_AREA_BYTES}; clips: ${clipCount} frames, ` +
                       `${(clips.x.length / celp.RATE).toFixed(1)}s\n`);
}

main();
