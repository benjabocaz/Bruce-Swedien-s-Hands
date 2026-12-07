#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "BinaryData.h"

class VintageKnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    explicit VintageKnobLookAndFeel(juce::Image kImg) : knobImg(std::move(kImg)) {}

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider&) override
    {
        if (!knobImg.isValid())
            return;

        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float cx = x + width * 0.5f;
        const float cy = y + height * 0.5f;
        const float size = (float)juce::jmin(width, height);
        const float scale = size / (float)juce::jmin(knobImg.getWidth(), knobImg.getHeight());

        auto transform = juce::AffineTransform::translation(-knobImg.getWidth() * 0.5f,
                                                            -knobImg.getHeight() * 0.5f)
                             .scaled(scale)
                             .rotated(angle)
                             .translated(cx, cy);

        g.setOpacity(1.0f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImageTransformed(knobImg, transform);
    }

private:
    juce::Image knobImg;
};

//==============================================================================
// Cache compartido en RAM con liberación automática (juce::SharedResourcePointer)
// 1 sola copia para todas las instancias abiertas; se libera 100% al cerrar el último editor.
//==============================================================================
struct BruceSharedAssets
{
    BruceSharedAssets();

    juce::Image bgImage, faderCapImage, knobImage, btnOnImage, btnOffImage;

private:
    static juce::Image fitToMax(const juce::Image& img, int maxW, int maxH);
    static juce::Image cropRelative(const juce::Image& src, float rx, float ry, float rw, float rh);
    static juce::Image cleanKnobImage(const juce::Image& src);
};

class BruceSwediensHandsAudioProcessorEditor : public juce::AudioProcessorEditor,
                                               private juce::Timer
{
public:
    explicit BruceSwediensHandsAudioProcessorEditor(BruceSwediensHandsAudioProcessor&);
    ~BruceSwediensHandsAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    inline float loadParam(const std::atomic<float>* ptr) const noexcept
    {
        return ptr != nullptr ? ptr->load(std::memory_order_relaxed) : 0.0f;
    }

    void timerCallback() override;
    void setupKnob(juce::Slider& s, const juce::String& paramId);
    void showReadout(const juce::String& text);
    void openPresetMenu();

    BruceSwediensHandsAudioProcessor& audioProcessor;
    juce::SharedResourcePointer<BruceSharedAssets> assets;
    std::unique_ptr<VintageKnobLookAndFeel> knobLnf;

    // Punteros cacheados APVTS (cero búsquedas de strings en timerCallback / paint / mouse)
    std::atomic<float>* pTarget    = nullptr;
    std::atomic<float>* pFloor     = nullptr;
    std::atomic<float>* pFaderTrim = nullptr;
    std::atomic<float>* pBypass    = nullptr;
    std::atomic<float>* pMixMode   = nullptr;
    std::atomic<float>* pSpeed     = nullptr;
    std::atomic<float>* pScMode    = nullptr;
    std::atomic<float>* pPush      = nullptr;

    juce::Slider targetSlider, rangeSlider, floorSlider, sensitivitySlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        targetAtt, rangeAtt, floorAtt, sensitivityAtt;

    juce::Rectangle<int> presetBarArea  { 92, 72, 190, 18 };
    juce::Rectangle<int> vuArea         { 92, 98, 190, 150 };
    juce::Rectangle<int> faderArea      { 368, 105, 92, 290 };
    juce::Rectangle<int> faderTrackArea { 374, 118, 52, 240 };
    juce::Rectangle<int> bypassArea     { 96, 286, 46, 42 };
    juce::Rectangle<int> modeArea       { 96, 372, 46, 42 };
    juce::Rectangle<int> readoutArea    { 196, 246, 138, 16 };
    juce::Rectangle<int> scLedArea      { 204, 266, 62, 20 };
    juce::Rectangle<int> pushLedArea    { 272, 266, 54, 20 };
    juce::Rectangle<int> speedPanelArea { 504, 324, 224, 68 };
    juce::Rectangle<int> speedAreas[5];

    bool isInitialized = false;
    bool isDraggingFader = false;
    float dragStartY = 0.0f;
    float dragStartTrimDb = 0.0f;

    juce::String activeReadoutText;
    int readoutFrames = 0;

    // Resalte temporal de referencias TARGET y FLOOR en la tira de 22 LEDs
    float lastTargetDb = -999.0f;
    float lastFloorDb  = -999.0f;
    int targetMarkerFrames = 0;
    int floorMarkerFrames  = 0;

    float displayGainDb = 0.0f;
    float displayFaderDb = 0.0f;
    float displayOutDb = -60.0f;
    float peakHoldOutDb = -60.0f;
    int peakHoldFrames = 0;

    // Dirty-flags para 0% GPU en reposo + sincronía con automatización de Logic Pro
    float lastPaintedGainDb  = -999.0f;
    float lastPaintedFaderDb = -999.0f;
    float lastPaintedOutDb   = -999.0f;
    float lastPaintedHoldDb  = -999.0f;
    int lastPaintedBypass    = -1;
    int lastPaintedMixMode   = -1;
    int lastPaintedSpeed     = -1;
    int lastPaintedScMode    = -1;
    int lastPaintedPushMode  = -1;
    int lastPaintedPresetIdx = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BruceSwediensHandsAudioProcessorEditor)
};
