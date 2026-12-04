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

    juce::Image cropped = cropRelative(src, 0.095f, 0.095f, 0.810f, 0.810f)
                              .convertedToFormat(juce::Image::ARGB);

    const int w = cropped.getWidth();
    const int h = cropped.getHeight();
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;
    const float maxR = juce::jmin(cx, cy);

    juce::Image::BitmapData data(cropped, juce::Image::BitmapData::readWrite);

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

                if (maxDiff <= 14 && r >= 135)
                    data.setPixelColour(x, y, juce::Colours::transparentBlack);
            }
        }
    }

    return cropped;
}

const BruceSwediensHandsAudioProcessorEditor::SharedAssets&
BruceSwediensHandsAudioProcessorEditor::getSharedAssets()
{
    static SharedAssets assets = []()
    {
        SharedAssets a;
        a.bgImage = juce::ImageCache::getFromMemory(BinaryData::background_png, BinaryData::background_pngSize);

        auto rawFader  = juce::ImageCache::getFromMemory(BinaryData::fader_cap_png, BinaryData::fader_cap_pngSize);
        auto rawKnob   = juce::ImageCache::getFromMemory(BinaryData::knob_png,      BinaryData::knob_pngSize);
        auto rawBtnOn  = juce::ImageCache::getFromMemory(BinaryData::btn_on_png,    BinaryData::btn_on_pngSize);
        auto rawBtnOff = juce::ImageCache::getFromMemory(BinaryData::btn_off_png,   BinaryData::btn_off_pngSize);

        a.faderCapImage = cropRelative(rawFader, 0.312f, 0.172f, 0.376f, 0.656f);
        a.knobImage     = cleanKnobImage(rawKnob);
        a.btnOnImage    = cropRelative(rawBtnOn,  0.212f, 0.212f, 0.576f, 0.576f);
        a.btnOffImage   = cropRelative(rawBtnOff, 0.212f, 0.212f, 0.576f, 0.576f);
        return a;
    }();
    return assets;
}

BruceSwediensHandsAudioProcessorEditor::BruceSwediensHandsAudioProcessorEditor(BruceSwediensHandsAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    const auto& assets = getSharedAssets();
    bgImage       = assets.bgImage;
    faderCapImage = assets.faderCapImage;
    knobImage     = assets.knobImage;
    btnOnImage    = assets.btnOnImage;
    btnOffImage   = assets.btnOffImage;

    knobLnf = std::make_unique<VintageKnobLookAndFeel>(knobImage);

    setupKnob(targetSlider, "target");
    setupKnob(rangeSlider, "range");
    setupKnob(floorSlider, "floor");
    setupKnob(sensitivitySlider, "sensitivity");

    targetAtt      = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "target", targetSlider);
    rangeAtt       = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "range", rangeSlider);
    floorAtt       = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "floor", floorSlider);
    sensitivityAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(audioProcessor.apvts, "sensitivity", sensitivitySlider);

    targetSlider.onValueChange = [this]()
    {
        if (isInitialized)
            showReadout("TARGET " + juce::String(targetSlider.getValue(), 1) + " dB");
    };
    rangeSlider.onValueChange = [this]()
    {
        if (isInitialized)
            showReadout("RANGE +/-" + juce::String(rangeSlider.getValue(), 1) + " dB");
    };
    floorSlider.onValueChange = [this]()
    {
        if (isInitialized)
            showReadout("FLOOR " + juce::String(floorSlider.getValue(), 1) + " dB");
    };
    sensitivitySlider.onValueChange = [this]()
    {
        if (isInitialized)
            showReadout("SENS " + juce::String((int)std::round(sensitivitySlider.getValue())) + "%");
    };

    const int btnX[5] = { 511, 555, 599, 643, 686 };
    for (int i = 0; i < 5; ++i)
        speedAreas[i] = juce::Rectangle<int>(btnX[i], 349, 36, 36);

    displayFaderDb = audioProcessor.apvts.getRawParameterValue("faderTrim")->load();
    isInitialized = true;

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
    if (auto* param = audioProcessor.apvts.getParameter(paramId))
        s.setDoubleClickReturnValue(true, param->convertFrom0to1(param->getDefaultValue()));
    addAndMakeVisible(s);
}

