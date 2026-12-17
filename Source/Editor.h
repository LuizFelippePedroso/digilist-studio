// Visual do DigiList Studio. Incluido por Plugin.cpp
#pragma once

namespace ui
{
const juce::Colour black (0xff0d0d0f), steel (0xff4a4d50), chrome (0xffc9cdd2), teal (0xff5fd3a6), lcd (0xff9fd629),
                   ink (0xff17260a), gold (0xffc99a14), blue (0xff0f4d63), red (0xffb01f24), led (0xffff3b30);

inline juce::Font font (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }
inline juce::String utf (const char* text) { return juce::String::fromUTF8 (text); }

struct Look : juce::LookAndFeel_V4
{
    Look()
    {
        setColour (juce::ComboBox::backgroundColourId, black);
        setColour (juce::ComboBox::outlineColourId, steel);
        setColour (juce::ComboBox::textColourId, juce::Colours::white);
        setColour (juce::ComboBox::arrowColourId, teal);
        setColour (juce::PopupMenu::backgroundColourId, black);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, red);
        setColour (juce::Slider::textBoxTextColourId, led);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff1c0506));
        setColour (juce::Slider::textBoxOutlineColourId, black);
    }

    // Botao giratorio preto com aro cromado
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override
    {
        const float r = (float) juce::jmin (w, h) * 0.5f - 2.0f;
        const juce::Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
        const float angle = start + pos * (end - start);
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r, r, 0.0f, start, angle, true);
        g.setColour (teal);
        g.strokePath (arc, juce::PathStrokeType (2.5f));
        g.setGradientFill (juce::ColourGradient (chrome, c.x - r, c.y - r, steel.darker(), c.x + r, c.y + r, false));
        g.fillEllipse (c.x - r + 3, c.y - r + 3, 2 * r - 6, 2 * r - 6);
        g.setColour (black);
        g.fillEllipse (c.x - r + 6, c.y - r + 6, 2 * r - 12, 2 * r - 12);
        g.setColour (juce::Colours::white);
        g.drawLine ({ c.getPointOnCircumference (r * 0.3f, angle), c.getPointOnCircumference (r - 7.0f, angle) }, 2.5f);
    }

    // Botao quadrado com LED, para modos, vozes e correcao
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        const juce::Rectangle<float> box (2.0f, (float) b.getHeight() * 0.5f - 7.0f, 14.0f, 14.0f);
        g.setColour (black);
        g.fillRect (box.expanded (2.0f));
        g.setColour (b.getToggleState() ? led : steel);
        g.fillRect (box);
        g.setColour (juce::Colours::white);
        g.setFont (font (12.0f));
        g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (24), juce::Justification::centredLeft);
    }
};
}

class DigiListEditor : public juce::AudioProcessorEditor, private juce::Timer
{
    static constexpr int W = 1000, H = 700;

