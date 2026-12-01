# Pocket Operator firmware

New firmware for Teenage Engineering Pocket Operators (EFM32LG), flashed over SWD by a Pocket
Integrator. **Installing it erases the stock firmware for good:** there's no way to back it up or
put it back.

- `futel`: a 16-step sequencer with two instruments, DTMF tones and telephone speech samples,
  with effects, all six stock sync modes and a talking clock. For the PO-24 Office and the
  PO-33 K.O.
- `potest`: chases the 16 sequencer LEDs and counts 000-999 on the LCD.
- `dtmf`: the 16 numbered keys play DTMF tones through the codec.
- `lcdtest`: steps through test patterns, for mapping a new model's LCD from photos.

**Writing your own?** Start with [docs/developing.md](docs/developing.md): the hardware, the
codec, audio, flashing, and the traps we found.

## Building and flashing

    make APP=futel MODEL=PO24       # APP in src/; MODEL is PO24 or PO33 (or PO12/14/16 for the digit maps)
    make status                     # read-only: is a PO there, is it locked?
    make unlock CONFIRM=erase       # destroys the stock firmware for good
    make flash APP=futel MODEL=PO24

`status`, `unlock` and `flash` use OpenOCD with any CMSIS-DAP probe on the PO's test pads, such as
a Pocket Integrator running debugprobe. A Pocket Integrator on its own firmware can flash a PO
itself, and its web dashboard installs futel without any of this.

Pin maps for the PO-12/14/16 are from https://hackingthepo.weebly.com/. The PO-24 and PO-33 K.O.
LCDs were traced from photos: [docs/po24_lcd_map.md](docs/po24_lcd_map.md) and
[docs/po33_lcd_map.md](docs/po33_lcd_map.md).

`vendor/` holds Silicon Labs device headers (Gecko SDK v4.4.0) and Arm CMSIS headers.
