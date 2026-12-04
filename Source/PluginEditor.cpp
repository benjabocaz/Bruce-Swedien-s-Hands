#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

juce::Image BruceSwediensHandsAudioProcessorEditor::cropRelative(const juce::Image& src,
                                                                 float rx, float ry, float rw, float rh)
{
    if (!src.isValid())
        return {};

    const int x = juce::jlimit(0, src.getWidth() - 1,  (int)std::round(rx * src.getWidth()));
    const int y = juce::jlimit(0, src.getHeight() - 1, (int)std::round(ry * src.getHeight()));
    const int w = juce::jlimit(1, src.getWidth() - x,  (int)std::round(rw * src.getWidth()));
    const int h = juce::jlimit(1, src.getHeight() - y, (int)std::round(rh * src.getHeight()));

    return src.getClippedImage({ x, y, w, h }).createCopy();
}

juce::Image BruceSwediensHandsAudioProcessorEditor::cleanKnobImage(const juce::Image& src)
{
    if (!src.isValid())
        return {};

    // 1. Recorta al cuadrado exacto donde vive la perilla (elimina el margen externo)
    juce::Image cropped = cropRelative(src, 0.095f, 0.095f, 0.810f, 0.810f)
                              .convertedToFormat(juce::Image::ARGB);

    const int w = cropped.getWidth();
    const int h = cropped.getHeight();
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;
    const float maxR = juce::jmin(cx, cy);

    juce::Image::BitmapData data(cropped, juce::Image::BitmapData::readWrite);

    // 2. Limpia la cuadrícula blanca/gris alrededor de los dientes de la perilla
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const float dx = (float)x - cx;
            const float dy = (float)y - cy;
            const float distNorm = std::sqrt(dx * dx + dy * dy) / maxR;

            if (distNorm > 0.995f)
            {
                data.setPixelColour(x, y, juce::Colours::transparentBlack);
            }
            else if (distNorm > 0.78f)
            {
                auto c = data.getPixelColour(x, y);
                int r = c.getRed(), g = c.getGreen(), b = c.getBlue();
                int maxDiff = std::max({ std::abs(r - g), std::abs(g - b), std::abs(r - b) });

                // Píxeles neutros claros/medios de la cuadrícula de fondo
                if (maxDiff <= 14 && r >= 135)
                    data.setPixelColour(x, y, juce::Colours::transparentBlack);
            }
        }
    }

    return cropped;
}

BruceSwediensHandsAudioProcessorEditor::BruceSwediensHandsAudioProcessorEditor(BruceSwediensHandsAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    bgImage = juce::ImageCache::getFromMemory(BinaryData::background_png, BinaryData::background_pngSize);

    auto rawFader  = juce::ImageCache::getFromMemory(BinaryData::fader_cap_png, BinaryData::fader_cap_pngSize);
    auto rawKnob   = juce::ImageCache::getFromMemory(BinaryData::knob_png,      BinaryData::knob_pngSize);
    auto rawBtnOn  = juce::ImageCache::getFromMemory(BinaryData::btn_on_png,    BinaryData::btn_on_pngSize);
    auto rawBtnOff = juce::ImageCache::getFromMemory(BinaryData::btn_off_png,   BinaryData::btn_off_pngSize);

    // Recortes exactos en C++ para eliminar la cuadrícula de los JPG
    faderCapImage = cropRelative(rawFader, 0.312f, 0.172f, 0.376f, 0.656f);
    knobImage     = cleanKnobImage(rawKnob);
    btnOnImage    = cropRelative(rawBtnOn,  0.212f, 0.212f, 0.576f, 0.576f);
    btnOffImage   = cropRelative(rawBtnOff, 0.212f, 0.212f, 0.576f, 0.576f);

    knobLnf = std::make_unique<VintageKnobLookAndFeel>(knobImage);

    setupKnob(targetSlider, "target");
    setupKnob(rangeSlider, "range");
    setupKnob(floorSlider, "floor");
    setupKnob(sensitivitySlider, "sensitivity");

    targetAtt      = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "target", targetSlider);
    rangeAtt       = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "range", rangeSlider);
    floorAtt       = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "floor", floorSlider);
    sensitivityAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "sensitivity", sensitivitySlider);

    const int btnX[5] = { 511, 555, 599, 643, 686 };
    for (int i = 0; i < 5; ++i)
        speedAreas[i] = juce::Rectangle<int>(btnX[i], 349, 36, 36);

    setSize(800, 450);
    startTimerHz(30);
}

