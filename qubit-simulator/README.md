# Qubit — A Physical 2‑Qubit Quantum Simulator

[![CI](https://github.com/<YOUR_USERNAME>/qubit-simulator/actions/workflows/build.yml/badge.svg)](https://github.com/<YOUR_USERNAME>/qubit-simulator/actions)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.x-red)
![Target](https://img.shields.io/badge/target-ESP32--S3-blue)
![License](https://img.shields.io/badge/license-MIT-green)

A hands‑on, tactile 2‑qubit quantum computer *simulator* running on an **ESP32‑S3**. Push buttons apply quantum gates, two rotary encoders continuously rotate the state, and **four round GC9A01 LCDs** show the probability and phase of each basis state — |00⟩, |01⟩, |10⟩, |11⟩ — in real time.

<p align="center">
  <img src="docs/media/hardware-build.png" width="320" alt="Hardware build on perfboard"/>
</p>

▶ **[Watch the hardware demo](docs/media/demo.mp4)** · 🔌 **[Schematic (Cirkit Designer)](https://app.cirkitdesigner.com/project/ede57d0e-31d1-4067-9aa0-cbb254000c05)** · 🧪 **[Wokwi simulation](https://wokwi.com/projects/479199751001455617)**

---

## Features

- Full 2‑qubit state‑vector simulation (4 complex amplitudes, single‑precision floats)
- Gates: **H, X, Y, Z**, **CNOT** (control Q0 → target Q1)
- **Continuous rotation** via encoders: *θ* (probability / Ry‑style) and *φ* (phase)
- **Measurement collapse** using the hardware RNG (`esp_random`), with Born‑rule probabilities
- Four 240×240 round displays, one per basis state:
  - circle radius ∝ √P (so area ∝ probability)
  - needle angle = phase of the amplitude
- 3 colour palettes (Woodland, Garden, Night), switchable at runtime
- Interrupt‑driven quadrature decoding with detent filtering; 200 ms lock‑out button debouncing
- Optional serial control: type the command letters in the terminal (handy without the front panel)
- Host‑side unit tests for the quantum engine + GitHub Actions CI

## Controls

| Control | GPIO | Action |
|---|---|---|
| Button **H** | 4 | Hadamard on active qubit |
| Button **X** | 5 | Pauli‑X |
| Button **Y** | 6 | Pauli‑Y |
| Button **Z** | 7 | Pauli‑Z |
| Button **M** | 15 | Measure (collapse to a basis state) |
| Button **R** | 16 | Reset to \|00⟩ |
| Button **C** | 17 | Cycle colour palette |
| Button **CNOT** | 18 | Controlled‑NOT (Q0 control, Q1 target) |
| Button **TARG** | 8 | Toggle active qubit (Q0 ↔ Q1) |
| Encoder 1 (CLK/DT) | 9 / 10 | Rotate probability (θ), 5° per detent |
| Encoder 2 (CLK/DT) | 11 / 12 | Rotate phase (φ), 15° per detent |

Serial keys (case‑insensitive): `H X Y Z M R C N T` map to the buttons above (`N` = CNOT, `T` = toggle target).

All buttons are active‑LOW with internal pull‑ups — wire each between the GPIO and GND.

## Hardware

| Part | Qty | Notes |
|---|---|---|
| ESP32‑S3 dev board | 1 | Uses GPIO 38/40/41/48 for display; GPIO 35–37 are untouched, so Octal‑PSRAM modules are fine |
| GC9A01 1.28" round TFT (SPI, 240×240) | 4 | Share SCK/MOSI/DC/RST; individual CS |
| Tactile push buttons | 9 | |
| Quadrature rotary encoders (with detents) | 2 | |
| Battery + DC‑DC boost/charger module | 1 | For portable use (see photo) |
| Perfboard / vero board, terminal block, wire | — | |

### Display wiring (shared SPI bus)

| Signal | GPIO |
|---|---|
| SCK | 40 |
| MOSI (SDA) | 38 |
| DC | 41 |
| RST (shared, all 4 panels) | 48 |
| CS – \|00⟩ (top‑left) | 1 |
| CS – \|01⟩ (top‑right) | 2 |
| CS – \|10⟩ (bottom‑left) | 21 |
| CS – \|11⟩ (bottom‑right) | 20 |

VCC → 3.3 V, GND → GND on every panel. Pin assignments live in one place: [`main/bsp_pins.h`](main/bsp_pins.h).

See [`docs/hardware.md`](docs/hardware.md) for the full schematic reference and build notes.

## Build & Flash

Requires [ESP-IDF v5.x](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/).

```bash
git clone https://github.com/<YOUR_USERNAME>/qubit-simulator.git
cd qubit-simulator
idf.py set-target esp32s3
idf.py build
idf.py -p <PORT> flash monitor
```

On boot the firmware initialises the SPI bus, resets all four panels together, and draws |00⟩ = 100 %.

## Project Structure

```
qubit-simulator/
├── CMakeLists.txt            # ESP-IDF project file
├── main/
│   ├── main.cpp              # app_main: control loop, command dispatch
│   ├── quantum_engine.{h,cpp}# 2-qubit state vector, gates, measurement
│   ├── display_gc9a01.{h,cpp}# GC9A01 driver + software rasteriser
│   ├── input_manager.{h,cpp} # button polling, encoder ISR decoding
│   └── bsp_pins.h            # board pin map
├── test/host/                # off-target unit tests for the engine
├── docs/                     # hardware notes, theory, media
└── .github/workflows/        # CI (firmware build + host tests)
```

## How It Works

Basis ordering is `|q0 q1⟩`, i.e. index = `2·q0 + q1`, so Q0 is the most‑significant bit.

- **Single‑qubit gates** act on amplitude pairs: Q0 pairs (|00⟩,|10⟩) and (|01⟩,|11⟩); Q1 pairs (|00⟩,|01⟩) and (|10⟩,|11⟩).
- **CNOT** (control Q0, target Q1) swaps |10⟩ ↔ |11⟩.
- **Encoder θ** applies a real rotation `[[cos θ/2, −sin θ/2],[sin θ/2, cos θ/2]]`; **encoder φ** multiplies the |1⟩ component of the active qubit by `e^{iφ}`.
- After every operation the state is renormalised to guard against float drift.
- **Display:** each panel draws a filled disc of radius `106·√P` with a needle at angle `phase − 90°` (phase 0 points up).

More detail: [`docs/architecture.md`](docs/architecture.md).

## Testing

The engine is hardware‑independent and tested on the host:

```bash
make -C test/host test
```

Tests cover gate identities (H·H = I, HZH = X), Y|0⟩ = i|1⟩, Bell‑state generation, norm preservation, and measurement collapse.

## Simulation

Try it without hardware in the [Wokwi project](https://wokwi.com/projects/479199751001455617).

## Roadmap

- [ ] Raise SPI clock above 10 MHz and push only changed panels (faster refresh)
- [ ] Bloch‑sphere / entanglement indicator view
- [ ] Additional gates (S, T, CZ, SWAP)
- [ ] 3D‑printed enclosure and front‑panel PCB

## License

MIT — see [LICENSE](LICENSE).
