// Junta o motor de harmonia (modo Vocalist) com um vocoder LPC (modo Robo)
#pragma once
#include "Harmonizer.h"
#include "Vocoder.h"
#include "Lpc.h"
#include "Saturator.h"
#include "Fx.h"

namespace digi
{
struct VoiceCtl { float level = 0.7f, pan = 0.0f, gender = 0.0f, detune = 0.0f, vibrato = 0.0f, timing = 0.0f; };

struct Controls { int mode = 0, voices = 2, key = 0, scale = 0; float tone = 0.7f, clarity = 0.5f, dry = 0.0f, fx = 0.8f, retune = 0.0f, humanize = 0.0f, transpose = 0.0f, robot = 0.3f, formant = 0.0f, portamento = 0.0f, scoop = 0.0f;
                  float cents = 0.0f;                      // ajuste fino em cents (soma ao Transpose)
                  int robotType = 0;                       // 0 = Talker (LPC), 1 = Bandas
                  bool stepped = false;                    // Bending: Smooth ou Stepped
                  int harmType = 0, chordType = 0;         // Harmony: Scalic / Chromatic / Chordal; tipo do acorde
                  float flex = 0.0f;                       // Flex-Tune
                  float drive = 0.0f, excite = 0.0f;       // saturacao e harmonicos
                  float nasal = 0.0f, squash = 0.0f, delay = 0.0f, verb = 0.0f;
                  std::array<VoiceCtl, 4> vc {};
                  std::array<int, 4> interval { 6, 8, 4, 0 }; };

class Engine
{
public:
    void prepare (double newRate)
    {
        rate = (float) newRate;
        lpc.prepare (rate);
        talker.prepare (rate); talkCarrier.prepare (rate);
        for (auto& s : sat) s.prepare (rate);
        harmLp = {};
        vocalFx.prepare (rate); gateLevel = 0.0f;
        gateAmp = gateEnv = hpPrev = hpIn = 0.0f; gateOpen = false; lastFormant = -1.0f;
        dec = std::max (1, (int) std::lround (newRate / 11025.0));
        light.prepare (newRate / dec, (int) (newRate / dec / 75.0));
        low.assign ((size_t) light.frameSize(), 0.0f);
        acc = 0; dc = lp1 = lp2 = voicedMix = 0; tick = 0; voicedNow = false; hang = 0; keys = { -1, -1, -1, -1 }; history = {}; hz = target_ = {}; dirty = true; seed = 1;
        harmony.prepare (newRate);
        latency = harmony.getLatency();
        audio.assign ((size_t) latency, 0.0f);
        aVoiced = 1.0f - std::pow (1.0f - 0.004f, 44100.0f / rate);                    // mesma velocidade em qualquer taxa
        lpcAhead  = std::clamp ((int) std::lround (rate * 0.0163f), 1, latency - 1);   // antecipacao medida em tempo, nao em amostras
        bandAhead = std::clamp ((int) std::lround (rate * 0.0125f), 1, latency - 1);
        notes.assign ((size_t) latency, -1);
        pos = 0;
        note = tracked = -1;
        hp1 = hp2 = last1 = last2 = 0.0f; conf = 0.0f; voiceHold = 0;
        lpL = lpR = dlp = 0.0f; hang = 0;
        levL = levR = levD = {};
        robotCarrier.prepare (rate);
        for (auto& v : robotVocoder) { v.prepare (rate); v.setTimes (1.5f, 18.0f); v.setFormant (1.12f); }   // articulacao precisa, timbre metalico
    }
    int getLatency() const { return latency; }
    void midiClear() { keys = { -1, -1, -1, -1 }; dirty = true; }
    int getNote() const    { return note; }
    int getAutoKey() const { return autoMajor < 0 ? -1 : effectiveKey(); }          // -1 = ainda ouvindo
    int getAutoMinor() const { return autoMajor < 0 ? -1 : (effectiveScale() == 1 || effectiveScale() == 6 || effectiveScale() == 7) ? 1 : 0; }
    float getConfidence() const { return conf; }
    float getClarity() const { return clarity; }
    float getJitter() const { return ctl.mode >= 1 ? harmony.getJitter() : jitterRobo; }
    void setClarityMin (float v) { clarityMin = v; }
    int heldKeys() const   { int n = 0; for (int h : keys) n += h >= 0; return n; }
    // Opcional: teclas MIDI presas mandam nas notas do robo
    void midi (int n, bool on)
    {
        if (on) { for (auto h : keys) if (h == n) return;           // nota repetida: ignora
                  for (auto& h : keys) if (h < 0) { h = n; break; } }
        else for (auto& h : keys) if (h == n) h = -1;
        dirty = true;
    }

