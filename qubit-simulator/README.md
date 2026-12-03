# Qubit — Portable 2‑Qubit Quantum State Simulator

[![CI](https://github.com/ahmedengineer-seecs/Embedded-System-Projects/actions/workflows/qubit-simulator.yml/badge.svg)](https://github.com/ahmedengineer-seecs/Embedded-System-Projects/actions/workflows/qubit-simulator.yml)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.x-red)
![Target](https://img.shields.io/badge/target-ESP32--S3-blue)
![Power](https://img.shields.io/badge/power-18650%20Li--Ion%20%2B%20USB--C-orange)
![License](https://img.shields.io/badge/license-MIT-green)

A standalone, **battery-powered** physical instrument for exploring two-qubit quantum mechanics. Built on an **ESP32‑S3**, it uses tactile gate keys and two rotary dials to prepare quantum states, and **four round GC9A01 displays** to show the live probability and phase of each basis state — |00⟩, |01⟩, |10⟩, |11⟩. It runs 8–9 hours on a rechargeable 18650 cell with USB‑C charging.

<p align="center">
  <img src="docs/media/hardware-build.png" width="320" alt="Hardware build on veroboard"/>
</p>

▶ **[Watch the hardware demo](docs/media/demo.mp4)** · 🔌 **[Schematic (Cirkit Designer)](https://app.cirkitdesigner.com/project/ede57d0e-31d1-4067-9aa0-cbb254000c05)** · 🧪 **[Wokwi simulation](https://wokwi.com/projects/479199751001455617)** · 📘 **[User manual (PDF)](docs/2-Qubit_Quantum_State_Simulator_User_Manual.pdf)** · 🔋 **[Power system report (PDF)](docs/Battery_Management_Power_System_Report.pdf)**

---

## Table of Contents

- [Features](#features)
- [How to Read the Displays](#how-to-read-the-displays)
- [Controls](#controls)
- [Guided Experiments](#guided-experiments)
- [Hardware](#hardware)
- [Power System & Battery Management](#power-system--battery-management)
- [Build & Flash](#build--flash)
- [Project Structure](#project-structure)
- [How It Works](#how-it-works)
- [Testing](#testing)
- [Care & Specifications](#care--specifications)
- [Roadmap](#roadmap)
- [License](#license)

## Features

- Full 2‑qubit state‑vector simulation (4 complex amplitudes, single‑precision floats)
- Gates: **H, X, Y, Z** on the selected qubit, and **CNOT** (control Q0 → target Q1)
- **Continuous rotation** with two rotary encoders: θ (amplitude, Ry‑style) and φ (phase, Rz‑style)
- **Measurement collapse** using the hardware RNG (`esp_random`) with Born‑rule probabilities
- Four 240×240 round IPS displays, one per basis state, with 3 colour palettes (Woodland, Garden, Night)
- **Fully portable:** 18650 Li‑Ion cell, USB‑C charging with protection, boost‑then‑regulate 3.3 V rail
- Interrupt‑driven quadrature decoding with detent filtering; 200 ms lock‑out button debouncing
- Optional serial control: type the command letters in a terminal
- Host‑side unit tests for the quantum engine, plus GitHub Actions CI

## How to Read the Displays

A 2‑qubit register is a superposition of four basis states:

```
|ψ⟩ = α|00⟩ + β|01⟩ + γ|10⟩ + δ|11⟩
```

Each screen shows one amplitude:

| Display | Basis | (Q0, Q1) | Probability |
|---|---|---|---|
| Top‑left | \|00⟩ | 0, 0 | \|α\|² |
| Top‑right | \|01⟩ | 0, 1 | \|β\|² |
| Bottom‑left | \|10⟩ | 1, 0 | \|γ\|² |
| Bottom‑right | \|11⟩ | 1, 1 | \|δ\|² |

- **Inner disk area = probability.** The filled area is the chance of collapsing to that state on measurement. The four areas always sum to 100 %.
- **Needle = phase.** 12 o'clock (up) = 0° (+1), 3 o'clock = 90° (+i), 6 o'clock = 180° (−1), 9 o'clock = 270° (−i).

## Controls

### Buttons (9) — active‑LOW, internal pull‑ups

| Key | GPIO | Function |
|---|---|---|
| **T** | 8 | Toggle the active target qubit (Q0 ↔ Q1) for H/X/Y/Z and the dials |
| **H** | 4 | Hadamard — equal superposition on the active qubit |
| **X** | 5 | Pauli‑X — bit flip (swaps \|0⟩ and \|1⟩ amplitudes) |
| **Y** | 6 | Pauli‑Y — bit flip combined with a 90° phase shift |
| **Z** | 7 | Pauli‑Z — phase flip (\|1⟩ phase shifts 180°) |
| **CNOT** | 18 | Flip Q1 if Q0 = 1 (swaps \|10⟩ ↔ \|11⟩) |
| **M** | 15 | Measure — collapse to one basis state at 100 % |
| **R** | 16 | Reset to \|00⟩ (100 %, 0° phase) and select Q0 |
| **C** | 17 | Cycle colour palette |

### Rotary dials (2)

| Dial | GPIO (CLK / DT) | Function | Step |
|---|---|---|---|
| Probability (θ) | 9 / 10 | Smoothly balances amplitude between \|0⟩ and \|1⟩ of the active qubit (continuous Ry) | 5° per detent |
| Phase (φ) | 11 / 12 | Smoothly rotates the relative phase of the active qubit (continuous Rz) | 15° per detent |

**Serial control:** the keys `H X Y Z M R C N T` (case‑insensitive, `N` = CNOT) work in the serial monitor too.

## Guided Experiments

**1. Uniform superposition**
1. Press **R** to reset to \|00⟩.
2. With Q0 active, press **H** — \|00⟩ and \|10⟩ each show 50 %.
3. Press **T** to select Q1, then **H** again — all four screens show 25 %.

**2. Entanglement — Bell state \|Φ+⟩ = (\|00⟩ + \|11⟩)/√2**
1. Press **R**, then **H** on Q0 (50 % \|00⟩, 50 % \|10⟩).
2. Press **CNOT** — the \|10⟩ probability moves to \|11⟩; only \|00⟩ and \|11⟩ stay lit at 50 % each.
3. Press **M** repeatedly (re‑creating the state each time). The result is always \|00⟩ or \|11⟩, never \|01⟩ or \|10⟩: perfectly correlated outcomes.

**3. Phase shift and interference**
1. Press **R**, then **H** (50 % \|00⟩, 50 % \|10⟩).
2. Press **Z** (or turn the phase dial 180°). The \|10⟩ needle swings down to 180°.
3. Press **H** again. Destructive interference sends \|00⟩ to 0 % and \|10⟩ to 100 %.

The full operating guide is in the [user manual](docs/2-Qubit_Quantum_State_Simulator_User_Manual.pdf).

## Hardware

| Part | Qty | Notes |
|---|---|---|
| ESP32‑S3 DevKitC‑1 | 1 | Display uses GPIO 38/40/41/48; GPIO 35–37 untouched, so Octal‑PSRAM modules are fine |
| GC9A01 1.28" round IPS TFT (SPI, 240×240) | 4 | Shared SCK/MOSI/DC/RST, individual CS |
| Tactile push buttons | 9 | |
| Quadrature rotary encoders (detented) | 2 | |
| Panasonic CGR18650A Li‑Ion cell (3.7 V, 2250 mAh) | 1 | |
| TP4056 USB‑C charger module with DW01A + FS8205A protection | 1 | |
| 5 V DC‑DC step‑up (boost) converter | 1 | |
| LD1117V33 (TO‑220) 3.3 V LDO | 1 | |
| 100 µF low‑ESR electrolytic capacitor, 16 V/25 V | 1 | LDO output stabilisation |
| SPDT slide switch | 1 | Main power / charge isolation |
| Veroboard, terminal block, wire | — | |

### Display wiring (shared SPI bus)

| Signal | GPIO |
|---|---|
| SCK | 40 |
| MOSI (SDA) | 38 |
| DC | 41 |
| RST (shared by all 4 panels) | 48 |
| CS — \|00⟩ (top‑left) | 1 |
| CS — \|01⟩ (top‑right) | 2 |
| CS — \|10⟩ (bottom‑left) | 21 |
| CS — \|11⟩ (bottom‑right) | 20 |

VCC and BLK of every panel go to the regulated 3.3 V rail. Pin assignments live in [`main/bsp_pins.h`](main/bsp_pins.h). More detail: [`docs/hardware.md`](docs/hardware.md).

## Power System & Battery Management

A single 18650 cell swings from 4.20 V (full) to 3.00 V (cut‑off). The LD1117V33 needs about 1.1 V of headroom, so wiring the cell straight to it would brown out below roughly 4.1 V. The design therefore uses a **boost‑then‑regulate** chain:

```
USB-C 5V ──► TP4056 charger + DW01A protection ◄──► 18650 cell
                         │
                         ▼
               Main power switch (SPDT)
                         │
                         ▼
        5V DC-DC boost ──► LD1117V33 LDO ──► 100 µF ──► clean 3.3 V rail
                                                          ├─ ESP32‑S3
                                                          └─ 4 × GC9A01
```

| Stage | Role |
|---|---|
| TP4056 + DW01A + FS8205A | CC/CV charging to 4.20 V; over‑charge, over‑discharge (2.5 V UVLO) and short‑circuit protection |
| SPDT slide switch | Isolates the load while charging so the TP4056 detects end of charge correctly |
| 5 V boost converter | Holds a constant 5 V bus as the cell discharges to 3.0 V, removing LDO dropout |
| LD1117V33 | Strips switching ripple and delivers a clean 3.3 V (800 mA max) |
| 100 µF output capacitor | Loop stability for the LDO; absorbs start‑up current spikes from the backlights and ESP32‑S3 |

**Power budget (3.3 V rail)**

| Load | Current | Power |
|---|---|---|
| ESP32‑S3 (240 MHz, Wi‑Fi/BT off) | ~85 mA | 280.5 mW |
| 4 × GC9A01 (logic + backlight) | ~90 mA | 297.0 mW |
| 9 buttons + 2 encoders | < 2 mA | 6.6 mW |
| **Total** | **~177 mA** | **~584 mW** |

With about 72 % combined conversion efficiency, the draw from the cell is roughly 220 mA, giving an estimated runtime of (2250 mAh × 0.85) / 220 mA ≈ **8.7 hours**.

**Validation results**

| Test | Result | Status |
|---|---|---|
| Regulated output accuracy (multimeter) | 3.30 V DC, within ±1 % | PASS |
| Rail isolation / short check | An initial 34.4 Ω veroboard bridge was found and cleared; the rail now reads kΩ/OL | PASS |
| Load transient (cold start, all 4 LCDs + ESP32‑S3) | No brownout resets | PASS |
| USB‑C charge termination | Red LED while charging, then blue/green at 4.20 V | PASS |

Full details: [`docs/power-system.md`](docs/power-system.md) and the [power system report (PDF)](docs/Battery_Management_Power_System_Report.pdf).

**Charging:** slide the power switch **OFF**, plug in any 5 V USB‑C source, and wait for the LED to turn blue/green (about 2.5–3 hours from empty). Unplug before switching the unit back ON.

## Build & Flash

Requires [ESP‑IDF v5.x](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/).

```bash
git clone https://github.com/ahmedengineer-seecs/Embedded-System-Projects.git
cd Embedded-System-Projects/qubit-simulator
idf.py set-target esp32s3
idf.py build
idf.py -p <PORT> flash monitor
```

On boot the firmware initialises the SPI bus, resets all four panels together, and shows \|00⟩ at 100 %.

## Project Structure

```
qubit-simulator/
├── CMakeLists.txt             # ESP-IDF project file
├── main/
│   ├── main.cpp               # app_main: control loop, command dispatch
│   ├── quantum_engine.{h,cpp} # 2-qubit state vector, gates, measurement
│   ├── display_gc9a01.{h,cpp} # GC9A01 driver + software rasteriser
│   ├── input_manager.{h,cpp}  # button polling, encoder ISR decoding
│   └── bsp_pins.h             # board pin map
├── test/host/                 # off-target unit tests for the engine
├── docs/                      # hardware, power, architecture, manuals, media
└── (CI workflow at repo root: .github/workflows/qubit-simulator.yml)
```

## How It Works

Basis ordering is `|q0 q1⟩`, i.e. index = `2·q0 + q1`, so Q0 is the most significant bit.

- **Single‑qubit gates** act on amplitude pairs: Q0 pairs (\|00⟩,\|10⟩) and (\|01⟩,\|11⟩); Q1 pairs (\|00⟩,\|01⟩) and (\|10⟩,\|11⟩).
- **CNOT** (control Q0, target Q1) swaps \|10⟩ ↔ \|11⟩.
- **Dial θ** applies a real rotation `[[cos θ/2, −sin θ/2],[sin θ/2, cos θ/2]]`; **dial φ** multiplies the \|1⟩ component of the active qubit by `e^{iφ}`.
- The state is renormalised after every operation to guard against float drift.
- **Rendering:** each panel draws a disc of radius `106·√P` (so area ∝ probability) with a needle at angle `phase − 90°`, so zero phase points up.

More detail: [`docs/architecture.md`](docs/architecture.md).

## Testing

The engine has no hardware dependencies and is tested on the host:

```bash
make -C test/host test
```

Tests cover gate identities (H·H = I, HZH = X), Y\|0⟩ = i\|1⟩, Bell‑state generation, norm preservation, and measurement collapse. CI also builds the firmware for ESP32‑S3.

## Care & Specifications

| Parameter | Specification |
|---|---|
| Quantum architecture | 2‑qubit complex state‑vector engine (4 basis states) |
| Displays | 4 × circular IPS TFT, 240 × 240 px |
| Controls | 9 keys + 2 quadrature rotary encoders |
| Battery | 18650 Li‑Ion, ~8–9 h runtime |
| Charging input | 5 V DC via USB‑C |

- Clean the screens with a dry microfibre cloth and avoid pressing on the glass edges.
- Keep dry and below 45 °C.
- For storage longer than a month, charge to 50–70 % and leave the switch OFF.

## Roadmap

- [ ] Raise the SPI clock above 10 MHz and update only changed panels (faster refresh)
- [ ] Battery level indicator on screen
- [ ] Bloch‑sphere / entanglement indicator view
- [ ] More gates (S, T, CZ, SWAP)
- [ ] 3D‑printed enclosure and a front‑panel PCB

## License

MIT — see [LICENSE](LICENSE).
