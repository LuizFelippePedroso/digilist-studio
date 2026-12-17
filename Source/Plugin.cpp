// DigiList Studio - fase 5: modos Scalic, Chromatic, Chordal, Pitch Correct e Vocoder
#include <juce_audio_utils/juce_audio_utils.h>
#include "Harmonizer.h"

using APVTS = juce::AudioProcessorValueTreeState;

static juce::StringArray noteNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

static juce::String noteText (int midi)
{
    return midi < 0 ? "--" : noteNames()[midi % 12] + juce::String (midi / 12 - 1);
}

static juce::String id (const char* name, int v) { return name + juce::String (v + 1); }

// Controles da pagina de cada voz. choices != nullptr = lista
struct Extra { const char* id; const char* name; float min, max, step, start; const char* choices; };
static const Extra extras[] = {
    { "det",  "Detune",        -100, 100, 1,    0,   nullptr },
    { "detr", "Detune aleat.",    0,  25, 1,    5,   nullptr },
    { "prnd", "Pitch aleat.",     0,   3, 1,    1,   "Desligado|Low|Medium|High" },
    { "gen",  "Gender",           0,   2, 1,    0,   "Desligado|Gender 1|Gender 2" },
    { "vtyp", "Onda vibrato",     0,   3, 1,    0,   "Sine|Square|Saw Up|Saw Down" },
    { "vdep", "Vibrato",          0, 100, 1,   15,   nullptr },
    { "vrat", "Vib. Hz",          0, 9.9f, 0.1f, 5.5f, nullptr },
    { "vdel", "Vib. atraso s",    0, 2.5f, 0.1f, 0.4f, nullptr },
    { "vrnd", "Vib. aleat.",      1,  10, 1,    3,   nullptr },
    { "scam", "Scoop",            0, 900, 10,   0,   nullptr },
    { "scrt", "Scoop veloc.",     0,  10, 1,    5,   nullptr },
    { "scoc", "Scoop freq. %",    0, 100, 1,   50,   nullptr },
    { "tim",  "Timing ms",        0,  80, 5,   15,   nullptr },
    { "timr", "Timing aleat.",    1,  10, 1,    3,   nullptr },
    { "att",  "Attack ms",        1, 500, 1,   20,   nullptr },
    { "rel",  "Release ms",      10, 1000, 1, 120,   nullptr } };
constexpr int kNumExtras = 16;