    void set (const Controls& c)
    {
        dirty = dirty || c.transpose != ctl.transpose || c.cents != ctl.cents || c.voices != ctl.voices || c.key != ctl.key || c.scale != ctl.scale;
        if (c.key != ctl.key) hist = {};
        ctl = c;
        harmony.setSpeed (1.0f - c.retune);        // retune 0 = trava na hora (efeito estalado)
        harmony.setTune (c.humanize, c.transpose + c.cents * 0.01f);
        harmony.setSmooth (! c.stepped);                          // Bending
        harmony.setPortamento (c.portamento);
        const float formantShift = std::pow (2.0f, c.formant * 0.5f);
        if (formantShift != lastFormant) { lastFormant = formantShift; for (auto& v : robotVocoder) v.setFormant (formantShift); }
        harmony.setKey (effectiveKey(), c.mode == 4 ? 8 : effectiveScaleFor (c));   // Formant nao muda a nota: escala cromatica
        midiDrives = c.mode == 1 && heldKeys() > 0;                // Digital: voz segue as teclas tocadas
        const Mode harmMode = (c.mode == 1 || c.mode == 2) ? (c.harmType == 1 ? Mode::chromatic : c.harmType == 2 ? Mode::chordal : Mode::scalic) : Mode::scalic;
        harmony.setMode (midiDrives ? Mode::vocoder : harmMode);
        harmony.setChord (effectiveKey(), c.chordType);
        harmony.setFlex (c.flex);
        harmony.setNatural (c.mode == 4);
        harmony.setCorrectionFormant (c.mode == 3 || c.mode == 1 ? std::pow (2.0f, c.formant * 0.5f) : 1.0f);
        for (int v = 0; v < 4; ++v) harmony.setMidiNote (v, midiDrives ? keys[(size_t) v] : -1);
        const int voicesOn = c.mode == 3 ? 0 : c.mode == 4 ? 1 : c.voices - 1;    // Pitch: sem vozes; Formant: 1
        for (int v = 0; v < 4; ++v)
        {
            VoiceSettings s;
            s.interval = c.mode == 4 ? 5 : c.interval[(size_t) v];
            s.enabled = v < voicesOn;
            s.formant = (c.mode == 4 && v == 0) ? std::pow (2.0f, c.formant * 0.5f) : 1.0f;
            static const int chromatic[11] = { -12, -9, -7, -5, -4, 0, 4, 5, 7, 9, 12 };      // intervalos fixos
            static const int chordSteps[11] = { -3, -3, -2, -2, -1, 0, 1, 1, 2, 2, 3 };       // notas do acorde acima/abaixo
            s.semitones = chromatic[std::clamp (c.interval[(size_t) v], 0, 10)];
            s.chordStep = chordSteps[std::clamp (c.interval[(size_t) v], 0, 10)];
            const auto& vc = c.vc[(size_t) v];
            s.detune = c.mode == 4 ? 0.0f : vc.detune;
            s.timingMs = c.mode == 4 ? 0.0f : vc.timing;
            s.vibDepth = c.mode == 4 ? 0.0f : vc.vibrato;
            if (c.mode != 4) s.formant = std::pow (2.0f, vc.gender * 0.33f);                   // Gender por voz
            s.attackMs = 10.0f; s.releaseMs = 80.0f;
            s.detuneRandom = c.mode == 4 ? 0.0f : 4.0f;                 // leve oscilacao propria: dobra mais natural
            s.scoopAmount = c.mode == 4 ? 0.0f : c.scoop * 2.0f; s.scoopRate = 5.0f; s.scoopChance = 60.0f;
            harmony.setVoice (v, s);
        }
    }

