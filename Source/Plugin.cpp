// DigiList Studio - fase 4: humanizacao, gender e mixagem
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
            const auto get = [&] (const char* name) { return value (id (name, v)); };
            const int gender = (int) get ("gen");
            const float g = gender == 0 ? 0.0f : value (gender == 1 ? "g1" : "g2") * 0.01f;
            digi::VoiceSettings s;
            s.interval = (int) get ("int");
            s.detune = get ("det");           s.detuneRandom = get ("detr");
            s.pitchRandom = (int) get ("prnd");
            s.vibType = (int) get ("vtyp");   s.vibDepth = get ("vdep");
            s.vibRate = get ("vrat");         s.vibDelay = get ("vdel");       s.vibRandom = get ("vrnd");
            s.scoopAmount = get ("scam");     s.scoopRate = get ("scrt");      s.scoopChance = get ("scoc");
            s.timingMs = get ("tim");         s.timingRandom = get ("timr");
            s.attackMs = get ("att");         s.releaseMs = get ("rel");
            s.formant = std::pow (2.0f, g * 5.0f / 12.0f);
            harmonizer.setVoice (v, s);
            const float level = value (id ("on", v)) > 0.5f ? value (id ("lvl", v)) * 0.01f * master : 0.0f;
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
        knob (leadPan, "leadpan");
        knob (gender1, "g1");
        knob (gender2, "g2");
        for (int v = 0; v < 4; ++v)
        {
            toggle (on[v], id ("on", v), "Voz " + juce::String (v + 1));
            combo (interval[v], id ("int", v));
            knob (level[v], id ("lvl", v));
            knob (pan[v], id ("pan", v));

            tabs[v].setButtonText ("Ajustar voz " + juce::String (v + 1));
            tabs[v].setClickingTogglesState (true);
            tabs[v].setRadioGroupId (1);
            tabs[v].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc62828));
            tabs[v].onClick = [this] { showPage(); };
            addAndMakeVisible (tabs[v]);

            for (int e = 0; e < kNumExtras; ++e)
                if (extras[e].choices != nullptr) combo (boxesX[v][e], id (extras[e].id, v));
                else                              knob (knobsX[v][e], id (extras[e].id, v));
        }
        tabs[0].setToggleState (true, juce::dontSendNotification);
        showPage();
        setSize (720, 640);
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
            g.drawRoundedRectangle ((float) (20 + v * 172), 200.0f, 164.0f, 162.0f, 6.0f, 1.5f);

        g.setColour (juce::Colour (0xffc0c0c0));
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        const char* top[] = { "Velocidade", "Sua voz", "Pan da voz", "Harmonias", "Gender 1", "Gender 2" };
        for (int i = 0; i < 6; ++i) label (g, top[i], 250 + i * 75, 100, 75);
        label (g, "Tom", 20, 100, 70);
        label (g, "Escala", 100, 100, 140);
        for (int v = 0; v < 4; ++v)
        {
            label (g, "Volume", 24 + v * 172, 272, 78);
            label (g, "Pan", 102 + v * 172, 272, 78);
        }
        for (int e = 0; e < kNumExtras; ++e)
            label (g, extras[e].name, 20 + (e % 8) * 85, 408 + (e / 8) * 112, 85);
    }

    void resized() override
    {
        keyBox.setBounds (20, 122, 70, 28);
        scaleBox.setBounds (100, 122, 140, 28);
        corr.setBounds (20, 162, 220, 26);
        juce::Slider* top[] = { &speed, &lead, &leadPan, &master, &gender1, &gender2 };
        for (int i = 0; i < 6; ++i) top[i]->setBounds (250 + i * 75, 116, 75, 78);
        for (int v = 0; v < 4; ++v)
        {
            const int x = 20 + v * 172;
            on[v].setBounds (x + 45, 206, 90, 24);
            interval[v].setBounds (x + 10, 236, 144, 28);
            level[v].setBounds (x + 4, 288, 78, 72);
            pan[v].setBounds (x + 82, 288, 78, 72);
            tabs[v].setBounds (x, 372, 164, 28);
            for (int e = 0; e < kNumExtras; ++e)
            {
                const int cx = 20 + (e % 8) * 85, cy = 428 + (e / 8) * 112;
                boxesX[v][e].setBounds (cx + 2, cy + 20, 81, 28);
                knobsX[v][e].setBounds (cx + 4, cy, 77, 80);
            }
        }
    }

private:
    void showPage()
    {
        for (int v = 0; v < 4; ++v)
            for (int e = 0; e < kNumExtras; ++e)
            {
                const bool shown = tabs[v].getToggleState();
                boxesX[v][e].setVisible (shown && extras[e].choices != nullptr);
                knobsX[v][e].setVisible (shown && extras[e].choices == nullptr);
            }
    }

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

    const juce::Rectangle<int> lcd { 20, 14, 680, 76 };
    DigiListProcessor& owner;
    juce::ComboBox keyBox, scaleBox, interval[4];
    juce::ToggleButton corr, on[4];
    juce::Slider speed, lead, master, leadPan, gender1, gender2, level[4], pan[4], knobsX[4][kNumExtras];
    juce::ComboBox boxesX[4][kNumExtras];
    juce::TextButton tabs[4];
    std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> boxLinks;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonLinks;
    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderLinks;
};

juce::AudioProcessorEditor* DigiListProcessor::createEditor() { return new DigiListEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigiListProcessor(); }
