#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

BruceSwediensHandsAudioProcessor::BruceSwediensHandsAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout BruceSwediensHandsAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "target", "Target", juce::NormalisableRange<float>(-36.0f, -6.0f, 0.1f), -18.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "range", "Range", juce::NormalisableRange<float>(0.0f, 12.0f, 0.1f), 6.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "floor", "Floor", juce::NormalisableRange<float>(-60.0f, -18.0f, 0.5f), -42.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "sensitivity", "Sensitivity", juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 75.0f));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "speed", "Speed",
        juce::StringArray { "Super Fast", "Fast", "Natural", "Slow", "Super Slow" }, 2));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "bypass", "Bypass", false));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "mixMode", "Mix Mode", true)); // false = TRACK (0 ms), true = MIX (15 ms lookahead)

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "scMode", "Sidechain Focus",
        juce::StringArray { "Full", "Vocal", "Bass" }, 1));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "push", "Upward Push", true)); // Upward compression under the hood

    return { params.begin(), params.end() };
}

bool BruceSwediensHandsAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainOutputChannelSet() == layouts.getMainInputChannelSet();
}

void BruceSwediensHandsAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/)
{
    currentSampleRate = sampleRate;
    lookaheadSamples = (int)std::round(0.015 * sampleRate); // 15 ms Lookahead

    lookaheadBuffer.setSize(2, lookaheadSamples + 64);
    lookaheadBuffer.clear();
    writePos = 0;

    rmsEnvSq = 0.0f;
    slowGainEnvDb = 0.0f;
    currentGainDb = 0.0f;
    currentLinearGain = 1.0f;
    hangCounterMs = 0.0f;
    controlCounter = 0;

    hpFilter.reset();
    lpFilter.reset();
    lastScMode = -1;

    bool mixMode = apvts.getRawParameterValue("mixMode")->load() > 0.5f;
    lastMixMode = mixMode;
    modeMixBlend = mixMode ? 1.0f : 0.0f;
    setLatencySamples(mixMode ? lookaheadSamples : 0);
}

void BruceSwediensHandsAudioProcessor::updateSidechainFilters(int scMode)
{
    if (scMode == lastScMode)
        return;

    lastScMode = scMode;
    hpFilter.reset();
    lpFilter.reset();

    if (scMode == 1) // VOCAL: 250 Hz - 3.5 kHz
    {
        hpFilter.setHighPass(currentSampleRate, 250.0);
        lpFilter.setLowPass(currentSampleRate, 3500.0);
    }
    else if (scMode == 2) // BASS: 40 Hz - 400 Hz
    {
        hpFilter.setHighPass(currentSampleRate, 40.0);
        lpFilter.setLowPass(currentSampleRate, 400.0);
    }
}

void BruceSwediensHandsAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();

    const bool isBypassed   = apvts.getRawParameterValue("bypass")->load() > 0.5f;
    const bool isMixMode    = apvts.getRawParameterValue("mixMode")->load() > 0.5f;
    const bool isPushOn     = apvts.getRawParameterValue("push")->load() > 0.5f;
    const float targetDb    = apvts.getRawParameterValue("target")->load();
    const float rangeDb     = apvts.getRawParameterValue("range")->load();
    const float floorDb     = apvts.getRawParameterValue("floor")->load();
    const float sensitivity = apvts.getRawParameterValue("sensitivity")->load() * 0.01f;
    const int speedIdx      = (int)apvts.getRawParameterValue("speed")->load();
    const int scMode        = (int)apvts.getRawParameterValue("scMode")->load();

    if (isMixMode != lastMixMode)
    {
        lastMixMode = isMixMode;
        setLatencySamples(isMixMode ? lookaheadSamples : 0);
    }

    updateSidechainFilters(scMode);

    static constexpr float rmsMsTable[5]   = { 15.0f,  30.0f,  60.0f,  120.0f, 250.0f };
    static constexpr float atkMsTable[5]   = { 10.0f,  25.0f,  50.0f,  110.0f, 220.0f };
    static constexpr float relMsTable[5]   = { 40.0f,  80.0f,  160.0f, 320.0f, 600.0f };
    static constexpr float slewDbPerSec[5] = { 45.0f,  28.0f,  16.0f,  9.0f,   4.0f   };

    const int sp = juce::jlimit(0, 4, speedIdx);
    const float rmsAlpha         = 1.0f - std::exp(-1.0f / (float)(0.001 * rmsMsTable[sp] * currentSampleRate));
    const float dtControl        = (float)controlBlockSize / (float)currentSampleRate;
    const float atkCoeff         = 1.0f - std::exp(-dtControl / (0.001f * atkMsTable[sp]));
    const float baseRelMs        = relMsTable[sp];
    const float floorReturnCoeff = 1.0f - std::exp(-dtControl / 0.180f);
    const float slowEnvCoeff     = 1.0f - std::exp(-dtControl / 0.650f);
    const float maxDeltaDb       = slewDbPerSec[sp] * dtControl;

    const float targetBlend = isMixMode ? 1.0f : 0.0f;
    const float blendStep   = 1.0f / std::max(1.0f, (float)(0.008 * currentSampleRate));

    const int bufLen = lookaheadBuffer.getNumSamples();
    float peakOut = 0.0f;
    float targetLinearGain = currentLinearGain;
    float gainStep = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        if (modeMixBlend < targetBlend)
            modeMixBlend = std::min(targetBlend, modeMixBlend + blendStep);
        else if (modeMixBlend > targetBlend)
            modeMixBlend = std::max(targetBlend, modeMixBlend - blendStep);

        // 1. Suma mono estéreo-enlazada para el detector
        float detIn = buffer.getSample(0, i);
        if (numChannels > 1)
            detIn = 0.5f * (detIn + buffer.getSample(1, i));

        // 2. Filtro Sidechain Focus
        float detFiltered = detIn;
        if (scMode != 0)
            detFiltered = lpFilter.process(hpFilter.process(detIn));

        // 3. Envolvente RMS
        rmsEnvSq += rmsAlpha * (detFiltered * detFiltered - rmsEnvSq);

        // 4. Cálculo del Rider + Upward Push a Control-Rate (cada 16 samples)
        if (controlCounter == 0)
        {
            float rmsDb = 10.0f * std::log10(std::max(rmsEnvSq, 1.0e-12f));
            float desiredGainDb = 0.0f;
            float activeCoeff = atkCoeff;

            // Balística dependiente del programa: si hubo mucha reducción sostenida, relaja más suave
            slowGainEnvDb += slowEnvCoeff * (std::abs(currentGainDb) - slowGainEnvDb);
            float pdRelMs = baseRelMs * (1.0f + juce::jlimit(0.0f, 1.0f, slowGainEnvDb / 10.0f) * 0.65f);
            float relCoeff = 1.0f - std::exp(-dtControl / (0.001f * pdRelMs));

            if (isBypassed)
            {
                desiredGainDb = 0.0f;
                activeCoeff = floorReturnCoeff;
            }
            else if (rmsDb < floorDb)
            {
                hangCounterMs += dtControl * 1000.0f;
                if (hangCounterMs <= 150.0f)
                {
                    desiredGainDb = currentGainDb;
                }
                else
                {
                    desiredGainDb = 0.0f;
                    activeCoeff = floorReturnCoeff;
                }
            }
            else
            {
                hangCounterMs = 0.0f;
                float diffDb = targetDb - rmsDb;

                // Zona muerta sutil (±0.35 dB)
                if (std::abs(diffDb) < 0.35f)
                    diffDb = 0.0f;

                float errorDb = diffDb * sensitivity;

                // Upward Compression under the hood (PUSH):
                // Levanta frases suaves por encima del Floor con mayor autoridad y suavidad
                if (isPushOn && errorDb > 0.0f)
                {
                    // Factor suave cerca del Floor para no levantar ruido de sala de golpe
                    float aboveFloor = juce::jlimit(0.0f, 1.0f, (rmsDb - floorDb) / 6.0f);
                    errorDb *= (1.0f + 0.38f * aboveFloor);
                }

                desiredGainDb = juce::jlimit(-rangeDb, rangeDb, errorDb);

                if (desiredGainDb < currentGainDb)
                {
                    activeCoeff = atkCoeff;
                }
                else
                {
                    // Si PUSH está activo y el fader sube, responde un poco más ágil para atrapar frases bajas
                    activeCoeff = isPushOn ? (1.0f - std::exp(-dtControl / (0.001f * (pdRelMs * 0.72f)))) : relCoeff;
                }
            }

            float nextGainDb = currentGainDb + activeCoeff * (desiredGainDb - currentGainDb);
            float delta = juce::jlimit(-maxDeltaDb, maxDeltaDb, nextGainDb - currentGainDb);
            currentGainDb += delta;

            targetLinearGain = std::pow(10.0f, currentGainDb * 0.05f);
            gainStep = (targetLinearGain - currentLinearGain) / (float)controlBlockSize;
        }

        if (++controlCounter >= controlBlockSize)
            controlCounter = 0;

        currentLinearGain += gainStep;

        // 5. Lookahead con crossfade sin clics + aplicación de ganancia
        int readPos = (writePos - lookaheadSamples + bufLen) % bufLen;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float inSample = buffer.getSample(ch, i);
            lookaheadBuffer.setSample(ch, writePos, inSample);

            float delayedSample = lookaheadBuffer.getSample(ch, readPos);
            float mixedSource = inSample + modeMixBlend * (delayedSample - inSample);
            float outSample = mixedSource * currentLinearGain;
            buffer.setSample(ch, i, outSample);

            float absOut = std::abs(outSample);
            if (absOut > peakOut)
                peakOut = absOut;
        }

        if (++writePos >= bufLen)
            writePos = 0;
    }

    uiGainDb.store(currentGainDb, std::memory_order_relaxed);
    uiOutputDb.store(20.0f * std::log10(std::max(peakOut, 1.0e-5f)), std::memory_order_relaxed);
}

void BruceSwediensHandsAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void BruceSwediensHandsAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* BruceSwediensHandsAudioProcessor::createEditor()
{
    return new BruceSwediensHandsAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BruceSwediensHandsAudioProcessor();
}