static APVTS::ParameterLayout createLayout()
{
    using Choice = juce::AudioParameterChoice;
    using Float = juce::AudioParameterFloat;
    APVTS::ParameterLayout layout;
    layout.add (std::make_unique<Choice> (juce::ParameterID { "key", 1 }, "Tom", noteNames(), 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "scale", 1 }, "Escala",
        juce::StringArray { "Major", "Minor", "Whole Tone", "Diminished", "Blues",
                            "Dorian", "Harmonic Minor", "Melodic Minor" }, 0));
    const auto percent = juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f);
    const juce::StringArray intervals { "Oitava abaixo", "6a abaixo", "5a abaixo", "4a abaixo", "3a abaixo",
                                        "Unissono", "3a acima", "4a acima", "5a acima", "6a acima", "Oitava acima",
                                        "2 oitavas abaixo", "2 oitavas acima" };
    layout.add (std::make_unique<Float> (juce::ParameterID { "lead", 1 }, "Sua voz", percent, 100.0f));
    layout.add (std::make_unique<Float> (juce::ParameterID { "voice", 1 }, "Harmonias", percent, 80.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "corr", 1 }, "Correcao", false));
    layout.add (std::make_unique<Float> (juce::ParameterID { "speed", 1 }, "Velocidade", percent, 50.0f));

    const int startInterval[] = { 6, 8, 4, 0 };
    const float startPan[] = { -20.0f, 20.0f, -35.0f, 35.0f };
    for (int v = 0; v < 4; ++v)
    {
        const auto name = "Voz " + juce::String (v + 1);
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id ("on", v), 1 }, name + " ligada", v == 0));
        layout.add (std::make_unique<Choice> (juce::ParameterID { id ("int", v), 1 }, name + " intervalo", intervals, startInterval[v]));
        layout.add (std::make_unique<Float> (juce::ParameterID { id ("lvl", v), 1 }, name + " volume", percent, 70.0f));
        layout.add (std::make_unique<Float> (juce::ParameterID { id ("pan", v), 1 }, name + " pan",
            juce::NormalisableRange<float> (-50.0f, 50.0f, 1.0f), startPan[v]));
    }
    const auto pan = juce::NormalisableRange<float> (-50.0f, 50.0f, 1.0f);
    const auto amount = juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f);
    layout.add (std::make_unique<Float> (juce::ParameterID { "leadpan", 1 }, "Pan da sua voz", pan, 0.0f));
    layout.add (std::make_unique<Float> (juce::ParameterID { "g1", 1 }, "Gender 1", amount, 40.0f));
    layout.add (std::make_unique<Float> (juce::ParameterID { "g2", 1 }, "Gender 2", amount, -40.0f));

    const float startDetune[] = { 8, -8, 12, -12 }, startTiming[] = { 15, 25, 20, 30 };
    for (int v = 0; v < 4; ++v)
        for (const auto& e : extras)
        {
            const juce::ParameterID pid { id (e.id, v), 1 };
            const auto name = "Voz " + juce::String (v + 1) + " " + e.name;
            float start = e.start;
            if (juce::String (e.id) == "det") start = startDetune[v];
            if (juce::String (e.id) == "tim") start = startTiming[v];
            if (e.choices != nullptr)
                layout.add (std::make_unique<Choice> (pid, name, juce::StringArray::fromTokens (e.choices, "|", ""), (int) start));
            else
                layout.add (std::make_unique<Float> (pid, name, juce::NormalisableRange<float> (e.min, e.max, e.step), start));
        }
    layout.add (std::make_unique<Choice> (juce::ParameterID { "mode", 1 }, "Modo",
        juce::StringArray { "Scalic", "Chromatic", "Chordal", "Pitch Correct", "Vocoder (MIDI)" }, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "chroot", 1 }, "Acorde", noteNames(), 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "chtype", 1 }, "Tipo de acorde",
        juce::StringArray { "Major", "Major 7th", "Minor", "Minor 7th", "Dominant 7th", "Minor 7th b5",
                            "Diminished 7th", "Augmented 7th", "Suspended", "Suspended 7th" }, 0));
    layout.add (std::make_unique<Float> (juce::ParameterID { "porta", 1 }, "Portamento",
        juce::NormalisableRange<float> (0.0f, 10.0f, 1.0f), 0.0f));
    layout.add (std::make_unique<Float> (juce::ParameterID { "bend", 1 }, "Pitch Bend",
        juce::NormalisableRange<float> (0.0f, 12.0f, 1.0f), 2.0f));

    juce::StringArray semitones;
    for (int s = -24; s <= 24; ++s) semitones.add ((s > 0 ? "+" : "") + juce::String (s) + " semitons");
    const juce::StringArray chordSteps { "4a nota abaixo", "3a nota abaixo", "2a nota abaixo", "1a nota abaixo",
                                         "1a nota acima", "2a nota acima", "3a nota acima", "4a nota acima" };
    const int startSemi[] = { 4, 7, -5, -12 }, startChord[] = { 4, 5, 3, 1 };
    for (int v = 0; v < 4; ++v)
    {
        const auto name = "Voz " + juce::String (v + 1);
        layout.add (std::make_unique<Choice> (juce::ParameterID { id ("semi", v), 1 }, name + " semitons", semitones, startSemi[v] + 24));
        layout.add (std::make_unique<Choice> (juce::ParameterID { id ("chd", v), 1 }, name + " nota do acorde", chordSteps, startChord[v]));
    }
    return layout;
}

