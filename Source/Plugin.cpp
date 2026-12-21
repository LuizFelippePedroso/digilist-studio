// DigiList Studio: harmonizador, correcao de afinacao, formant e voz de robo
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

using APVTS = juce::AudioProcessorValueTreeState;

static const juce::StringArray kIntervals { "Oitava abaixo", "6a abaixo", "5a abaixo", "4a abaixo", "3a abaixo",
                                            "Unissono", "3a acima", "4a acima", "5a acima", "6a acima", "Oitava acima" };

static APVTS::ParameterLayout createLayout()
{
    APVTS::ParameterLayout l;
    auto choice = [&] (const char* id, const char* name, juce::StringArray items, int start)
    { l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 2 }, name, items, start)); };
    auto knob = [&] (const char* id, const char* name, float start, float lo = 0.0f, float hi = 100.0f)
    { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 2 }, name,
          juce::NormalisableRange<float> (lo, hi, 1.0f), start)); };
    choice ("mode", "Modo", { "Robo", "Digital", "Harmony", "Pitch", "Formant" }, 0);
    choice ("voices", "Vozes", { "Solo", "Dupla", "Trio", "Quarteto" }, 0);
    choice ("key", "Tom", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "Auto" }, 12);
    choice ("scale", "Escala", { "Major", "Minor", "Whole Tone", "Diminished", "Blues",
                                 "Dorian", "Harmonic Minor", "Melodic Minor", "Chromatic", "Auto (maior/menor)" }, 9);
    knob ("tone", "Brilho", 80.0f);
    knob ("clarity", "Clareza", 50.0f);
    knob ("dry", "Voz limpa", 0.0f);
    knob ("fx", "Efeito", 80.0f);
    knob ("retune", "Retune Speed", 0.0f);
    knob ("humanize", "Humanize", 0.0f);
    knob ("transpose", "Transpose", 0.0f, -12.0f, 12.0f);
    knob ("robot", "Robo", 20.0f);
    knob ("formant", "Formant", 0.0f, -100.0f, 100.0f);
    knob ("porta", "Portamento", 0.0f, 0.0f, 10.0f);
    knob ("scoop", "Scoop", 0.0f);
    choice ("rtype", "Motor do Robo", { "Talker (LPC)", "Bandas" }, 0);
    choice ("bend", "Bending", { "Smooth", "Stepped" }, 0);
    knob ("flex", "Flex-Tune", 0.0f);
    choice ("htype", "Tipo de harmonia", { "Scalic", "Chromatic", "Chordal" }, 0);
    choice ("ctype", "Acorde", { "Maior", "Maior 7", "Menor", "Menor 7", "Dominante 7", "Menor 7b5", "Diminuto 7", "Aumentado 7", "Sus", "Sus 7" }, 0);
    {   // controles de cada voz de harmonia
        const float level[] = { 70, 70, 70, 70 }, pan[] = { -40, 40, -20, 20 }, det[] = { 7, -7, 7, -7 }, tim[] = { 8, 12, 16, 20 };
        for (int v = 0; v < 4; ++v)
        {
            const juce::String p = "v" + juce::String (v + 1);
            auto add = [&] (const char* id, const char* name, float lo, float hi, float start)
            { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { p + id, 2 }, p + " " + name, juce::NormalisableRange<float> (lo, hi, 1.0f), start)); };
            add ("level", "Nivel", 0, 100, level[v]);  add ("pan", "Pan", -100, 100, pan[v]);  add ("gender", "Gender", -100, 100, 0);
            add ("detune", "Detune", -50, 50, det[v]); add ("vib", "Vibrato", 0, 100, 0);       add ("timing", "Timing", 0, 80, tim[v]);
        }
    }
    knob ("ref", "Referencia (Hz)", 440.0f, 400.0f, 480.0f);
    knob ("cents", "Ajuste fino (cents)", 0.0f, -100.0f, 100.0f);
    knob ("drive", "Saturacao", 20.0f);
    knob ("excite", "Harmonicos", 15.0f);
    knob ("nasal", "Nasal", 0.0f);
    knob ("comp", "Compressao", 0.0f);
    knob ("delay", "Delay", 0.0f);
    knob ("reverb", "Reverb", 0.0f);
    knob ("in", "Input Level", 50.0f);
    knob ("out", "Output Level", 50.0f);
    choice ("power", "Power", { "Off", "On" }, 1);
    const int defaults[] = { 6, 8, 4, 0 };
    for (int i = 0; i < 4; ++i)
        choice (("i" + juce::String (i + 1)).toRawUTF8(), ("Intervalo voz " + juce::String (i + 1)).toRawUTF8(), kIntervals, defaults[i]);
    return l;
}

