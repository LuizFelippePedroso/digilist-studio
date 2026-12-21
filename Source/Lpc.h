// Vocoder por LPC (modelo matematico da boca, estilo "Talker"): ordem ~32, consoantes passam limpas
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace digi
{
class LpcVocoder
{
public:
    static constexpr int kMax = 40;

    void prepare (float newRate)
    {
        rate = newRate;
        auto rc = [this] (float c) { return 1.0f - std::pow (1.0f - c, 44100.0f / rate); };   // mesma velocidade em qualquer taxa
        aSmooth = rc (0.01f); aEnergy = rc (0.004f);
        order = std::clamp ((int) std::lround (rate / 1400.0f), 24, kMax);
        window.assign ((size_t) std::min (2048, (int) (rate * 0.021f)), 0.0f);
        hop = std::max (64, (int) (rate / 170.0f));
        wpos = count = 0;
        target = k = {};
        for (auto& s : state) s = {};
        gain = gainTarget = lfE = hfE = sib = lp = 0.0f;
        power = { 0.3f, 0.3f }; lastCarrier = {};
    }

    // Chame uma vez por amostra com a voz
    void push (float x)
    {
        window[(size_t) wpos] = x;
        wpos = (wpos + 1) % (int) window.size();
        if (++count >= hop) { count = 0; analyse(); }
        gain += aSmooth * (gainTarget - gain);
        for (int i = 0; i < order; ++i) k[(size_t) i] += aSmooth * (target[(size_t) i] - k[(size_t) i]);

        // Sibilancia: energia acima de ~4,5 kHz em relacao ao resto
        const float c = 1.0f - std::exp (-6.2831853f * 4500.0f / rate);
        lp += c * (x - lp);
        const float hf = x - lp;
        hfE += aEnergy * (hf * hf - hfE);
        lfE += aEnergy * (lp * lp - lfE);
        const float ratio = hfE / (hfE + lfE + 1.0e-9f);
        sib += aSmooth * (std::clamp ((ratio - 0.35f) * 4.0f, 0.0f, 1.0f) - sib);
    }

    float sibilance() const { return sib; }

    // Filtra a portadora (canal 0 ou 1) com o formato da sua boca
    float synth (float carrier, int ch)
    {
        const float flat = carrier - 0.95f * lastCarrier[(size_t) ch];
        lastCarrier[(size_t) ch] = carrier;
        power[(size_t) ch] += 0.001f * (flat * flat - power[(size_t) ch]);
        auto& st = state[(size_t) ch];
        float e = carrier * gain / std::sqrt (power[(size_t) ch] + 1.0e-6f);
        for (int i = order - 1; i >= 0; --i)
        {
            e -= k[(size_t) i] * st[(size_t) i];
            st[(size_t) i + 1] = st[(size_t) i] + k[(size_t) i] * e;
        }
        st[0] = e;
        return e;
    }

private:
    void analyse()
    {
        const int n = (int) window.size();
        std::array<double, kMax + 1> r {}, a {}, b {};
        std::vector<float>& w = scratch;
        w.resize ((size_t) n);
        float previous = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float s = window[(size_t) ((wpos + i) % n)];
            const float hann = 0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) (n - 1));
            w[(size_t) i] = (s - 0.95f * previous) * hann;
            previous = s;
        }
        for (int lag = 0; lag <= order; ++lag)
            for (int i = lag; i < n; ++i) r[(size_t) lag] += (double) w[(size_t) i] * w[(size_t) (i - lag)];

        target = {};
        if (r[0] < 1.0e-7) { gainTarget = 0.0f; return; }
        r[0] *= 1.001;
        for (int lag = 1; lag <= order; ++lag)               // evita ressonancias que apitam
        {
            const double t = 6.283185 * 70.0 * lag / rate;
            r[(size_t) lag] *= std::exp (-0.5 * t * t);
        }
        double error = r[0];
        for (int i = 1; i <= order; ++i)
        {
            double sum = r[(size_t) i];
            for (int j = 1; j < i; ++j) sum += a[(size_t) j] * r[(size_t) (i - j)];
            const double ref = std::clamp (-sum / error, -0.98, 0.98);
            b = a;
            for (int j = 1; j < i; ++j) a[(size_t) j] = b[(size_t) j] + ref * b[(size_t) (i - j)];
            a[(size_t) i] = ref;
            target[(size_t) (i - 1)] = (float) ref;
            error *= 1.0 - ref * ref;
        }
        gainTarget = (float) std::sqrt (error / (0.375 * n));
    }

    std::vector<float> window, scratch;
    std::array<float, kMax> k {}, target {};
    std::array<std::array<float, kMax + 1>, 2> state {};
    std::array<float, 2> power { 0.3f, 0.3f }, lastCarrier {};
    float rate = 44100, gain = 0, gainTarget = 0, lfE = 0, hfE = 0, sib = 0, lp = 0;
    float aSmooth = 0.01f, aEnergy = 0.004f;
    int order = 32, wpos = 0, count = 0, hop = 256;
};
}
