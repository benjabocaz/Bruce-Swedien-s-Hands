#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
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

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float> uiGainDb   { 0.0f };   // Movimiento real del rider (aguja VU GR)
    std::atomic<float> uiOutputDb { -60.0f }; // Nivel de salida para LEDs

private:
    double currentSampleRate = 48000.0;

    SimpleBiquad hpFilter, lpFilter;
    int lastScMode = -1;

    juce::AudioBuffer<float> lookaheadBuffer;
    int lookaheadSamples = 0;
    int writePos = 0;
    bool lastMixMode = false;
    float modeMixBlend = 1.0f;
    float activeStageBlend = 1.0f;

    float rmsEnvSq = 0.0f;
    float slowRmsEnvSq = 0.0f;  // Envolvente lenta para Decay Freeze (anti-reverb / anti-platillos)
    float fastPeakEnv = 0.0f;   // Detector híbrido de picos para modo LOCK
    float slowGainEnvDb = 0.0f; // Balística dependiente del programa
    float currentGainDb = 0.0f;
    float currentTrimDb = 0.0f;
    float currentLinearGain = 1.0f;
    float hangCounterMs = 0.0f;
    int controlCounter = 0;
    static constexpr int controlBlockSize = 16;

    // DC Blocker ligero para Console Silk (2 canales)
    float dcPrevIn[2]  = { 0.0f, 0.0f };
    float dcPrevOut[2] = { 0.0f, 0.0f };

    void updateSidechainFilters(int scMode);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BruceSwediensHandsAudioProcessor)
};
