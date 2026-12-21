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
        const char* lists[] = { "mode", "voices", "key", "scale", "i1", "i2", "i3", "i4", "rtype", "bend", "htype", "ctype" };
        for (int i = 0; i < 12; ++i)
        {
            boxes[i].addItemList (p.params.getParameter (lists[i])->getAllValueStrings(), 1);
            addAndMakeVisible (boxes[i]);
            boxLinks[i] = std::make_unique<APVTS::ComboBoxAttachment> (p.params, lists[i], boxes[i]);
        }
        const char* knobs[] = { "tone", "clarity", "dry", "fx", "in", "out", "retune", "humanize", "transpose", "robot", "formant", "porta", "scoop", "flex" };
        for (int i = 0; i < 14; ++i)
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

        for (int i = 0; i < 4; ++i)                      // editor de voz: escolhe a voz e edita seus 6 botoes
        {
            voiceBtn[i].setButtonText ("VOZ " + juce::String (i + 1));
            voiceBtn[i].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc77700));
            voiceBtn[i].onClick = [this, i] { selectVoice (i); };
            addAndMakeVisible (voiceBtn[i]);
        }
        for (int k = 0; k < 6; ++k)
        {
            auto& s = sliders[14 + k];
            s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
            s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 18);
            addAndMakeVisible (s);
        }
        for (int i = 0; i < processor.getNumPrograms(); ++i) presetBox.addItem (processor.getProgramName (i), i + 1);
        presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
        presetBox.onChange = [this] { processor.setCurrentProgram (presetBox.getSelectedId() - 1); };
        addAndMakeVisible (presetBox);
        for (int k = 0; k < 2; ++k)                                    // referencia (Hz) e ajuste fino (cents)
        {
            auto& s = sliders[20 + k];
            s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
            s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 18);
            addAndMakeVisible (s);
            extraLinks[k] = std::make_unique<APVTS::SliderAttachment> (p.params, extraIds[k], s);
        }
        const char* timbre[6] = { "drive", "excite", "nasal", "comp", "delay", "reverb" };
        for (int k = 0; k < 6; ++k)                                    // personalizacao do timbre
        {
            auto& s = sliders[22 + k];
            s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
            s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 46, 18);
            addAndMakeVisible (s);
            timbreLinks[k] = std::make_unique<APVTS::SliderAttachment> (p.params, timbre[k], s);
        }
        tabBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff00707c));
        tabBtn.onClick = [this] { showTimbre = ! showTimbre; shownState = -1; updateVisibility(); };
        addAndMakeVisible (tabBtn);
        selectVoice (0);
        updateVisibility();
        startTimerHz (20);
    }
    ~DigiListEditor() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0b0c0e));
        g.setGradientFill ({ juce::Colour (0xff3a3d42), 0, 0, juce::Colour (0xff222427), 0, 400, false });
        g.fillRect (32, 8, 856, getHeight() - 16);
        g.setColour (juce::Colours::white.withAlpha (0.025f));          // metal escovado
        for (int y = 10; y < 392; y += 3) g.drawHorizontalLine (y, 32.0f, 888.0f);
        for (int x : { 4, 890 })
        {
            g.setColour (juce::Colour (0xff1b1c1f));
            g.fillRect (x, 8, 26, getHeight() - 16);
            g.setColour (juce::Colours::black);
            for (int y : { 28, 160, 320, getHeight() - 50 }) g.fillRoundedRectangle ((float) x + 5, (float) y, 16, 11, 5);
        }
        g.setColour (juce::Colour (0xff00a6b8));
        g.fillRect (48, 70, 824, 3);
        g.fillRect (48, 350, 824, 3);

        text (g, "DigiList Studio", 50, 24, 280, 34, 30, juce::Colours::white, juce::Font::bold | juce::Font::italic);
        text (g, "PRESET", 350, 12, 290, 16, 10, juce::Colours::silver);

        g.setColour (juce::Colour (0xff08090a));
        g.fillRoundedRectangle (140, 90, 340, 142, 6);
        g.setColour (juce::Colour (processor.params.getRawParameterValue ("power")->load() > 0.5f ? 0xffa8c94a : 0xff3b4522));
        g.fillRect (152, 102, 250, 118);
        const int n = processor.note;
        const juce::String lines[] = { boxes[0].getText().toUpperCase() + " / " + boxes[1].getText(),
                                       "KEY: " + (boxes[2].getSelectedId() == 13 ? (processor.autoKeyShown < 0 ? juce::String ("Auto...") : juce::String ("Auto ") + keyNames[processor.autoKeyShown]) : boxes[2].getText()) + " " + (boxes[3].getSelectedId() == 10 ? (processor.autoMinorShown < 0 ? juce::String ("Auto...") : processor.autoMinorShown == 1 ? juce::String ("Minor") : juce::String ("Major")) : boxes[3].getText()),
                                       "NOTE: " + (n < 0 ? juce::String ("--") : juce::MidiMessage::getMidiNoteName (n, true, true, 4)) };
        g.setColour (juce::Colour (0xff17240a));
        g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 19.0f, juce::Font::bold)));
        for (int i = 0; i < 3; ++i) g.drawText (lines[i], 162, 112 + i * 34, 236, 26, juce::Justification::left);

        meter (g, 420, processor.inLevel);
        meter (g, 450, processor.outLevel);
        text (g, "IN", 414, 208, 26, 16, 11, juce::Colours::silver);
        text (g, "OUT", 444, 208, 30, 16, 11, juce::Colours::silver);

        const char* labels[] = { "BRILHO", "CLAREZA", "VOZ LIMPA", "EFEITO", "INPUT", "OUTPUT", "RETUNE", "HUMANIZE", "TRANSPOSE", "ROBO", "FORMANT", "PORTAM.", "SCOOP", "FLEX-TUNE" };
        for (int i = 0; i < 14; ++i) if (sliders[i].isVisible()) text (g, labels[i], sliders[i].getX(), sliders[i].getY() - 20, sliders[i].getWidth(), 18, 12, juce::Colours::white);
        for (int i = 0; i < 4; ++i)                    // intervalos de cada voz de harmonia
        {
            if (! boxes[4 + i].isVisible()) continue;
            g.setColour (juce::Colour (0xff141518));
            g.fillRoundedRectangle ((float) boxes[4 + i].getX() - 8, 436, (float) boxes[4 + i].getWidth() + 16, 60, 6);
            text (g, "INTERVALO VOZ " + juce::String (i + 1), boxes[4 + i].getX(), 442, boxes[4 + i].getWidth(), 18, 12, juce::Colours::silver);
        }
        const int py = panelTop();
        const bool custom = sliders[22].isVisible();
        g.setColour (juce::Colour (0xff141518));                       // editor de voz ou personalizacao
        g.fillRoundedRectangle (48.0f, (float) py, 824.0f, 172.0f, 6.0f);
        if (custom)
        {
            text (g, "PERSONALIZAR O TIMBRE", 56, py + 8, 200, 14, 11, juce::Colours::silver);
            const char* names[] = { "SATURACAO", "HARMONICOS", "NASAL", "COMPRESSAO", "DELAY", "REVERB" };
            for (int k = 0; k < 6; ++k) text (g, names[k], sliders[22 + k].getX(), py + 60, 100, 16, 12, juce::Colours::white);
        }
        else
        {
            text (g, "EDITAR VOZ DE HARMONIA", 56, py + 4, 330, 14, 11, juce::Colours::silver);
            text (g, "TIPO DE HARMONIA", 420, py + 4, 150, 14, 10, juce::Colours::silver);
            if (boxes[11].isVisible()) text (g, "ACORDE", 590, py + 4, 150, 14, 10, juce::Colours::silver);
            const char* voiceLabels[] = { "NIVEL", "PAN", "GENDER", "DETUNE", "VIBRATO", "TIMING" };
            for (int k = 0; k < 6; ++k) text (g, voiceLabels[k], sliders[14 + k].getX(), sliders[14 + k].getY() - 18, 100, 16, 12, juce::Colours::white);
        }
        const int top = tuningTop();
        if (sliders[20].isVisible())
        {
        g.setColour (juce::Colour (0xff141518));                       // afinacao: referencia e cents
        g.fillRoundedRectangle (48.0f, (float) top, 824.0f, 70.0f, 6.0f);
        text (g, "AFINACAO", 56, top + 4, 120, 14, 11, juce::Colours::silver);
        text (g, "REFERENCIA (La 4, Hz)", 150, top + 6, 170, 14, 10, juce::Colours::silver);
        if (sliders[21].isVisible()) text (g, "AJUSTE FINO (cents)", 400, top + 6, 170, 14, 10, juce::Colours::silver);
        }
        if (boxes[8].isVisible()) text (g, "MOTOR DO ROBO", 660, 14, 110, 16, 10, juce::Colours::silver);
        if (boxes[9].isVisible()) text (g, "BENDING", 780, 14, 90, 16, 10, juce::Colours::silver);
        g.setColour (processor.note >= 0 ? juce::Colour (0xff66ff66) : juce::Colour (0xff1c3a1c));    // LED Lock: nota reconhecida
        g.fillEllipse (152.0f, 223.0f, 7.0f, 7.0f);
        text (g, "LOCK", 162, 219, 40, 14, 10, juce::Colours::silver);
        const char* sections[] = { "MODO", "VOZES", "TOM", "ESCALA" };
        for (int i = 0; i < 4; ++i)
        {
            if (! boxes[i].isVisible()) continue;
            g.setColour (juce::Colour (0xff141518));
            g.fillRoundedRectangle ((float) boxes[i].getX() - 8, 356, (float) boxes[i].getWidth() + 16, 76, 6);
            text (g, sections[i], boxes[i].getX(), 364, boxes[i].getWidth(), 18, 13, juce::Colours::silver);
        }
    }

    void resized() override
    {
        power.setBounds (52, 130, 70, 56);
        for (int i = 0; i < 4; ++i)
        {
            boxes[4 + i].setBounds (60 + i * 208, 462, 180, 28);
            sliders[i].setBounds (496 + i * 70, 108, 68, 92);
            boxes[i].setBounds (60 + i * 208, 390, 180, 30);
        }
        sliders[4].setBounds (792, 100, 70, 84);
        sliders[5].setBounds (792, 226, 70, 84);
        for (int i = 6; i < 10; ++i) sliders[i].setBounds (496 + (i - 6) * 70, 254, 68, 92);
        sliders[10].setBounds (296, 254, 68, 92);
        sliders[11].setBounds (140, 254, 68, 92);
        sliders[12].setBounds (218, 254, 68, 92);
        presetBox.setBounds (350, 32, 290, 26);
        boxes[8].setBounds (660, 32, 110, 26);
        boxes[9].setBounds (780, 32, 90, 26);
        for (int i = 0; i < 4; ++i) voiceBtn[i].setBounds (60 + i * 84, 526, 76, 26);
        boxes[10].setBounds (420, 526, 150, 26);
        boxes[11].setBounds (590, 526, 150, 26);
        for (int k = 0; k < 6; ++k) sliders[14 + k].setBounds (60 + k * 134, 582, 100, 90);
        for (int k = 0; k < 6; ++k) sliders[22 + k].setBounds (60 + k * 134, panelTop() + 78, 100, 90);
        tabBtn.setBounds (756, panelTop() + 22, 108, 26);
        sliders[13].setBounds (370, 254, 68, 92);
        sliders[20].setBounds (200, tuningTop() + 20, 70, 46);
        sliders[21].setBounds (450, tuningTop() + 20, 70, 46);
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
        updateVisibility();
        repaint (140, 90, 340, 142);
    }

    int tuningTop() const { return harmonies > 0 ? 684 : 620; }
    int panelTop() const  { return harmonies > 0 ? 504 : 440; }
    int choiceOf (const char* id) const { return (int) processor.params.getRawParameterValue (id)->load(); }

    // Cada efeito mostra somente os controles que realmente mudam o som dele
    void updateVisibility()
    {
        const int mode = choiceOf ("mode"), rtype = choiceOf ("rtype"), htype = choiceOf ("htype");
        const bool robo = mode == 0, digital = mode == 1, harmony = mode == 2, pitch = mode == 3, formant = mode == 4;
        const int voices = choiceOf ("voices");                      // 0 = Solo ... 3 = Quarteto
        const int h = (digital || harmony) ? voices : 0;             // quantas vozes de harmonia existem
        const int state = mode + 8 * (rtype + 2 * (htype + 4 * voices));
        const bool custom = h == 0 || showTimbre;
        if (state == shownState) return;
        shownState = state;
        harmonies = h;

        const bool tuning = digital || harmony || pitch;
        const bool show[14] = { robo || digital, robo || digital, true, true, true, true,   // brilho, clareza, voz limpa, efeito, in, out
                                tuning, tuning, robo || digital || pitch,                   // retune, humanize, transpose
                                digital, digital || pitch || formant || (robo && rtype == 1), // robo, formant
                                h > 0, h > 0, tuning };                                     // portamento, scoop, flex
        for (int i = 0; i < 14; ++i) sliders[i].setVisible (show[i]);

        boxes[1].setVisible (robo || digital || harmony);
        boxes[2].setVisible (! formant);  boxes[3].setVisible (! formant);
        for (int i = 0; i < 4; ++i) boxes[4 + i].setVisible (i < h);
        boxes[8].setVisible (robo);
        boxes[9].setVisible (h > 0);
        boxes[10].setVisible (! custom);
        boxes[11].setVisible (! custom && htype == 2);

        if (selectedVoice >= h) selectVoice (0);
        for (int i = 0; i < 4; ++i) voiceBtn[i].setVisible (! custom && i < h);
        for (int k = 0; k < 6; ++k) sliders[14 + k].setVisible (! custom);
        for (int k = 0; k < 6; ++k) sliders[22 + k].setVisible (custom);
        tabBtn.setVisible (h > 0);
        tabBtn.setButtonText (showTimbre ? "VER VOZES" : "PERSONALIZAR");
        sliders[20].setVisible (! formant);
        sliders[21].setVisible (robo || digital || pitch);

        const int height = formant ? 630 : tuningTop() + 86;
        if (getHeight() != height || getWidth() != 920) setSize (920, height);
        else resized();
        repaint();
    }

    void selectVoice (int v)
    {
        selectedVoice = v;
        const char* names[] = { "level", "pan", "gender", "detune", "vib", "timing" };
        for (int k = 0; k < 6; ++k)
        {
            voiceLinks[k].reset();                       // liga os 6 botoes aos parametros da voz escolhida
            voiceLinks[k] = std::make_unique<APVTS::SliderAttachment> (processor.params, "v" + juce::String (v + 1) + names[k], sliders[14 + k]);
        }
        for (int i = 0; i < 4; ++i) voiceBtn[i].setToggleState (i == v, juce::dontSendNotification);
    }

    const char* extraIds[2] = { "ref", "cents" };
    const char* keyNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    std::unique_ptr<APVTS::SliderAttachment> extraLinks[2];
    juce::ComboBox presetBox;
    juce::TextButton voiceBtn[4];
    std::unique_ptr<APVTS::SliderAttachment> voiceLinks[6];
    int selectedVoice = 0, harmonies = 0, shownState = -1;
    RackLook look;
    DigiListProcessor& processor;
    juce::ComboBox boxes[12];
    juce::Slider sliders[28];
    juce::TextButton tabBtn;
    bool showTimbre = false;
    std::unique_ptr<APVTS::SliderAttachment> timbreLinks[6];
    juce::TextButton power;
    std::unique_ptr<APVTS::ComboBoxAttachment> boxLinks[12];
    std::unique_ptr<APVTS::SliderAttachment> sliderLinks[14];
    std::unique_ptr<APVTS::ButtonAttachment> powerLink;
};
