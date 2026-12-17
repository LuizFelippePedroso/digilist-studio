// DigiList Studio - fase 3: quatro vozes e correcao de afinacao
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
                                        "Unissono", "3a acima", "4a acima", "5a acima", "6a acima", "Oitava acima" };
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
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto value = [this] (const juce::String& name) { return params.getRawParameterValue (name)->load(); };
        harmonizer.setKey ((int) value ("key"), (int) value ("scale"));
        harmonizer.setSpeed (value ("speed") * 0.01f);
        const float lead = value ("lead") * 0.01f, master = value ("voice") * 0.01f;
        const float corrTarget = value ("corr") > 0.5f ? 1.0f : 0.0f;

        const int channels = juce::jmin (2, buffer.getNumChannels());
        float target[4][2];
        for (int v = 0; v < 4; ++v)
        {
            harmonizer.setInterval (v, (int) value (id ("int", v)));
            const float level = value (id ("on", v)) > 0.5f ? value (id ("lvl", v)) * 0.01f * master : 0.0f;
            const float angle = (value (id ("pan", v)) + 50.0f) * 0.01f * juce::MathConstants<float>::halfPi;
            target[v][0] = channels == 1 ? level : level * std::cos (angle) * juce::MathConstants<float>::sqrt2;
            target[v][1] = level * std::sin (angle) * juce::MathConstants<float>::sqrt2;
        }

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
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
                float out = (delayed * (1.0f - wet) + f.corrected * wet) * lead;
                for (int v = 0; v < 4; ++v)
                {
                    gains[v][c] += 0.002f * (target[v][c] - gains[v][c]);
                    out += f.voice[(size_t) v] * f.gain * gains[v][c];
                }
                buffer.setSample (c, i, out);
            }
            if (++dryPos >= dry[0].size()) dryPos = 0;
        }
        sungNote = harmonizer.getSungNote();
        for (int v = 0; v < 4; ++v) voiceNotes[v] = harmonizer.getVoiceNote (v);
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
    std::atomic<int> sungNote { -1 };
    std::atomic<int> voiceNotes[4] { -1, -1, -1, -1 };

private:
    digi::Harmonizer harmonizer;
    std::vector<float> dry[2];
    size_t dryPos = 0;
    float corrMix = 0.0f;
    std::array<std::array<float, 2>, 4> gains {};
};

class DigiListEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DigiListEditor (DigiListProcessor& p) : AudioProcessorEditor (p), owner (p)
    {
        combo (keyBox, "key");
        combo (scaleBox, "scale");
        toggle (corr, "corr", "Correcao de afinacao");
        knob (speed, "speed");
        knob (lead, "lead");
        knob (master, "voice");
        for (int v = 0; v < 4; ++v)
        {
            toggle (on[v], id ("on", v), "Voz " + juce::String (v + 1));
            combo (interval[v], id ("int", v));
            knob (level[v], id ("lvl", v));
            knob (pan[v], id ("pan", v));
        }
        setSize (640, 560);
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff111111));
        g.setColour (juce::Colour (0xff9acd32));
        g.fillRoundedRectangle (lcd.toFloat(), 6.0f);
        g.setColour (juce::Colour (0xff14240a));
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.drawText ("DigiList Studio", lcd.withHeight (30), juce::Justification::centred);

        juce::String notes = noteText (owner.sungNote) + "  > ";
        for (int v = 0; v < 4; ++v)
            notes << "  " << (on[v].getToggleState() ? noteText (owner.voiceNotes[v]) : juce::String ("."));
        g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
        g.drawText (notes, lcd.withTrimmedTop (25), juce::Justification::centred);

        g.setColour (juce::Colour (0xffc62828));
        for (int v = 0; v < 4; ++v)
            g.drawRoundedRectangle ((float) (20 + v * 152), 230.0f, 144.0f, 310.0f, 6.0f, 1.5f);

        g.setColour (juce::Colour (0xffc0c0c0));
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        label (g, "Tom", 20, 118, 90);
        label (g, "Escala", 120, 118, 150);
        label (g, "Velocidade", 280, 118, 100);
        label (g, "Sua voz", 420, 118, 100);
        label (g, "Harmonias", 520, 118, 100);
        for (int v = 0; v < 4; ++v)
        {
            label (g, "Volume", 20 + v * 152, 312, 144);
            label (g, "Pan", 20 + v * 152, 420, 144);
        }
    }

    void resized() override
    {
        keyBox.setBounds (20, 140, 90, 28);
        scaleBox.setBounds (120, 140, 150, 28);
        corr.setBounds (20, 182, 220, 26);
        speed.setBounds (280, 136, 100, 85);
        lead.setBounds (420, 136, 100, 85);
        master.setBounds (520, 136, 100, 85);
        for (int v = 0; v < 4; ++v)
        {
            const int x = 20 + v * 152;
            on[v].setBounds (x + 36, 240, 90, 26);
            interval[v].setBounds (x + 8, 274, 128, 28);
            level[v].setBounds (x + 22, 332, 100, 85);
            pan[v].setBounds (x + 22, 440, 100, 85);
        }
    }

private:
    static void label (juce::Graphics& g, const char* text, int x, int y, int w)
    {
        g.drawText (text, x, y, w, 18, juce::Justification::centred);
    }

    void combo (juce::ComboBox& box, const juce::String& name)
    {
        box.addItemList (dynamic_cast<juce::AudioParameterChoice*> (owner.params.getParameter (name))->choices, 1);
        addAndMakeVisible (box);
        boxLinks.push_back (std::make_unique<APVTS::ComboBoxAttachment> (owner.params, name, box));
    }

    void toggle (juce::ToggleButton& button, const juce::String& name, const juce::String& text)
    {
        button.setButtonText (text);
        button.setColour (juce::ToggleButton::tickColourId, juce::Colour (0xffd4af37));
        addAndMakeVisible (button);
        buttonLinks.push_back (std::make_unique<APVTS::ButtonAttachment> (owner.params, name, button));
    }

    void knob (juce::Slider& s, const juce::String& name)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 18);
        s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffc62828));
        s.setColour (juce::Slider::thumbColourId, juce::Colour (0xffd4af37));
        addAndMakeVisible (s);
        sliderLinks.push_back (std::make_unique<APVTS::SliderAttachment> (owner.params, name, s));
    }

    void timerCallback() override { repaint (lcd); }

    const juce::Rectangle<int> lcd { 20, 20, 600, 85 };
    DigiListProcessor& owner;
    juce::ComboBox keyBox, scaleBox, interval[4];
    juce::ToggleButton corr, on[4];
    juce::Slider speed, lead, master, level[4], pan[4];
    std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> boxLinks;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonLinks;
    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderLinks;
};

juce::AudioProcessorEditor* DigiListProcessor::createEditor() { return new DigiListEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
