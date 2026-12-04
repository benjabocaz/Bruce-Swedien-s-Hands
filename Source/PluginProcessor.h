#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cmath>
#include <vector>

struct SimpleBiquad
{
    void reset() { z1 = z2 = 0.0f; }

    void setHighPass(double sampleRate, double freq, double q = 0.7071)
    {
        double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        double cosw0 = std::cos(w0);
        double alpha = std::sin(w0) / (2.0 * q);
        double a0 = 1.0 + alpha;
        b0 = (float)(((1.0 + cosw0) / 2.0) / a0);
        b1 = (float)(-(1.0 + cosw0) / a0);
        b2 = b0;
        a1 = (float)((-2.0 * cosw0) / a0);
        a2 = (float)((1.0 - alpha) / a0);
    }

    void setLowPass(double sampleRate, double freq, double q = 0.7071)
    {
        double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        double cosw0 = std::cos(w0);
        double alpha = std::sin(w0) / (2.0 * q);
        double a0 = 1.0 + alpha;
        b0 = (float)(((1.0 - cosw0) / 2.0) / a0);
        b1 = (float)((1.0 - cosw0) / a0);
        b2 = b0;
        a1 = (float)((-2.0 * cosw0) / a0);
        a2 = (float)((1.0 - alpha) / a0);
    }

    void setHighShelf(double sampleRate, double freq, double gainDb, double q = 0.7071)
    {
        double A = std::pow(10.0, gainDb / 40.0);
        double w0 = 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
        double cosw0 = std::cos(w0);
        double sinw0 = std::sin(w0);
        double alpha = sinw0 / (2.0 * q);
        double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

        double a0 = (A + 1.0) - (A - 1.0) * cosw0 + twoSqrtAAlpha;
        b0 = (float)((A * ((A + 1.0) + (A - 1.0) * cosw0 + twoSqrtAAlpha)) / a0);
        b1 = (float)((-2.0 * A * ((A - 1.0) + (A + 1.0) * cosw0)) / a0);
        b2 = (float)((A * ((A + 1.0) + (A - 1.0) * cosw0 - twoSqrtAAlpha)) / a0);
        a1 = (float)((2.0 * ((A - 1.0) - (A + 1.0) * cosw0)) / a0);
        a2 = (float)(((A + 1.0) - (A - 1.0) * cosw0 - twoSqrtAAlpha) / a0);
    }

    inline float process(float x)
    {
        float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;
};

struct FactoryPreset
{
    const char* name;
    float targetDb;
    float rangeDb;
    float floorDb;
    float sensitivity;
    int speedIdx;
    int scMode;
    int pushMode;
    bool mixMode;
    float faderTrimDb;
};

class BruceSwediensHandsAudioProcessor : public juce::AudioProcessor
{
public:
    BruceSwediensHandsAudioProcessor();
    ~BruceSwediensHandsAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    static const std::vector<FactoryPreset>& getFactoryPresets();
    void loadFactoryPreset(int index);

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float> uiGainDb   { 0.0f };   // Movimiento real del rider (aguja VU GR)
    std::atomic<float> uiOutputDb { -60.0f }; // Nivel de salida para LEDs

private:
    std::atomic<int> currentPresetIndex { 0 };
    double currentSampleRate = 48000.0;

    // Punteros directos a parámetros (cero búsquedas de texto en processBlock)
    std::atomic<float>* pTarget      = nullptr;
    std::atomic<float>* pRange       = nullptr;
    std::atomic<float>* pFloor       = nullptr;
    std::atomic<float>* pSensitivity = nullptr;
    std::atomic<float>* pSpeed       = nullptr;
    std::atomic<float>* pBypass      = nullptr;
    std::atomic<float>* pMixMode     = nullptr;
    std::atomic<float>* pScMode      = nullptr;
    std::atomic<float>* pPush        = nullptr;
    std::atomic<float>* pFaderTrim   = nullptr;

    SimpleBiquad hpFilter, lpFilter;
    SimpleBiquad kWeightShelf; // Ponderación perceptual tipo LUFS (+3.5 dB sobre 2.2 kHz)
    int lastScMode = -1;

    juce::AudioBuffer<float> lookaheadBuffer;
    int lookaheadSamples = 0;
    int writePos = 0;
    int silenceSamplesCounter = 0; // Espera a vaciar el búfer lookahead antes de entrar en Sleep
    bool lastMixMode = false;
    float modeMixBlend = 1.0f;
    float activeStageBlend = 1.0f;

    // Coeficientes cacheados para evitar std::exp() en cada bloque
    int lastSpeedIdx = -1;
    int lastPushMode = -1;
    float cachedDtControl = 0.0f;
    float cachedPeakRelCoeff = 0.0f;
    float cachedTrimSmoothCoeff = 0.0f;
    float cachedSlowEnvCoeff = 0.0f;
    float cachedBlendStep = 0.0f;
    float cachedRmsAlpha = 0.0f;
    float cachedAtkCoeff = 0.0f;
    float cachedBaseRelMs = 185.0f;
    float cachedFloorReturnCoeff = 0.0f;
    float cachedMaxDownDeltaDb = 0.0f;
    float cachedMaxUpDeltaDb = 0.0f;

    float rmsEnvSq = 0.0f;
    float prevRmsDb = -90.0f;
    int decayStreakCount = 0;   // Contador de pendiente negativa sostenida (Decay Freeze inteligente)
    float fastPeakEnv = 0.0f;   // Detector híbrido de picos + Auto-Headroom
    float slowGainEnvDb = 0.0f; // Balística dependiente del programa
    float currentGainDb = 0.0f;
    float currentTrimDb = 0.0f;
    float currentLinearGain = 1.0f;
    float hangCounterMs = 0.0f;
    int controlCounter = 0;
    static constexpr int controlBlockSize = 32;

    // DC Blocker ligero para Console Silk (2 canales)
    float dcPrevIn[2]  = { 0.0f, 0.0f };
    float dcPrevOut[2] = { 0.0f, 0.0f };

    void updateSidechainFilters(int scMode);
    void updateBallisticsCache(int speedIdx, int pushMode);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BruceSwediensHandsAudioProcessor)
};