    // Uma amostra de voz entra, saem esquerda e direita
    void process (float x, float& left, float& right)
    {
        const float x0 = x;                              // voz original (sem filtro)
        x = conditioned (x);                             // corta graves e ruido de fundo antes de detectar a nota
        const float k = 0.002f;                          // botoes suavizados: sem estalos
        cur.fx += k * (ctl.fx - cur.fx);  cur.dry += k * (ctl.dry - cur.dry);  cur.tone += k * (ctl.tone - cur.tone);
        cur.clarity += k * (ctl.clarity - cur.clarity);
        cur.drive += k * (ctl.drive - cur.drive);  cur.excite += k * (ctl.excite - cur.excite);
        cur.nasal += k * (ctl.nasal - cur.nasal);  cur.squash += k * (ctl.squash - cur.squash);
        cur.delay += k * (ctl.delay - cur.delay);  cur.verb += k * (ctl.verb - cur.verb);  cur.robot += k * (ctl.robot - cur.robot);
        Harmonizer::Frame f;
        if (ctl.mode >= 1) f = harmony.process (x);
        else track (x);
        const float voice = audio[(size_t) pos];         // voz atrasada, alinhada com as harmonias
        audio[(size_t) pos] = x0;
        const int shown = ctl.mode >= 1 ? harmony.getSnappedNote() : tracked;
        note = notes[(size_t) pos];
        // Inteligencia de voz: so processa onde ha voz cantada com nota clara. Sussurro, ruido e gritos sujos passam intactos
        const float clarityNow = ctl.mode >= 1 ? harmony.getClarity() : light.lastClarity();
        if (clarityNow > 0.0f) clarity += 0.0004f * (clarityNow - clarity);            // clareza media da nota (~50 ms)
        const bool pitched = (ctl.mode >= 1 ? harmony.isVoiced() : voicedNow) && clarity > clarityMin;
        voiceHold = pitched ? (int) (rate * 0.14f) : std::max (0, voiceHold - 1);
        const float jit = ctl.mode >= 1 ? harmony.getJitter() : jitterRobo;
        (void) jit;                                                                   // vibrato e saltos de nota nao reduzem mais o efeito
        const float reliable = 1.0f;
        const float target = voiceHold > 0 ? reliable : 0.0f;
        conf += (target > conf ? 0.02f : 0.0012f) * (target - conf);                   // entra rapido, sai devagar
        notes[(size_t) pos] = shown;
        pos = (pos + 1) % latency;
        if (++autoTick >= 512)
        {
            autoTick = 0;
            for (auto& h : hist) h *= 0.99942f;                        // esquece devagar (~14 s)
            const int raw = ctl.mode >= 1 ? harmony.getSungNote() : rawNote;
            if (raw >= 0) hist[(size_t) (raw % 12)] += 1.0f;
            updateAutoKey();
        }

        const float clean = voice * (cur.dry * conf + (1.0f - conf));                     // sem voz cantada, o original passa intacto
        left = right = 0.0f;                                                            // so o efeito (recebe a saturacao)
        if (ctl.mode >= 1)
        {
            const float tuned = f.corrected * f.gain + voice * (1.0f - f.gain);      // sua voz ja corrigida
            float lead = 0.0f;
            if      (ctl.mode == 1)                                                                   // DIGITAL: meio humano, meio robo
            {
                const float a = 1.5707963f * cur.robot;                                               // botao Robo: 0 humano, 100 maquina
                lead = (midiDrives ? 0.0f : 0.85f * std::cos (a) * tuned) + 0.85f * std::sin (a) * talkLayer (voice, f.corrected);
            }
            else if (ctl.mode == 2) lead = 0.85f * voice;                                              // HARMONY
            else if (ctl.mode == 3) lead = tuned;                                                      // PITCH
            else                    lead = voice * (1.0f - f.gain);                                    // FORMANT (consoantes)
            lead *= cur.fx * conf;
            left += lead; right += lead;
            float hl = 0.0f, hr = 0.0f;
            for (int v = 0; v < 4; ++v)
            {
                lvl[(size_t) v] += 0.002f * (ctl.vc[(size_t) v].level - lvl[(size_t) v]);        // nivel e pan por voz, suavizados
                pnn[(size_t) v] += 0.002f * (0.5f + 0.5f * ctl.vc[(size_t) v].pan - pnn[(size_t) v]);
                const float h = f.voice[(size_t) v] * (ctl.mode == 4 ? 1.0f : lvl[(size_t) v]) * cur.fx * conf;
                const float p = ctl.mode == 4 ? 0.5f : pnn[(size_t) v];
                hl += h * (1.0f - p); hr += h * p;
            }
            const float hk = 1.0f - std::exp (-6.2831853f * 140.0f / rate);        // tira o embolo grave das harmonias
            harmLp[0] += hk * (hl - harmLp[0]); harmLp[1] += hk * (hr - harmLp[1]);
            left += hl - harmLp[0]; right += hr - harmLp[1];
            finish (clean, left, right);
            return;
        }
        float rl, rr;
        robot (voice, rl, rr);                                  // ROBO: vocoder multibanda
        // cortes ritmicos secos: o robo abre e fecha junto com as silabas
        const float mag = std::abs (voice);
        gateLevel += (mag > gateLevel ? 0.02f : 0.002f) * (mag - gateLevel);
        const float cut = std::clamp ((gateLevel - 0.004f) / 0.012f, 0.0f, 1.0f);
        left = rl * cur.fx * conf * cut; right = rr * cur.fx * conf * cut;
        finish (clean, left, right);
    }

private:
    struct Level { float in = 0, out = 0, inF = 0, outF = 0, gain = 0.6f; };
    // Tom escolhido pelo usuario (0-11) ou, em "Auto", o tom que melhor encaixa nas notas cantadas
    int effectiveKey() const { return ctl.key < 12 ? ctl.key : autoKey; }
    int effectiveScale() const { return effectiveScaleFor (ctl); }
    int effectiveScaleFor (const Controls& c) const
    {
        if (c.scale == 9) return autoMajor < 0 ? 8 : (autoIsMinor ? 1 : 0);          // Escala Auto: maior ou menor, conforme o que ouviu
        return (c.key >= 12 && autoMajor < 0) ? 8 : c.scale;                          // ouvindo o tom: cromatica
    }

