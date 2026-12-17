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
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        maxPeriod = (int) (sampleRate / 80.0);          // nota mais grave: 80 Hz
        latency = maxPeriod * 9 / 4;
        hop = std::max (64, (int) (sampleRate / 170.0));
        detector.prepare (sampleRate, maxPeriod);
        input.assign (size, 0.0f);
        output.assign (size, 0.0f);
        frame.assign ((size_t) detector.frameSize(), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill (input.begin(), input.end(), 0.0f);
        std::fill (output.begin(), output.end(), 0.0f);
        marks.fill (0);
        time = 0; lastMark = 0; markIndex = 0; synthMark = 0.0; counter = 0;
        period = (float) maxPeriod / 2.0f;
        ratio = targetRatio = 1.0f;
        gain = 0.0f;
        voiced = false; sungNote = -1; outNote = -1;
    }

    int getLatency() const   { return latency; }
    int getSungNote() const  { return voiced ? sungNote : -1; }
    int getVoiceNote() const { return voiced ? outNote : -1; }

    void setHarmony (int newKey, int newScale, int newInterval)
    {
        key = newKey; scale = newScale; steps = kIntervalSteps[newInterval];
    }

    // Recebe uma amostra da voz e devolve uma amostra da harmonia (atrasada em getLatency())
    float process (float x)
    {
        input[index (time)] = x;
        if (++counter >= hop) { counter = 0; analyse(); }
        placeMarks();

        const long long outPos = time - latency;
        ratio += 0.005f * (targetRatio - ratio);
        while (synthMark - period <= (double) outPos + 1.0)
        {
            addGrain();
            synthMark += std::max (16.0f, period / ratio);
        }

        float y = 0.0f;
        if (outPos >= 0) { y = output[index (outPos)]; output[index (outPos)] = 0.0f; }
        gain += 0.003f * ((voiced ? 1.0f : 0.0f) - gain);   // entra e sai sem estalos
        ++time;
        return y * gain;
    }

private:
    static constexpr int size = 1 << 15, mask = size - 1;
    static size_t index (long long t) { return (size_t) (t & mask); }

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
        voiced = true;

        outNote = harmonyNote (sungNote, key, scale, steps);
        targetRatio = std::clamp (midiToHz ((float) outNote) * p / (float) sampleRate, 0.25f, 4.0f);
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
    void addGrain()
    {
        const long long centre = std::llround (synthMark);
        long long source = lastMark;
        for (auto m : marks)
            if (std::llabs (m - centre) < std::llabs (source - centre)) source = m;

        const int half = (int) std::lround (period);
        const float norm = 1.0f / std::max (1.0f, ratio);
        for (int i = -half; i <= half; ++i)
        {
            if (centre + i < 0 || source + i < 0 || source + i > time || centre + i < time - latency) continue;
            const float w = 0.5f + 0.5f * std::cos (3.14159265f * (float) i / (float) half);
            output[index (centre + i)] += input[index (source + i)] * w * norm;
        }
    }

    PitchDetector detector;
    std::vector<float> input, output, frame;
    std::array<long long, 64> marks {};
    double sampleRate = 44100.0, synthMark = 0.0;
    long long time = 0, lastMark = 0;
    int maxPeriod = 551, latency = 1240, hop = 256, counter = 0, markIndex = 0;
    int key = 0, scale = 0, steps = 2, sungNote = -1, outNote = -1;
    float period = 256.0f, ratio = 1.0f, targetRatio = 1.0f, gain = 0.0f;
    bool voiced = false;
};
}
