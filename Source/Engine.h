// Junta o motor de harmonia (modo Vocalist) com um vocoder LPC (modo Robo)
#pragma once
#include "Harmonizer.h"

namespace digi
{
struct Controls { int mode = 0, voices = 2, key = 0, scale = 0; float tone = 0.7f, clarity = 0.5f, dry = 0.0f, fx = 0.8f; };

class Engine
{
public:
    void prepare (double newRate)
    {
        rate = (float) newRate;
        harmony.prepare (newRate);
        latency = harmony.getLatency();
        audio.assign ((size_t) latency, 0.0f);
        notes.assign ((size_t) latency, -1);
        window.assign ((size_t) (rate * 0.023f), 0.0f);
        order = std::min (48, (int) (rate / 1500.0f) + 4);
        pos = write = count = age = 0;
        stable = candidate = note = -1;
        k = target = state = {};
        phase = {};
        gain = gainTarget = level = lp = hp1 = hp2 = last1 = last2 = lastSaw = voicedMix = 0.0f;
        carrierPower = 0.3f;
    }
    int getLatency() const { return latency; }
    int getNote() const    { return note; }

    void set (const Controls& c)
    {
        ctl = c;
        harmony.setKey (c.key, c.scale);
        harmony.setMode (Mode::scalic);
        const int interval[] = { 6, 8, 4, 0 };          // 3a, 5a, 3a abaixo, oitava abaixo
        for (int v = 0; v < 4; ++v)
        {
            VoiceSettings s;
            s.interval = interval[v];
            s.enabled = v < c.voices - 1;
            s.detune = (v % 2 == 0 ? 7.0f : -7.0f);
            s.timingMs = 8.0f + 4.0f * (float) v;
            s.attackMs = 10.0f; s.releaseMs = 80.0f;
            harmony.setVoice (v, s);
        }
    }

    // Uma amostra de voz entra, saem esquerda e direita
    void process (float x, float& left, float& right)
    {
        const auto f = harmony.process (x);
        const float voice = audio[(size_t) pos];         // voz atrasada, alinhada com as harmonias
        note = notes[(size_t) pos];
        audio[(size_t) pos] = x;
        notes[(size_t) pos] = steady (harmony.getSungNote());
        pos = (pos + 1) % latency;

        left = right = voice * ctl.dry;
        if (ctl.mode == 1)                               // Vocalist: vozes naturais
        {
            const float pan[] = { 0.3f, 0.7f, 0.5f, 0.5f };
            left  += voice * ctl.fx * 0.7f;
            right += voice * ctl.fx * 0.7f;
            for (int v = 0; v < 4; ++v)
            {
                left  += f.voice[(size_t) v] * (1.0f - pan[v]) * ctl.fx * 1.2f;
                right += f.voice[(size_t) v] * pan[v] * ctl.fx * 1.2f;
            }
            return;
        }
        const float y = robot (voice) * ctl.fx;
        left += y; right += y;
    }

private:
    // So aceita uma nota nova se ela durar 20 ms: corta saltos e tremidas
    int steady (int raw)
    {
        if (raw < 0)                 { stable = candidate = -1; return -1; }
        if (raw != candidate)        { candidate = raw; age = 0; }
        if (stable < 0 || ++age >= (int) (rate * 0.02f)) stable = candidate;
        return stable;
    }

