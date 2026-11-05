# Pocket Operator test firmware

Chases the 16 sequencer LEDs and counts 000-999 on the LCD, for proving the PI can
reflash a PO (EFM32LG890F128). Pin maps are from https://hackingthepo.weebly.com/,
which covers the PO-12/14/16. The PO-24 map was traced from photos (lcd_map_photos.md).

Attach the PI running the debugprobe firmware (`syncmaker/debugprobe`), batteries out,
dummy plugs in both audio jacks.

    make MODEL=PO24       # digit map: PO24, PO16, PO14 or PO12
    make status           # read-only: is a PO there, is it locked?
    make unlock CONFIRM=erase   # destroys the stock firmware for good
    make flash MODEL=PO24

The PO-24's LCD segments are named and mapped in [docs/po24_lcd_map.md](docs/po24_lcd_map.md).

`vendor/` holds Silicon Labs device headers (Gecko SDK v4.4.0) and Arm CMSIS headers.
