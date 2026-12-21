// Motor de harmonia (TD-PSOLA) com humanizacao por voz
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <vector>
#include "PitchDetector.h"
#include "Scales.h"

namespace digi
{
enum class Mode { scalic, chromatic, chordal, pitchCorrect, vocoder };

struct VoiceSettings
{
    int semitones = 4;                // modo Chromatic
    int chordStep = 1;                // modo Chordal
    bool enabled = true;
    int interval = 6;                 // posicao em kIntervalSteps
    float detune = 0, detuneRandom = 0;                       // cents
    int pitchRandom = 0;                                      // 0 = desligado, 1..3
    float vibDepth = 0, vibRate = 5.5f, vibDelay = 0.4f, vibRandom = 1;
    int vibType = 0;                                          // seno, quadrada, serra sobe, serra desce
    float scoopAmount = 0, scoopRate = 5, scoopChance = 50;   // cents, 0..10, %
    float timingMs = 0, timingRandom = 1;
    float attackMs = 20, releaseMs = 120;
    float formant = 1.0f;             // gender: acima de 1 = mais fino
};

class Harmonizer
{
public:
    static constexpr int kVoices = 4;

    // Uma amostra de saida: a sua voz corrigida e as 4 harmonias ja com envelope
    struct Frame { float corrected = 0.0f; std::array<float, kVoices> voice {}; float gain = 0.0f; };

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        maxPeriod = (int) (sampleRate / 80.0);          // nota mais grave: 80 Hz
        latency = maxPeriod * 9 / 4;
        hop = std::max (64, (int) (sampleRate / 130.0));
        dec = std::max (1, (int) std::lround (sampleRate / 22050.0));      // detecta a nota em ~22 kHz: bem mais leve em 96/192 kHz
        detector.prepare (sampleRate / dec, std::max (8, maxPeriod / dec));
        input.assign (size, 0.0f);
        for (auto& s : shifters) { s.output.assign (size, 0.0f); s.line.assign (size, 0.0f); }
        frame.assign ((size_t) detector.frameSize(), 0.0f);
        reset();
    }

    void reset()
    {
        std::fill (input.begin(), input.end(), 0.0f);
        for (auto& s : shifters)
        {
            std::fill (s.output.begin(), s.output.end(), 0.0f);
            std::fill (s.line.begin(), s.line.end(), 0.0f);
            s.synthMark = 0.0; s.ratio = s.target = 1.0f; s.note = -1;
            s.env = s.delay = s.delayTarget = s.cents = 0.0f;
        }
        marks.fill (0);
        time = 0; lastMark = holdMark = 0; markIndex = 0; counter = 0;
        period = (float) maxPeriod / 2.0f;
        gain = 0.0f; correction = 0.0f;
        voiced = false; sungNote = snapped = -1;
    }

    int getLatency() const         { return latency; }
    int getSungNote() const        { return voiced ? sungNote : -1; }
    int getSnappedNote() const     { return voiced ? snapped : -1; }      // nota da escala que esta sendo afinada
    void setNatural (bool n)       { natural = n; }                       // modo Formant: nao puxa a altura
    float getSungMidi() const      { return voiced ? lastMidi : -1.0f; }
    int getVoiceNote (int v) const { return voiced ? shifters[(size_t) v].note : -1; }

