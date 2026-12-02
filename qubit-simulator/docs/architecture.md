# Firmware Architecture

```
            ┌────────────┐  commands  ┌────────────────┐
 buttons ──▶│            │───────────▶│ QuantumEngine  │
 encoders ─▶│InputManager│  Δθ, Δφ    │ (4 × complex)  │
 UART ─────▶│   + main   │            └───────┬────────┘
            └────────────┘                    │ P, phase
                                              ▼
                                     ┌────────────────┐
                                     │ DisplayManager │──SPI──▶ 4 × GC9A01
                                     └────────────────┘
```

## Modules

| Module | Responsibility |
|---|---|
| `main.cpp` | Initialises subsystems; 100 Hz cooperative loop polling buttons, encoders and the serial console; dispatches commands; triggers a redraw after any state change. |
| `quantum_engine` | State vector of four complex amplitudes for the basis states 00, 01, 10, 11. Gates, CNOT, continuous rotation, Born‑rule measurement, renormalisation. No hardware dependencies other than `esp_random()`. |
| `input_manager` | Button scan with per‑button lock‑out debounce. Encoder decoding in an IRAM ISR using a transition decoder and a "quarter‑step" accumulator that only emits a click at the detent (rest) position. `pollEncoders()` returns and clears pending clicks inside a critical section. |
| `display_gc9a01` | One 240×240 RGB565 framebuffer (~112 KB). Software primitives (circle, triangle, rounded rect, 5×7 glyphs). The framebuffer is rendered for each panel in turn and pushed over SPI with manual CS. |
| `bsp_pins.h` | Single source of truth for pin assignments. |

## Rendering a basis state

1. Fill background, draw empty disc (r = 106) and outline ring (r = 110).
2. Fill disc of radius `106·√P`.
3. Draw needle at `phase − π/2` (so zero phase points up), length `radius − 5`.
4. Draw the basis‑state badge (e.g. 01) and push the buffer.

## Known limitations

- Redraw of all four panels takes a few hundred ms at 10 MHz SPI; fast encoder spinning will queue clicks (they accumulate and are applied together).
- The display shows per‑basis probability and phase only; it does not visualise entanglement directly.
- Measurement uses `esp_random() % 1000000`, which is more than adequate for a demo but has a tiny modulo bias.
