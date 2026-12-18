// Painel no estilo de um processador de rack
#pragma once

class DigiListEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DigiListEditor (DigiListProcessor& p) : AudioProcessorEditor (p), processor (p)
    {
        const char* lists[] = { "mode", "voices", "key", "scale" };
        for (int i = 0; i < 4; ++i)
        {
            boxes[i].addItemList (p.params.getParameter (lists[i])->getAllValueStrings(), 1);
            addAndMakeVisible (boxes[i]);
            boxLinks[i] = std::make_unique<APVTS::ComboBoxAttachment> (p.params, lists[i], boxes[i]);
        }
        const char* knobs[] = { "tone", "clarity", "dry", "fx" };
        for (int i = 0; i < 4; ++i)
        {
            auto& s = sliders[i];
            s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
            s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 50, 16);
            s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffffb300));
            s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
            addAndMakeVisible (s);
            sliderLinks[i] = std::make_unique<APVTS::SliderAttachment> (p.params, knobs[i], s);
        }
        setSize (760, 260);
        startTimerHz (20);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0d0d0f));
        g.setGradientFill ({ juce::Colour (0xff4a4d52), 0, 0, juce::Colour (0xff2b2d31), 0, 260, false });
        g.fillRect (30, 6, 700, 248);
        for (int x : { 15, 745 })
            for (int y : { 30, 230 })
            {
                g.setColour (juce::Colour (0xffc9ccd1));
                g.fillEllipse ((float) x - 6, (float) y - 6, 12, 12);
                g.setColour (juce::Colours::black);
                g.drawLine ((float) x - 4, (float) y, (float) x + 4, (float) y, 2);
            }
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold | juce::Font::italic)));
        g.drawText ("DigiList Studio", 50, 14, 300, 28, juce::Justification::centredLeft);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText ("VOCAL HARMONY + ROBOT VOICE", 410, 14, 300, 28, juce::Justification::centredRight);
        g.setColour (juce::Colour (0xffffb300));
        g.fillRect (50, 46, 660, 2);

        g.setColour (juce::Colour (0xff0a0a0a));
        g.fillRoundedRectangle (48, 58, 270, 92, 4);
        g.setColour (juce::Colour (0xff9acd32));
        g.fillRect (56, 66, 254, 76);
        g.setColour (juce::Colour (0xff14240a));
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 17.0f, juce::Font::bold)));
        const int n = processor.note;
        g.drawText (boxes[0].getText().toUpperCase() + " / " + boxes[1].getText(), 66, 72, 240, 22, juce::Justification::left);
        g.drawText (boxes[2].getText() + " " + boxes[3].getText(), 66, 94, 240, 22, juce::Justification::left);
        g.drawText ("NOTA: " + (n < 0 ? juce::String ("--") : juce::MidiMessage::getMidiNoteName (n, true, true, 4)),
                    66, 116, 240, 22, juce::Justification::left);

        g.setColour (juce::Colour (0xffe6e6e6));
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        const char* labels[] = { "MODO", "VOZES", "TOM", "ESCALA" };
        for (int i = 0; i < 4; ++i)
        {
            g.drawText (labels[i], 48 + i * 168, 166, 155, 18, juce::Justification::centred);
            const char* names[] = { "BRILHO", "CLAREZA", "VOZ LIMPA", "EFEITO" };
            g.drawText (names[i], 340 + i * 93, 58, 90, 18, juce::Justification::centred);
        }
    }

    void resized() override
    {
        for (int i = 0; i < 4; ++i)
        {
            boxes[i].setBounds (48 + i * 168, 188, 155, 30);
            sliders[i].setBounds (340 + i * 93, 76, 90, 80);
        }
    }

private:
    void timerCallback() override { repaint (48, 58, 270, 92); }

    DigiListProcessor& processor;
    juce::ComboBox boxes[4];
    juce::Slider sliders[4];
    std::unique_ptr<APVTS::ComboBoxAttachment> boxLinks[4];
    std::unique_ptr<APVTS::SliderAttachment> sliderLinks[4];
};