    void setKey (int newKey, int newScale)                { key = newKey; scale = newScale; }
    void setVoice (int v, const VoiceSettings& settings)  { shifters[(size_t) v].set = settings; }
    void setSpeed (float speed01)                         { speed = speed01; }
    bool isVoiced() const { return voiced; }
    float getJitter() const { return jitter; }      // oscilacao da nota: voz estavel ~0,1; voz suja ou gritada bem mais
    float getClarity() const { return detector.lastClarity(); }
    void setTune (float newHumanize, float newTranspose)  { humanize = newHumanize; transposeSemi = newTranspose; }
    void setCorrectionFormant (float f)                   { correctionFormant = f; }   // formant da voz corrigida (modo Pitch)
    void setFlex (float zone01)                           { flex = zone01; }   // Flex-Tune: 0 a 1 (ate 50 cents)
    void setSmooth (bool shouldFollow)                    { smooth = shouldFollow; }   // Bending
    void setMode (Mode newMode)                           { mode = newMode; }
    void setChord (int root, int type)                    { chordRoot = root; chordType = type; }
    void setPortamento (float rate)                       { portamento = rate; }   // 0 a 10
    void setMidiNote (int v, int note)                    { midiNotes[(size_t) v] = note; }   // -1 = solta
    void setBend (float semitones)                        { bend = semitones; }
    float getCents() const { return voiced ? cents : 0.0f; }   // desvio da voz em relacao a escala
    int getCorrectedNote() const { return voiced ? harmonyNote (sungNote, key, scale, 0) : -1; }

    // Recebe uma amostra da voz; a saida vem atrasada em getLatency()
    Frame process (float x)
    {
        input[index (time)] = x;
        if (++counter >= hop) { counter = 0; analyse(); }
        placeMarks();

        Frame out;
        const long long outPos = time - latency;
        const float sr = (float) sampleRate;
        for (int i = 0; i <= kVoices; ++i)              // a ultima e a correcao
        {
            auto& s = shifters[(size_t) i];
            if (i < kVoices && ! isActive (i) && s.env < 0.001f)   // voz parada nao gasta processador
            {
                s.synthMark = (double) outPos;
                s.output[index (outPos)] = 0.0f;
                s.line[index (time)] = 0.0f;
                continue;
            }
            s.ratio += 0.005f * (s.target - s.ratio);
            if (i < kVoices && (time & 31) == 0) modulate (s);

            const float bendNow = (mode == Mode::vocoder && i < kVoices) ? bend : 0.0f;
            const float shift = std::clamp (s.ratio * std::pow (2.0f, s.cents / 1200.0f + bendNow / 12.0f), 0.25f, 4.0f);
            while (s.synthMark - 1.35 * period <= (double) outPos + 1.0)
            {
                addGrain (s, shift);
                s.synthMark += std::max (16.0f, period / shift);
            }
            float y = 0.0f;
            if (outPos >= 0) { y = s.output[index (outPos)]; s.output[index (outPos)] = 0.0f; }
            if (i == kVoices) { out.corrected = y; continue; }

            // Envelope de entrada e saida
            const bool sounding = voiced && isActive (i);
            const float ms = sounding ? s.set.attackMs : s.set.releaseMs;
            const float step = 1.0f - std::exp (-1000.0f / (sr * std::max (1.0f, ms)));
            s.env += step * ((sounding ? 1.0f : 0.0f) - s.env);

            // Timing: atrasa a voz sem pulos
            s.line[index (time)] = y * s.env;
            s.delay += std::clamp (s.delayTarget - s.delay, -0.01f, 0.01f);
            const int whole = (int) s.delay;
            const float frac = s.delay - (float) whole;
            out.voice[(size_t) i] = (1.0f - frac) * s.line[index (time - whole)] + frac * s.line[index (time - whole - 1)];
        }
        gain += 0.003f * ((voiced ? 1.0f : 0.0f) - gain);
        out.gain = gain;
        ++time;
        return out;
    }

private:
    static constexpr int size = 1 << 15, mask = size - 1;
    static size_t index (long long t) { return (size_t) (t & mask); }

    struct Shifter
    {
        VoiceSettings set;
        std::vector<float> output, line;
        double synthMark = 0.0;
        float ratio = 1.0f, target = 1.0f, cents = 0.0f, env = 0.0f, delay = 0.0f, delayTarget = 0.0f;
        float phase = 0.0f, age = 0.0f, scoop = 0.0f, noteRandom = 0.0f, drift = 0.0f, driftTarget = 0.0f, rateRandom = 0.0f;
        int note = -1;
        float glide = 0.0f;
    };