BruceSwediensHandsAudioProcessorEditor::~BruceSwediensHandsAudioProcessorEditor()
{
    stopTimer();
    targetSlider.setLookAndFeel(nullptr);
    rangeSlider.setLookAndFeel(nullptr);
    floorSlider.setLookAndFeel(nullptr);
    sensitivitySlider.setLookAndFeel(nullptr);
}

void BruceSwediensHandsAudioProcessorEditor::setupKnob(juce::Slider& s, const juce::String& paramId)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setLookAndFeel(knobLnf.get());
    s.setDoubleClickReturnValue(true, audioProcessor.apvts.getParameter(paramId)->getDefaultValue());
    addAndMakeVisible(s);
}

void BruceSwediensHandsAudioProcessorEditor::resized()
{
    targetSlider.setBounds(514, 119, 72, 72);
    rangeSlider.setBounds(644, 119, 72, 72);
    floorSlider.setBounds(582, 220, 68, 68);
    sensitivitySlider.setBounds(218, 316, 72, 72);
}

void BruceSwediensHandsAudioProcessorEditor::timerCallback()
{
    const float targetGain = audioProcessor.uiGainDb.load(std::memory_order_relaxed);
    const float targetOut  = audioProcessor.uiOutputDb.load(std::memory_order_relaxed);

    displayGainDb += 0.35f * (targetGain - displayGainDb);
    displayOutDb  += 0.30f * (targetOut  - displayOutDb);

    if (targetOut >= peakHoldOutDb)
    {
        peakHoldOutDb = targetOut;
        peakHoldFrames = 24;
    }
    else if (peakHoldFrames > 0)
    {
        --peakHoldFrames;
    }
    else
    {
        peakHoldOutDb = std::max(displayOutDb, peakHoldOutDb - 1.2f);
    }

    repaint(vuArea);
    repaint(faderArea);
}

void BruceSwediensHandsAudioProcessorEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto pos = e.getPosition();
    auto resetParam = [&](const juce::String& id)
    {
        if (auto* p = audioProcessor.apvts.getParameter(id))
            p->setValueNotifyingHost(p->getDefaultValue());
    };

    if (targetSlider.getBounds().contains(pos))            resetParam("target");
    else if (rangeSlider.getBounds().contains(pos))       resetParam("range");
    else if (floorSlider.getBounds().contains(pos))       resetParam("floor");
    else if (sensitivitySlider.getBounds().contains(pos)) resetParam("sensitivity");
}

void BruceSwediensHandsAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    auto pos = e.getPosition();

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

    if (bypassArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("bypass"))
            param->setValueNotifyingHost(param->getValue() > 0.5f ? 0.0f : 1.0f);
        repaint(bypassArea);
        return;
    }

    if (modeArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("mixMode"))
            param->setValueNotifyingHost(param->getValue() > 0.5f ? 0.0f : 1.0f);
        repaint(modeArea);
        return;
    }

    if (scLedArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("scMode"))
        {
            int next = ((int)audioProcessor.apvts.getRawParameterValue("scMode")->load() + 1) % 3;
            param->setValueNotifyingHost(param->convertTo0to1((float)next));
        }
        repaint(scLedArea);
        return;
    }

    if (pushLedArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("push"))
            param->setValueNotifyingHost(param->getValue() > 0.5f ? 0.0f : 1.0f);
        repaint(pushLedArea);
    }
}

void BruceSwediensHandsAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (bgImage.isValid())
        g.drawImage(bgImage, getLocalBounds().toFloat());

    // 1. Aguja del Vúmetro (movimiento de ganancia del rider en dB)
    {
        const float norm = juce::jlimit(-1.0f, 1.0f, displayGainDb / 12.0f);
        const float angle = norm * 0.72f;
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

    // 2. Tira de LEDs ámbar con Peak Hold
    {
        const int numLeds = 22;
        const float normOut = juce::jlimit(0.0f, 1.0f, (displayOutDb + 48.0f) / 48.0f);
        const int litLeds = (int)std::round(normOut * numLeds);

        const float normHold = juce::jlimit(0.0f, 1.0f, (peakHoldOutDb + 48.0f) / 48.0f);
        const int holdIdx = juce::jlimit(0, numLeds - 1, (int)std::round(normHold * (numLeds - 1)));

        for (int i = 0; i < numLeds; ++i)
        {
            float y = 365.0f - i * 11.2f;
            if (i < litLeds || i == holdIdx)
            {
                juce::Colour c = (i > 18) ? juce::Colour(0xffff5522) : juce::Colour(0xffffb833);
                g.setColour(c);
                g.fillRoundedRectangle(439.0f, y, 10.0f, 7.0f, 1.5f);
            }
        }
    }

    // 3. Tapa del Fader motorizado (recortada al metal cepillado)
    if (faderCapImage.isValid())
    {
        const float normGain = juce::jlimit(-1.0f, 1.0f, displayGainDb / 12.0f);
        const float centerY = 224.0f - normGain * 85.0f;
        const float capW = 30.0f;
        const float capH = 48.0f;
        juce::Rectangle<float> capRect(399.0f - capW * 0.5f, centerY - capH * 0.5f, capW, capH);

        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(capRect.translated(2.0f, 3.0f), 3.0f);

        juce::Graphics::ScopedSaveState state(g);
        juce::Path capClip;
        capClip.addRoundedRectangle(capRect, 3.0f);
        g.reduceClipRegion(capClip);
        g.drawImage(faderCapImage, capRect, juce::RectanglePlacement::stretchToFit);
    }

    // 4. Botones SPEED (encajados dentro de los 5 marcos del chasis)
    const int activeSpeed = (int)audioProcessor.apvts.getRawParameterValue("speed")->load();
    for (int i = 0; i < 5; ++i)
    {
        const auto& img = (i == activeSpeed) ? btnOnImage : btnOffImage;
        if (img.isValid())
        {
            juce::Rectangle<float> btnRect = speedAreas[i].toFloat();
            juce::Graphics::ScopedSaveState state(g);
            juce::Path btnClip;
            btnClip.addRoundedRectangle(btnRect, 3.0f);
            g.reduceClipRegion(btnClip);
            g.drawImage(img, btnRect, juce::RectanglePlacement::stretchToFit);
        }
    }

    // 5. Palancas de BYPASS y MODE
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

    // 6. Botón LED discreto Sidechain Focus (FULL / VOCAL / BASS)
    {
        const int sc = (int)audioProcessor.apvts.getRawParameterValue("scMode")->load();
        const juce::String labels[3] = { "FULL", "VOCAL", "BASS" };
        const juce::Colour ledColors[3] = {
            juce::Colour(0xff4a4a4a),
            juce::Colour(0xffffb833),
            juce::Colour(0xff4fc3f7)
        };

        g.setColour(juce::Colour(0xff1c1e20));
        g.fillRoundedRectangle(scLedArea.toFloat(), 4.0f);
        g.setColour(juce::Colour(0xff555046));
        g.drawRoundedRectangle(scLedArea.toFloat(), 4.0f, 1.0f);

        g.setColour(ledColors[sc]);
        g.fillEllipse((float)scLedArea.getX() + 5.0f, (float)scLedArea.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setColour(juce::Colour(0xffdcd3be));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(labels[sc], scLedArea.withTrimmedLeft(14), juce::Justification::centredLeft);
    }

    // 7. Botón LED discreto Upward Compression (PUSH)
    {
        const bool pushOn = audioProcessor.apvts.getRawParameterValue("push")->load() > 0.5f;

        g.setColour(juce::Colour(0xff1c1e20));
        g.fillRoundedRectangle(pushLedArea.toFloat(), 4.0f);
        g.setColour(pushOn ? juce::Colour(0xffb8862b) : juce::Colour(0xff555046));
        g.drawRoundedRectangle(pushLedArea.toFloat(), 4.0f, 1.0f);

        g.setColour(pushOn ? juce::Colour(0xffff6b35) : juce::Colour(0xff4a4a4a));
        g.fillEllipse((float)pushLedArea.getX() + 5.0f, (float)pushLedArea.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setColour(pushOn ? juce::Colour(0xffffe5b4) : juce::Colour(0xff9e988c));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText("PUSH", pushLedArea.withTrimmedLeft(14), juce::Justification::centredLeft);
    }
}
