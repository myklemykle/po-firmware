# Pocket Operator firmware

Firmware for Pocket Operators (EFM32LG), flashed over SWD by a Pocket Integrator.

- `potest`: chases the 16 sequencer LEDs and counts 000-999 on the LCD.
- `dtmf`: the 16 numbered keys play DTMF tones through the codec.
- `futel`: a 16-step sequencer with two instruments, DTMF tones and telephone samples. PO-24 only for now.

Pin maps are from https://hackingthepo.weebly.com/,
which covers the PO-12/14/16. The PO-24 map was traced from photos (lcd_map_photos.md).

Attach the PI running the debugprobe firmware (`syncmaker/debugprobe`), batteries out,
dummy plugs in both audio jacks.

    make APP=dtmf MODEL=PO24  # APP in src/; MODEL picks the digit map
    make status           # read-only: is a PO there, is it locked?
    make unlock CONFIRM=erase   # destroys the stock firmware for good
    make flash APP=dtmf MODEL=PO24

The PO-24's LCD segments are named and mapped in [docs/po24_lcd_map.md](docs/po24_lcd_map.md).

`vendor/` holds Silicon Labs device headers (Gecko SDK v4.4.0) and Arm CMSIS headers.