// Presets de fabrica. Nao mexem em Tom, Escala, Power, Input e Output: esses sao seus.
struct PresetValue { const char* id; float value; };
struct Preset { const char* name; std::vector<PresetValue> values; };

static const std::vector<PresetValue>& baseValues()
{
    static const std::vector<PresetValue> v {
        { "mode", 0 }, { "voices", 0 }, { "tone", 80 }, { "clarity", 50 }, { "dry", 0 }, { "fx", 80 }, { "retune", 0 }, { "humanize", 0 },
        { "transpose", 0 }, { "robot", 20 }, { "formant", 0 }, { "porta", 0 }, { "scoop", 0 }, { "rtype", 0 }, { "bend", 0 }, { "flex", 0 },
        { "htype", 0 }, { "ctype", 0 }, { "drive", 20 }, { "excite", 15 }, { "nasal", 0 }, { "comp", 0 }, { "delay", 0 }, { "reverb", 0 }, { "i1", 6 }, { "i2", 8 }, { "i3", 4 }, { "i4", 0 },
        { "v1level", 70 }, { "v1pan", -40 }, { "v1gender", 0 }, { "v1detune", 7 },  { "v1vib", 0 }, { "v1timing", 8 },
        { "v2level", 70 }, { "v2pan", 40 },  { "v2gender", 0 }, { "v2detune", -7 }, { "v2vib", 0 }, { "v2timing", 12 },
        { "v3level", 70 }, { "v3pan", -20 }, { "v3gender", 0 }, { "v3detune", 7 },  { "v3vib", 0 }, { "v3timing", 16 },
        { "v4level", 70 }, { "v4pan", 20 },  { "v4gender", 0 }, { "v4detune", -7 }, { "v4vib", 0 }, { "v4timing", 20 } };
    return v;
}

static const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> p {
        { "Init (padrao)", {} },
        // Instrumento vocal polifonico: humano + talker em acorde, transicoes suaves, brilho nostalgico
        { "Digital Love (estilo Vocalist)", { { "mode", 1 }, { "voices", 2 }, { "retune", 8 }, { "robot", 55 }, { "bend", 0 }, { "porta", 1 },
            { "fx", 100 }, { "tone", 72 }, { "clarity", 45 }, { "drive", 22 }, { "excite", 35 }, { "comp", 30 }, { "delay", 10 }, { "reverb", 12 },
            { "i1", 6 }, { "i2", 8 }, { "v1level", 30 }, { "v1pan", -60 }, { "v1detune", 7 }, { "v1timing", 10 },
            { "v2level", 26 }, { "v2pan", 60 }, { "v2detune", -7 }, { "v2timing", 16 } } },
        // Vocoder seco, compacto, nasal e metalico, com cortes precisos
        { "Harder Better (estilo Talker)", { { "mode", 0 }, { "rtype", 0 }, { "voices", 0 }, { "fx", 100 }, { "tone", 92 }, { "clarity", 75 },
            { "bend", 1 }, { "drive", 55 }, { "excite", 40 }, { "nasal", 45 }, { "comp", 55 } } },
        // Suave, levemente agudo e etereo: afinacao polida, sem vocoder, com dobras, eco e reverb
        { "Fireflies (Auto-Tune suave)", { { "mode", 1 }, { "voices", 2 }, { "robot", 0 }, { "retune", 12 }, { "formant", 14 }, { "fx", 100 }, { "tone", 80 },
            { "drive", 8 }, { "excite", 40 }, { "comp", 45 }, { "delay", 22 }, { "reverb", 30 },
            { "i1", 5 }, { "i2", 5 }, { "v1level", 36 }, { "v1pan", -65 }, { "v1detune", 9 }, { "v1timing", 16 }, { "v1gender", 12 },
            { "v2level", 36 }, { "v2pan", 65 }, { "v2detune", -9 }, { "v2timing", 24 }, { "v2gender", 12 } } },
        // Agudo, nasal e caricato, notas travadas: formant alto, talker e oitava discreta
        { "Blue (estilo Eiffel 65)", { { "mode", 1 }, { "voices", 1 }, { "retune", 0 }, { "bend", 1 }, { "robot", 55 }, { "formant", 55 }, { "fx", 100 },
            { "tone", 85 }, { "clarity", 55 }, { "drive", 30 }, { "excite", 25 }, { "nasal", 60 }, { "comp", 45 }, { "reverb", 6 },
            { "i1", 10 }, { "v1level", 18 }, { "v1pan", 0 }, { "v1detune", 0 }, { "v1timing", 0 }, { "v1gender", 30 } } } };
    return p;
}