    void updateAutoKey()
    {
        if (ctl.key < 12 && ctl.scale != 9) return;                     // so trabalha quando Tom ou Escala estao em Auto
        static const float major[] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
        static const float minor[] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
        float total = 0.0f;
        for (float h : hist) total += h;
        if (total < 60.0f) return;                                      // ainda ouvindo
        const float mean = total / 12.0f;
        // Primeiro decide pelo CONJUNTO DE NOTAS (quantas notas cantadas cabem na escala); o perfil de tonalidade so desempata maior/menor
        auto coverage = [&] (int majorKey) { float s = 0; for (int d : { 0, 2, 4, 5, 7, 9, 11 }) s += hist[(size_t) ((majorKey + d) % 12)]; return s / total; };
        auto correlation = [&] (const float* prof, int tonic)
        {
            float xy = 0, xx = 0, yy = 0, my = 0;
            for (int i = 0; i < 12; ++i) my += prof[i] / 12.0f;
            for (int i = 0; i < 12; ++i) { const float x = hist[(size_t) ((i + tonic) % 12)] - mean, y = prof[i] - my; xy += x * y; xx += x * x; yy += y * y; }
            return xy / std::sqrt (xx * yy + 1.0e-9f);
        };
        float bestScore = -2.0f; int bestTonic = -1; bool bestMinor = false;
        for (int k = 0; k < 12; ++k)
            for (int isMinor = 0; isMinor < 2; ++isMinor)
            {
                if (ctl.key < 12 && k != ctl.key) continue;             // Tom manual: so decide entre maior e menor
                const int majorKey = isMinor ? (k + 3) % 12 : k;
                const float score = coverage (majorKey) + 0.12f * correlation (isMinor ? minor : major, k);
                if (score > bestScore) { bestScore = score; bestTonic = k; bestMinor = isMinor != 0; }
            }
        if (bestTonic < 0) return;
        const int bestMajor = bestMinor ? (bestTonic + 3) % 12 : bestTonic;      // menor vira a maior relativa
        if (bestMajor == autoMajor && bestMinor == autoIsMinor) return;
        if (autoMajor >= 0)                                                      // so troca de tom com folga, comparando com a pontuacao ATUAL do tom em uso
        {
            const int curTonic = autoIsMinor ? (autoMajor + 9) % 12 : autoMajor;
            const float current = coverage (autoMajor) + 0.12f * correlation (autoIsMinor ? minor : major, curTonic);
            if (bestScore < current + 0.04f) return;
        }
        autoMajor = bestMajor; autoIsMinor = bestMinor; autoScore = bestScore;
        if (ctl.scale == 9) autoKey = bestTonic;
        else
        {
            const bool minorScale = ctl.scale == 1 || ctl.scale == 6 || ctl.scale == 7;
            autoKey = minorScale ? (autoMajor + 9) % 12 : ctl.scale == 5 ? (autoMajor + 2) % 12 : autoMajor;
        }
        harmony.setKey (effectiveKey(), effectiveScale());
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
        {   // oscilacao da nota (mesma medida do modo Digital): voz estavel e baixa, ruido e gritos sujos sao altos
            ring[(size_t) (ringPos++ & 7)] = m;
            auto s2 = ring; std::sort (s2.begin(), s2.end());
            const float med = 0.5f * (s2[3] + s2[4]);
            std::array<float, 8> dev; for (int i = 0; i < 8; ++i) dev[(size_t) i] = std::abs (ring[(size_t) i] - med);
            std::sort (dev.begin(), dev.end());
            jitterRobo += 0.15f * (0.5f * (dev[3] + dev[4]) - jitterRobo);
        }
        rawNote = (int) std::lround (m);

        int best = -1;                                   // nota da escala mais proxima
        for (int n = (int) m - 3; n <= (int) m + 4; ++n)
            if (harmonyNote (n, effectiveKey(), effectiveScale(), 0) == n && (best < 0 || std::abs (m - (float) n) < std::abs (m - (float) best)))
                best = n;
        const bool stale = tracked < 0 || harmonyNote (tracked, effectiveKey(), effectiveScale(), 0) != tracked;
        if (stale || std::abs (m - (float) best) < std::abs (m - (float) tracked) - 0.35f)
        {
            tracked = best;
            dirty = true;
        }
    }

