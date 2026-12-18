// Vocoder multibanda e oscilador (carrier) sintetizado
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include "Scales.h"

namespace digi
{
struct Biquad   // passa-faixa (RBJ), ganho 1 no centro
{
    float b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (float rate, float freq, float q)
    {
        const float w = 6.2831853f * std::min (freq, 0.45f * rate) / rate, alpha = std::sin (w) / (2.0f * q), a0 = 1.0f + alpha;
        b0 = alpha / a0; b2 = -alpha / a0; a1 = -2.0f * std::cos (w) / a0; a2 = (1.0f - alpha) / a0;
    }
    float run (float x) { const float y = b0 * x + z1; z1 = -a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

class Vocoder
{
public:
    static constexpr int kBands = 20;

    void prepare (float newRate) { rate = newRate; setFormant (1.0f); reset(); }
    void reset() { for (auto& b : bands) { b.env = 0; for (auto* f : { &b.m1, &b.m2, &b.c1, &b.c2 }) f->z1 = f->z2 = 0; } }

    // formant > 1 sobe o timbre da portadora, < 1 deixa mais grave
    void setFormant (float shift)
    {
        for (int i = 0; i < kBands; ++i)
        {
            const float f = 110.0f * std::pow (7500.0f / 110.0f, (float) i / (kBands - 1));
            bands[(size_t) i].m1.set (rate, f, q);  bands[(size_t) i].m2.set (rate, f, q);
            bands[(size_t) i].c1.set (rate, f * shift, q); bands[(size_t) i].c2.set (rate, f * shift, q);
        }
    }
    void setTimes (float attackMs, float releaseMs)
    {
        attack = 1.0f - std::exp (-1000.0f / (rate * attackMs));
        release = 1.0f - std::exp (-1000.0f / (rate * releaseMs));
    }

    float process (float voice, float carrier)
    {
        float sum = 0.0f;
        for (auto& b : bands)
        {
            const float e = std::abs (b.m2.run (b.m1.run (voice)));
            b.env += (e > b.env ? attack : release) * (e - b.env);
            sum += b.c2.run (b.c1.run (carrier)) * b.env;
        }
        return sum * 6.0f;
    }

private:
    struct Band { Biquad m1, m2, c1, c2; float env = 0; };
    std::array<Band, kBands> bands;
    float rate = 44100, attack = 0.2f, release = 0.01f, q = 5.0f;
};

// Ate 4 notas, cada uma com dois serras levemente desafinados (esquerda e direita) e um sub-oscilador
class Carrier
{
public:
    void prepare (float newRate) { rate = newRate; phase = {}; hz = {}; }
    void setNote (int v, float newHz) { target[(size_t) v] = newHz; }
    void setCount (int n) { count = n; }

    void next (float glide, float spread, float sub, float& left, float& right)
    {
        left = right = 0.0f;
        for (int v = 0; v < count; ++v)
        {
            auto& f = hz[(size_t) v];
            if (f < 20.0f) f = target[(size_t) v];
            f += glide * (target[(size_t) v] - f);
            for (int d = 0; d < 2; ++d)
            {
                auto& p = phase[(size_t) (v * 3 + d)];
                const float inc = std::max (20.0f, f) * (d == 0 ? 1.0f + spread : 1.0f - spread) / rate;
                p += inc; if (p >= 1.0f) p -= 1.0f;
                float q = p + 0.5f; if (q >= 1.0f) q -= 1.0f;
                const float s = saw (p, inc) - 0.35f * saw (q, inc);     // serra mais "metalica"
                (d == 0 ? left : right) += s;
            }
            auto& sp = phase[(size_t) (v * 3 + 2)];
            sp += std::max (20.0f, f) * 0.5f / rate; if (sp >= 1.0f) sp -= 1.0f;
            const float square = sp < 0.5f ? 1.0f : -1.0f;
            left += sub * square; right += sub * square;
        }
        const float norm = 1.0f / std::sqrt ((float) std::max (1, count));
        left *= norm; right *= norm;
    }

private:
    static float saw (float p, float inc)    // serra sem chiado digital (PolyBLEP)
    {
        float y = 2.0f * p - 1.0f;
        if (p < inc)               { const float t = p / inc;          y -= t + t - t * t - 1.0f; }
        else if (p > 1.0f - inc)   { const float t = (p - 1.0f) / inc; y -= t * t + t + t + 1.0f; }
        return y;
    }
    std::array<float, 4> target {}, hz {};
    std::array<float, 12> phase {};
    int count = 1;
    float rate = 44100;
};
}