    float robot (float voice)
    {
        window[(size_t) write] = voice;
        write = (write + 1) % (int) window.size();
        if (++count >= 128) { count = 0; analyse(); }

        // Portadora: ondas dente de serra nas notas da harmonia
        voicedMix += 0.004f * ((note >= 0 ? 1.0f : 0.0f) - voicedMix);
        if (note >= 0) held = note;
        const int steps[] = { 0, 2, 4, -7 };
        float saw = 0.0f;
        for (int v = 0; v < ctl.voices; ++v)
        {
            const float hz = midiToHz ((float) (v == 0 ? held : harmonyNote (held, ctl.key, ctl.scale, steps[v] == -7 ? -100 : steps[v])));
            for (int d = 0; d < 2; ++d)
            {
                auto& p = phase[(size_t) (v * 2 + d)];
                const float inc = hz * (d == 0 ? 1.003f : 0.997f) / rate;
                p += inc; if (p >= 1.0f) p -= 1.0f;
                float s = 2.0f * p - 1.0f;               // polyBLEP reduz o chiado digital
                if (p < inc)             { const float t = p / inc;          s -= t + t - t * t - 1.0f; }
                else if (p > 1.0f - inc) { const float t = (p - 1.0f) / inc; s -= t * t + t + t + 1.0f; }
                saw += s;
            }
        }
        saw /= std::sqrt ((float) (ctl.voices * 2));
        const float flat = saw - 0.95f * lastSaw;
        lastSaw = saw;
        carrierPower += 0.001f * (flat * flat - carrierPower);

        // Filtro em trelica que copia o formato da sua boca para a portadora
        gain += 0.01f * (gainTarget - gain);
        float e = saw * gain / std::sqrt (carrierPower + 1.0e-6f);
        for (int i = order - 1; i >= 0; --i)
        {
            k[(size_t) i] += 0.02f * (target[(size_t) i] - k[(size_t) i]);
            e -= k[(size_t) i] * state[(size_t) i];
            state[(size_t) i + 1] = state[(size_t) i] + k[(size_t) i] * e;
        }
        state[0] = e;
        lp += (0.08f + 0.92f * ctl.tone * ctl.tone) * (e - lp);

        // Consoantes: agudos da voz original, para entender as palavras
        const float a = std::exp (-6.2831853f * 3500.0f / rate);
        const float h = a * (hp1 + voice - last1);
        last1 = voice; hp1 = h;
        hp2 = a * (hp2 + h - last2); last2 = h;

        const float out = lp * voicedMix + hp2 * ctl.clarity * 2.0f + voice * (1.0f - voicedMix) * ctl.clarity;
        return std::tanh (out);                          // segura os picos
    }

    void analyse()
    {
        const int n = (int) window.size();
        std::array<double, 49> r {};
        std::array<float, 8192> w {};
        float previous = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float s = window[(size_t) ((write + i) % n)];
            const float hann = 0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) (n - 1));
            w[(size_t) i] = (s - 0.95f * previous) * hann;
            previous = s;
        }
        for (int lag = 0; lag <= order; ++lag)
            for (int i = lag; i < n; ++i) r[(size_t) lag] += (double) w[(size_t) i] * w[(size_t) (i - lag)];

        target = {};
        if (r[0] < 1.0e-7) { gainTarget = 0.0f; return; }
        r[0] *= 1.0001;
        std::array<double, 49> a {}, b {};               // Levinson-Durbin
        double error = r[0];
        for (int i = 1; i <= order; ++i)
        {
            double sum = r[(size_t) i];
            for (int j = 1; j < i; ++j) sum += a[(size_t) j] * r[(size_t) (i - j)];
            const double ref = std::clamp (-sum / error, -0.995, 0.995);
            b = a;
            for (int j = 1; j < i; ++j) a[(size_t) j] = b[(size_t) j] + ref * b[(size_t) (i - j)];
            a[(size_t) i] = ref;
            target[(size_t) (i - 1)] = (float) ref;
            error *= 1.0 - ref * ref;
        }
        gainTarget = (float) std::sqrt (error / (0.375 * n));
    }

    Harmonizer harmony;
    Controls ctl;
    std::vector<float> audio, window;
    std::vector<int> notes;
    std::array<float, 49> k {}, target {}, state {};
    std::array<float, 8> phase {};
    float rate = 44100, gain = 0, gainTarget = 0, level = 0, lp = 0, hp1 = 0, hp2 = 0,
          last1 = 0, last2 = 0, lastSaw = 0, carrierPower = 0.3f, voicedMix = 0;
    int latency = 1, order = 33, pos = 0, write = 0, count = 0, note = -1, held = 60, stable = -1, candidate = -1, age = 0;
};
}