    // ROBO: vocoder multibanda com portadora sintetizada na nota da escala
    void robot (float voice, float& left, float& right)
    {
        if (note >= 0 && note != held) { held = note; dirty = true; }
        int played = 0;
        std::array<int, 4> play {};
        for (int h : keys) if (h >= 0) play[(size_t) played++] = h;
        if (dirty)
        {
            dirty = false;
            const int steps[] = { 0, 2, 4, -100 };
            const int voices = played > 0 ? played : ctl.voices;
            for (int v = 0; v < voices; ++v)
                robotCarrier.setNote (v, midiToHz ((float) (played > 0 ? play[(size_t) v] : harmonyNote (held, effectiveKey(), effectiveScale(), steps[v]) + ctl.transpose + ctl.cents * 0.01f)));
            robotCarrier.setCount (voices);
        }
        hang = voicedNow ? (int) (rate * 0.12f) : std::max (0, hang - 1);
        voicedMix += aVoiced * ((hang > 0 || played > 0 ? 1.0f : 0.0f) - voicedMix);

        float cl, cr;
        robotCarrier.next (0.004f, 0.003f, 0.45f, cl, cr);                 // notas trocam rapido, como num teclado
        seed = seed * 1664525u + 1013904223u;
        const float noise = ((float) (seed >> 16) / 32768.0f - 1.0f) * 0.5f;
        if (voicedMix > 0.9f)                                              // mede a potencia da portadora (com pre-enfase) so enquanto ha voz
        {
            const float fl = cl - 0.95f * lastCl;
            sawPow += (sawPowInit ? 0.002f : 0.05f) * (fl * fl - sawPow); sawPowInit = true;
        }
        lastCl = cl;
        const float noiseScale = std::sqrt (std::max (sawPow, 1.0e-4f) / 0.158f);   // 0,158 = potencia do ruido bruto com pre-enfase
        const float noiseOut = noise * noiseScale;
        cl = cl * voicedMix + noiseOut * (1.0f - voicedMix);
        cr = cr * voicedMix + noiseOut * (1.0f - voicedMix);

        float l, r;
        if (ctl.robotType == 0)                                             // Talker: LPC, com consoantes limpas
        {
            lpc.push (audio[(size_t) ((pos + lpcAhead) % latency)]);   // o LPC enxerga a voz um pouco adiantada: a saida fica alinhada com a latencia informada
            const float duck = 1.0f - 0.85f * lpc.sibilance();
            l = lpc.synth (cl, 0) * duck; r = lpc.synth (cr, 1) * duck;
        }
        else
        {
            const float ahead = audio[(size_t) ((pos + bandAhead) % latency)];   // os filtros do vocoder atrasam: alimenta mais cedo
            l = robotVocoder[0].process (ahead, cl); r = robotVocoder[1].process (ahead, cr);
        }
        const float fc = 1500.0f * std::pow (5.0f, cur.tone);               // Brilho: 1,5 kHz a 7,5 kHz
        const float k = 1.0f - std::exp (-6.2831853f * fc / rate);
        lpL += k * (l - lpL); lpR += k * (r - lpR);
        const float hf = consonants (voice) * cur.clarity * (ctl.robotType == 0 ? 0.6f + 0.8f * lpc.sibilance() : 1.0f);                  // Clareza: sibilantes da voz original
        const float a = leveled (voice, lpL, levL), b = leveled (voice, lpR, levR);
        const float mid = 0.5f * (a + b), side = 0.5f * (a - b) * 0.25f;     // largura leve, como no aparelho
        left = mid + side + hf; right = mid - side + hf;
    }

