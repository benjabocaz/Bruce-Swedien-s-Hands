#include "PluginEditor.h"
#include <cmath>

BruceSwediensHandsAudioProcessorEditor::BruceSwediensHandsAudioProcessorEditor(BruceSwediensHandsAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    bgImage       = juce::ImageCache::getFromMemory(BinaryData::background_png, BinaryData::background_pngSize);
    faderCapImage = juce::ImageCache::getFromMemory(BinaryData::fader_cap_png,  BinaryData::fader_cap_pngSize);
    knobImage     = juce::ImageCache::getFromMemory(BinaryData::knob_png,       BinaryData::knob_pngSize);
    btnOnImage    = juce::ImageCache::getFromMemory(BinaryData::btn_on_png,     BinaryData::btn_on_pngSize);
    btnOffImage   = juce::ImageCache::getFromMemory(BinaryData::btn_off_png,    BinaryData::btn_off_pngSize);

    knobLnf = std::make_unique<VintageKnobLookAndFeel>(knobImage);

    setupKnob(targetSlider);
    setupKnob(rangeSlider);
    setupKnob(floorSlider);
    setupKnob(sensitivitySlider);

    targetAtt      = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "target", targetSlider);
    rangeAtt       = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "range", rangeSlider);
    floorAtt       = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "floor", floorSlider);
    sensitivityAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "sensitivity", sensitivitySlider);

    // Coordenadas de los 5 botones de SPEED
    const int btnX[5] = { 508, 551, 595, 639, 682 };
    for (int i = 0; i < 5; ++i)
        speedAreas[i] = juce::Rectangle<int>(btnX[i], 346, 40, 40);

    setSize(800, 450);
    startTimerHz(30); // 30 FPS: fluido y consumo mínimo de GPU
}

BruceSwediensHandsAudioProcessorEditor::~BruceSwediensHandsAudioProcessorEditor()
{
    stopTimer();
    targetSlider.setLookAndFeel(nullptr);
    rangeSlider.setLookAndFeel(nullptr);
    floorSlider.setLookAndFeel(nullptr);
    sensitivitySlider.setLookAndFeel(nullptr);
}

void BruceSwediensHandsAudioProcessorEditor::setupKnob(juce::Slider& s)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setLookAndFeel(knobLnf.get());
    addAndMakeVisible(s);
}

void BruceSwediensHandsAudioProcessorEditor::resized()
{
    targetSlider.setBounds(513, 124, 72, 72);
    rangeSlider.setBounds(642, 124, 72, 72);
    floorSlider.setBounds(582, 219, 66, 66);
    sensitivitySlider.setBounds(218, 316, 72, 72);
}

void BruceSwediensHandsAudioProcessorEditor::timerCallback()
{
    const float targetGain = audioProcessor.uiGainDb.load(std::memory_order_relaxed);
    const float targetOut  = audioProcessor.uiOutputDb.load(std::memory_order_relaxed);

    // Balística analógica suave para la aguja del VU y el fader
    displayGainDb += 0.35f * (targetGain - displayGainDb);
    displayOutDb  += 0.30f * (targetOut  - displayOutDb);

    // Repintado parcial: solo las zonas que se mueven
    repaint(vuArea);
    repaint(faderArea);
}

void BruceSwediensHandsAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    auto pos = e.getPosition();

    // 1. Botones SPEED
    for (int i = 0; i < 5; ++i)
    {
        if (speedAreas[i].contains(pos))
        {
            if (auto* param = audioProcessor.apvts.getParameter("speed"))
                param->setValueNotifyingHost(param->convertTo0to1((float)i));
            repaint();
            return;
        }
    }

    // 2. Switch BYPASS (IN / OUT)
    if (bypassArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("bypass"))
            param->setValueNotifyingHost(param->getValue() > 0.5f ? 0.0f : 1.0f);
        repaint(bypassArea);
        return;
    }

    // 3. Switch MODE (TRACK / MIX)
    if (modeArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("mixMode"))
            param->setValueNotifyingHost(param->getValue() > 0.5f ? 0.0f : 1.0f);
        repaint(modeArea);
        return;
    }

    // 4. Botón LED discreto Sidechain Focus (FULL -> VOCAL -> BASS)
    if (scLedArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("scMode"))
        {
            int next = ((int)audioProcessor.apvts.getRawParameterValue("scMode")->load() + 1) % 3;
            param->setValueNotifyingHost(param->convertTo0to1((float)next));
        }
        repaint(scLedArea);
    }
}

