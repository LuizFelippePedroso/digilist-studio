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
        dec = std::max (1, (int) std::lround (newRate / 11025.0));
        light.prepare (newRate / dec, (int) (newRate / dec / 75.0));
        low.assign ((size_t) light.frameSize(), 0.0f);
        acc = 0; dc = lp1 = lp2 = voicedMix = inPow = outPow = 0; tick = 0; voicedNow = false; hang = 0; keys = { -1, -1, -1, -1 }; history = {}; hz = target_ = {}; dirty = true; seed = 1;
        harmony.prepare (newRate);
        latency = harmony.getLatency();
        audio.assign ((size_t) latency, 0.0f);
        notes.assign ((size_t) latency, -1);
        window.assign ((size_t) (rate * 0.023f), 0.0f);
        order = std::min (48, (int) (rate / 1500.0f) + 4);
        pos = write = count = 0;
        note = tracked = -1;
        k = target = state = {};
        phase = {};
        gain = gainTarget = level = lp = hp1 = hp2 = last1 = last2 = lastSaw = 
        carrierPower = 0.3f;
    }
    int getLatency() const { return latency; }
    int getNote() const    { return note; }
    // Opcional: teclas MIDI presas mandam nas notas do robo
    void midi (int n, bool on)
    {
        if (on) { for (auto& h : keys) if (h < 0) { h = n; break; } }
        else for (auto& h : keys) if (h == n) h = -1;
        dirty = true;
    }

    void set (const Controls& c)
    {
        dirty = dirty || c.voices != ctl.voices || c.key != ctl.key || c.scale != ctl.scale;
        if (c.key != ctl.key) hist = {};
        ctl = c;
        harmony.setSpeed (1.0f);
        harmony.setSmooth (true);
        harmony.setKey (effectiveKey(), c.scale);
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
        Harmonizer::Frame f;
        if (ctl.mode == 1) f = harmony.process (x);
        else track (x);
        const float voice = audio[(size_t) pos];         // voz atrasada, alinhada com as harmonias
        audio[(size_t) pos] = x;
        const int shown = ctl.mode == 1 ? harmony.getSungNote() : tracked;
        note = notes[(size_t) pos];
        notes[(size_t) pos] = shown;
        pos = (pos + 1) % latency;
        if (++autoTick >= 512)
        {
            autoTick = 0;
            for (auto& h : hist) h *= 0.99942f;                        // esquece devagar (~14 s)
            const int raw = ctl.mode == 1 ? harmony.getSungNote() : rawNote;
            if (raw >= 0) hist[(size_t) (raw % 12)] += 1.0f;
            updateAutoKey();
        }

        left = right = voice * ctl.dry;
        if (ctl.mode == 1)                               // Digital: voz travada no tom + harmonias
        {
            const float lead = voice * ctl.fx * 0.8f;          // sua voz passa natural, sem afinador
            left += lead; right += lead;
            const float pan[] = { 0.2f, 0.8f, 0.35f, 0.65f };
            for (int v = 0; v < 4; ++v)
            {
                left  += f.voice[(size_t) v] * (1.0f - pan[v]) * ctl.fx;
                right += f.voice[(size_t) v] * pan[v] * ctl.fx;
            }
            left = 0.95f * std::tanh (left); right = 0.95f * std::tanh (right);   // sem estourar
            return;
        }
        const float y = robot (voice) * ctl.fx;
        left += y; right += y;
    }

