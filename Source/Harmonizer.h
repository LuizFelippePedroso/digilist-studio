// Motor de harmonia: muda a altura da voz preservando o timbre (TD-PSOLA)
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "PitchDetector.h"
#include "Scales.h"

namespace digi
{
class Harmonizer
{
public:
    static constexpr int kVoices = 4;

    // Uma amostra de saida: a sua voz corrigida, as 4 harmonias e o quanto ha de nota
    struct Frame { float corrected = 0.0f; std::array<float, kVoices> voice {}; float gain = 0.0f; };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        maxPeriod = (int) (sampleRate / 80.0);          // nota mais grave: 80 Hz
        latency = maxPeriod * 9 / 4;
        hop = std::max (64, (int) (sampleRate / 170.0));
        detector.prepare (sampleRate, maxPeriod);
        input.assign (size, 0.0f);
        for (auto& s : shifters) s.output.assign (size, 0.0f);
        frame.assign ((size_t) detector.frameSize(), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill (input.begin(), input.end(), 0.0f);
        for (auto& s : shifters)
        {
            std::fill (s.output.begin(), s.output.end(), 0.0f);
            s.synthMark = 0.0; s.ratio = s.target = 1.0f; s.note = -1;
        }
        marks.fill (0);
        time = 0; lastMark = 0; markIndex = 0; counter = 0;
        period = (float) maxPeriod / 2.0f;
        gain = 0.0f; correction = 0.0f;
        voiced = false; sungNote = -1;
    }

    int getLatency() const        { return latency; }
    int getSungNote() const       { return voiced ? sungNote : -1; }
    int getVoiceNote (int v) const { return voiced ? shifters[(size_t) v].note : -1; }

    void setKey (int newKey, int newScale)   { key = newKey; scale = newScale; }
    void setInterval (int v, int interval)   { steps[(size_t) v] = kIntervalSteps[interval]; }
    void setSpeed (float speed01)            { speed = speed01; }   // 0 = natural, 1 = robotico

    // Recebe uma amostra da voz; a saida vem atrasada em getLatency()
    Frame process (float x)
    {
        input[index (time)] = x;
        if (++counter >= hop) { counter = 0; analyse(); }
        placeMarks();

        Frame out;
        const long long outPos = time - latency;
        for (int i = 0; i <= kVoices; ++i)              // a ultima e a correcao
        {
            auto& s = shifters[(size_t) i];
            s.ratio += 0.005f * (s.target - s.ratio);
            while (s.synthMark - period <= (double) outPos + 1.0)
            {
                addGrain (s);
                s.synthMark += std::max (16.0f, period / s.ratio);
            }
            float y = 0.0f;
            if (outPos >= 0) { y = s.output[index (outPos)]; s.output[index (outPos)] = 0.0f; }
            if (i < kVoices) out.voice[(size_t) i] = y; else out.corrected = y;
        }
        gain += 0.003f * ((voiced ? 1.0f : 0.0f) - gain);   // entra e sai sem estalos
        out.gain = gain;
        ++time;
        return out;
    }

private:
    static constexpr int size = 1 << 15, mask = size - 1;
    static size_t index (long long t) { return (size_t) (t & mask); }

    struct Shifter
    {
        std::vector<float> output;
        double synthMark = 0.0;
        float ratio = 1.0f, target = 1.0f;
        int note = -1;
    };

    void analyse()
    {
        const int n = detector.frameSize();
        if (time < n) return;
        for (int i = 0; i < n; ++i) frame[(size_t) i] = input[index (time - n + 1 + i)];

        const float p = detector.detect (frame.data());
        if (p <= 0.0f) { voiced = false; return; }

        period = p;
        const float midi = hzToMidi ((float) sampleRate / p);
        // Histerese: so troca de nota quando a voz realmente saiu dela
        if (! voiced || std::abs (midi - (float) sungNote) > 0.65f)
            sungNote = (int) std::lround (midi);
        if (! voiced) correction = 0.0f;
        voiced = true;

        for (size_t v = 0; v < (size_t) kVoices; ++v)
        {
            auto& s = shifters[v];
            s.note = harmonyNote (sungNote, key, scale, steps[v]);
            s.target = std::clamp (midiToHz ((float) s.note) * p / (float) sampleRate, 0.25f, 4.0f);
        }

        // Correcao: leva a sua voz ate a nota da escala, na velocidade escolhida
        const float wanted = (float) harmonyNote (sungNote, key, scale, 0) - midi;
        const float tau = 0.001f + 0.3f * (1.0f - speed) * (1.0f - speed);
        correction += (1.0f - std::exp (-(float) hop / ((float) sampleRate * tau))) * (wanted - correction);
        shifters[kVoices].target = std::pow (2.0f, correction / 12.0f);
    }

    // Marca o pico de cada ciclo da voz
    void placeMarks()
    {
        const int step = (int) std::lround (period);
        const int reach = voiced ? step / 5 : 0;
        while (lastMark + step + reach + step <= time)
        {
            long long best = lastMark + step;
            for (long long t = lastMark + step - reach; t <= lastMark + step + reach; ++t)
                if (input[index (t)] > input[index (best)]) best = t;
            lastMark = best;
            markIndex = (markIndex + 1) % (int) marks.size();
            marks[(size_t) markIndex] = best;
        }
    }

    // Copia dois ciclos da voz, com as bordas suavizadas, para o ponto de saida
    void addGrain (Shifter& s)
    {
        const long long centre = std::llround (s.synthMark);
        long long source = lastMark;
        for (auto m : marks)
            if (std::llabs (m - centre) < std::llabs (source - centre)) source = m;

        const int half = (int) std::lround (period);
        const float norm = 1.0f / std::max (1.0f, s.ratio);
        for (int i = -half; i <= half; ++i)
        {
            if (centre + i < 0 || source + i < 0 || source + i > time || centre + i < time - latency) continue;
            const float w = 0.5f + 0.5f * std::cos (3.14159265f * (float) i / (float) half);
            s.output[index (centre + i)] += input[index (source + i)] * w * norm;
        }
    }

    PitchDetector detector;
    std::vector<float> input, frame;
    std::array<Shifter, kVoices + 1> shifters;
    std::array<int, kVoices> steps { 2, 4, -2, -100 };
    std::array<long long, 64> marks {};
    double sampleRate = 44100.0;
    long long time = 0, lastMark = 0;
    int maxPeriod = 551, latency = 1240, hop = 256, counter = 0, markIndex = 0;
    int key = 0, scale = 0, sungNote = -1;
    float period = 256.0f, gain = 0.0f, correction = 0.0f, speed = 0.5f;
    bool voiced = false;
};
}
