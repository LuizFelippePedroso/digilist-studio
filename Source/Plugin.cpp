// DigiList Studio - fase 2: deteccao de nota e uma voz de harmonia (Scalic)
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

static APVTS::ParameterLayout createLayout()
{
    using Choice = juce::AudioParameterChoice;
    using Float = juce::AudioParameterFloat;
    APVTS::ParameterLayout layout;
    layout.add (std::make_unique<Choice> (juce::ParameterID { "key", 1 }, "Tom", noteNames(), 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "scale", 1 }, "Escala",
        juce::StringArray { "Major", "Minor", "Whole Tone", "Diminished", "Blues",
                            "Dorian", "Harmonic Minor", "Melodic Minor" }, 0));
    layout.add (std::make_unique<Choice> (juce::ParameterID { "interval", 1 }, "Intervalo",
        juce::StringArray { "Oitava abaixo", "6a abaixo", "5a abaixo", "4a abaixo", "3a abaixo",
                            "Unissono", "3a acima", "4a acima", "5a acima", "6a acima",
                            "Oitava acima" }, 6));
    layout.add (std::make_unique<Float> (juce::ParameterID { "lead", 1 }, "Sua voz",
        juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f));
    layout.add (std::make_unique<Float> (juce::ParameterID { "voice", 1 }, "Harmonia",
        juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 70.0f));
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
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto value = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
        harmonizer.setHarmony ((int) value ("key"), (int) value ("scale"), (int) value ("interval"));
        const float lead = value ("lead") * 0.01f, voice = value ("voice") * 0.01f;

        const int channels = juce::jmin (2, buffer.getNumChannels());
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float mono = 0.0f;
            for (int c = 0; c < channels; ++c) mono += buffer.getSample (c, i);
            const float harmony = harmonizer.process (mono / (float) juce::jmax (1, channels)) * voice;

            // Sua voz e atrasada igual a harmonia, para as duas chegarem juntas
            for (int c = 0; c < channels; ++c)
            {
                const float delayed = dry[c][dryPos];
                dry[c][dryPos] = buffer.getSample (c, i);
                buffer.setSample (c, i, delayed * lead + harmony);
            }
            if (++dryPos >= dry[0].size()) dryPos = 0;
        }
        sungNote = harmonizer.getSungNote();
        voiceNote = harmonizer.getVoiceNote();
    }
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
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
    std::atomic<int> sungNote { -1 }, voiceNote { -1 };

private:
    digi::Harmonizer harmonizer;
    std::vector<float> dry[2];
    size_t dryPos = 0;
};

class DigiListEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DigiListEditor (DigiListProcessor& p) : AudioProcessorEditor (p), processor (p)
    {
        const char* ids[] = { "key", "scale", "interval" };
        for (int i = 0; i < 3; ++i)
        {
            auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p.params.getParameter (ids[i]));
            boxes[i].addItemList (choice->choices, 1);
            addAndMakeVisible (boxes[i]);
            boxLinks[i] = std::make_unique<APVTS::ComboBoxAttachment> (p.params, ids[i], boxes[i]);
        }
        const char* sliderIds[] = { "lead", "voice" };
        for (int i = 0; i < 2; ++i)
        {
            sliders[i].setSliderStyle (juce::Slider::RotaryVerticalDrag);
            sliders[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 18);
            sliders[i].setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffc62828));
            sliders[i].setColour (juce::Slider::thumbColourId, juce::Colour (0xffd4af37));
            addAndMakeVisible (sliders[i]);
            sliderLinks[i] = std::make_unique<APVTS::SliderAttachment> (p.params, sliderIds[i], sliders[i]);
        }
        setSize (520, 340);
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff111111));
        const juce::Rectangle<int> lcd (20, 20, 480, 100);
        g.setColour (juce::Colour (0xff9acd32));
        g.fillRoundedRectangle (lcd.toFloat(), 6.0f);
        g.setColour (juce::Colour (0xff14240a));
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.drawText ("DigiList Studio", lcd.withHeight (30), juce::Justification::centred);
        g.setFont (juce::Font (juce::FontOptions (36.0f, juce::Font::bold)));
        g.drawText (noteText (processor.sungNote) + "  >  " + noteText (processor.voiceNote),
                    lcd.withTrimmedTop (25), juce::Justification::centred);

        g.setColour (juce::Colour (0xffc0c0c0));
        g.setFont (juce::Font (juce::FontOptions (14.0f)));
        const char* labels[] = { "Tom", "Escala", "Intervalo" };
        for (int i = 0; i < 3; ++i)
            g.drawText (labels[i], 20 + i * 165, 135, 150, 18, juce::Justification::centred);
        g.drawText ("Sua voz", 110, 210, 110, 18, juce::Justification::centred);
        g.drawText ("Harmonia", 300, 210, 110, 18, juce::Justification::centred);
    }

    void resized() override
    {
        for (int i = 0; i < 3; ++i) boxes[i].setBounds (20 + i * 165, 158, 150, 28);
        sliders[0].setBounds (110, 230, 110, 95);
        sliders[1].setBounds (300, 230, 110, 95);
    }

private:
    void timerCallback() override { repaint (20, 20, 480, 100); }

    DigiListProcessor& processor;
    juce::ComboBox boxes[3];
    juce::Slider sliders[2];
    std::unique_ptr<APVTS::ComboBoxAttachment> boxLinks[3];
    std::unique_ptr<APVTS::SliderAttachment> sliderLinks[2];
};

juce::AudioProcessorEditor* DigiListProcessor::createEditor() { return new DigiListEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
