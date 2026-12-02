#include "quantum_engine.h"
#include <math.h>
#include "esp_random.h"

namespace {
    constexpr float INV_SQRT2 = 0.70710678118f;
    constexpr float EPSILON   = 1e-8f;
}

QuantumEngine::QuantumEngine() {
    resetToGround();
}

void QuantumEngine::resetToGround() {
    state_[0] = {1.0f, 0.0f}; // 100% |00>
    state_[1] = {0.0f, 0.0f};
    state_[2] = {0.0f, 0.0f};
    state_[3] = {0.0f, 0.0f};
}

ComplexAmp QuantumEngine::add(const ComplexAmp &a, const ComplexAmp &b) {
    return {a.re + b.re, a.im + b.im};
}

ComplexAmp QuantumEngine::sub(const ComplexAmp &a, const ComplexAmp &b) {
    return {a.re - b.re, a.im - b.im};
}

ComplexAmp QuantumEngine::mul(const ComplexAmp &a, const ComplexAmp &b) {
    return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}

ComplexAmp QuantumEngine::scale(const ComplexAmp &a, float k) {
    return {a.re * k, a.im * k};
}

float QuantumEngine::normSquared(const ComplexAmp &a) {
    return (a.re * a.re) + (a.im * a.im);
}

void QuantumEngine::normalize() {
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        sum += normSquared(state_[i]);
    }
    float norm = sqrtf(sum);
    if (norm < EPSILON) {
        resetToGround();
        return;
    }
    float invNorm = 1.0f / norm;
    for (int i = 0; i < 4; ++i) {
        state_[i].re *= invNorm;
        state_[i].im *= invNorm;
    }
}

void QuantumEngine::applySingleQubitGate(char gate, int targetQubit) {
    int pairs[2][2];
    if (targetQubit == 0) {
        // Control bit pairings: (|00>, |10>) and (|01>, |11>)
        pairs[0][0] = 0; pairs[0][1] = 2;
        pairs[1][0] = 1; pairs[1][1] = 3;
    } else {
        // Target bit pairings: (|00>, |01>) and (|10>, |11>)
        pairs[0][0] = 0; pairs[0][1] = 1;
        pairs[1][0] = 2; pairs[1][1] = 3;
    }

    for (int k = 0; k < 2; ++k) {
        ComplexAmp a = state_[pairs[k][0]];
        ComplexAmp b = state_[pairs[k][1]];
        ComplexAmp outA{}, outB{};

        switch (gate) {
            case 'X':
                outA = b;
                outB = a;
                break;
            case 'Y':
                outA = {b.im, -b.re};  // -i * b
                outB = {-a.im, a.re};  //  i * a
                break;
            case 'Z':
                outA = a;
                outB = {-b.re, -b.im}; // -b
                break;
            case 'H':
            default:
                outA = scale(add(a, b), INV_SQRT2);
                outB = scale(sub(a, b), INV_SQRT2);
                break;
        }
        state_[pairs[k][0]] = outA;
        state_[pairs[k][1]] = outB;
    }
    normalize();
}

void QuantumEngine::applyCNOT() {
    // Standard Quantum Computing Ordering: Control=Q0, Target=Q1
    // Swaps |10> <-> |11>
    ComplexAmp temp = state_[2];
    state_[2] = state_[3];
    state_[3] = temp;
    normalize();
}

int QuantumEngine::measureCollapse() {
    float draw = (float)(esp_random() % 1000000) / 1000000.0f;
    float cumulative = 0.0f;
    int selected = 0;

    for (int i = 0; i < 4; ++i) {
        cumulative += normSquared(state_[i]);
        if (draw <= cumulative) {
            selected = i;
            break;
        }
    }

    for (int i = 0; i < 4; ++i) {
        state_[i] = (i == selected) ? ComplexAmp{1.0f, 0.0f} : ComplexAmp{0.0f, 0.0f};
    }
    return selected;
}

void QuantumEngine::rotateContinuous(int targetQubit, float deltaTheta, float deltaPhi) {
    int pairs[2][2];
    if (targetQubit == 0) {
        pairs[0][0] = 0; pairs[0][1] = 2;
        pairs[1][0] = 1; pairs[1][1] = 3;
    } else {
        pairs[0][0] = 0; pairs[0][1] = 1;
        pairs[1][0] = 2; pairs[1][1] = 3;
    }

    if (fabsf(deltaTheta) > EPSILON) {
        float halfTheta = deltaTheta * 0.5f;
        ComplexAmp rot[2][2] = {
            { {cosf(halfTheta), 0.0f}, {-sinf(halfTheta), 0.0f} },
            { {sinf(halfTheta), 0.0f}, { cosf(halfTheta), 0.0f} }
        };
        for (int k = 0; k < 2; ++k) {
            ComplexAmp a0 = state_[pairs[k][0]];
            ComplexAmp b0 = state_[pairs[k][1]];
            state_[pairs[k][0]] = add(mul(rot[0][0], a0), mul(rot[0][1], b0));
            state_[pairs[k][1]] = add(mul(rot[1][0], a0), mul(rot[1][1], b0));
        }
    }

    if (fabsf(deltaPhi) > EPSILON) {
        ComplexAmp phaseShift = {cosf(deltaPhi), sinf(deltaPhi)};
        for (int k = 0; k < 2; ++k) {
            state_[pairs[k][1]] = mul(state_[pairs[k][1]], phaseShift);
        }
    }
    normalize();
}

float QuantumEngine::getProbability(uint8_t index) const {
    if (index >= 4) return 0.0f;
    return normSquared(state_[index]);
}

float QuantumEngine::getPhase(uint8_t index) const {
    if (index >= 4 || normSquared(state_[index]) < EPSILON) return 0.0f;
    return atan2f(state_[index].im, state_[index].re);
}

void QuantumEngine::getStateAmplitudes(ComplexAmp outAmps[4]) const {
    for (int i = 0; i < 4; ++i) {
        outAmps[i] = state_[i];
    }
}