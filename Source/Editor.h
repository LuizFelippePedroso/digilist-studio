// Painel de rack: metal escovado, visor verde, medidores e botoes que funcionam
#pragma once

struct RackLook : juce::LookAndFeel_V4
{
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider&) override
    {
        const auto c = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
        const float r = (float) juce::jmin (w, h) * 0.38f;
        g.setColour (juce::Colour (0xff9a9da3));
        for (int i = 0; i <= 10; ++i)
        {
            const float a = start + (end - start) * (float) i / 10.0f;
            g.drawLine ({ c.getPointOnCircumference (r + 3, a), c.getPointOnCircumference (r + 7, a) }, 1.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (c.x - r, c.y - r + 4, 2 * r, 2 * r);
        g.setGradientFill ({ juce::Colour (0xff5a5d63), c.x - r, c.y - r, juce::Colour (0xff101113), c.x + r, c.y + r, false });
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
        const float a = start + (end - start) * pos;
        g.setColour (juce::Colours::white);
        g.drawLine ({ c.getPointOnCircumference (r * 0.45f, a), c.getPointOnCircumference (r * 0.92f, a) }, 2.5f);
    }
};

class DigiListEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DigiListEditor (DigiListProcessor& p) : AudioProcessorEditor (p), processor (p)
    {
        setLookAndFeel (&look);
        const char* lists[] = { "mode", "voices", "key", "scale" };
        for (int i = 0; i < 4; ++i)
        {
            boxes[i].addItemList (p.params.getParameter (lists[i])->getAllValueStrings(), 1);
            addAndMakeVisible (boxes[i]);
            boxLinks[i] = std::make_unique<APVTS::ComboBoxAttachment> (p.params, lists[i], boxes[i]);
        }
        const char* knobs[] = { "tone", "clarity", "dry", "fx", "in", "out" };
        for (int i = 0; i < 6; ++i)
        {
            sliders[i].setSliderStyle (juce::Slider::RotaryVerticalDrag);
            sliders[i].setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 18);
            addAndMakeVisible (sliders[i]);
            sliderLinks[i] = std::make_unique<APVTS::SliderAttachment> (p.params, knobs[i], sliders[i]);
        }
        power.setButtonText ("POWER");
        power.setClickingTogglesState (true);
        power.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb71c1c));
        addAndMakeVisible (power);
        powerLink = std::make_unique<APVTS::ButtonAttachment> (p.params, "power", power);

        const char* names[] = { "C", "D", "E", "F", "G", "A", "B" };
        const int keyId[] = { 1, 3, 5, 6, 8, 10, 12 };
        for (int i = 0; i < 7; ++i)                      // atalhos de tom
        {
            keys[i].setButtonText (names[i]);
            keys[i].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc77700));
            const int target = keyId[i];
            keys[i].onClick = [this, target] { boxes[2].setSelectedId (target); };
            addAndMakeVisible (keys[i]);
        }
        setSize (920, 400);
        startTimerHz (20);
    }
    ~DigiListEditor() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0b0c0e));
        g.setGradientFill ({ juce::Colour (0xff3a3d42), 0, 0, juce::Colour (0xff222427), 0, 400, false });
        g.fillRect (32, 8, 856, 384);
        g.setColour (juce::Colours::white.withAlpha (0.025f));          // metal escovado
        for (int y = 10; y < 392; y += 3) g.drawHorizontalLine (y, 32.0f, 888.0f);
        for (int x : { 4, 890 })
        {
            g.setColour (juce::Colour (0xff1b1c1f));
            g.fillRect (x, 8, 26, 384);
            g.setColour (juce::Colours::black);
            for (int y : { 28, 120, 260, 352 }) g.fillRoundedRectangle ((float) x + 5, (float) y, 16, 11, 5);
        }
        g.setColour (juce::Colour (0xff00a6b8));
        g.fillRect (48, 70, 824, 3);
        g.fillRect (48, 292, 824, 3);

        text (g, "DigiList Studio", 50, 24, 280, 34, 30, juce::Colours::white, juce::Font::bold | juce::Font::italic);
        text (g, "VOCAL HARMONY PROCESSOR", 340, 30, 300, 24, 14, juce::Colours::silver);

        g.setColour (juce::Colour (0xff08090a));
        g.fillRoundedRectangle (140, 90, 340, 142, 6);
        g.setColour (juce::Colour (processor.params.getRawParameterValue ("power")->load() > 0.5f ? 0xffa8c94a : 0xff3b4522));
        g.fillRect (152, 102, 250, 118);
        const int n = processor.note;
        const juce::String lines[] = { boxes[0].getText().toUpperCase() + " / " + boxes[1].getText(),
                                       "KEY: " + boxes[2].getText() + " " + boxes[3].getText(),
                                       "NOTE: " + (n < 0 ? juce::String ("--") : juce::MidiMessage::getMidiNoteName (n, true, true, 4)) };
        g.setColour (juce::Colour (0xff17240a));
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 19.0f, juce::Font::bold)));
        for (int i = 0; i < 3; ++i) g.drawText (lines[i], 162, 112 + i * 34, 236, 26, juce::Justification::left);

        meter (g, 420, processor.inLevel);
        meter (g, 450, processor.outLevel);
        text (g, "IN", 414, 208, 26, 16, 11, juce::Colours::silver);
        text (g, "OUT", 444, 208, 30, 16, 11, juce::Colours::silver);

        const char* labels[] = { "BRILHO", "CLAREZA", "VOZ LIMPA", "EFEITO", "INPUT", "OUTPUT" };
        for (int i = 0; i < 6; ++i) text (g, labels[i], sliders[i].getX(), sliders[i].getY() - 20, sliders[i].getWidth(), 18, 12, juce::Colours::white);
        const char* sections[] = { "MODO", "VOZES", "TOM", "ESCALA" };
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (juce::Colour (0xff141518));
            g.fillRoundedRectangle ((float) boxes[i].getX() - 8, 306, (float) boxes[i].getWidth() + 16, 76, 6);
            text (g, sections[i], boxes[i].getX(), 314, boxes[i].getWidth(), 18, 13, juce::Colours::silver);
        }
    }

    void resized() override
    {
        power.setBounds (52, 130, 70, 56);
        for (int i = 0; i < 4; ++i)
        {
            sliders[i].setBounds (496 + i * 70, 108, 68, 92);
            boxes[i].setBounds (60 + i * 208, 340, 180, 30);
        }
        sliders[4].setBounds (792, 100, 70, 84);
        sliders[5].setBounds (792, 198, 70, 84);
        for (int i = 0; i < 7; ++i) keys[i].setBounds (496 + i * 40, 244, 34, 30);
    }

