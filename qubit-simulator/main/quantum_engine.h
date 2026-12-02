#pragma once
#include <stdint.h>

struct ComplexAmp {
    float re;
    float im;
};

class QuantumEngine {
public:
    QuantumEngine();

    void resetToGround();
    void applySingleQubitGate(char gate, int targetQubit);
    void applyCNOT();
    int  measureCollapse(); // Returns collapsed state index: 0, 1, 2, or 3
    void rotateContinuous(int targetQubit, float deltaTheta, float deltaPhi);

    float getProbability(uint8_t index) const;
    float getPhase(uint8_t index) const;
    void  getStateAmplitudes(ComplexAmp outAmps[4]) const;

private:
    ComplexAmp state_[4]; // Basis vectors: |00>, |01>, |10>, |11>

    void normalize();
    static ComplexAmp add(const ComplexAmp &a, const ComplexAmp &b);
    static ComplexAmp sub(const ComplexAmp &a, const ComplexAmp &b);
    static ComplexAmp mul(const ComplexAmp &a, const ComplexAmp &b);
    static ComplexAmp scale(const ComplexAmp &a, float k);
    static float normSquared(const ComplexAmp &a);
};