    // DIGITAL: a parte "maquina" e a sua propria boca (LPC) cantando numa portadora em unissono, na nota afinada
    float talkLayer (float voice, float shifted)
    {
        const int n = note >= 0 ? note : held;
        if (note >= 0) held = note;
        talkCarrier.setNote (0, midiToHz ((float) n + ctl.transpose + ctl.cents * 0.01f));
        // polifonico: acompanha o botao Vozes (nota, terca e quinta da escala)
        const int chord = std::min (3, ctl.voices);
        for (int v = 1; v < chord; ++v)
            talkCarrier.setNote (v, midiToHz ((float) harmonyNote (n, effectiveKey(), effectiveScale(), 2 * v) + ctl.transpose + ctl.cents * 0.01f));
        talkCarrier.setCount (chord);
        float cl, cr;
        talkCarrier.next (0.0012f, 0.004f, 0.12f, cl, cr);                // desliza suave entre as notas
        // com Formant ligado, o robo "fala" com a boca ja transformada
        talker.push (std::abs (ctl.formant) > 0.01f ? shifted : audio[(size_t) ((pos + lpcAhead) % latency)]);
        const float y = talker.synth (0.5f * (cl + cr), 0) * (1.0f - 0.85f * talker.sibilance());
        const float fc = 2500.0f * std::pow (3.5f, cur.tone);
        dlp += (1.0f - std::exp (-6.2831853f * fc / rate)) * (y - dlp);
        return leveled (voice, dlp, levD) + consonants (voice) * cur.clarity;
    }

    // Saturacao e harmonicos no efeito; a voz limpa entra depois, sem cor
    void finish (float clean, float& left, float& right)
    {
        left  = sat[0].process (left,  cur.drive, cur.excite);
        right = sat[1].process (right, cur.drive, cur.excite);
        vocalFx.process (left, right, cur.nasal, cur.squash, cur.delay, cur.verb);
        left = softLimit (clean + left); right = softLimit (clean + right);
    }

    // Entrada: filtro de graves (~90 Hz) e portao de ruido, so para detectar e processar (a voz limpa e a original)
    float conditioned (float x)
    {
        const float a = std::exp (-6.2831853f * 90.0f / rate);
        const float y = a * (hpPrev + x - hpIn);
        hpIn = x; hpPrev = y;
        gateEnv += (std::abs (y) > gateEnv ? 0.02f : 0.0002f) * (std::abs (y) - gateEnv);
        if (gateEnv > 0.0025f) gateOpen = true; else if (gateEnv < 0.0010f) gateOpen = false;   // histerese (~-52 dBFS)
        gateAmp += (gateOpen ? 0.02f : 0.0004f) * ((gateOpen ? 1.0f : 0.0f) - gateAmp);        // fecha devagar: o fim da nota nao e cortado
        return y * gateAmp;
    }