private:
    // Tom escolhido pelo usuario (0-11) ou, em "Auto", o tom que melhor encaixa nas notas cantadas
    int effectiveKey() const { return ctl.key < 12 ? ctl.key : autoKey; }

    void updateAutoKey()
    {
        if (ctl.key < 12) return;
        static const float major[] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
        static const float minor[] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
        float total = 0.0f;
        for (float h : hist) total += h;
        if (total < 60.0f) return;                                      // ainda ouvindo
        const float mean = total / 12.0f;
        float bestScore = -2.0f; int bestMajor = autoMajor;
        for (int k = 0; k < 12; ++k)
            for (int isMinor = 0; isMinor < 2; ++isMinor)
            {
                const float* prof = isMinor ? minor : major;
                float xy = 0, xx = 0, yy = 0, my = 0;
                for (int i = 0; i < 12; ++i) my += prof[i] / 12.0f;
                for (int i = 0; i < 12; ++i)
                {
                    const float x = hist[(size_t) ((i + k) % 12)] - mean, y = prof[i] - my;
                    xy += x * y; xx += x * x; yy += y * y;
                }
                const float score = xy / std::sqrt (xx * yy + 1.0e-9f);
                if (score > bestScore) { bestScore = score; bestMajor = isMinor ? (k + 3) % 12 : k; }   // menor vira a maior relativa
            }
        if (bestMajor == autoMajor) return;
        if (autoMajor >= 0 && bestScore < autoScore + 0.03f) return;    // so troca de tom com folga
        autoMajor = bestMajor; autoScore = bestScore;
        const bool minorScale = ctl.scale == 1 || ctl.scale == 6 || ctl.scale == 7;
        autoKey = minorScale ? (autoMajor + 9) % 12 : ctl.scale == 5 ? (autoMajor + 2) % 12 : autoMajor;
        harmony.setKey (autoKey, ctl.scale);
        dirty = true;
    }

    void track (float x)
    {
        const float c = 1.0f - std::exp (-6.2831853f * 1400.0f / rate);
        lp1 += c * (x - lp1); lp2 += c * (lp1 - lp2);
        if (++tick < dec) return;
        tick = 0;
        low[(size_t) acc] = lp2;
        if (++acc < (int) low.size()) return;
        const float p = light.detect (low.data());
        const int step = (int) low.size() / 6;
        std::copy (low.begin() + step, low.end(), low.begin());
        acc -= step;
        voicedNow = p > 0.0f;
        if (! voicedNow) { rawNote = -1; return; }
        std::rotate (history.begin(), history.begin() + 1, history.end());
        history.back() = hzToMidi (rate / (float) dec / p);
        if (tracked < 0) history.fill (history.back());
        auto sorted = history;
        std::sort (sorted.begin(), sorted.end());
        const float m = sorted[2];
        rawNote = (int) std::lround (m);

        int best = -1;                                   // nota da escala mais proxima
        for (int n = (int) m - 3; n <= (int) m + 4; ++n)
            if (harmonyNote (n, effectiveKey(), ctl.scale, 0) == n && (best < 0 || std::abs (m - (float) n) < std::abs (m - (float) best)))
                best = n;
        const bool stale = tracked < 0 || harmonyNote (tracked, effectiveKey(), ctl.scale, 0) != tracked;
        if (stale || std::abs (m - (float) best) < std::abs (m - (float) tracked) - 0.35f)
        {
            tracked = best;
            dirty = true;
        }
    }

    float robot (float voice)
    {
        window[(size_t) write] = voice;
        write = (write + 1) % (int) window.size();
        if (++count >= 256) { count = 0; analyse(); }

        if (note >= 0 && note != held) { held = note; dirty = true; }
        int count_ = 0;
        std::array<int, 4> play {};
        for (int h : keys) if (h >= 0) play[(size_t) count_++] = h;
        if (dirty)
        {
            dirty = false;
            const int steps[] = { 0, 2, 4, -100 };
            for (int v = 0; v < 4; ++v)
                target_[(size_t) v] = midiToHz ((float) (count_ > 0 ? play[(size_t) std::min (v, count_ - 1)]
                                                       : (v == 0 ? held : harmonyNote (held, effectiveKey(), ctl.scale, steps[v]))));
        }
        const int voices = count_ > 0 ? count_ : ctl.voices;
        auto blep = [] (float p, float inc)              // reduz o chiado digital
        {
            if (p < inc)        { const float t = p / inc;          return t + t - t * t - 1.0f; }
            if (p > 1.0f - inc) { const float t = (p - 1.0f) / inc; return t * t + t + t + 1.0f; }
            return 0.0f;
        };
        float saw = 0.0f;
        for (int v = 0; v < voices; ++v)
        {
            auto& f = hz[(size_t) v];
            if (f < 20.0f) f = target_[(size_t) v];      // primeira nota: sem escorregar do zero
            f += 0.006f * (target_[(size_t) v] - f);
            for (int d = 0; d < 2; ++d)
            {
                auto& p = phase[(size_t) (v * 2 + d)];
                const float inc = std::max (20.0f, f) * (d == 0 ? 1.0025f : 0.9975f) / rate;
                p += inc; if (p >= 1.0f) p -= 1.0f;
                const float one = 2.0f * p - 1.0f - blep (p, inc);
                float q = p + 0.5f; if (q >= 1.0f) q -= 1.0f;
                const float two = 2.0f * q - 1.0f - blep (q, inc);
                saw += one - 0.35f * two;
            }
        }
        saw /= std::sqrt ((float) (voices * 2));
        hang = voicedNow ? (int) (rate * 0.12f) : std::max (0, hang - 1);   // nao vira chiado em falhas curtas
        voicedMix += 0.003f * ((hang > 0 || count_ > 0 ? 1.0f : 0.0f) - voicedMix);
        seed = seed * 1664525u + 1013904223u;
        saw = saw * voicedMix + ((float) (seed >> 16) / 32768.0f - 1.0f) * 0.3f * (1.0f - voicedMix);
        const float flat = saw - 0.95f * lastSaw;
        lastSaw = saw;
        carrierPower += 0.001f * (flat * flat - carrierPower);

        // Filtro em trelica que copia o formato da sua boca para a portadora
        gain += 0.01f * (gainTarget - gain);
        float e = saw * gain / std::sqrt (carrierPower + 1.0e-6f);
        for (int i = order - 1; i >= 0; --i)
        {
            k[(size_t) i] += 0.01f * (target[(size_t) i] - k[(size_t) i]);
            e -= k[(size_t) i] * state[(size_t) i];
            state[(size_t) i + 1] = state[(size_t) i] + k[(size_t) i] * e;
        }
        state[0] = e;
        lp += (0.15f + 0.85f * ctl.tone * ctl.tone) * (e - lp);

        // Consoantes: agudos da voz original, para entender as palavras
        const float a = std::exp (-6.2831853f * 3500.0f / rate);
        const float h = a * (hp1 + voice - last1);
        last1 = voice; hp1 = h;
        hp2 = a * (hp2 + h - last2); last2 = h;

        const float out = lp + hp2 * ctl.clarity;
        inPow += 0.002f * (voice * voice - inPow);       // o robo acompanha o volume da sua voz
        outPow += 0.002f * (out * out - outPow);
        const float match = std::clamp (std::sqrt (inPow / (outPow + 1.0e-9f)), 0.05f, 4.0f);
        level += 0.002f * (match - level);
        return 0.95f * std::tanh (out * level * 1.2f);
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
        r[0] *= 1.001;
        for (int lag = 1; lag <= order; ++lag)
        {
            const double t = 6.283185 * 70.0 * lag / rate;
            r[(size_t) lag] *= std::exp (-0.5 * t * t);
        }
        std::array<double, 49> a {}, b {};               // Levinson-Durbin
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

    Harmonizer harmony;
    PitchDetector light;
    std::vector<float> low;
    std::array<float, 5> history {};
    std::array<float, 4> hz {}, target_ {};
    float dc = 0, lp1 = 0, lp2 = 0, voicedMix = 0, inPow = 0, outPow = 0;
    bool voicedNow = false;
    std::array<int, 4> keys { -1, -1, -1, -1 };
    int dec = 4, tick = 0, acc = 0, tracked = -1;
    bool dirty = true;
    int hang = 0;
    std::array<float, 12> hist {};
    int autoKey = 0, autoMajor = -1, autoTick = 0, rawNote = -1;
    float autoScore = 0.0f;
    std::uint32_t seed = 1;
    Controls ctl;
    std::vector<float> audio, window;
    std::vector<int> notes;
    std::array<float, 49> k {}, target {}, state {};
    std::array<float, 8> phase {};
    float rate = 44100, gain = 0, gainTarget = 0, level = 0, lp = 0, hp1 = 0, hp2 = 0,
          last1 = 0, last2 = 0, lastSaw = 0, carrierPower = 0.3f;
    int latency = 1, order = 33, pos = 0, write = 0, count = 0, note = -1, held = 60;
};
}