void BruceSwediensHandsAudioProcessorEditor::showReadout(const juce::String& text)
{
    activeReadoutText = text;
    readoutFrames = 45;
    repaint(readoutArea);
}

void BruceSwediensHandsAudioProcessorEditor::openPresetMenu()
{
    juce::PopupMenu menu;
    const auto& presets = BruceSwediensHandsAudioProcessor::getFactoryPresets();
    const int current = audioProcessor.getCurrentProgram();

    for (int i = 0; i < (int)presets.size(); ++i)
        menu.addItem(i + 1, juce::String(i + 1) + ". " + presets[(size_t)i].name, true, i == current);

    juce::Component::SafePointer<BruceSwediensHandsAudioProcessorEditor> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options()
                           .withTargetComponent(this)
                           .withTargetScreenArea(presetBarArea.translated(getScreenX(), getScreenY())),
                       [safeThis, &presets](int chosenId)
                       {
                           if (safeThis == nullptr)
                               return;

                           if (chosenId > 0)
                           {
                               int idx = chosenId - 1;
                               safeThis->audioProcessor.loadFactoryPreset(idx);
                               safeThis->showReadout(presets[(size_t)idx].name);
                           }
                           safeThis->repaint();
                       });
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
    const float trimDb     = audioProcessor.apvts.getRawParameterValue("faderTrim")->load();
    const int bypassedInt  = audioProcessor.apvts.getRawParameterValue("bypass")->load() > 0.5f ? 1 : 0;
    const int mixModeInt   = audioProcessor.apvts.getRawParameterValue("mixMode")->load() > 0.5f ? 1 : 0;
    const int speedInt     = juce::jlimit(0, 4, (int)std::round(audioProcessor.apvts.getRawParameterValue("speed")->load()));
    const int scModeInt    = juce::jlimit(0, 2, (int)std::round(audioProcessor.apvts.getRawParameterValue("scMode")->load()));
    const int pushModeInt  = juce::jlimit(0, 2, (int)std::round(audioProcessor.apvts.getRawParameterValue("push")->load()));
    const int presetIdx    = audioProcessor.getCurrentProgram();
    const float targetOut  = audioProcessor.uiOutputDb.load(std::memory_order_relaxed);

    const float targetFader = juce::jlimit(-12.0f, 12.0f, (bypassedInt ? 0.0f : targetGain) + trimDb);

    displayGainDb += 0.35f * (targetGain - displayGainDb);
    if (isDraggingFader)
        displayFaderDb = targetFader;
    else
        displayFaderDb += 0.45f * (targetFader - displayFaderDb);

    displayOutDb += 0.30f * (targetOut - displayOutDb);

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

    if (readoutFrames > 0)
    {
        --readoutFrames;
        if (readoutFrames == 0)
            repaint(readoutArea);
    }

    // Sincronía visual automática si Logic Pro automatiza switches o cambia presets
    if (bypassedInt != lastPaintedBypass)   { lastPaintedBypass = bypassedInt;   repaint(bypassArea); }
    if (mixModeInt  != lastPaintedMixMode)  { lastPaintedMixMode = mixModeInt;   repaint(modeArea); }
    if (speedInt    != lastPaintedSpeed)    { lastPaintedSpeed = speedInt;       repaint(speedPanelArea); }
    if (scModeInt   != lastPaintedScMode)   { lastPaintedScMode = scModeInt;     repaint(scLedArea); }
    if (pushModeInt != lastPaintedPushMode) { lastPaintedPushMode = pushModeInt; repaint(pushLedArea); }
    if (presetIdx   != lastPaintedPresetIdx){ lastPaintedPresetIdx = presetIdx;  repaint(presetBarArea); }

    if (std::abs(displayGainDb - lastPaintedGainDb) > 0.04f)
    {
        lastPaintedGainDb = displayGainDb;
        repaint(vuArea);
    }

    if (isDraggingFader
        || std::abs(displayFaderDb - lastPaintedFaderDb) > 0.04f
        || std::abs(displayOutDb   - lastPaintedOutDb)   > 0.15f
        || std::abs(peakHoldOutDb  - lastPaintedHoldDb)  > 0.15f)
    {
        lastPaintedFaderDb = displayFaderDb;
        lastPaintedOutDb   = displayOutDb;
        lastPaintedHoldDb  = peakHoldOutDb;
        repaint(faderArea);
    }
}

void BruceSwediensHandsAudioProcessorEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto pos = e.getPosition();
    auto resetParam = [&](const juce::String& id)
    {
        if (auto* p = audioProcessor.apvts.getParameter(id))
            p->setValueNotifyingHost(p->getDefaultValue());
    };

    if (faderTrackArea.contains(pos))
    {
        resetParam("faderTrim");
        displayFaderDb = audioProcessor.uiGainDb.load(std::memory_order_relaxed);
        showReadout("TRIM 0.0 dB");
        repaint(faderArea);
        return;
    }

    if (targetSlider.getBounds().contains(pos))            resetParam("target");
    else if (rangeSlider.getBounds().contains(pos))       resetParam("range");
    else if (floorSlider.getBounds().contains(pos))       resetParam("floor");
    else if (sensitivitySlider.getBounds().contains(pos)) resetParam("sensitivity");
}

void BruceSwediensHandsAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    auto pos = e.getPosition();

    if (presetBarArea.contains(pos))
    {
        openPresetMenu();
        return;
    }

    if (faderTrackArea.contains(pos))
    {
        isDraggingFader = true;
        dragStartY = (float)pos.y;
        dragStartTrimDb = audioProcessor.apvts.getRawParameterValue("faderTrim")->load();
        if (auto* param = audioProcessor.apvts.getParameter("faderTrim"))
            param->beginChangeGesture();
        repaint(faderArea);
        return;
    }

    for (int i = 0; i < 5; ++i)
    {
        if (speedAreas[i].contains(pos))
        {
            if (auto* param = audioProcessor.apvts.getParameter("speed"))
                param->setValueNotifyingHost(param->convertTo0to1((float)i));
            repaint(speedPanelArea);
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
            int next = ((int)std::round(audioProcessor.apvts.getRawParameterValue("scMode")->load()) + 1) % 3;
            param->setValueNotifyingHost(param->convertTo0to1((float)next));
        }
        repaint(scLedArea);
        return;
    }

    if (pushLedArea.contains(pos))
    {
        if (auto* param = audioProcessor.apvts.getParameter("push"))
        {
            int next = ((int)std::round(audioProcessor.apvts.getRawParameterValue("push")->load()) + 1) % 3;
            param->setValueNotifyingHost(param->convertTo0to1((float)next));
            static const char* modeNames[3] = { "MODE: CLASSIC", "MODE: UPWARD PUSH", "MODE: EXTREME LOCK" };
            showReadout(modeNames[next]);
        }
        repaint(pushLedArea);
    }
}

void BruceSwediensHandsAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (!isDraggingFader)
        return;

    const float deltaPx = dragStartY - (float)e.getPosition().y;
    const float newTrim = juce::jlimit(-12.0f, 12.0f, dragStartTrimDb + deltaPx * (24.0f / 176.0f));

    if (auto* param = audioProcessor.apvts.getParameter("faderTrim"))
        param->setValueNotifyingHost(param->convertTo0to1(newTrim));

    const float riderDb = audioProcessor.uiGainDb.load(std::memory_order_relaxed);
    displayFaderDb = juce::jlimit(-12.0f, 12.0f, riderDb + newTrim);
    showReadout("TRIM " + juce::String(newTrim > 0.0f ? "+" : "") + juce::String(newTrim, 1) + " dB");
    repaint(faderArea);
}