    float consonants (float voice)
    {
        const float a = std::exp (-6.2831853f * 3500.0f / rate);
        const float h = a * (hp1 + voice - last1);
        last1 = voice; hp1 = h;
        hp2 = a * (hp2 + h - last2); last2 = h;
        return hp2;
    }

    // Mantem o volume do efeito parecido com o da voz que entrou
    // Limitador suave: abaixo de 0,7 nao mexe em nada (preserva a dinamica); acima, comprime devagar ate 0,95
    static float softLimit (float x)
    {
        const float a = std::abs (x);
        if (a < 0.7f) return x;
        const float y = 0.7f + 0.25f * std::tanh ((a - 0.7f) / 0.25f);
        return x < 0 ? -y : y;
    }

    static float leveled (float voice, float out, Level& s)
    {
        s.in += 0.0004f * (voice * voice - s.in);
        s.out += 0.0004f * (out * out - s.out);
        s.inF += 0.002f * (voice * voice - s.inF);                        // medida rapida (~10 ms): corta o excesso no ataque
        s.outF += 0.002f * (out * out - s.outF);
        if (s.inF >= 1.0e-6f) s.gain = std::min (s.gain, std::clamp (std::sqrt (s.inF / (s.outF + 1.0e-9f)), 0.05f, 4.0f));
        if (s.in >= 1.0e-6f)                                              // silencio: segura o ultimo ganho bom
        {
            const float match = std::clamp (std::sqrt (s.in / (s.out + 1.0e-9f)), 0.05f, 4.0f);
            s.gain += (match < s.gain ? 0.02f : 0.001f) * (match - s.gain);   // desce rapido, sobe devagar
        }
        return softLimit (out * s.gain);
    }

    Harmonizer harmony;
    Carrier robotCarrier, talkCarrier;
    std::array<Vocoder, 2> robotVocoder;
    LpcVocoder lpc, talker;
    std::array<Saturator, 2> sat;
    std::array<float, 2> harmLp {};
    VocalFx vocalFx;
    float gateLevel = 0.0f;
    float gateAmp = 0, gateEnv = 0, hpPrev = 0, hpIn = 0, lastFormant = -1.0f;
    bool gateOpen = false, midiDrives = false;
    std::array<float, 4> lvl { 0.7f, 0.7f, 0.7f, 0.7f }, pnn { 0.5f, 0.5f, 0.5f, 0.5f };
    float lpL = 0, lpR = 0, dlp = 0;
    PitchDetector light;
    std::vector<float> low;
    std::array<float, 5> history {};
    std::array<float, 4> hz {}, target_ {};
    float dc = 0, lp1 = 0, lp2 = 0, voicedMix = 0, inPow = 0, outPow = 0;
    bool voicedNow = false;
    std::array<int, 4> keys { -1, -1, -1, -1 };
    int dec = 4, tick = 0, acc = 0, tracked = -1;
    bool dirty = true;
    int hang = 0, voiceHold = 0;
    std::array<float, 8> ring {};
    int ringPos = 0;
    float jitterRobo = 0.0f;
    float conf = 0.0f, clarity = 0.9f, clarityMin = 0.0f;
    std::array<float, 12> hist {};
    int autoKey = 0, autoMajor = -1, autoTick = 0, rawNote = -1;
    bool autoIsMinor = false, sawPowInit = false;
    float sawPow = 1.0f, lastCl = 0.0f;
    float autoScore = 0.0f;
    std::uint32_t seed = 1;
    Controls ctl, cur;
    std::vector<float> audio;
    std::vector<int> notes;
    float rate = 44100, hp1 = 0, hp2 = 0, last1 = 0, last2 = 0;
    Level levL, levR, levD;
    int latency = 1, pos = 0, note = -1, held = 60;
    float aVoiced = 0.004f;
    int lpcAhead = 720, bandAhead = 550;               // calculados em prepare(): 16,3 ms e 12,5 ms, em qualquer taxa de amostragem
};
}
