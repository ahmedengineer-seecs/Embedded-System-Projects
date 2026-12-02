// Host unit tests for QuantumEngine (no hardware required).
#include "quantum_engine.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

static uint32_t g_rand = 0;
extern "C++" uint32_t esp_random(void) { return g_rand; }

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); ++failures; } } while (0)
static bool near(float a, float b, float tol = 1e-4f) { return std::fabs(a - b) < tol; }

static float total(const QuantumEngine &q) {
    float s = 0; for (int i = 0; i < 4; ++i) s += q.getProbability(i); return s;
}

int main() {
    { QuantumEngine q;
      CHECK(near(q.getProbability(0), 1.f), "ground state is |00>"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 0);
      CHECK(near(q.getProbability(0), 0.5f) && near(q.getProbability(2), 0.5f), "H on Q0 -> |00>,|10> at 50%"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 1);
      CHECK(near(q.getProbability(0), 0.5f) && near(q.getProbability(1), 0.5f), "H on Q1 -> |00>,|01> at 50%"); }

    { QuantumEngine q; q.applySingleQubitGate('X', 0);
      CHECK(near(q.getProbability(2), 1.f), "X on Q0 -> |10>"); }

    { QuantumEngine q; q.applySingleQubitGate('X', 1);
      CHECK(near(q.getProbability(1), 1.f), "X on Q1 -> |01>"); }

    { QuantumEngine q; q.applySingleQubitGate('Y', 1);   // Y|0> = i|1>
      ComplexAmp a[4]; q.getStateAmplitudes(a);
      CHECK(near(a[1].re, 0.f) && near(a[1].im, 1.f), "Y|0> = i|1>"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 0); q.applyCNOT();   // CNOT(Q0->Q1) on |+>|0>
      CHECK(near(q.getProbability(0), 0.5f) && near(q.getProbability(3), 0.5f),
            "H(Q0)+CNOT -> Bell state (|00>+|11>)/sqrt2"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 0); q.applySingleQubitGate('H', 0);
      CHECK(near(q.getProbability(0), 1.f), "H*H = I"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 0); q.applySingleQubitGate('Z', 0); q.applySingleQubitGate('H', 0);
      CHECK(near(q.getProbability(2), 1.f), "HZH = X"); }

    { QuantumEngine q; q.rotateContinuous(0, (float)M_PI, 0.f);        // theta = pi -> full flip
      CHECK(near(q.getProbability(2), 1.f, 1e-3f), "rotate theta=pi on Q0 flips to |10>"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 1);
      for (int i = 0; i < 500; ++i) q.rotateContinuous(i & 1, 0.0873f, 0.2618f);
      CHECK(near(total(q), 1.f, 1e-3f), "norm preserved after 500 rotations"); }

    { QuantumEngine q; q.applySingleQubitGate('H', 0); q.applyCNOT();
      g_rand = 900000; int r = q.measureCollapse();                   // draw 0.9 -> upper basis
      CHECK(r == 3 && near(q.getProbability(3), 1.f), "measurement collapses to sampled basis state"); }

    printf(failures ? "%d test(s) failed\n" : "All engine tests passed\n", failures);
    return failures ? 1 : 0;
}