    struct Panel : juce::Component
    {
        std::function<void (juce::Graphics&)> draw;
        void paint (juce::Graphics& g) override { draw (g); }
    };

public:
    explicit DigiListEditor (DigiListProcessor& p) : AudioProcessorEditor (p), owner (p)
    {
        setLookAndFeel (&look);
        panel.draw = [this] (juce::Graphics& g) { drawPanel (g); };
        panel.setBounds (0, 0, W, H);
        addAndMakeVisible (panel);

        combo (keyBox, "key", { 420, 36, 70, 28 });
        combo (scaleBox, "scale", { 420, 90, 160, 28 });
        toggle (corr, "corr", ui::utf ("Corre\xc3\xa7\xc3\xa3o"), { 30, 244, 110, 24 });
        knob (speed, "speed", { 20, 164, 80, 80 });
        knob (lead, "lead", { 105, 164, 80, 80 });
        knob (leadPan, "leadpan", { 190, 164, 80, 80 });
        knob (master, "voice", { 640, 164, 80, 80 });
        knob (gender1, "g1", { 725, 164, 80, 80 });
        knob (gender2, "g2", { 810, 164, 80, 80 });
        knob (porta, "porta", { 895, 164, 80, 80 });
        combo (rootBox, "chroot", { 492, 240, 46, 24 });
        combo (typeBox, "chtype", { 542, 240, 78, 24 });
        knob (bend, "bend", { 560, 196, 56, 42 });

        const char* modes[] = { "Scalic", "Chromatic", "Chordal", "Pitch Correct", "Vocoder" };
        auto* modeParam = p.params.getParameter ("mode");
        modeLink = std::make_unique<juce::ParameterAttachment> (*modeParam, [this] (float v) { showMode ((int) v); });
        for (int i = 0; i < 5; ++i)
        {
            modeButtons[i].setButtonText (modes[i]);
            modeButtons[i].onClick = [this, i] { modeLink->setValueAsCompleteGesture ((float) i); showMode (i); };
            place (modeButtons[i], { i < 3 ? 298 : 420, 166 + (i % 3) * 24, i < 3 ? 110 : 130, 22 });
        }

        for (int v = 0; v < 4; ++v)
        {
            const int x = 12 + v * 246;
            toggle (on[v], id ("on", v), "VOZ " + juce::String (v + 1), { x + 10, 286, 90, 22 });
            combo (interval[v], id ("int", v), { x + 10, 314, 218, 26 });
            combo (semi[v], id ("semi", v), { x + 10, 314, 218, 26 });
            combo (chord[v], id ("chd", v), { x + 10, 314, 218, 26 });
            knob (level[v], id ("lvl", v), { x + 30, 344, 80, 68 });
            knob (pan[v], id ("pan", v), { x + 128, 344, 80, 68 });

            tabs[v].setButtonText ("Ajustar voz " + juce::String (v + 1));
            tabs[v].setClickingTogglesState (true);
            tabs[v].setRadioGroupId (1);
            tabs[v].setColour (juce::TextButton::buttonColourId, ui::black);
            tabs[v].setColour (juce::TextButton::buttonOnColourId, ui::red);
            tabs[v].onClick = [this] { showPage(); };
            place (tabs[v], { x, 428, 238, 24 });

            for (int e = 0; e < kNumExtras; ++e)
            {
                const int cx = 12 + (e % 8) * 122, cy = 468 + (e / 8) * 78;
                if (extras[e].choices != nullptr) combo (boxesX[v][e], id (extras[e].id, v), { cx + 6, cy + 18, 110, 26 });
                else                              knob (knobsX[v][e], id (extras[e].id, v), { cx + 26, cy, 70, 62 });
            }
        }
        tabs[0].setToggleState (true, juce::dontSendNotification);
        showPage();
        modeLink->sendInitialUpdate();

        // A janela pode ser redimensionada mantendo a proporcao
        setResizable (true, true);
        setResizeLimits (W * 7 / 10, H * 7 / 10, W * 3 / 2, H * 3 / 2);
        getConstrainer()->setFixedAspectRatio ((double) W / H);
        setSize (W, H);
        startTimerHz (30);
    }

    ~DigiListEditor() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override { g.fillAll (ui::black); }
    void resized() override { panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / W)); }

