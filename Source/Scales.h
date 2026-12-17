// Notas, escalas e calculo da nota de harmonia
#pragma once
#include <cmath>
#include <vector>

namespace digi
{
inline const std::vector<std::vector<int>>& scaleTable()
{
    static const std::vector<std::vector<int>> t {
        { 0, 2, 4, 5, 7, 9, 11 },      // Major
        { 0, 2, 3, 5, 7, 8, 10 },      // Minor
        { 0, 2, 4, 6, 8, 10 },         // Whole Tone
        { 0, 2, 3, 5, 6, 8, 9, 11 },   // Diminished
        { 0, 3, 5, 6, 7, 10 },         // Blues
        { 0, 2, 3, 5, 7, 9, 10 },      // Dorian
        { 0, 2, 3, 5, 7, 8, 11 },      // Harmonic Minor
        { 0, 2, 3, 5, 7, 9, 11 } };    // Melodic Minor
    return t;
}

inline float hzToMidi (float hz)   { return 69.0f + 12.0f * std::log2 (hz / 440.0f); }
inline float midiToHz (float midi) { return 440.0f * std::pow (2.0f, (midi - 69.0f) / 12.0f); }

// Posicoes do seletor de intervalo, contadas em graus da escala (100 = uma oitava)
constexpr int kNumIntervals = 11;
constexpr int kIntervalSteps[kNumIntervals] = { -100, -5, -4, -3, -2, 0, 2, 3, 4, 5, 100 };

// Recebe a nota cantada e devolve a nota da harmonia, sempre dentro da escala
inline int harmonyNote (int sungNote, int key, int scaleIndex, int steps)
{
    const auto& scale = scaleTable()[(size_t) scaleIndex];
    const int size = (int) scale.size();
    if (steps == 100)  steps = size;
    if (steps == -100) steps = -size;

    // Acha o grau da escala mais proximo da nota cantada
    int bestDegree = 0, bestDistance = 1000;
    for (int degree = -size; degree <= 11 * size; ++degree)
    {
        const int octave = (int) std::floor ((double) degree / size);
        const int note = key + 12 * octave + scale[(size_t) (degree - octave * size)];
        const int distance = std::abs (note - sungNote);
        if (distance < bestDistance) { bestDistance = distance; bestDegree = degree; }
    }

    const int degree = bestDegree + steps;
    const int octave = (int) std::floor ((double) degree / size);
    return key + 12 * octave + scale[(size_t) (degree - octave * size)];
}
}