void BruceSwediensHandsAudioProcessorEditor::mouseUp(const juce::MouseEvent&)
{
    if (!isDraggingFader)
        return;

    isDraggingFader = false;
    if (auto* param = audioProcessor.apvts.getParameter("faderTrim"))
        param->endChangeGesture();
    repaint(faderArea);
}

void BruceSwediensHandsAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.setOpacity(1.0f);
    if (bgImage.isValid())
        g.drawImage(bgImage, getLocalBounds().toFloat());

    // 1. Barra discreta de Factory Presets arriba del vúmetro GR (sin mutar presetBarArea)
    {
        const auto& presets = BruceSwediensHandsAudioProcessor::getFactoryPresets();
        const int idx = juce::jlimit(0, (int)presets.size() - 1, audioProcessor.getCurrentProgram());
        const juce::String label = juce::String(presets[(size_t)idx].name);

        g.setColour(juce::Colour(0xe6141618));
        g.fillRoundedRectangle(presetBarArea.toFloat(), 3.0f);
        g.setColour(juce::Colour(0xff6d5b3a));
        g.drawRoundedRectangle(presetBarArea.toFloat(), 3.0f, 0.8f);

        auto textArea  = presetBarArea.withTrimmedLeft(6).withTrimmedRight(16);
        auto arrowArea = presetBarArea.withLeft(presetBarArea.getRight() - 16);

        g.setColour(juce::Colour(0xffecd9b0));
        g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
        g.drawFittedText(label, textArea, juce::Justification::centredLeft, 1);

        g.setColour(juce::Colour(0xffffb833));
        g.drawText("v", arrowArea, juce::Justification::centred);
    }

    // 2. Aguja del Vúmetro (movimiento real del rider en dB: izq baja, der sube)
    {
        const float norm = juce::jlimit(-1.0f, 1.0f, displayGainDb / 14.0f);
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

    // 3. Tira de LEDs ámbar con Peak Hold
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

    // 4. Tapa del Fader motorizado + Trim manual (100% opaca)
    if (faderCapImage.isValid())
    {
        const float normFader = juce::jlimit(-1.0f, 1.0f, displayFaderDb / 12.0f);
        const float centerY = 230.0f - normFader * 88.0f;
        const float capW = 30.0f;
        const float capH = 48.0f;
        juce::Rectangle<float> capRect(399.0f - capW * 0.5f, centerY - capH * 0.5f, capW, capH);

        g.setColour(juce::Colours::black.withAlpha(0.48f));
        g.fillRoundedRectangle(capRect.translated(2.0f, 3.5f), 3.0f);

        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path capClip;
            capClip.addRoundedRectangle(capRect, 3.0f);
            g.reduceClipRegion(capClip);
            g.setOpacity(1.0f);
            g.drawImage(faderCapImage, capRect, juce::RectanglePlacement::stretchToFit);
        }

        const float trimDb = audioProcessor.apvts.getRawParameterValue("faderTrim")->load();
        if (isDraggingFader || std::abs(trimDb) >= 0.1f)
        {
            juce::Rectangle<float> badge(373.0f, 376.0f, 52.0f, 15.0f);
            g.setColour(juce::Colour(0xe016181a));
            g.fillRoundedRectangle(badge, 3.0f);
            g.setColour(juce::Colour(0xffffb833).withAlpha(0.75f));
            g.drawRoundedRectangle(badge, 3.0f, 0.8f);

            juce::String txt = (trimDb > 0.0f ? "+" : "") + juce::String(trimDb, 1) + " dB";
            g.setColour(juce::Colour(0xffffe5b4));
            g.setFont(juce::FontOptions(8.8f, juce::Font::bold));
            g.drawText(txt, badge, juce::Justification::centred);
        }
    }

    // 5. Botones SPEED con iluminación ámbar clara + LED superior encendido
    const int activeSpeed = juce::jlimit(0, 4, (int)std::round(audioProcessor.apvts.getRawParameterValue("speed")->load()));
    for (int i = 0; i < 5; ++i)
    {
        const bool isActive = (i == activeSpeed);
        const auto& img = isActive ? btnOnImage : btnOffImage;

        if (img.isValid())
        {
            juce::Rectangle<float> btnRect = speedAreas[i].toFloat();
            {
                juce::Graphics::ScopedSaveState state(g);
                juce::Path btnClip;
                btnClip.addRoundedRectangle(btnRect, 3.0f);
                g.reduceClipRegion(btnClip);
                g.setOpacity(1.0f);
                g.drawImage(img, btnRect, juce::RectanglePlacement::stretchToFit);

                if (isActive)
                {
                    juce::ColourGradient glow(
                        juce::Colour(0xffffd466).withAlpha(0.42f), btnRect.getCentreX(), btnRect.getCentreY(),
                        juce::Colour(0xffff7a1a).withAlpha(0.08f), btnRect.getX(), btnRect.getY(), true);
                    g.setGradientFill(glow);
                    g.fillRect(btnRect);
                }
            }

            if (isActive)
            {
                g.setColour(juce::Colour(0xffffc44d).withAlpha(0.85f));
                g.drawRoundedRectangle(btnRect.reduced(0.5f), 3.0f, 1.3f);

                const float ledX = btnRect.getCentreX();
                const float ledY = 336.0f;
                g.setColour(juce::Colour(0xffff9d1a).withAlpha(0.35f));
                g.fillEllipse(ledX - 5.5f, ledY - 5.5f, 11.0f, 11.0f);
                g.setColour(juce::Colour(0xffffdf7a));
                g.fillEllipse(ledX - 2.6f, ledY - 2.6f, 5.2f, 5.2f);
            }
        }
    }

    // 6. Palancas de BYPASS y MODE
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

    // 7. Visor discreto de valor en dB / %
    if (readoutFrames > 0 && activeReadoutText.isNotEmpty())
    {
        g.setColour(juce::Colour(0xe6141618));
        g.fillRoundedRectangle(readoutArea.toFloat(), 3.0f);
        g.setColour(juce::Colour(0xff8c6d36));
        g.drawRoundedRectangle(readoutArea.toFloat(), 3.0f, 0.8f);

        g.setColour(juce::Colour(0xffffe5b4));
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawText(activeReadoutText, readoutArea, juce::Justification::centred);
    }

    // 8. Botón LED discreto Sidechain Focus (FULL / VOCAL / BASS)
    {
        const int sc = juce::jlimit(0, 2, (int)std::round(audioProcessor.apvts.getRawParameterValue("scMode")->load()));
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

    // 9. Botón LED 3 estados (OFF / PUSH / LOCK)
    {
        const int pm = juce::jlimit(0, 2, (int)std::round(audioProcessor.apvts.getRawParameterValue("push")->load()));
        const juce::String labels[3] = { "OFF", "PUSH", "LOCK" };
        const juce::Colour ledColors[3] = {
            juce::Colour(0xff4a4a4a),
            juce::Colour(0xffff7a29),
            juce::Colour(0xffff2e2e)
        };
        const juce::Colour borderColors[3] = {
            juce::Colour(0xff555046),
            juce::Colour(0xffb8862b),
            juce::Colour(0xffd94136)
        };
        const juce::Colour textColors[3] = {
            juce::Colour(0xff9e988c),
            juce::Colour(0xffffe5b4),
            juce::Colour(0xffffd6d6)
        };

        g.setColour(juce::Colour(0xff1c1e20));
        g.fillRoundedRectangle(pushLedArea.toFloat(), 4.0f);
        g.setColour(borderColors[pm]);
        g.drawRoundedRectangle(pushLedArea.toFloat(), 4.0f, 1.0f);

        g.setColour(ledColors[pm]);
        g.fillEllipse((float)pushLedArea.getX() + 5.0f, (float)pushLedArea.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setColour(textColors[pm]);
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(labels[pm], pushLedArea.withTrimmedLeft(14), juce::Justification::centredLeft);
    }
}