private:
    void place (juce::Component& c, juce::Rectangle<int> r) { c.setBounds (r); panel.addAndMakeVisible (c); }

    void combo (juce::ComboBox& box, const juce::String& name, juce::Rectangle<int> r)
    {
        box.addItemList (dynamic_cast<juce::AudioParameterChoice*> (owner.params.getParameter (name))->choices, 1);
        place (box, r);
        boxLinks.push_back (std::make_unique<APVTS::ComboBoxAttachment> (owner.params, name, box));
    }

    void toggle (juce::ToggleButton& b, const juce::String& name, const juce::String& text, juce::Rectangle<int> r)
    {
        b.setButtonText (text);
        place (b, r);
        buttonLinks.push_back (std::make_unique<APVTS::ButtonAttachment> (owner.params, name, b));
    }

    void knob (juce::Slider& s, const juce::String& name, juce::Rectangle<int> r)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 15);
        place (s, r);
        sliderLinks.push_back (std::make_unique<APVTS::SliderAttachment> (owner.params, name, s));
    }

    void showMode (int m)
    {
        mode = m;
        for (int i = 0; i < 5; ++i) modeButtons[i].setToggleState (i == m, juce::dontSendNotification);
        for (int v = 0; v < 4; ++v)
        {
            interval[v].setVisible (m == 0 || m > 2);
            semi[v].setVisible (m == 1);
            chord[v].setVisible (m == 2);
            interval[v].setEnabled (m == 0);
        }
        rootBox.setVisible (m == 2);
        typeBox.setVisible (m == 2);
        bend.setVisible (m == 4);
        panel.repaint();
    }

    void showPage()
    {
        for (int v = 0; v < 4; ++v)
            for (int e = 0; e < kNumExtras; ++e)
            {
                boxesX[v][e].setVisible (tabs[v].getToggleState() && extras[e].choices != nullptr);
                knobsX[v][e].setVisible (tabs[v].getToggleState() && extras[e].choices == nullptr);
            }
    }

    static void text (juce::Graphics& g, const juce::String& t, int x, int y, int w, juce::Colour colour = juce::Colours::white, float size = 12.0f)
    {
        g.setColour (colour);
        g.setFont (ui::font (size));
        g.drawText (t, x, y, w, (int) size + 4, juce::Justification::centred);
    }

    static void block (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour colour)
    {
        g.setGradientFill (juce::ColourGradient (colour.brighter (0.15f), 0.0f, (float) r.getY(), colour.darker (0.35f), 0.0f, (float) r.getBottom(), false));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
    }

    void drawPanel (juce::Graphics& g)
    {
        g.fillAll (ui::black);
        block (g, { 6, 6, 988, 134 }, ui::steel);                     // frente de rack
        g.setColour (ui::teal);
        g.fillRect (6, 10, 988, 2);
        g.fillRect (6, 134, 988, 2);

        // Visor LCD
        g.setColour (ui::black);
        g.fillRoundedRectangle (16.0f, 20.0f, 390.0f, 106.0f, 5.0f);
        g.setColour (ui::lcd);
        g.fillRect (24, 28, 374, 90);
        const char* modeNames[] = { "SCALIC", "CHROMATIC", "CHORDAL", "PITCH CORRECT", "VOCODER" };
        text (g, juce::String (modeNames[mode]) + "   " + keyBox.getText() + " " + scaleBox.getText(), 24, 34, 374, ui::ink, 14.0f);
        text (g, ui::utf ("VOC\xc3\x8a  ") + noteText (owner.sungNote), 24, 56, 374, ui::ink, 24.0f);
        juce::String notes;
        if (mode == 3) notes = "CORRIGIDA  " + noteText (owner.correctedNote);
        else for (int v = 0; v < 4; ++v)
            notes << (v + 1) << ":" << (owner.voiceNotes[v] >= 0 && (on[v].getToggleState() || mode == 4) ? noteText (owner.voiceNotes[v]) : juce::String ("--")) << "   ";
        text (g, notes.trimEnd(), 24, 90, 374, ui::ink, 18.0f);

        text (g, "TOM", 420, 20, 70);
        text (g, "ESCALA", 420, 72, 160);

        // Medidor redondo: quantos cents a voz esta fora da nota
        const juce::Point<float> c (665.0f, 76.0f);
        for (int i = -10; i <= 10; ++i)
        {
            const float angle = (float) i * 0.21f;
            const bool lit = owner.sungNote >= 0 && std::abs ((float) i * 5.0f - owner.cents) < 3.5f;
            g.setColour (lit ? (std::abs (i) < 2 ? ui::teal : ui::led) : ui::black);
            g.drawLine ({ c.getPointOnCircumference (40.0f, angle), c.getPointOnCircumference (56.0f, angle) }, 5.0f);
        }
        g.setGradientFill (juce::ColourGradient (ui::chrome, c.x, c.y - 34, ui::black, c.x, c.y + 34, false));
        g.fillEllipse (c.x - 34, c.y - 34, 68, 68);
        text (g, noteText (owner.sungNote), 635, 66, 60, juce::Colours::white, 18.0f);
        text (g, "-50      CENTS      +50", 590, 118, 150, ui::chrome, 11.0f);

        text (g, "DigiList", 760, 40, 220, juce::Colours::white, 40.0f);
        text (g, "S T U D I O", 760, 84, 220, ui::teal, 18.0f);
        text (g, "VOCAL HARMONY PROCESSOR", 760, 108, 220, ui::chrome, 11.0f);

        // Blocos coloridos
        block (g, { 12, 146, 270, 126 }, ui::gold);
        block (g, { 288, 146, 340, 126 }, ui::blue);
        block (g, { 634, 146, 354, 126 }, ui::red);
        const char* names[] = { "VELOC.", "SUA VOZ", "PAN", "HARMONIAS", "GENDER 1", "GENDER 2", "PORTAMENTO" };
        const int xs[] = { 20, 105, 190, 640, 725, 810, 895 };
        for (int i = 0; i < 7; ++i) text (g, names[i], xs[i], 150, 80);
        text (g, "MODO", 288, 150, 340);
        if (mode == 2) text (g, "ACORDE", 492, 222, 128);
        if (mode == 4) text (g, "BEND", 556, 178, 64);

        for (int v = 0; v < 4; ++v)
        {
            const int x = 12 + v * 246;
            block (g, { x, 278, 238, 146 }, juce::Colour (0xff2b2d31));
            g.setColour (owner.voiceNotes[v] >= 0 && (on[v].getToggleState() || mode == 4) ? ui::teal : ui::black);
            g.fillRect (x + 150, 294, 78, 5);
            text (g, "VOL", x + 10, 372, 26, ui::chrome, 11.0f);
            text (g, "PAN", x + 204, 372, 28, ui::chrome, 11.0f);
        }

        block (g, { 6, 456, 988, 166 }, juce::Colour (0xff25272b));
        for (int e = 0; e < kNumExtras; ++e)
            text (g, extras[e].name, 12 + (e % 8) * 122, 456 + (e / 8) * 80 + (e / 8), 122, ui::chrome, 11.0f);

        drawKeyboard (g, { 12.0f, 628.0f, 976.0f, 66.0f });
    }

    // Teclado: verde = sua voz, vermelho = harmonias, ponto = notas da escala
    void drawKeyboard (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const float width = area.getWidth() / 29.0f;   // C2 a C6
        const auto& scale = digi::scaleTable()[(size_t) juce::jmax (0, scaleBox.getSelectedItemIndex())];
        for (int pass = 0; pass < 2; ++pass)
        {
            int white = 0;
            for (int note = 36; note <= 84; ++note)
            {
                const int pc = note % 12;
                const bool isBlack = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                const float x = area.getX() + width * (float) white - (isBlack ? width * 0.3f : 0.0f);
                if (! isBlack) ++white;
                if (isBlack != (pass == 1)) continue;

                const juce::Rectangle<float> key (x, area.getY(), isBlack ? width * 0.6f : width - 1.0f, isBlack ? 40.0f : area.getHeight());
                juce::Colour colour = isBlack ? ui::black : juce::Colour (0xffeceff1);
                for (int v = 0; v < 4; ++v)
                    if (owner.voiceNotes[v] == note && (on[v].getToggleState() || mode == 4) && mode != 3) colour = ui::led;
                if (owner.sungNote == note) colour = ui::teal;
                g.setColour (colour);
                g.fillRect (key);

                const int degree = (pc - juce::jmax (0, keyBox.getSelectedItemIndex()) + 12) % 12;
                if (std::find (scale.begin(), scale.end(), degree) != scale.end())
                {
                    g.setColour (ui::gold);
                    g.fillEllipse (key.getCentreX() - 2.5f, key.getBottom() - 9.0f, 5.0f, 5.0f);
                }
            }
        }
    }

    void timerCallback() override { panel.repaint(); }

    ui::Look look;
    Panel panel;
    DigiListProcessor& owner;
    int mode = 0;
    juce::ComboBox keyBox, scaleBox, rootBox, typeBox, interval[4], semi[4], chord[4], boxesX[4][kNumExtras];
    juce::ToggleButton corr, on[4], modeButtons[5];
    juce::Slider speed, lead, leadPan, master, gender1, gender2, porta, bend, level[4], pan[4], knobsX[4][kNumExtras];
    juce::TextButton tabs[4];
    std::unique_ptr<juce::ParameterAttachment> modeLink;
    std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> boxLinks;
    std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonLinks;
    std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderLinks;
};
