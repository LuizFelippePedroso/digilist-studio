// DigiList Studio - fase 1: plugin vazio (o audio passa sem alteracao)
#include <juce_audio_utils/juce_audio_utils.h>

class DigiListEditor : public juce::AudioProcessorEditor
{
public:
    explicit DigiListEditor (juce::AudioProcessor& p) : AudioProcessorEditor (p)
    {
        setSize (480, 240);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff111111));

        auto lcd = getLocalBounds().reduced (30, 60);
        g.setColour (juce::Colour (0xff9acd32));
        g.fillRoundedRectangle (lcd.toFloat(), 6.0f);

        g.setColour (juce::Colour (0xff14240a));
        g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
        g.drawText ("DigiList Studio", lcd.removeFromTop (75), juce::Justification::centred);
        g.setFont (juce::Font (juce::FontOptions (15.0f)));
        g.drawText ("Fase 1 - plugin vazio", lcd, juce::Justification::centred);
    }
};

class DigiListProcessor : public juce::AudioProcessor
{
public:
    DigiListProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == layouts.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    // Sem alteracao: o que entra no buffer e o que sai
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override { return new DigiListEditor (*this); }
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DigiList Studio"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
