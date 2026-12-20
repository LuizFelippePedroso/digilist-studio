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
        { 0, 2, 3, 5, 7, 9, 11 },      // Melodic Minor
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } };   // Chromatic
    return t;
}

// n-esima nota do acorde acima (n > 0) ou abaixo (n < 0) da nota cantada
inline int chordNote (int sungNote, int root, int type, int n)
{
    static const std::vector<std::vector<int>> chords {
        { 0, 4, 7 }, { 0, 4, 7, 11 }, { 0, 3, 7 }, { 0, 3, 7, 10 }, { 0, 4, 7, 10 },
        { 0, 3, 6, 10 }, { 0, 3, 6, 9 }, { 0, 4, 8, 10 }, { 0, 5, 7 }, { 0, 5, 7, 10 } };
    const int direction = n > 0 ? 1 : -1;
    int note = sungNote;
    for (int left = std::abs (n); left > 0;)
    {
        note += direction;
        for (int tone : chords[(size_t) type])
            if (((note - root - tone) % 12 + 12) % 12 == 0) { --left; break; }
    }
    return note;
}

// Referencia de afinacao (La 4). E reajustada no inicio de cada bloco de audio, entao varias instancias nao se misturam.
inline thread_local float gRefA4 = 440.0f;
inline float hzToMidi (float hz)   { return 69.0f + 12.0f * std::log2 (hz / gRefA4); }
inline float midiToHz (float midi) { return gRefA4 * std::pow (2.0f, (midi - 69.0f) / 12.0f); }

// Posicoes do seletor de intervalo, contadas em graus da escala (100 = uma oitava)
constexpr int kNumIntervals = 13;
constexpr int kIntervalSteps[kNumIntervals] = { -100, -5, -4, -3, -2, 0, 2, 3, 4, 5, 100, -200, 200 };

// Recebe a nota cantada e devolve a nota da harmonia, sempre dentro da escala
inline int harmonyNote (int sungNote, int key, int scaleIndex, int steps)
{
    const auto& scale = scaleTable()[(size_t) scaleIndex];
    const int size = (int) scale.size();
    if (steps == 100)  steps = size;
    if (steps == -100) steps = -size;
    if (steps == 200)  steps = 2 * size;
    if (steps == -200) steps = -2 * size;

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
