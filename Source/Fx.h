// Timbre e ambiente do efeito: nasal, compressao, eco (ping-pong) e reverb. Tudo em 0 = nao altera o som
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace digi
{
class VocalFx
{
public:
    void prepare (float newRate)
    {
        rate = newRate;
        const float w = 6.2831853f * 1150.0f / rate, alpha = std::sin (w) / (2.0f * 1.6f);
        b0 = alpha / (1.0f + alpha); a1 = -2.0f * std::cos (w) / (1.0f + alpha); a2 = (1.0f - alpha) / (1.0f + alpha);
        eq = {}; env = 0.0f;
        for (auto& d : echo) d.assign ((size_t) (rate * 0.29f), 0.0f);
        const float combMs[2][4] = { { 29.7f, 37.1f, 41.1f, 43.7f }, { 30.9f, 36.1f, 42.3f, 45.1f } };
        const float passMs[2][2] = { { 5.0f, 1.7f }, { 5.3f, 1.9f } };
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < 4; ++i) comb[c][i].set ((int) (rate * combMs[c][i] * 0.001f));
            for (int i = 0; i < 2; ++i) pass[c][i].set ((int) (rate * passMs[c][i] * 0.001f));
        }
        echoPos = 0;
    }

    void process (float& l, float& r, float nasal, float squash, float delay, float verb)
    {
        float* x[2] = { &l, &r };
        for (int c = 0; c < 2; ++c)                                  // nasal: realca a faixa de 1,15 kHz e tira corpo
        {
            auto& s = eq[(size_t) c];
            const float in = *x[c], band = b0 * in + s[0];
            s[0] = -a1 * band + s[1]; s[1] = -b0 * in - a2 * band;
            *x[c] = in + nasal * (1.6f * band - 0.25f * (in - band));
        }
        const float peak = std::max (std::abs (l), std::abs (r));    // compressor 4:1 acima de -22 dB
        env += (peak > env ? 0.01f : 0.0003f) * (peak - env);
        const float over = std::max (1.0f, env / 0.08f);
        const float g = 1.0f + squash * (std::pow (over, -0.75f) * 1.5f - 1.0f);
        l *= g; r *= g;

        const float eL = echo[0][echoPos], eR = echo[1][echoPos];
        echo[0][echoPos] = 0.5f * (l + r) + 0.35f * eR;
        echo[1][echoPos] = 0.35f * eL;
        if (++echoPos >= echo[0].size()) echoPos = 0;

        const float send = 0.5f * (l + r);
        float wet[2] = { 0.0f, 0.0f };
        for (int c = 0; c < 2; ++c)
        {
            for (auto& k : comb[c]) wet[c] += k.comb (send);
            wet[c] *= 0.25f;
            for (auto& a : pass[c]) wet[c] = a.allpass (wet[c]);
        }
        l += 0.5f * delay * eL + verb * wet[0];
        r += 0.5f * delay * eR + verb * wet[1];
    }

private:
    struct Line
    {
        std::vector<float> d; size_t p = 0; float lp = 0;
        void set (int n) { d.assign ((size_t) std::max (1, n), 0.0f); p = 0; lp = 0; }
        float comb (float x)
        {
            const float y = d[p];
            lp += 0.6f * (y - lp);
            d[p] = x + 0.78f * lp;
            if (++p >= d.size()) p = 0;
            return y;
        }
        float allpass (float x)
        {
            const float y = d[p] - 0.5f * x;
            d[p] = x + 0.5f * y;
            if (++p >= d.size()) p = 0;
            return y;
        }
    };
    float rate = 44100, b0 = 0, a1 = 0, a2 = 0, env = 0;
    std::array<std::array<float, 2>, 2> eq {};
    std::array<std::vector<float>, 2> echo;
    size_t echoPos = 0;
    Line comb[2][4], pass[2][2];
};
}