class DigiListProcessor : public juce::AudioProcessor
{
public:
    DigiListProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "params", createLayout())
    {
        const char* ids[] = { "mode", "voices", "key", "scale", "tone", "clarity", "dry", "fx", "retune", "humanize",
                              "transpose", "robot", "formant", "in", "out", "power", "i1", "i2", "i3", "i4", "porta", "scoop", "rtype", "bend", "flex", "htype", "ctype", "ref", "cents", "drive", "excite", "nasal", "comp", "delay", "reverb" };
        for (int i = 0; i < kCount; ++i) raw[i] = params.getRawParameterValue (ids[i]);   // buscados uma vez so
        const char* names[] = { "level", "pan", "gender", "detune", "vib", "timing" };
        for (int v = 0; v < 4; ++v)
            for (int k = 0; k < 6; ++k) voiceRaw[v][k] = params.getRawParameterValue ("v" + juce::String (v + 1) + names[k]);
    }

    bool isBusesLayoutSupported (const BusesLayout& b) const override
    {
        const auto out = b.getMainOutputChannelSet();
        return out == b.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }
    void prepareToPlay (double sampleRate, int) override
    {
        engine.prepare (sampleRate);
        setLatencySamples (engine.getLatency());
        for (auto& d : delayLine) d.assign ((size_t) engine.getLatency(), 0.0f);
        delayPos = 0;
        inGain.reset (sampleRate, 0.03);  outGain.reset (sampleRate, 0.03);
        inGain.setCurrentAndTargetValue (value (kIn) * 0.02f);
        outGain.setCurrentAndTargetValue (value (kOut) * 0.02f);
        bypassMix = value (kPower) > 0.5f ? 0.0f : 1.0f;
        appliedMode = (int) value (kMode); modeGain = 1.0f; modeStep = (float) (1.0 / (0.01 * sampleRate));
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        digi::gRefA4 = value (kRef);                                    // referencia de afinacao desta instancia
        for (const auto meta : midi)                     // MIDI primeiro: as teclas valem ja neste bloco
        {
            const auto m = meta.getMessage();
            if (m.isNoteOnOrOff()) engine.midi (m.getNoteNumber(), m.isNoteOn());
            else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.midiClear();
        }
        digi::Controls c;
        const int requestedMode = (int) value (kMode);                 // troca de modo com fade curto (sem estalo)
        if (requestedMode != appliedMode && modeGain <= 0.001f) appliedMode = requestedMode;
        const float modeTarget = requestedMode == appliedMode ? 1.0f : 0.0f;
        c.mode = appliedMode;   c.voices = (int) value (kVoices) + 1;
        c.key = (int) value (kKey);     c.scale = (int) value (kScale);
        c.tone = value (kTone) * 0.01f; c.clarity = value (kClarity) * 0.01f;
        c.dry = value (kDry) * 0.01f;   c.fx = value (kFx) * 0.01f;
        c.retune = value (kRetune) * 0.01f; c.humanize = value (kHumanize) * 0.01f;
        c.transpose = value (kTranspose);   c.robot = value (kRobot) * 0.01f;
        c.formant = value (kFormant) * 0.01f;
        for (int i = 0; i < 4; ++i) c.interval[(size_t) i] = (int) value (kInt1 + i);
        c.cents = value (kCents);
        c.drive = value (kDrive) * 0.01f;  c.excite = value (kExcite) * 0.01f;
        c.nasal = value (kNasal) * 0.01f;  c.squash = value (kComp) * 0.01f;
        c.delay = value (kDelay) * 0.01f;  c.verb = value (kReverb) * 0.01f;
        c.portamento = value (kPorta);  c.scoop = value (kScoop);
        c.robotType = (int) value (kRType);  c.stepped = value (kBend) > 0.5f;
        c.flex = value (kFlex) * 0.01f;  c.harmType = (int) value (kHType);  c.chordType = (int) value (kCType);
        for (int v = 0; v < 4; ++v)
        {
            auto& vc = c.vc[(size_t) v];
            vc.level = voiceRaw[v][0]->load() * 0.01f;  vc.pan = voiceRaw[v][1]->load() * 0.01f;  vc.gender = voiceRaw[v][2]->load() * 0.01f;
            vc.detune = voiceRaw[v][3]->load();         vc.vibrato = voiceRaw[v][4]->load() * 0.5f;  vc.timing = voiceRaw[v][5]->load();
        }
        engine.set (c);

        inGain.setTargetValue (value (kIn) * 0.02f);
        outGain.setTargetValue (value (kOut) * 0.02f);
        const float bypassTarget = value (kPower) > 0.5f ? 0.0f : 1.0f;
        const int channels = juce::jmin (2, buffer.getNumChannels());
        const size_t ring = delayLine[0].size();
        float inPeak = 0.0f, outPeak = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float x[2] = { 0.0f, 0.0f }, delayed[2] = { 0.0f, 0.0f }, mono = 0.0f;
            for (int ch = 0; ch < channels; ++ch) { x[ch] = buffer.getSample (ch, i); mono += x[ch]; }
            mono /= (float) juce::jmax (1, channels);
            for (int ch = 0; ch < channels; ++ch)             // audio original, atrasado igual ao efeito
            {
                delayed[ch] = delayLine[ch][delayPos];
                delayLine[ch][delayPos] = x[ch];
            }
            if (++delayPos >= ring) delayPos = 0;

            bypassMix += 0.003f * (bypassTarget - bypassMix);
            if (std::abs (bypassTarget - bypassMix) < 1.0e-4f) bypassMix = bypassTarget;

            const float fed = mono * inGain.getNextValue();
            const float gain = outGain.getNextValue();
            float left = 0.0f, right = 0.0f;
            if (bypassMix < 1.0f) engine.process (fed, left, right);   // bypass total nao gasta processador
            modeGain += (modeTarget > modeGain ? 1.0f : -1.0f) * std::min (std::abs (modeTarget - modeGain), modeStep);
            const float g2 = gain * modeGain;
            const float proc[2] = { left * g2, channels > 1 ? right * g2 : 0.5f * (left + right) * g2 };

            for (int ch = 0; ch < channels; ++ch)
                buffer.setSample (ch, i, delayed[ch] * bypassMix + proc[ch] * (1.0f - bypassMix));
            inPeak = std::max (inPeak, std::abs (fed));
            outPeak = std::max (outPeak, std::abs (buffer.getSample (0, i)));
        }
        note = engine.getNote();
        autoKeyShown = engine.getAutoKey();  autoMinorShown = engine.getAutoMinor();
        inLevel = inPeak; outLevel = outPeak;
    }
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "DigiList Studio"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return (int) factoryPresets().size(); }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override
    {
        if (index < 0 || index >= getNumPrograms() || index == currentProgram) return;
        currentProgram = index;
        auto apply = [this] (const PresetValue& v)
        { if (auto* p = params.getParameter (v.id)) p->setValueNotifyingHost (p->convertTo0to1 (v.value)); };
        for (const auto& v : baseValues()) apply (v);                       // zera o que sobrou do preset anterior
        for (const auto& v : factoryPresets()[(size_t) index].values) apply (v);
    }
    const juce::String getProgramName (int index) override
    { return index >= 0 && index < getNumPrograms() ? juce::String (factoryPresets()[(size_t) index].name) : juce::String(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        auto state = params.copyState();
        state.setProperty ("preset", currentProgram, nullptr);
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void* data, int bytes) override
    {
        if (auto xml = getXmlFromBinary (data, bytes))
        {
            params.replaceState (juce::ValueTree::fromXml (*xml));
            currentProgram = juce::jlimit (0, getNumPrograms() - 1, xml->getIntAttribute ("preset", 0));
        }
    }

    APVTS params;
    std::atomic<int> note { -1 }, autoKeyShown { -1 }, autoMinorShown { -1 };
    std::atomic<float> inLevel { 0.0f }, outLevel { 0.0f };

private:
    enum { kMode, kVoices, kKey, kScale, kTone, kClarity, kDry, kFx, kRetune, kHumanize, kTranspose,
           kRobot, kFormant, kIn, kOut, kPower, kInt1, kInt2, kInt3, kInt4, kPorta, kScoop, kRType, kBend, kFlex, kHType, kCType, kRef, kCents, kDrive, kExcite, kNasal, kComp, kDelay, kReverb, kCount };
    float value (int id) const { return raw[id]->load(); }

    digi::Engine engine;
    std::atomic<float>* raw[kCount] {};
    std::atomic<float>* voiceRaw[4][6] {};
    std::vector<float> delayLine[2];
    size_t delayPos = 0;
    float bypassMix = 0.0f, modeGain = 1.0f, modeStep = 0.002f;
    int appliedMode = 0, currentProgram = 0;
    juce::SmoothedValue<float> inGain { 1.0f }, outGain { 1.0f };
};

#include "Editor.h"

juce::AudioProcessorEditor* DigiListProcessor::createEditor() { return new DigiListEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
