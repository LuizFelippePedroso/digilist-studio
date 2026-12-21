// Saturacao "de fita/valvula" e gerador de harmonicos agudos
#pragma once
#include <algorithm>
#include <cmath>

namespace digi
{
class Saturator
{
public:
    void prepare (float newRate)
    {
        rate = newRate;
        aHp  = std::exp (-6.2831853f * 2500.0f / rate);
        aDc  = std::exp (-6.2831853f * 20.0f / rate);
        x1 = 0.0; dcIn = dcOut = 0.0f; h1 = h2 = h3 = {};
    }

    // drive e excite: 0 a 1. Com os dois em zero a saida e identica a entrada
    float process (float x, float drive, float excite)
    {
        // Saturacao assimetrica (harmonicos pares e impares). ADAA: quase sem chiado de aliasing
        const double g = 1.0 + 5.0 * drive, bias = 0.25, tb = std::tanh (bias);
        auto f = [&] (double v) { return std::tanh (g * v + bias) - tb; };
        auto F = [&] (double v) { const double u = std::abs (g * v + bias); return (u + std::log1p (std::exp (-2.0 * u))) / g - v * tb; };
        const double d = (double) x - x1;
        const double y = std::abs (d) > 1.0e-4 ? (F (x) - F (x1)) / d : f (0.5 * ((double) x + x1));
        x1 = x;
        const double makeup = 0.4 / (f (0.2) - f (-0.2));                 // mesmo volume em nivel tipico de voz
        const float added = (float) (y * makeup) - x;
        dcOut = aDc * (dcOut + added - dcIn); dcIn = added;               // tira o deslocamento DC
        const float warm = x + std::min (1.0f, 3.0f * drive) * dcOut;

        // Excitador: cria harmonicos novos so a partir dos agudos
        const float h = highpass (highpass (x, h1), h2);
        const float t = (std::tanh (8.0f * h + 0.5f) - 0.4621172f) * 0.125f;
        return warm + 1.3f * excite * highpass (t, h3);
    }

private:
    struct Hp { float in = 0, out = 0; };
    float highpass (float x, Hp& s) const { s.out = aHp * (s.out + x - s.in); s.in = x; return s.out; }
    double x1 = 0.0;
    float rate = 44100, aHp = 0.7f, aDc = 0.997f, dcIn = 0, dcOut = 0;
    Hp h1, h2, h3;
};
}
