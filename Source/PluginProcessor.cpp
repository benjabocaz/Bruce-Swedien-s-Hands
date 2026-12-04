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
        "push", "Upward Push", true));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "faderTrim", "Manual Fader Trim", juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f));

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
    currentTrimDb = apvts.getRawParameterValue("faderTrim")->load();
    currentLinearGain = std::pow(10.0f, currentTrimDb * 0.05f);
    hangCounterMs = 0.0f;
    controlCounter = 0;

    dcPrevIn[0] = dcPrevIn[1] = 0.0f;
    dcPrevOut[0] = dcPrevOut[1] = 0.0f;

    hpFilter.reset();
    lpFilter.reset();
    lastScMode = -1;

    bool mixMode = apvts.getRawParameterValue("mixMode")->load() > 0.5f;
    bool isBypassed = apvts.getRawParameterValue("bypass")->load() > 0.5f;
    lastMixMode = mixMode;
    modeMixBlend = mixMode ? 1.0f : 0.0f;
    activeStageBlend = isBypassed ? 0.0f : 1.0f;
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

    const bool isBypassed    = apvts.getRawParameterValue("bypass")->load() > 0.5f;
    const bool isMixMode     = apvts.getRawParameterValue("mixMode")->load() > 0.5f;
    const bool isPushOn      = apvts.getRawParameterValue("push")->load() > 0.5f;
    const float targetDb     = apvts.getRawParameterValue("target")->load();
    const float rangeDb      = apvts.getRawParameterValue("range")->load();
    const float floorDb      = apvts.getRawParameterValue("floor")->load();
    const float sensitivity  = apvts.getRawParameterValue("sensitivity")->load() * 0.01f;
    const float faderTrimDb  = apvts.getRawParameterValue("faderTrim")->load();
    const int speedIdx       = (int)apvts.getRawParameterValue("speed")->load();
    const int scMode         = (int)apvts.getRawParameterValue("scMode")->load();

    if (isMixMode != lastMixMode)
    {
        lastMixMode = isMixMode;
        setLatencySamples(isMixMode ? lookaheadSamples : 0);
    }

    updateSidechainFilters(scMode);

    // Tablas con asimetría de mano humana (baja más rápido de lo que sube)
    static constexpr float rmsMsTable[5]   = { 15.0f,  30.0f,  60.0f,  120.0f, 250.0f };
    static constexpr float atkMsTable[5]   = {  9.0f,  22.0f,  42.0f,  100.0f, 200.0f };
    static constexpr float relMsTable[5]   = { 45.0f,  95.0f,  195.0f, 360.0f, 650.0f };
    static constexpr float slewDownDbSec[5]= { 48.0f,  32.0f,  20.0f,  11.0f,  5.0f   };
    static constexpr float slewUpDbSec[5]  = { 38.0f,  24.0f,  13.5f,  7.5f,   3.5f   };

    const int sp = juce::jlimit(0, 4, speedIdx);
    const float rmsAlpha         = 1.0f - std::exp(-1.0f / (float)(0.001 * rmsMsTable[sp] * currentSampleRate));
    const float dtControl        = (float)controlBlockSize / (float)currentSampleRate;
    const float atkCoeff         = 1.0f - std::exp(-dtControl / (0.001f * atkMsTable[sp]));
    const float baseRelMs        = relMsTable[sp];
    const float floorReturnCoeff = 1.0f - std::exp(-dtControl / 0.180f);
    const float trimSmoothCoeff  = 1.0f - std::exp(-dtControl / 0.025f);
    const float slowEnvCoeff     = 1.0f - std::exp(-dtControl / 0.650f);
    const float maxDownDeltaDb   = slewDownDbSec[sp] * dtControl;
    const float maxUpDeltaDb     = slewUpDbSec[sp]   * dtControl;

    const float targetBlend      = isMixMode ? 1.0f : 0.0f;
    const float targetActive     = isBypassed ? 0.0f : 1.0f;
    const float blendStep        = 1.0f / std::max(1.0f, (float)(0.008 * currentSampleRate));

    auto softLimitRange = [](float x, float limit) -> float
    {
        if (limit <= 0.001f) return 0.0f;
        const float kneeStart = limit * 0.72f;
        const float absX = std::abs(x);
        if (absX <= kneeStart) return x;
        const float head = limit - kneeStart;
        const float excess = absX - kneeStart;
        const float shaped = kneeStart + head * std::tanh(excess / head);
        return (x >= 0.0f) ? shaped : -shaped;
    };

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

        if (activeStageBlend < targetActive)
            activeStageBlend = std::min(targetActive, activeStageBlend + blendStep);
        else if (activeStageBlend > targetActive)
            activeStageBlend = std::max(targetActive, activeStageBlend - blendStep);

        // 1. Suma mono estéreo-enlazada para el detector
        float detIn = buffer.getSample(0, i);
        if (numChannels > 1)
            detIn = 0.5f * (detIn + buffer.getSample(1, i));

        // 2. Filtro Sidechain Focus
        float detFiltered = detIn;
        if (scMode != 0)
            detFiltered = lpFilter.process(hpFilter.process(detIn));

        // 3. Detector ciego a transientes ultracortos (protege consonantes/ataques) + Envolvente RMS
        float instSq = detFiltered * detFiltered;
        float cappedSq = std::min(instSq, std::max(rmsEnvSq * 6.0f, 1.0e-5f));
        rmsEnvSq += rmsAlpha * (cappedSq - rmsEnvSq);

        // 4. Cálculo del Rider + Upward Push + Soft-Knee a Control-Rate (cada 16 samples)
        if (controlCounter == 0)
        {
            float rmsDb = 10.0f * std::log10(std::max(rmsEnvSq, 1.0e-12f));
            float desiredGainDb = 0.0f;
            float activeCoeff = atkCoeff;

            // Balística dependiente del programa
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

                // Upward Compression under the hood (PUSH)
                if (isPushOn && errorDb > 0.0f)
                {
                    float aboveFloor = juce::jlimit(0.0f, 1.0f, (rmsDb - floorDb) / 6.0f);
                    errorDb *= (1.0f + 0.38f * aboveFloor);
                }

                // Soft-Knee en el tope de RANGE (respiración emocional)
                desiredGainDb = softLimitRange(errorDb, rangeDb);

                if (desiredGainDb < currentGainDb)
                {
                    activeCoeff = atkCoeff;
                }
                else
                {
                    activeCoeff = isPushOn
                        ? (1.0f - std::exp(-dtControl / (0.001f * (pdRelMs * 0.72f))))
                        : relCoeff;
                }
            }

            float nextGainDb = currentGainDb + activeCoeff * (desiredGainDb - currentGainDb);
            float rawDelta = nextGainDb - currentGainDb;
            float delta = juce::jlimit(-maxDownDeltaDb, maxUpDeltaDb, rawDelta);
            currentGainDb += delta;

            // Suavizado del Trim manual del fader
            const float targetTrim = isBypassed ? 0.0f : faderTrimDb;
            currentTrimDb += trimSmoothCoeff * (targetTrim - currentTrimDb);

            const float totalGainDb = currentGainDb + currentTrimDb;
            targetLinearGain = std::pow(10.0f, totalGainDb * 0.05f);
            gainStep = (targetLinearGain - currentLinearGain) / (float)controlBlockSize;
        }

        if (++controlCounter >= controlBlockSize)
            controlCounter = 0;

        currentLinearGain += gainStep;

        // 5. Lookahead + Ganancia + Console Silk + Tape Soft-Ceiling (-0.5 dBFS)
        int readPos = (writePos - lookaheadSamples + bufLen) % bufLen;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float inSample = buffer.getSample(ch, i);
            lookaheadBuffer.setSample(ch, writePos, inSample);

            float delayedSample = lookaheadBuffer.getSample(ch, readPos);
            float mixedSource = inSample + modeMixBlend * (delayedSample - inSample);
            float cleanOut = mixedSource * currentLinearGain;
            float processed = cleanOut;

            if (activeStageBlend > 0.0001f)
            {
                // Console Silk: micro-armónicos pares e impares casi invisibles
                const float x = processed;
                const float x2 = x * x;
                const float silkRaw = x + 0.0045f * x2 - 0.012f * (x2 * x);

                // DC Blocker ultra liviano (~5 Hz)
                const int dcIdx = (ch < 2) ? ch : 0;
                const float dcOut = silkRaw - dcPrevIn[dcIdx] + 0.9993f * dcPrevOut[dcIdx];
                dcPrevIn[dcIdx] = silkRaw;
                dcPrevOut[dcIdx] = dcOut;
                processed = dcOut;

                // Tape Soft-Ceiling (-0.5 dBFS ≈ 0.944) con curva racional sin trigonométricas
                constexpr float ceiling = 0.944f;
                constexpr float thresh  = 0.820f;
                const float absS = std::abs(processed);
                if (absS > thresh)
                {
                    constexpr float head = ceiling - thresh;
                    const float excess = absS - thresh;
                    const float shaped = thresh + head * (excess / (excess + head));
                    processed = (processed >= 0.0f) ? shaped : -shaped;
                }
            }

            float outSample = cleanOut + activeStageBlend * (processed - cleanOut);
            buffer.setSample(ch, i, outSample);

            float absOut = std::abs(outSample);
            if (absOut > peakOut)
                peakOut = absOut;
        }

        if (++writePos >= bufLen)
            writePos = 0;
    }

    uiGainDb.store(currentGainDb, std::memory_order_relaxed);
    uiFaderDb.store(juce::jlimit(-12.0f, 12.0f, currentGainDb + currentTrimDb), std::memory_order_relaxed);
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
