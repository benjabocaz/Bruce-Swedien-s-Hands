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
        "range", "Range", juce::NormalisableRange<float>(0.0f, 18.0f, 0.1f), 6.0f));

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

    // 0 = OFF (clásico), 1 = PUSH (upward musical), 2 = LOCK (dinámicas extremas + Decay Freeze)
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "push", "Ride Mode",
        juce::StringArray { "Off", "Push", "Lock" }, 1));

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
    slowRmsEnvSq = 0.0f;
    fastPeakEnv = 0.0f;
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

    const bool isBypassed   = apvts.getRawParameterValue("bypass")->load() > 0.5f;
    const bool isMixMode    = apvts.getRawParameterValue("mixMode")->load() > 0.5f;
    const int pushMode      = juce::jlimit(0, 2, (int)std::round(apvts.getRawParameterValue("push")->load()));
    const bool isPushOn     = (pushMode == 1);
    const bool isLockOn     = (pushMode == 2);

    const float targetDb    = apvts.getRawParameterValue("target")->load();
    const float rangeDb     = apvts.getRawParameterValue("range")->load();
    const float floorDb     = apvts.getRawParameterValue("floor")->load();
    const float sensitivity = apvts.getRawParameterValue("sensitivity")->load() * 0.01f;
    const float faderTrimDb = apvts.getRawParameterValue("faderTrim")->load();
    const int speedIdx      = juce::jlimit(0, 4, (int)std::round(apvts.getRawParameterValue("speed")->load()));
    const int scMode        = juce::jlimit(0, 2, (int)std::round(apvts.getRawParameterValue("scMode")->load()));

    if (isMixMode != lastMixMode)
    {
        lastMixMode = isMixMode;
        setLatencySamples(isMixMode ? lookaheadSamples : 0);
    }

    updateSidechainFilters(scMode);

    // Compensación interna del filtro Sidechain para que TARGET coincida con el medidor de Logic
    const float scCompDb = (scMode == 1) ? 3.5f : ((scMode == 2) ? 2.5f : 0.0f);

    // Tablas con asimetría de mano humana
    static constexpr float rmsMsTable[5]    = { 14.0f,  28.0f,  58.0f,  115.0f, 240.0f };
    static constexpr float atkMsTable[5]    = {  8.0f,  20.0f,  40.0f,   95.0f, 190.0f };
    static constexpr float relMsTable[5]    = { 42.0f,  90.0f, 185.0f,  350.0f, 620.0f };
    static constexpr float slewDownDbSec[5] = { 54.0f,  34.0f,  21.0f,   11.5f,   5.5f };
    static constexpr float slewUpDbSec[5]   = { 44.0f,  26.0f,  14.5f,    8.0f,   3.8f };

    const float rmsAlpha         = 1.0f - std::exp(-1.0f / (float)(0.001 * rmsMsTable[speedIdx] * currentSampleRate));
    const float slowRmsAlpha     = 1.0f - std::exp(-1.0f / (float)(0.001 * (rmsMsTable[speedIdx] * 3.0f + 45.0f) * currentSampleRate));
    const float peakRelCoeff     = std::exp(-1.0f / (float)(0.035 * currentSampleRate));

    const float dtControl        = (float)controlBlockSize / (float)currentSampleRate;
    const float atkMs            = isLockOn ? (atkMsTable[speedIdx] * 0.72f) : atkMsTable[speedIdx];
    const float atkCoeff         = 1.0f - std::exp(-dtControl / (0.001f * atkMs));
    const float baseRelMs        = relMsTable[speedIdx];
    const float floorReturnCoeff = 1.0f - std::exp(-dtControl / (isLockOn ? 0.120f : 0.180f));
    const float trimSmoothCoeff  = 1.0f - std::exp(-dtControl / 0.020f);
    const float slowEnvCoeff     = 1.0f - std::exp(-dtControl / 0.650f);

    const float maxDownDeltaDb   = slewDownDbSec[speedIdx] * (isLockOn ? 1.40f : 1.0f) * dtControl;
    const float maxUpDeltaDb     = slewUpDbSec[speedIdx]   * (isLockOn ? 1.75f : 1.0f) * dtControl;

    const float targetBlend      = isMixMode ? 1.0f : 0.0f;
    const float targetActive     = isBypassed ? 0.0f : 1.0f;
    const float blendStep        = 1.0f / std::max(1.0f, (float)(0.008 * currentSampleRate));

    const float kneeRatio        = isLockOn ? 0.94f : 0.72f;
    const float deadZoneDb       = isLockOn ? 0.15f : 0.35f;

    auto softLimitRange = [kneeRatio](float x, float limit) -> float
    {
        if (limit <= 0.001f) return 0.0f;
        const float kneeStart = limit * kneeRatio;
        const float absX = std::abs(x);
        if (absX <= kneeStart) return x;
        const float head = std::max(0.05f, limit - kneeStart);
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

        // 3. Detector RMS (rápido + lento para Decay Freeze) + Pico rápido (híbrido en LOCK)
        const float absDet = std::abs(detFiltered);
        const float instSq = detFiltered * detFiltered;

        // En LOCK dejamos pasar picos con mayor honestidad para atrapar gritos fuertes
        const float peakCapMult = isLockOn ? 24.0f : 6.0f;
        const float cappedSq = std::min(instSq, std::max(rmsEnvSq * peakCapMult, 1.0e-5f));
        rmsEnvSq += rmsAlpha * (cappedSq - rmsEnvSq);
        slowRmsEnvSq += slowRmsAlpha * (cappedSq - slowRmsEnvSq);

        if (absDet > fastPeakEnv)
            fastPeakEnv = absDet;
        else
            fastPeakEnv *= peakRelCoeff;

        // 4. Cálculo del Rider + Upward + Decay Freeze a Control-Rate (cada 16 samples)
        if (controlCounter == 0)
        {
            const float rmsDb     = 10.0f * std::log10(std::max(rmsEnvSq, 1.0e-12f)) + scCompDb;
            const float slowRmsDb = 10.0f * std::log10(std::max(slowRmsEnvSq, 1.0e-12f)) + scCompDb;
            const float peakDb    = 20.0f * std::log10(std::max(fastPeakEnv, 1.0e-6f)) + scCompDb;

            // Detector híbrido en LOCK: mezcla cuerpo RMS con picos repentinos
            float effectiveDb = rmsDb;
            if (isLockOn && (peakDb - 6.0f) > rmsDb)
                effectiveDb = 0.68f * rmsDb + 0.32f * (peakDb - 6.0f);

            float desiredGainDb = 0.0f;
            float activeCoeff = atkCoeff;

            // Balística dependiente del programa
            slowGainEnvDb += slowEnvCoeff * (std::abs(currentGainDb) - slowGainEnvDb);
            const float pdFactor = isLockOn ? 0.30f : 0.65f;
            const float pdRelMs = baseRelMs * (1.0f + juce::jlimit(0.0f, 1.0f, slowGainEnvDb / 10.0f) * pdFactor);
            const float relCoeff = 1.0f - std::exp(-dtControl / (0.001f * pdRelMs));

            if (isBypassed)
            {
                desiredGainDb = 0.0f;
                activeCoeff = floorReturnCoeff;
            }
            else if (rmsDb < floorDb)
            {
                hangCounterMs += dtControl * 1000.0f;
                // En LOCK, si el fader estaba subiendo (+dB), espera menos antes de soltar a 0 dB
                const float hangLimitMs = (isLockOn && currentGainDb > 0.5f) ? 65.0f : 150.0f;
                if (hangCounterMs <= hangLimitMs)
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
                float diffDb = targetDb - effectiveDb;

                if (std::abs(diffDb) < deadZoneDb)
                    diffDb = 0.0f;

                float errorDb = diffDb * sensitivity;

                // Upward Compression en PUSH y LOCK con rampa de confianza sobre el FLOOR
                if (errorDb > 0.0f && (isPushOn || isLockOn))
                {
                    const float aboveFloor = juce::jlimit(0.0f, 1.0f, (rmsDb - floorDb) / 5.5f);
                    const float boostAmt = isLockOn ? 0.55f : 0.35f;
                    errorDb *= (1.0f + boostAmt * aboveFloor);
                }

                desiredGainDb = softLimitRange(errorDb, rangeDb);

                // Decay Freeze: si la señal está cayendo (cola de reverb o platillos), congela la subida
                if (pushMode > 0 && desiredGainDb > currentGainDb)
                {
                    const float decayThreshDb = isLockOn ? 2.0f : 3.5f;
                    if (rmsDb < slowRmsDb - decayThreshDb)
                        desiredGainDb = currentGainDb;
                }

                if (desiredGainDb < currentGainDb)
                {
                    activeCoeff = atkCoeff;
                }
                else
                {
                    const float upScale = isLockOn ? 0.50f : (isPushOn ? 0.72f : 1.0f);
                    activeCoeff = 1.0f - std::exp(-dtControl / (0.001f * (pdRelMs * upScale)));
                }
            }

            const float nextGainDb = currentGainDb + activeCoeff * (desiredGainDb - currentGainDb);
            const float rawDelta = nextGainDb - currentGainDb;
            const float delta = juce::jlimit(-maxDownDeltaDb, maxUpDeltaDb, rawDelta);
            currentGainDb += delta;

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
                const float x = processed;
                const float x2 = x * x;
                const float silkRaw = x + 0.0045f * x2 - 0.012f * (x2 * x);

                const int dcIdx = (ch < 2) ? ch : 0;
                const float dcOut = silkRaw - dcPrevIn[dcIdx] + 0.9993f * dcPrevOut[dcIdx];
                dcPrevIn[dcIdx] = silkRaw;
                dcPrevOut[dcIdx] = dcOut;
                processed = dcOut;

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
