# Writing your own Pocket Operator firmware

What we learned writing new firmware for two Pocket Operators, a PO-24 Office and a PO-33 K.O.,
from scratch and without TE's source. This is for whoever does it next. The code in `src/` is
the working reference for everything here; this document explains why it looks the way it does
and lists the traps, most of which cost us an evening each.

Much of the groundwork is from [hackingthepo.weebly.com](https://hackingthepo.weebly.com/), which
covers the PO-12/14/16: pin maps, LCD digit wiring, and captured I2C traffic from the stock
firmware to the codec. Where this document says "stock does X", it's from that traffic, from our
own captures, or from listening to a stock unit side by side.

## Contents

1. [Before you start: you can't go back](#before-you-start-you-cant-go-back)
2. [The chip and the toolchain](#the-chip-and-the-toolchain)
3. [Getting in: SWD, locking and flashing](#getting-in-swd-locking-and-flashing)
4. [Memory map](#memory-map)
5. [Pins](#pins)
6. [Clocks](#clocks)
7. [Keys](#keys)
8. [LEDs](#leds)
9. [The LCD](#the-lcd)
10. [Knobs and the supply voltage](#knobs-and-the-supply-voltage)
11. [Audio: the codec](#audio-the-codec)
12. [Audio: I2S and DMA](#audio-i2s-and-dma)
13. [Audio: the jacks, sync and line in](#audio-the-jacks-sync-and-line-in)
14. [Interrupts and CPU budget](#interrupts-and-cpu-budget)
15. [Saving to flash](#saving-to-flash)
16. [Sleep](#sleep)
17. [Talking to running firmware](#talking-to-running-firmware)
18. [Models and revisions](#models-and-revisions)
19. [Open questions](#open-questions)

## Before you start: you can't go back

The stock firmware is read-protected. The only way past the lock is the EFM32's AAP device
erase, which wipes flash and RAM. **There is no way to dump the stock firmware first and no way to
put it back.** Every unit you open becomes a unit that runs only what you write for it. Decide
that per unit, and keep at least one stock unit of each model you care about, for comparing
sound, timing and behaviour; we leaned on ours constantly.

A locked unit is still useful: its debug port answers, so you can identify the chip and confirm
your wiring without harming anything (`make status`).

## The chip and the toolchain

- **MCU:** Silicon Labs EFM32LG890 (Leopard Gecko), ARM Cortex-M3, 48MHz max. Both our units are
  revision 170 with **256KB flash** and **32KB RAM**, according to DEVINFO. We build
  with the F128's device header; trust DEVINFO (`DEVINFO->MSIZE`) for the real sizes. The linker
  script is named for the F128 but the Makefile sizes flash per model.
- **Codec:** Cirrus Logic CS42L52 (ID register reads 0xE3), on I2C and I2S.
- **Toolchain:** `arm-none-eabi-gcc`, `-mcpu=cortex-m3 -mthumb -Os`, freestanding, no libc. You
  must supply `memset` and `memcpy` (GCC emits calls to them even freestanding); see
  `src/startup.c`. Device headers are Silicon Labs' Gecko SDK v4.4.0 plus CMSIS, in `vendor/`.
- **Debugger:** OpenOCD with `target/efm32.cfg` over any CMSIS-DAP probe. We use a Pocket
  Integrator, which has pogo pins for the PO's test pads, running either debugprobe or its own
  firmware that flashes POs directly.

Practical notes on the core:
- 64-bit divides are expensive library calls. In audio code, replace divides by constants with
  multiplies. Several "late audio block" bugs were a stray `/ 12` or `/ 127` on 64-bit values.
- The flash has a small cache. Aggressive unrolling can make a hot loop *slower* by pushing it out
  of the cache: our speech synth measured 212 cycles a step rolled up against 282 unrolled.
- The DWT cycle counter (`DWT->CYCCNT`, enabled via `DEMCR.TRCENA`) is the best profiler you have.
  `audio.c` keeps `audio_timing` for a debugger to read.
- Paint the stack at reset (`startup.c` does) so a debugger can see the high-water mark. 32KB goes
  quickly.

## Getting in: SWD, locking and flashing

The PO's SWD signals are on its test pads (the ones a Pocket Integrator's pogo pins touch). On
the units we've had, before what's called revision D:

| PO signal | MCU pin | Also used for |
|---|---|---|
| SWCLK | PF0 | the Play LED |
| SWDIO | PF1 | line-in jack sense |
| SWO | PC15 | line-out jack sense |
| /RESET | | |

That sharing shapes a lot of the firmware: see [Pins](#pins).

**Identifying the state:** read AP0's IDR. `0x16E60001` is the EFM32 AAP, which means the chip
is **locked** (stock firmware). `0x24770011` is a normal AHB-AP: unlocked. DP IDCODE answers
either way (`0x2BA01477`, Cortex-M3), so you can confirm the chip on a locked unit.
`openocd/status.cfg` is read-only and safe.

**Unlocking** (`openocd/unlock.cfg`, `make unlock CONFIRM=erase`): AN0062 §4.3. Write the key
0xCFACC118 to AAP_CMDKEY, then AAP_CMD = 1 (device erase), poll AAP_STATUS until not busy, then
key again and AAP_CMD = 2 (system reset). This is the irreversible step. Lock bits are only
re-read at a pin or power reset, so the chip may still look locked until it's reset.

**Flashing** (`openocd/flash.cfg`): halt at a real reset before writing. Flashing a chip whose
firmware is running timed out for us whatever we tried with clocks and interrupts; from reset it's
reliable. Set DEMCR = TRCENA | VC_CORERESET, then request a system reset (AIRCR = 0x05FA0004);
the core halts on its first instruction. This also catches a **blank chip**, which faults and
resets in a loop faster than a plain halt request can land. Afterwards, clear DEMCR and DHCSR
before resetting, so the chip can't stay halted if SWD drops at the reset.

Other SWD findings:
- Writing flash over SWD through the MSC: WRITETRIG timed out for us; WRITEONCE per word works.
  A small loader in the PO's RAM that the debugger streams pages to is about five times faster
  than driving the MSC word by word over SWD.
- **A PO in deep sleep (EM2) doesn't answer SWD.** Pulse /RESET: held in reset the debug port
  never answers, but just after release it always does.
- **Dirty pads** caused most of our "cannot read IDR" failures. Clean the pads and the pogo pins
  before suspecting anything else. Old units with marginal pads may need it every time.
- Run OpenOCD with a timeout that kills OpenOCD itself: a stale OpenOCD holds the probe and the
  next run fails mysteriously.
- If your firmware takes PF0 or PF1, a crash while it holds them locks the debugger out until a
  power cycle (or a reset, if the reset path still works). Keep that window short.

## Memory map

Flash, 256KB, as futel lays it out (sizes from the Makefile; other apps may differ):

| Range | What |
|---|---|
| 0x00000-0x000FF | vector table |
| 0x00100-0x0017F | firmware info block (`src/fwinfo.h`), 128 bytes, fixed address |
| ... -0x1EFFF | the firmware image (up to 124KB) |
| 0x1F000-0x32FFF | futel's sample kit area, 80KB, written separately (`src/kit.h`) |
| 0x33000-0x3FFFF | saved data, the top 52KB: knob automation (two banks of 18KB), then the pattern log (4 × 4KB) |

RAM is 32KB at 0x20000000. Flash pages are **2KB**, rated for about 20,000 erases each.

**Reserve RAM for the stack.** It grows down from the top of RAM into whatever `.bss` leaves,
and nothing stops it: no MPU guard, no fault. futel once had 536 bytes left over while its
deepest use was 1248, and the stack quietly overwrote the end of `.bss` (the knob automation's
index), which surfaced weeks later as lost and duplicated recordings. The linker script now fails
any build that leaves less than `__stack_size` (2KB). `startup.c` paints the free stack with a
mark, so `tools/stackcheck.py` can read the deepest use over SWD with the PO stopped; measure
after exercising everything, with an `EXTRA_CFLAGS=-DSTACK_PROBE` build if the stack has no room
to show its real depth.

The **firmware info block** at 0x100 is worth copying into any firmware you write: a fixed,
versioned record (magic "POFW", layout number, app name, model, git version, build time, image
size, saved-data size, and addresses of RAM mailboxes) that any tool can read over SWD without
knowing the image. It's how the Pocket Integrator and the dashboard identify what's on a PO, back
up and restore its data, and find things to talk to. Fields are only ever appended; tools check
`layout` and `size`.

Keep firmware out of the saved-data pages in the linker script (the Makefile generates
`memory.ld` with the right length), so a larger build can never overwrite patterns.

## Pins

The full map is in `src/board.c` and `src/audio.c`. In summary:

| Function | Pins |
|---|---|
| LED rows (high to light) | PC0, PA5, PB3, PB15 |
| LED columns (low to light, 47Ω each) | PB1, PA6, PA3, PA1 |
| Key common line (drive low) | PC14 |
| Numbered keys 1-16 | PC2 PD15 PE0 PC7 / PC3 PB11 PD8 PC10 / PC4 PD13 PB10 PC8 / PC5 PB12 PB9 PC6 |
| sound, pattern, bpm | PC1, PD14, PE1 |
| solo, FX, play, write | PC12, PC11, PC9, PE3 |
| Knobs (ADC) | left PD5 (CH5), right PD4 (CH4) |
| Codec reset (also its 2.5V LDO enable) | PC13 |
| Codec I2C (I2C0 location 1) | SDA PD6, SCL PD7 |
| Codec I2S (USART1 location 1) | TX PD0, RX PD1, CLK PD2, WS PD3 |
| Codec MCLK (TIMER3 CC2 location 1) | PE2 |
| Play LED | PF0 (= SWCLK) |
| Line-in sense | PF1 (= SWDIO) |
| Line-out sense | PC15 (= SWO) |
| LCD | the LCD controller's SEG and COM lines |

**The shared debug pins.** Leave PF0 and PF1 routed to the debug port by default:

- **PC15 / line-out sense** is easy: SWO is unused, so make it an input with pull-up and read it.
- **PF1 / line-in sense:** read it briefly. Every 100ms, with interrupts off, switch PF1 to an
  input for a few cycles, read it, and restore the previous mode. The debugger never notices.
  Require two matching reads before acting on it.
- **PF0 / Play LED:** take it only while playing, and hand it back to the debug port
  (`GPIO_ROUTE_SWCLKPEN`) when stopped. Drive it at the weakest drive mode that works (1mA here;
  0.5mA lit the LED but was too weak for a Pocket Integrator to read through it). A debug probe
  may still be holding SWCLK low after a session, and the two shouldn't fight hard.
- A Pocket Integrator follows a PO's play state by watching for **rising edges** on the Play LED
  pad: a steadily lit LED reads as stopped after about a bar. Pulse it (we do 1kHz, half on, from
  the LED scan).

Don't drive any MCU pin harder than you need to; these pads are also touched by external
hardware.

## Clocks

- **HFXO**, a 48MHz crystal: the core clock and the audio clocks. At 48MHz flash needs two wait
  states (`MSC_READCTRL_MODE_WS2`) and the low-energy peripherals need the core clock divided
  (`CMU_CTRL_HFLE`, LE divide by 2) before switching to it. If it fails to start there is no sound
  at all.
- **LFXO**, a 32.768kHz watch crystal: the LCD, the RTC and so the step clock and the time of day.
  Start it with a timeout and fall back to the LFRCO (less accurate tempo) if it doesn't; we show
  an error code so it's noticed.
- **Audio sample rate is 46,875Hz, not 48kHz.** The I2S bit clock comes from USART1's clock
  divider, which can't make 48kHz × 32 from 48MHz without fractional bits it doesn't have. 46,875
  is MCLK/512 with MCLK = 24MHz (TIMER3 PWM at half of HFXO). The codec auto-detects the speed.
  Every rate-dependent constant in your code must use the real rate.
- **Tempo** comes from the RTC on the LFXO: COMP0 schedules the next step in 32kHz ticks. The RTC
  counter is 24 bits (wraps every 512s); keep your arithmetic masked.

## Keys

23 keys. Each key's pin is pulled up internally; a press connects it to PC14, which is driven
low. Set each pin's output register high and its mode to INPUTPULL to select the pull-up.

Debounce per key: press after about 3ms down, release only after **30ms** up. Held rubber domes
drop out briefly, and a short release time makes held keys chatter.

Many keys share a pin *number* across ports, and the EFM32's external interrupts are per pin
number, so you can't give every key its own wake interrupt. To wake on a key from deep sleep we
poll instead: see [Sleep](#sleep).

## LEDs

A 4×4 matrix: row high plus column low lights one LED, with only a 47Ω resistor per column
limiting current. **Never leave an LED on steadily**: scan the rows from a timer and keep pulses
short. Stock pulse widths are about 3, 16 and 42µs per 250µs row for its brightness levels; ours
are 2/16/40µs (plus 200µs for a "flash" level), in `TIMER1_IRQHandler`.

Two subtleties:
- The shortest pulse is too short to get its own interrupt and must not be stretched by audio
  interrupts, so it's timed with interrupts off; that stays well under one I2S frame.
- A timer interrupt delayed past its new period lets the counter run all the way round, leaving a
  row lit for over a millisecond (visible flicker). `led_timer_next` expires it instead.

## The LCD

The EFM32's LCD controller: 4 COM lines × up to 40 SEG, 1/3 bias, quadruplex, about a 32Hz frame
(LFACLK/64 with FDIV 1), from the internal boost.

- **Drive level is per model.** At 1/3 bias an off segment still sees a third of the drive, so
  too much voltage makes off segments faintly visible. The PO-24 matches stock by eye at boost
  level 0, contrast 27/31. The PO-33 K.O.'s glass fades at that setting whenever neighbouring SEG
  lines switch against each other, and needs full drive (boost 7, contrast 31). See `lcdmap.h`.
- **Segment maps differ per model** and aren't documented anywhere. hackingthepo has the digit
  wiring for the PO-12/14/16. We traced the PO-24 and PO-33 K.O. from photos:
  `docs/po24_lcd_map.md` and `docs/po33_lcd_map.md`, with `src/po24_lcd.h` and `src/po33_lcd.h`.
  To map a new model, flash `lcdtest` (it steps through 18 bit patterns on key presses at full
  drive), photograph each frame, and run `tools/lcd_trace/auto.py` on the folder: it aligns the
  photos and labels each segment as COM.SEG.
- Write segment registers between `LCD->FREEZE` freeze and update, so a frame never shows half
  drawn (`lcd_flush`).

## Knobs and the supply voltage

The knobs are potentiometers read by ADC0 against VDD.

- **They're high impedance.** With a short acquisition time the sampling capacitor keeps part of
  the previous channel's voltage, so turning one knob drags the other's reading. Use a long
  acquisition (256 cycles) and **discard the first conversion after switching channels**.
- **Single readings jump.** About 2-3% of reads land up to ~27 counts away, more while notes
  start. Anything that treats "the knob moved" as an event (recording automation, taking over a
  parameter) needs averaging (we average 8 conversions) and a median of three readings, plus a
  threshold before a knob counts as turned.
- **Supply voltage:** ADC input VDD/3 against the 1.25V reference. We refuse to write flash below
  2.1V. Powered over the test pads from a Pocket Integrator it reads about 2.31V, so don't set
  that threshold much higher.

## Audio: the codec

The CS42L52 is reset by PC13, which also enables its 2.5V regulator: holding it low is the way to
turn the codec fully off. After releasing reset, wait about 10ms.

- **The first I2C access is always NAKed,** as in the stock traffic. Do a dummy write first, then
  read the ID register (0x01) to confirm it's there.
- I2C address 0x94 (8-bit form), 100kHz.

Setup, following the stock traffic (`codec_setup` in `audio.c`):

| Reg | Value | Meaning |
|---|---|---|
| 0x05 | 0xA1 | auto-detect speed, MCLK divide by 2 |
| 0x06 | 0x27 | slave, I2S, 16-bit |
| 0x02 | 0x00 | power everything up, including the ADCs and their charge pump (needed for line in) |
| 0x26 | 0xF0 | output (PCM) channels swapped, ADCs straight |
| 0x08 / 0x09 | 0x81 | AIN1A to ADCA, AIN1B to ADCB (line in) |
| 0x12 / 0x13 | 0x00 | ALC soft ramp off |
| 0x16 / 0x17 | 0x0C | ADC volumes |
| 0x27 | 0x04 | limiter thresholds 0dB |
| 0x1E | 0x06 | beep off, tone control off |

**Outputs.** One output at a time: the speaker when nothing is in the line-out jack, headphone/line
out when something is. Switching follows stock exactly; see `codec_set_output`. Points worth
knowing:
- Mute (0x0F) around switching the power register (0x04), or it pops.
- Stock's **volume tables** differ for the speaker and line out (`speaker_volume`,
  `line_out_volume`): 16 steps written to master volume 0x20 (A) and 0x21 (B). The default is
  step 9. **Stock resets the volume to step 5 when line out is unplugged,** so headphones put in
  next don't start at line level; we do the same.
- Stock turns the limiter off on line out (0x28 = 0x3F).
- **Tone control:** 0x1F holds treble (high nibble) and bass (low nibble), 0 = +12dB, 8 = flat,
  15 = -10.5dB, in 1.5dB steps. 0x1E bits 4-3 pick the treble corner (5, 7, 10, 15kHz), bits 2-1
  the bass corner (50, 100, 200, 250Hz), bit 0 enables tone control. Stock writes shelf values
  (bass +12dB on line out, -10.5dB on the speaker) **but leaves tone control off**, so they have no
  effect: stock is flat. futel exposes the shelves through a RAM mailbox (`fw_tone_t`).
- Stock leaves line out muted until playback starts. If your sounds can start any time, unmute
  it at once.

**ALC on line in**, as stock sets it per sync mode: 0x2C = 0x3C (gain riding between -3dB and
-30dB), and 0x2A bit 7 enables it on B, bit 6 on A. Stock enables it on whichever line-in
channels carry sound and leaves it off on a sync-only channel. Only enable it with something in
the jack.

Reading and writing codec registers live from a debugger is invaluable for this: see
`audio_codec_mailbox` and `openocd/codec_lib.tcl`.

## Audio: I2S and DMA

I2S is USART1 in synchronous master mode with I2S enabled: 16-bit words, MSB first, left-justified
with one bit of delay (standard I2S), driving CLK and WS; MCLK comes from TIMER3.

**Use DMA both ways.** The first version fed I2S from its interrupt, one sample at a time. That
works for output alone, but adding line in made it about 94k interrupts a second: the main loop
slowed to a third, keys lagged, and the step clock's interrupt starved. Now two PL230 DMA
channels ping-pong between halves of 64-frame buffers (about 1.4ms each), so the CPU hears from
audio about 1,500 times a second. The DMA control blocks must be aligned to their size (512
bytes for 16 channels' primary plus alternate).

Traps:
- **An I2S underrun seems to silence the codec,** not just glitch it. Render into one half while
  the DMA plays the other, and never let the DMA run dry.
- **A long interrupts-off stretch stops the DMA.** A flash erase holds interrupts off for about
  20ms, longer than both halves last. The DMA finishes with nothing re-armed and stops, and because
  the USART only clocks I2S while it has data, audio stays dead until power is cycled. The main
  loop must notice (output channel no longer enabled) and restart it: `dma_keep_running`.
- **Channel order after a restart.** The USART receives two frames at a time and flags whether the
  first is a right one. Start the input DMA only when a left frame is first (drop single frames
  with `RXDATAX` until it is; `RXDOUBLE` would drop both and keep the wrong order). And **restart
  the USART itself** (disable, clear RX/TX, re-enable) every time the DMA starts: after waking from
  deep sleep it otherwise came back with left and right swapped about half the time.
- **Slot order:** with register 0x26 as stock sets it, each frame's **first sample is the jack's
  left** on both line in and line out. We had output backwards for a while; a stock PO-33 in SY4
  told us so by playing our sync pulses as sound.
- Render in **PendSV**, not in the DMA interrupt. The DMA interrupt re-arms the finished half and
  pends PendSV, which renders the next block at a lower priority, so the LED scan and other short
  interrupts can still get in.
- Render a **block at a time** (`audio_render_block`), each voice in a tight loop with its state
  in locals, then mix. Per-sample calls through a voice loop cost a third of the CPU before
  anything played.

## Audio: the jacks, sync and line in

Pocket Operator sync is a pulse on the **left** channel of a stereo jack: **two pulses per beat**
(one every eighth note), about 5ms long. The sync modes, as stock:

| Mode | Line in | Line out | Tempo |
|---|---|---|---|
| SY0 | stereo sound | stereo sound | own |
| SY1 | stereo sound | mono sound right, sync left | own, sent |
| SY2 | sync left | stereo sound | follows |
| SY3 | sync left | mono sound right, sync left | follows, passed on |
| SY4 | mono sound right, sync left | stereo sound | follows |
| SY5 | mono sound right, sync left | mono sound right, sync left | follows, passed on |

Line in is mixed into line out (stereo, or the right channel to both sides). Stock only offers
the following modes (SY2-SY5) with something in the line-in jack, and pulling it out goes back to
SY0 or SY1, whichever sends what the current mode did. Following, play waits for the first pulse
to start the bar.

- **Detecting pulses:** the input is AC-coupled, so a square pulse shows as a jump to near full
  scale that sags and falls below zero when it ends. Use hysteresis: arm below a low threshold,
  fire above a high one (2000 and 8000 here). Each pulse plays an even step and sets the tempo
  from the gap; schedule the odd step between pulses.
- **Sending:** full-scale pulses (32767) on the left for 5ms, on even steps. While sending, stock
  keeps the sync channel's master volume at 0dB whatever the volume setting, so followers always
  see it; do the same (0x21 = 0x00, the jack's left).
- Line in to line out goes through a small ring of blocks read a couple behind; both DMA channels
  run off the same I2S clock, so the gap holds.

## Interrupts and CPU budget

Priorities, highest first, as futel sets them:

| Priority | What |
|---|---|
| 0 | DMA (I2S both ways): re-arm, hand over |
| 1 | TIMER1, the LED scan (short pulses) |
| 2 | PendSV, audio rendering, a block at a time |
| 3 | the app's own (the RTC step clock) |
| 4 | background work for the audio (futel borrows the unused AES interrupt) |

Anything rendering shares with lower levels needs masking there. A block is 64 frames at
46,875Hz, about 65,500 cycles at 48MHz; a render that takes longer than that is late and
audible as crackle. Measure it (`audio_timing`, a late-render counter), and when a feature is too
expensive:
- spread work across blocks (plan the next frame's filter in a lower-priority interrupt pended
  after each block, rather than all at a block boundary);
- prepare note starts outside the audio interrupt;
- put a load limit on voices that fades the oldest rather than running late;
- keep hot loops in RAM-friendly, cache-friendly shapes (see the toolchain notes).

## Saving to flash

- **Flash operations stall the CPU**, up to about 22ms with interrupts off for an erase. Only save
  when a hiccup won't be heard: we wait until stopped *and* silent (saving at stop cut off the last
  ringing note). The DMA will stop; restart it afterwards (see above).
- Flash-writing functions must run from RAM (`.ramfunc`), since flash can't be read while it's
  being written.
- **Write power-safe logs, not images.** `patstore.c` logs changes into a rotating set of pages:
  each page starts with a snapshot and has its magic written last, so a power cut mid-write leaves
  the previous page in charge. Each record carries its own CRC-8, so a record cut short is
  skipped. Rotating spreads wear across pages.
- Check the supply voltage before writing (see above).
- Version your saved formats from the start, and make old firmware skip new record kinds rather
  than choke on them; the CRC seed per record kind does that here.

## Sleep

Stopped and untouched for two minutes, futel goes into EM2 (deep sleep): it saves, turns the LEDs
off, mutes and stops audio, holds the codec in reset (which also cuts its regulator), and sets
`SLEEPDEEP`. The LCD keeps running from the LFXO and shows the time.

- Since keys can't all have wake interrupts, the RTC's COMP1 wakes the CPU 32 times a second to
  look at the keys (`keys_raw`, undebounced). A press wakes everything: restart the HFXO, the
  codec and the DMA (and the USART: see the channel-order trap), and swallow the waking press.
- EM2 drops the debug connection. A debugger has to reset the PO to reach it.
- RAM mailboxes are frozen while asleep. Give a debugger a mailbox command that wakes the app, and
  one that sends it to sleep at once, for testing.

## Talking to running firmware

A pattern that served us well: small structs in RAM, at addresses published in the info block,
that a debugger (or a Pocket Integrator over SWD) writes a request into and the app answers by
overwriting a field. Examples in futel:

- `fw_clock_t`: set the time of day (seconds since midnight, then request "!SET"; answered
  "DONE"). Works asleep too.
- `fw_tone_t`: the codec's tone shelves per output; applied and saved.
- `audio_codec_mailbox`: read or write any codec register while running.
- `futel_mailbox`: edit patterns, play for a timed test, sleep and wake.
- `audio_in_stats`, `audio_timing`: read-only measurements (line-in levels per channel, pulse
  count and gap, late renders, render cycles).

Reading RAM over SWD while the app runs is safe and doesn't disturb it, as long as the app isn't
holding the debug pins (that is, not while futel is playing, since the Play LED owns SWCLK).

## Models and revisions

- **PO-24 Office** and **PO-33 K.O.** use the same MCU and codec. What differs between models is
  the LCD (segment map and drive level), the key legends, and what the firmware does.
- The digit maps for the PO-12, PO-14 and PO-16 come from hackingthepo; we haven't run firmware on
  those.
- A later "Metal series" PO-33 K.O. (with a MEMS microphone) turned out to be the same chip and
  pads. What looked like "no SWD" on it was deep sleep, not moved pads.
- **Revision D boards** differ: the Play signal seems to have moved from pad 6 to pad 9. On the
  one rev D unit we probed, SWD answered only with garbled data just after a reset, and a reset
  once left it hung; we haven't got in. Treat rev D as unknown.

## Open questions

- **Rev D:** where SWD lives now and how to reach it (a logic analyser on the pads during play and
  reset would answer it).
- **The K.O.'s line in with the jack empty:** the left channel swung full range with nothing
  plugged in. The internal microphone may be normalled into line-in left by the jack switch.
- **Low end on line in:** sound passed through line in seemed lighter in the bass than through a
  stock unit. The codec's input high-pass filter is a suspect; unconfirmed.
- **Driving the shared debug pins while playing:** a Pocket Integrator can reach the PO over SWD
  between Play LED pulses (the LED's dark part), which allows a live link while playing. Our
  version is a work in progress on a branch.
