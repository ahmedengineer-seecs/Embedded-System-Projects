# Hardware Notes

- **Schematic:** [Qubit Circuit Diagram V2 on Cirkit Designer](https://app.cirkitdesigner.com/project/ede57d0e-31d1-4067-9aa0-cbb254000c05)
- **Simulation:** [Wokwi project](https://wokwi.com/projects/479199751001455617)
- **Build:** soldered on vero/perfboard; the finished build is shown in [`media/hardware-build.png`](media/hardware-build.png) and [`media/demo.mp4`](media/demo.mp4).

## Header split

The firmware pin map ([`main/bsp_pins.h`](../main/bsp_pins.h)) is organised by ESP32‑S3 dev‑board header:

| Header | Function | GPIOs |
|---|---|---|
| Right | SPI bus + displays | 40 (SCK), 38 (MOSI), 41 (DC), 48 (RST), 1 / 2 / 21 / 20 (CS) |
| Left | 9 push buttons | 4, 5, 6, 7, 15, 16, 17, 18, 8 |
| Left | 2 rotary encoders | 9, 10, 11, 12 |

## Electrical notes

- **Buttons:** active‑LOW, internal pull‑ups enabled, switch to GND. Software lock‑out is 200 ms.
- **Encoders:** A/B lines use internal pull‑ups and any‑edge interrupts; common pin to GND. Add 10 nF to GND on A/B if your encoders are noisy.
- **Displays:** four GC9A01 panels share SCK, MOSI, DC and RST; each has its own CS. MISO is not used. CS lines idle high; the driver toggles CS manually.
- **SPI:** SPI2_HOST, mode 0, 10 MHz, DMA auto.
- **Power:** panels run from 3.3 V. For portable use the prototype uses a battery with a DC‑DC boost module feeding the dev board (see photo).

## Display orientation

The init sequence sets MADCTL = `0x88` (vertical flip, BGR) and inversion ON, so text and the bottom basis badge appear upright with the panels mounted as in the photo. Change `0x36` data in `display_gc9a01.cpp` if you mount them differently.