void BruceSwediensHandsAudioProcessorEditor::paint(juce::Graphics& g)
{
    // 1. Fondo estático
    if (bgImage.isValid())
        g.drawImage(bgImage, getLocalBounds().toFloat());

    // 2. Aguja del Vúmetro (GR / Rider Movement)
    {
        const float norm = juce::jlimit(-1.0f, 1.0f, displayGainDb / 12.0f);
        const float angle = norm * 0.72f; // ±41 grados
        const float pivotX = 187.0f;
        const float pivotY = 218.0f;
        const float len = 76.0f;
        const float tipX = pivotX + std::sin(angle) * len;
        const float tipY = pivotY - std::cos(angle) * len;

        g.setColour(juce::Colours::black.withAlpha(0.28f));
        g.drawLine(pivotX + 2.0f, pivotY + 2.0f, tipX + 2.0f, tipY + 2.0f, 2.2f);
        g.setColour(juce::Colour(0xff231f1b));
        g.drawLine(pivotX, pivotY, tipX, tipY, 2.0f);
    }

    // 3. Tira de LEDs ámbar al lado del fader
    {
        const int numLeds = 22;
        const float normOut = juce::jlimit(0.0f, 1.0f, (displayOutDb + 48.0f) / 48.0f);
        const int litLeds = (int)std::round(normOut * numLeds);

        for (int i = 0; i < litLeds; ++i)
        {
            float y = 365.0f - i * 11.2f;
            juce::Colour c = (i > 18) ? juce::Colour(0xffff5522) : juce::Colour(0xffffb833);
            g.setColour(c);
            g.fillRoundedRectangle(439.0f, y, 10.0f, 7.0f, 1.5f);
        }
    }

    // 4. Tapa del Fader motorizado
    if (faderCapImage.isValid())
    {
        // 0 dB centrado en y=224, ±12 dB recorre ±85 px
        const float normGain = juce::jlimit(-1.0f, 1.0f, displayGainDb / 12.0f);
        const float centerY = 224.0f - normGain * 85.0f;
        const float capW = 36.0f;
        const float capH = 54.0f;
        g.drawImage(faderCapImage, 399.0f - capW * 0.5f, centerY - capH * 0.5f, capW, capH,
                    0, 0, faderCapImage.getWidth(), faderCapImage.getHeight());
    }

    // 5. Botones SPEED (5 modos)
    const int activeSpeed = (int)audioProcessor.apvts.getRawParameterValue("speed")->load();
    for (int i = 0; i < 5; ++i)
    {
        const auto& img = (i == activeSpeed) ? btnOnImage : btnOffImage;
        if (img.isValid())
            g.drawImage(img, speedAreas[i].toFloat());
    }

    // 6. Indicadores de palanca para BYPASS y MODE
    auto drawToggleLever = [&](juce::Rectangle<int> area, bool isRight)
    {
        auto c = area.getCentre().toFloat();
        float dx = isRight ? 10.0f : -10.0f;
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawLine(c.x, c.y, c.x + dx, c.y + 3.0f, 5.0f);
        g.setColour(juce::Colour(0xffd0ccc4));
        g.drawLine(c.x, c.y, c.x + dx, c.y, 4.0f);
        g.setColour(juce::Colours::white.withAlpha(0.8f));
        g.fillEllipse(c.x + dx - 3.5f, c.y - 3.5f, 7.0f, 7.0f);
    };

    drawToggleLever(bypassArea, audioProcessor.apvts.getRawParameterValue("bypass")->load() > 0.5f);
    drawToggleLever(modeArea,   audioProcessor.apvts.getRawParameterValue("mixMode")->load() > 0.5f);

    // 7. Botón LED discreto Sidechain Focus (FULL / VOCAL / BASS)
    {
        const int sc = (int)audioProcessor.apvts.getRawParameterValue("scMode")->load();
        const juce::String labels[3] = { "FULL", "VOCAL", "BASS" };
        const juce::Colour ledColors[3] = {
            juce::Colour(0xff4a4a4a), // Apagado (FULL)
            juce::Colour(0xffffb833), // Ámbar (VOCAL)
            juce::Colour(0xff4fc3f7)  // Azul cálido (BASS)
        };

        g.setColour(juce::Colour(0xff1c1e20));
        g.fillRoundedRectangle(scLedArea.toFloat(), 4.0f);
        g.setColour(juce::Colour(0xff555046));
        g.drawRoundedRectangle(scLedArea.toFloat(), 4.0f, 1.0f);

        g.setColour(ledColors[sc]);
        g.fillEllipse((float)scLedArea.getX() + 5.0f, (float)scLedArea.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setColour(juce::Colour(0xffdcd3be));
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(labels[sc], scLedArea.withTrimmedLeft(14), juce::Justification::centredLeft);
    }
}