class DigiListProcessor : public juce::AudioProcessor
{
public:
    DigiListProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "params", createLayout()) {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == layouts.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void prepareToPlay (double sampleRate, int) override
    {
        harmonizer.prepare (sampleRate);
        setLatencySamples (harmonizer.getLatency());   // a DAW compensa o atraso
        for (auto& d : dry) d.assign ((size_t) harmonizer.getLatency(), 0.0f);
        dryPos = 0;
        corrMix = 0.0f;
        for (auto& g : gains) g = {};
        held.fill (-1);
        wheel = 0.0f;
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto value = [this] (const juce::String& name) { return params.getRawParameterValue (name)->load(); };
        harmonizer.setKey ((int) value ("key"), (int) value ("scale"));
        harmonizer.setSpeed (value ("speed") * 0.01f);
        const float lead = value ("lead") * 0.01f, master = value ("voice") * 0.01f;
        const auto mode = static_cast<digi::Mode> ((int) value ("mode"));
        harmonizer.setMode (mode);
        harmonizer.setChord ((int) value ("chroot"), (int) value ("chtype"));
        harmonizer.setPortamento (value ("porta"));
        const float bendRange = value ("bend");
        const float corrTarget = (value ("corr") > 0.5f || mode == digi::Mode::pitchCorrect) ? 1.0f : 0.0f;

        const int channels = juce::jmin (2, buffer.getNumChannels());
        float target[4][2];
        for (int v = 0; v < 4; ++v)
        {
            const auto get = [&] (const char* name) { return value (id (name, v)); };
            const int gender = (int) get ("gen");
            const float g = gender == 0 ? 0.0f : value (gender == 1 ? "g1" : "g2") * 0.01f;
            digi::VoiceSettings s;
            s.interval = (int) get ("int");
            s.semitones = (int) get ("semi") - 24;
            const int chordIndex = (int) get ("chd");
            s.chordStep = chordIndex < 4 ? chordIndex - 4 : chordIndex - 3;
            s.enabled = value (id ("on", v)) > 0.5f;
            s.detune = get ("det");           s.detuneRandom = get ("detr");
            s.pitchRandom = (int) get ("prnd");
            s.vibType = (int) get ("vtyp");   s.vibDepth = get ("vdep");
            s.vibRate = get ("vrat");         s.vibDelay = get ("vdel");       s.vibRandom = get ("vrnd");
            s.scoopAmount = get ("scam");     s.scoopRate = get ("scrt");      s.scoopChance = get ("scoc");
            s.timingMs = get ("tim");         s.timingRandom = get ("timr");
            s.attackMs = get ("att");         s.releaseMs = get ("rel");
            s.formant = std::pow (2.0f, g * 5.0f / 12.0f);
            harmonizer.setVoice (v, s);
            const float level = (value (id ("on", v)) > 0.5f || mode == digi::Mode::vocoder) ? value (id ("lvl", v)) * 0.01f * master : 0.0f;
            const float angle = (value (id ("pan", v)) + 50.0f) * 0.01f * juce::MathConstants<float>::halfPi;
            target[v][0] = channels == 1 ? level : level * std::cos (angle) * juce::MathConstants<float>::sqrt2;
            target[v][1] = level * std::sin (angle) * juce::MathConstants<float>::sqrt2;
        }

        const float leadAngle = (value ("leadpan") + 50.0f) * 0.01f * juce::MathConstants<float>::halfPi;
        float leadGain[2] = { lead, lead };
        if (channels == 2)
        {
            leadGain[0] *= std::cos (leadAngle) * juce::MathConstants<float>::sqrt2;
            leadGain[1] *= std::sin (leadAngle) * juce::MathConstants<float>::sqrt2;
        }

        auto event = midi.begin();
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            for (; event != midi.end() && (*event).samplePosition <= i; ++event)
                handleMidi ((*event).getMessage());
            for (int v = 0; v < 4; ++v) harmonizer.setMidiNote (v, held[(size_t) v]);
            harmonizer.setBend (wheel * bendRange);

            float mono = 0.0f;
            for (int c = 0; c < channels; ++c) mono += buffer.getSample (c, i);
            const auto f = harmonizer.process (mono / (float) juce::jmax (1, channels));

            corrMix += 0.002f * (corrTarget - corrMix);
            const float wet = corrMix * f.gain;   // sem nota (s, t, respiro) volta a voz original

            // Sua voz e atrasada igual as harmonias, para tudo chegar junto
            for (int c = 0; c < channels; ++c)
            {
                const float delayed = dry[c][dryPos];
                dry[c][dryPos] = buffer.getSample (c, i);
                float out = (delayed * (1.0f - wet) + f.corrected * wet) * leadGain[c];
                for (int v = 0; v < 4; ++v)
                {
                    gains[v][c] += 0.002f * (target[v][c] - gains[v][c]);
                    out += f.voice[(size_t) v] * gains[v][c];
                }
                buffer.setSample (c, i, out);
            }
            if (++dryPos >= dry[0].size()) dryPos = 0;
        }
        sungNote = harmonizer.getSungNote();
        for (int v = 0; v < 4; ++v) voiceNotes[v] = harmonizer.getVoiceNote (v);
        correctedNote = harmonizer.getCorrectedNote();
        cents = harmonizer.getCents();
    }
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DigiList Studio"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    // Guarda os ajustes junto com o projeto da DAW
    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void* data, int bytes) override
    {
        if (auto xml = getXmlFromBinary (data, bytes))
            params.replaceState (juce::ValueTree::fromXml (*xml));
    }

    APVTS params;
    std::atomic<int> sungNote { -1 }, correctedNote { -1 };
    std::atomic<float> cents { 0.0f };
    std::atomic<int> voiceNotes[4] { -1, -1, -1, -1 };

private:
    // Vocoder: cada tecla presa ocupa uma voz (no maximo 4)
    void handleMidi (const juce::MidiMessage& m)
    {
        if (m.isNoteOn())
        {
            auto slot = std::find (held.begin(), held.end(), -1);
            if (slot == held.end()) { slot = held.begin() + next; next = (next + 1) % 4; }
            *slot = m.getNoteNumber();
        }
        else if (m.isNoteOff())  std::replace (held.begin(), held.end(), m.getNoteNumber(), -1);
        else if (m.isPitchWheel()) wheel = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
        else if (m.isAllNotesOff() || m.isAllSoundOff()) held.fill (-1);
    }

    std::array<int, 4> held { -1, -1, -1, -1 };
    int next = 0;
    float wheel = 0.0f;
    digi::Harmonizer harmonizer;
    std::vector<float> dry[2];
    size_t dryPos = 0;
    float corrMix = 0.0f;
    std::array<std::array<float, 2>, 4> gains {};
};

#include "Editor.h"

juce::AudioProcessorEditor* DigiListProcessor::createEditor() { return new DigiListEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