private:
    static void text (juce::Graphics& g, const juce::String& t, int x, int y, int w, int h, float size,
                      juce::Colour colour, int style = juce::Font::plain)
    {
        g.setColour (colour);
        g.setFont (juce::Font (juce::FontOptions (size, style)));
        g.drawText (t, x, y, w, h, juce::Justification::centred);
    }
    static void meter (juce::Graphics& g, int x, float level)
    {
        const float db = juce::Decibels::gainToDecibels (level, -60.0f);
        for (int i = 0; i < 10; ++i)
        {
            const bool lit = db > -36.0f + 4.0f * (float) i;
            const auto colour = i > 8 ? juce::Colours::red : i > 6 ? juce::Colours::orange : juce::Colours::limegreen;
            g.setColour (colour.withAlpha (lit ? 1.0f : 0.15f));
            g.fillRect (x, 194 - i * 10, 14, 7);
        }
    }
    void timerCallback() override
    {
        const int ids[] = { 1, 3, 5, 6, 8, 10, 12 };
        for (int i = 0; i < 7; ++i) keys[i].setToggleState (boxes[2].getSelectedId() == ids[i], juce::dontSendNotification);
        repaint (140, 90, 340, 142);
    }

    RackLook look;
    DigiListProcessor& processor;
    juce::ComboBox boxes[4];
    juce::Slider sliders[6];
    juce::TextButton power, keys[7];
    std::unique_ptr<APVTS::ComboBoxAttachment> boxLinks[4];
    std::unique_ptr<APVTS::SliderAttachment> sliderLinks[6];
    std::unique_ptr<APVTS::ButtonAttachment> powerLink;
};
