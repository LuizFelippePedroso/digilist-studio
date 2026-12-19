// Deteccao de altura (algoritmo YIN) para uma voz por vez
#pragma once
#include <cmath>
#include <vector>

namespace digi
{
class PitchDetector
{
public:
    void prepare (double newSampleRate, int newMaxPeriod)
    {
        sampleRate = newSampleRate;
        maxPeriod = newMaxPeriod;
        minPeriod = (int) (sampleRate / 1100.0);   // nota mais aguda aceita
        diff.assign ((size_t) maxPeriod + 1, 0.0f);
    }

    float lastClarity() const { return clarity_; }   // 1 = voz limpa e periodica, 0 = ruido, sussurro ou grito sujo
    int frameSize() const { return 2 * maxPeriod; }

    // frame tem frameSize() amostras. Devolve o periodo em amostras, ou 0 se nao ha nota
    float detect (const float* frame)
    {
        float energy = 0.0f;
        for (int i = 0; i < frameSize(); ++i) energy += frame[i] * frame[i];
        clarity_ = 0.0f;
        if (std::sqrt (energy / (float) frameSize()) < 0.005f) return 0.0f;   // silencio

        float running = 0.0f;
        diff[0] = 1.0f;
        for (int lag = 1; lag <= maxPeriod; ++lag)
        {
            float sum = 0.0f;
            for (int i = 0; i < maxPeriod; i += 2)     // metade das contas, mesma precisao pratica
            {
                const float d = frame[i] - frame[i + lag];
                sum += d * d;
            }
            running += sum;
            diff[(size_t) lag] = running > 0.0f ? sum * (float) lag / running : 1.0f;
        }

        for (int lag = minPeriod; lag < maxPeriod; ++lag)
        {
            if (diff[(size_t) lag] >= threshold) continue;
            while (lag + 1 < maxPeriod && diff[(size_t) lag + 1] < diff[(size_t) lag]) ++lag;

            clarity_ = 1.0f - diff[(size_t) lag];
            // Ajuste fino entre amostras (parabola)
            const float a = diff[(size_t) lag - 1], b = diff[(size_t) lag], c = diff[(size_t) lag + 1];
            const float den = a - 2.0f * b + c;
            return (float) lag + (den != 0.0f ? 0.5f * (a - c) / den : 0.0f);
        }
        // Sem vale claro (voz soprosa): usa o melhor vale, se ainda for razoavel
        int best = minPeriod;
        for (int lag = minPeriod + 1; lag < maxPeriod; ++lag) if (diff[(size_t) lag] < diff[(size_t) best]) best = lag;
        if (diff[(size_t) best] < 0.21f && best > minPeriod + 1 && best + 1 < maxPeriod)   // sussurro e ruido nao passam
        {
            clarity_ = 1.0f - diff[(size_t) best];
            const float a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
            const float den = a - 2.0f * b + c;
            return (float) best + (std::abs (den) > 1.0e-9f ? 0.5f * (a - c) / den : 0.0f);
        }
        return 0.0f;
    }

private:
    float threshold = 0.10f;      // quanto menor, mais exigente (mais seguro com varias vozes juntas)
private:
    double sampleRate = 44100.0;
    int maxPeriod = 551, minPeriod = 40;
    std::vector<float> diff;
    float clarity_ = 0.0f;
};
}