    bool isActive (int v) const
    {
        if (mode == Mode::pitchCorrect) return false;
        if (mode == Mode::vocoder)      return midiNotes[(size_t) v] >= 0;
        return shifters[(size_t) v].set.enabled;
    }

    float random()   // -1 a 1
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float) (seed % 20001u) / 10000.0f - 1.0f;
    }

    // Comeco de uma nota: sorteia as variacoes desta nota
    void startNote (Shifter& s, bool newPhrase)
    {
        const float amount[] = { 0.0f, 5.0f, 10.0f, 20.0f };
        s.noteRandom = random() * amount[s.set.pitchRandom];
        s.scoop = (random() + 1.0f) * 50.0f < s.set.scoopChance ? -s.set.scoopAmount : 0.0f;
        s.age = 0.0f;
        s.phase = 0.0f;
        if (newPhrase)
        {
            const float ms = std::clamp (s.set.timingMs + random() * s.set.timingRandom * 1.5f, 0.0f, 95.0f);
            s.delayTarget = ms * 0.001f * (float) sampleRate;
            if (s.env < 0.02f) s.delay = s.delayTarget;
        }
    }

    // Vibrato, detune e scoop, atualizados a cada 32 amostras
    void modulate (Shifter& s)
    {
        const float dt = 32.0f / (float) sampleRate;
        const auto& v = s.set;
        if (std::abs (s.driftTarget - s.drift) < 0.05f)
        {
            s.driftTarget = random();
            s.rateRandom = random();
        }
        s.drift += 3.0f * dt * (s.driftTarget - s.drift);
        s.age += dt;
        s.scoop *= std::exp (-dt * (2.0f + 2.5f * v.scoopRate));

        float wave = 0.0f;
        const float amount = std::clamp ((s.age - v.vibDelay) * 4.0f, 0.0f, 1.0f);   // vibrato entra aos poucos
        if (amount > 0.0f)
        {
            s.phase += dt * v.vibRate * (1.0f + 0.02f * v.vibRandom * s.rateRandom);
            s.phase -= std::floor (s.phase);
            if      (v.vibType == 0) wave = std::sin (6.2831853f * s.phase);
            else if (v.vibType == 1) wave = s.phase < 0.5f ? 1.0f : -1.0f;
            else if (v.vibType == 2) wave = 2.0f * s.phase - 1.0f;
            else                     wave = 1.0f - 2.0f * s.phase;
        }
        s.cents = v.detune + v.detuneRandom * s.drift + s.noteRandom + s.scoop + v.vibDepth * wave * amount;
    }

    void analyse()
    {
        const int n = detector.frameSize();
        if (time < (long long) n * dec) return;
        for (int i = 0; i < n; ++i)                      // media de 'dec' amostras = reducao com filtro simples
        {
            float sum = 0.0f;
            for (int j = 0; j < dec; ++j) sum += input[index (time - (long long) n * dec + 1 + (long long) i * dec + j)];
            frame[(size_t) i] = sum / (float) dec;
        }

        float smooth1 = 0.0f, smooth2 = 0.0f;        // passa-baixas (~1,2 kHz): ruido e distorcao dos gritos atrapalham menos a nota
        const float lpK = 1.0f - std::exp (-6.2831853f * 1200.0f / ((float) sampleRate / (float) dec));
        for (int i = 0; i < n; ++i) { smooth1 += lpK * (frame[(size_t) i] - smooth1); smooth2 += lpK * (smooth1 - smooth2); frame[(size_t) i] = smooth2; }
        float p = detector.detect (frame.data()) * (float) dec;
        if (p <= 0.0f)
        {
            if (++misses < 4) return;                   // falha curta (consoante, ruido): segura a nota por ~20 ms
            voiced = false; jumpCount = 0; return;
        }
        misses = 0;

        // Filtro de seguranca: um salto de mais de 5 semitons so vale se se repetir (evita erros de oitava e ruido)
        float midi = hzToMidi ((float) sampleRate / p);
        if (voiced && std::abs (midi - lastMidi) > 5.0f)
        {
            jumpCount = std::abs (midi - jumpMidi) < 1.0f ? jumpCount + 1 : 1;
            jumpMidi = midi;
            if (jumpCount < 3) return;                  // ignora este quadro e segura a nota anterior
        }
        jumpCount = 0;
        if (! voiced) recent = { midi, midi, midi };
        recent = { recent[1], recent[2], midi };
        if (voiced) midi = std::max (std::min (recent[0], recent[1]), std::min (std::max (recent[0], recent[1]), recent[2]));   // mediana de 3
        lastMidi = midi;
        {
            ring[(size_t) (ringPos++ & 7)] = midi;
            auto sorted = ring; std::sort (sorted.begin(), sorted.end());
            const float med = 0.5f * (sorted[3] + sorted[4]);
            std::array<float, 8> dev; for (int i = 0; i < 8; ++i) dev[(size_t) i] = std::abs (ring[(size_t) i] - med);
            std::sort (dev.begin(), dev.end());
            jitter += 0.05f * (0.5f * (dev[3] + dev[4]) - jitter);
        }
        p = (float) sampleRate / midiToHz (midi);
        period = p;
        const bool newPhrase = ! voiced;
        bool newNote = newPhrase;
        // Histerese: so troca de nota quando a voz realmente saiu dela
        if (newPhrase || std::abs (midi - (float) sungNote) > 0.65f)
        {
            const int rounded = (int) std::lround (midi);
            newNote = newNote || rounded != sungNote;
            sungNote = rounded;
        }
        if (newPhrase) correction = 0.0f;
        voiced = true;
        holdMark = lastMark;

        // Nota de destino: a nota da ESCALA mais proxima da altura real (nao do semitom arredondado), com histerese
        int best = -1;
        for (int k = (int) midi - 3; k <= (int) midi + 4; ++k)
            if (harmonyNote (k, key, scale, 0) == k && (best < 0 || std::abs (midi - (float) k) < std::abs (midi - (float) best)))
                best = k;
        const bool stale = newPhrase || snapped < 0 || harmonyNote (snapped, key, scale, 0) != snapped;
        if (stale || std::abs (midi - (float) best) < std::abs (midi - (float) snapped) - 0.3f)
        {
            newNote = newNote || best != snapped;
            snapped = best;
        }

        // Correcao: leva a sua voz ate a nota da escala, na velocidade escolhida
        float deviation = (float) snapped - midi;
        const float zone = 0.5f * flex;                 // Flex-Tune: perto da nota, corrige menos e preserva o vibrato
        if (zone > 0.0f) { const float a = std::min (1.0f, std::abs (deviation) / zone); deviation *= a * a * (3.0f - 2.0f * a); }
        deviation = std::clamp (deviation, -2.0f, 2.0f);   // nunca corrige mais que 2 semitons: erro de deteccao nao vira nota absurda
        const float wanted = deviation * (1.0f - 0.7f * humanize) + transposeSemi;
        const float tau = 0.001f + 0.3f * (1.0f - speed) * (1.0f - speed);
        cents = -100.0f * wanted;
        correction += (1.0f - std::exp (-(float) hop / ((float) sampleRate * tau))) * (wanted - correction);
        shifters[kVoices].target = std::pow (2.0f, correction / 12.0f);
        // As harmonias acompanham o que sobra de desafinacao DEPOIS da correcao, nao o da voz crua
        const float residual = natural ? midi - (float) snapped : midi + correction - transposeSemi - (float) snapped;

        for (size_t v = 0; v < (size_t) kVoices; ++v)
        {
            auto& s = shifters[v];
            if (newNote) startNote (s, newPhrase);

            int wantedNote = -1;
            if      (mode == Mode::scalic)    wantedNote = harmonyNote (snapped, key, scale, kIntervalSteps[s.set.interval]);
            else if (mode == Mode::chromatic) wantedNote = snapped + s.set.semitones;
            else if (mode == Mode::chordal)   wantedNote = chordNote (snapped, chordRoot, chordType, s.set.chordStep);
            else if (mode == Mode::vocoder)   wantedNote = midiNotes[v];

            if (wantedNote < 0) { s.note = -1; continue; }   // a cauda mantem a ultima altura

            // Portamento: desliza de uma nota para a outra
            const bool jump = newPhrase || s.note < 0 || portamento <= 0.0f;
            const float a = jump ? 1.0f : 1.0f - std::exp (-(float) hop / ((float) sampleRate * 0.03f * portamento));
            s.glide += a * ((float) wantedNote - s.glide);
            s.note = wantedNote;
            // Smooth: a voz mantem o intervalo e acompanha vibrato e deslizes do cantor
            const float pitch = (smooth && mode != Mode::vocoder) ? s.glide + residual : s.glide;
            s.target = std::clamp (midiToHz (pitch) * p / (float) sampleRate, 0.25f, 4.0f);
        }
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

    // Copia dois ciclos da voz para a saida. O formant estica ou encolhe o pedaco (gender)
    void addGrain (Shifter& s, float shift)
    {
        const long long centre = std::llround (s.synthMark);
        long long source = lastMark;
        for (auto m : marks)
            if (std::llabs (m - centre) < std::llabs (source - centre)) source = m;
        const bool isVoice = &s != &shifters[kVoices];
        if (isVoice && ! voiced) source = holdMark;   // o release repete o fim da nota

        const float formant = isVoice ? s.set.formant : correctionFormant;
        const int half = std::max (8, (int) std::lround (period / formant));
        const float norm = 1.0f / std::max (1.0f, shift / formant);
        for (int i = -half; i <= half; ++i)
        {
            const double read = (double) source + (double) ((float) i * formant);
            const long long r = (long long) std::floor (read);
            if (centre + i < 0 || r < 0 || r + 1 > time || centre + i < time - latency) continue;
            const float frac = (float) (read - (double) r);
            const float x = input[index (r)] + frac * (input[index (r + 1)] - input[index (r)]);
            const float w = 0.5f + 0.5f * std::cos (3.14159265f * (float) i / (float) half);
            s.output[index (centre + i)] += x * w * norm;
        }
    }

    PitchDetector detector;
    std::vector<float> input, frame;
    std::array<Shifter, kVoices + 1> shifters;
    std::array<long long, 64> marks {};
    double sampleRate = 44100.0;
    long long time = 0, lastMark = 0, holdMark = 0;
    int maxPeriod = 551, latency = 1240, hop = 256, counter = 0, markIndex = 0;
    int key = 0, scale = 0, sungNote = -1, snapped = -1;
    bool natural = false;
    int dec = 1;
    float correctionFormant = 1.0f, humanize = 0.0f, transposeSemi = 0.0f, flex = 0.0f;
    float cents = 0.0f, period = 256.0f, gain = 0.0f, correction = 0.0f, speed = 0.5f;
    std::uint32_t seed = 2463534242u;
    bool voiced = false, smooth = true;
    int misses = 0, ringPos = 0;
    std::array<float, 8> ring {};
    float jitter = 0.0f;
    float lastMidi = 0.0f, jumpMidi = 0.0f;
    int jumpCount = 0;
    std::array<float, 3> recent {};
    Mode mode = Mode::scalic;
    int chordRoot = 0, chordType = 0;
    float portamento = 0.0f, bend = 0.0f;
    std::array<int, kVoices> midiNotes { -1, -1, -1, -1 };
};
}
