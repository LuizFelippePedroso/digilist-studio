// DigiList Studio: harmonizador e voz de robo
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

using APVTS = juce::AudioProcessorValueTreeState;

static APVTS::ParameterLayout createLayout()
{
    APVTS::ParameterLayout l;
    auto choice = [&] (const char* id, const char* name, juce::StringArray items, int start)
    { l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 2 }, name, items, start)); };
    auto knob = [&] (const char* id, const char* name, float start)
    { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 2 }, name,
          juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), start)); };
    choice ("mode", "Modo", { "Robo", "Digital" }, 0);
    choice ("voices", "Vozes", { "Solo", "Dupla", "Trio", "Quarteto" }, 0);
    choice ("key", "Tom", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "Auto" }, 12);
    choice ("scale", "Escala", { "Major", "Minor", "Whole Tone", "Diminished", "Blues",
                                 "Dorian", "Harmonic Minor", "Melodic Minor" }, 0);
    knob ("tone", "Brilho", 80.0f);
    knob ("clarity", "Clareza", 50.0f);
    knob ("dry", "Voz limpa", 0.0f);
    knob ("fx", "Efeito", 80.0f);
    knob ("retune", "Retune Speed", 0.0f);
    knob ("humanize", "Humanize", 0.0f);
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "transpose", 2 }, "Transpose",
          juce::NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f));
    knob ("robot", "Robo", 30.0f);
    knob ("in", "Input Level", 50.0f);
    knob ("out", "Output Level", 50.0f);
    choice ("power", "Power", { "Off", "On" }, 1);
    return l;
}

class DigiListProcessor : public juce::AudioProcessor
{
public:
    DigiListProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "params", createLayout()) {}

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
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto v = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
        digi::Controls c;
        c.mode = (int) v ("mode");   c.voices = (int) v ("voices") + 1;
        c.key = (int) v ("key");     c.scale = (int) v ("scale");
        c.tone = v ("tone") * 0.01f; c.clarity = v ("clarity") * 0.01f;
        c.dry = v ("dry") * 0.01f;   c.fx = v ("fx") * 0.01f;
        c.retune = v ("retune") * 0.01f; c.humanize = v ("humanize") * 0.01f;
        c.transpose = v ("transpose");   c.robot = v ("robot") * 0.01f;
        engine.set (c);
        const bool on = v ("power") > 0.5f;
        const float inGain = v ("in") * 0.02f, outGain = v ("out") * 0.02f;
        if (! on) { c.dry = 1.0f; c.fx = 0.0f; engine.set (c); }
        float inPeak = 0.0f, outPeak = 0.0f;

        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOnOrOff()) engine.midi (m.getNoteNumber(), m.isNoteOn());
        }
        const bool stereo = buffer.getNumChannels() > 1;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float in = stereo ? 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i))
                                    : buffer.getSample (0, i);
            float left = 0.0f, right = 0.0f;
            const float fed = in * (on ? inGain : 1.0f);
            engine.process (fed, left, right);
            if (on) { left *= outGain; right *= outGain; }
            inPeak = std::max (inPeak, std::abs (fed));
            outPeak = std::max (outPeak, std::abs (left));
            buffer.setSample (0, i, stereo ? left : 0.5f * (left + right));
            if (stereo) buffer.setSample (1, i, right);
        }
        note = engine.getNote();
        inLevel = inPeak; outLevel = outPeak;
    }
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "DigiList Studio"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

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
    std::atomic<int> note { -1 };
    std::atomic<float> inLevel { 0.0f }, outLevel { 0.0f };

private:
    digi::Engine engine;
};

#include "Editor.h"

juce::AudioProcessorEditor* DigiListProcessor::createEditor() { return new DigiListEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
