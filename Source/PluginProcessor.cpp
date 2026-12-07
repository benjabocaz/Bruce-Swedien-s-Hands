#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

const std::vector<FactoryPreset>& BruceSwediensHandsAudioProcessor::getFactoryPresets()
{
    static const std::vector<FactoryPreset> presets = {
        // name, targetDb, rangeDb, floorDb, sensitivity, speedIdx, scMode, pushMode, mixMode, faderTrimDb
        { "Lead Vocal - Console Ride",     -19.0f,  7.5f, -46.0f,  80.0f, 2, 1, 1, true,  0.0f },
        { "Lead Vocal - Extreme Take",     -24.0f, 15.0f, -50.0f,  92.0f, 1, 1, 2, true,  0.0f },
        { "Vocal - Live Tracking (0ms)",   -18.0f,  6.0f, -44.0f,  70.0f, 2, 1, 1, false, 0.0f },
        { "Drum Bus - Glue & Cymbals",     -17.0f,  4.5f, -42.0f,  65.0f, 3, 0, 1, true,  0.0f },
        { "Bass Guitar - Steady Groove",   -18.0f,  7.0f, -45.0f,  82.0f, 2, 2, 1, true,  0.0f },
        { "Bass Synth - Sub & Punch",      -16.5f,  8.5f, -44.0f,  88.0f, 1, 2, 2, true,  0.0f },
        { "Electric Guitar - Rhythm/Lead", -18.5f,  7.0f, -45.0f,  78.0f, 2, 0, 1, true,  0.0f },
        { "Acoustic Guitar - Dynamic",     -21.0f, 10.0f, -48.0f,  85.0f, 3, 0, 1, true,  0.0f },
        { "Open Synth / Pad - Swell",      -19.5f,  8.0f, -46.0f,  75.0f, 4, 0, 0, true,  0.0f },
        { "Staccato Synth / Arp - Snap",   -17.5f,  6.5f, -43.0f,  85.0f, 0, 0, 1, true,  0.0f },
        { "High-Headroom Raw Take",        -30.0f, 14.0f, -54.0f,  90.0f, 2, 1, 2, true,  0.0f },
        { "Subtle Bus Polish",             -16.0f,  3.0f, -45.0f,  50.0f, 4, 0, 0, true,  0.0f }
    };
    return presets;
}

BruceSwediensHandsAudioProcessor::BruceSwediensHandsAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    pTarget      = apvts.getRawParameterValue("target");
    pRange       = apvts.getRawParameterValue("range");
    pFloor       = apvts.getRawParameterValue("floor");
    pSensitivity = apvts.getRawParameterValue("sensitivity");
    pSpeed       = apvts.getRawParameterValue("speed");
    pBypass      = apvts.getRawParameterValue("bypass");
    pMixMode     = apvts.getRawParameterValue("mixMode");
    pScMode      = apvts.getRawParameterValue("scMode");
    pPush        = apvts.getRawParameterValue("push");
    pFaderTrim   = apvts.getRawParameterValue("faderTrim");
}

int BruceSwediensHandsAudioProcessor::getNumPrograms()
{
    return (int)getFactoryPresets().size();
}

int BruceSwediensHandsAudioProcessor::getCurrentProgram()
{
    return currentPresetIndex.load(std::memory_order_relaxed);
}

void BruceSwediensHandsAudioProcessor::setCurrentProgram(int index)
{
    const auto& presets = getFactoryPresets();
    if (index >= 0 && index < (int)presets.size())
        loadFactoryPreset(index);
}

const juce::String BruceSwediensHandsAudioProcessor::getProgramName(int index)
{
    const auto& presets = getFactoryPresets();
    if (index >= 0 && index < (int)presets.size())
        return presets[(size_t)index].name;
    return {};
}

void BruceSwediensHandsAudioProcessor::changeProgramName(int, const juce::String&)
{
}

void BruceSwediensHandsAudioProcessor::loadFactoryPreset(int index)
{
    const auto& presets = getFactoryPresets();
    if (index < 0 || index >= (int)presets.size())
        return;

    currentPresetIndex.store(index, std::memory_order_relaxed);
    const auto& pr = presets[(size_t)index];

    auto setFloatParam = [&](const char* paramId, float value)
    {
        if (auto* p = apvts.getParameter(paramId))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(value));
            p->endChangeGesture();
        }
    };

    auto setBoolParam = [&](const char* paramId, bool value)
    {
        if (auto* p = apvts.getParameter(paramId))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(value ? 1.0f : 0.0f);
            p->endChangeGesture();
        }
    };

    setFloatParam("target", pr.targetDb);
    setFloatParam("range", pr.rangeDb);
    setFloatParam("floor", pr.floorDb);
    setFloatParam("sensitivity", pr.sensitivity);
    setFloatParam("speed", (float)pr.speedIdx);
    setFloatParam("scMode", (float)pr.scMode);
    setFloatParam("push", (float)pr.pushMode);
    setBoolParam("mixMode", pr.mixMode);
    setFloatParam("faderTrim", pr.faderTrimDb);
}

juce::AudioProcessorValueTreeState::ParameterLayout BruceSwediensHandsAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "target", "Target", juce::NormalisableRange<float>(-42.0f, -6.0f, 0.1f), -19.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "range", "Range", juce::NormalisableRange<float>(0.0f, 18.0f, 0.1f), 7.5f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "floor", "Floor", juce::NormalisableRange<float>(-60.0f, -18.0f, 0.5f), -46.0f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "sensitivity", "Sensitivity", juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f), 80.0f));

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

    // 0 = OFF (clásico), 1 = PUSH (upward musical), 2 = LOCK (dinámicas extremas 1:1 + Auto-Headroom)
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
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    lookaheadSamples = (int)std::round(0.015 * currentSampleRate); // 15 ms Lookahead

    lookaheadBuffer.setSize(2, lookaheadSamples + 64, false, false, true);
    lookaheadBuffer.clear();
    writePos = 0;
    silenceSamplesCounter = lookaheadSamples + 64;

    rmsEnvSq = 0.0f;
    bodyEnvSq = 0.0f;
    sibEnvSq = 0.0f;
    prevRmsDb = -90.0f;
    decayStreakMs = 0.0f;
    fastPeakEnv = 0.0f;
    slowGainEnvDb = 0.0f;
    currentGainDb = 0.0f;
    currentTrimDb = pFaderTrim->load(std::memory_order_relaxed);
    currentLinearGain = std::pow(10.0f, currentTrimDb * 0.05f);
    currentGainStep = 0.0f;
    hangCounterMs = 0.0f;
    controlCounter = 0;

    dcPrevIn[0] = dcPrevIn[1] = 0.0f;
    dcPrevOut[0] = dcPrevOut[1] = 0.0f;

    // Coeficientes calibrados por sampleRate (consistencia exacta en 44.1 / 48 / 96 / 192 kHz)
    cachedDtControl        = (float)controlBlockSize / (float)currentSampleRate;
    cachedPeakRelCoeff     = std::exp(-1.0f / (float)(0.040 * currentSampleRate));
    cachedTrimSmoothCoeff  = 1.0f - std::exp(-cachedDtControl / 0.020f);
    cachedSlowEnvCoeff     = 1.0f - std::exp(-cachedDtControl / 0.650f);
    cachedPhraseDriftCoeff = 1.0f - std::exp(-cachedDtControl / 1.850f); // Memoria de frase suave en pausas cortas
    cachedSibAlpha         = 1.0f - std::exp(-1.0f / (float)(0.012 * currentSampleRate));
    cachedDcCoeff          = std::exp(-juce::MathConstants<float>::twoPi * 5.3f / (float)currentSampleRate);
    cachedBlendStep        = 1.0f / std::max(1.0f, (float)(0.008 * currentSampleRate));

    lastSpeedIdx = -1;
    lastPushMode = -1;

    hpFilter.reset();
    lpFilter.reset();
    kWeightShelf.reset();
    kWeightShelf.setHighShelf(currentSampleRate, 2200.0, 3.5, 0.7071); // Curva perceptual tipo LUFS
    bodyLpFilter.reset();
    bodyLpFilter.setLowPass(currentSampleRate, 1500.0, 0.7071);        // Cuerpo vocal (250 Hz - 1.5 kHz)
    sibHpFilter.reset();
    sibHpFilter.setHighPass(currentSampleRate, 4500.0, 0.7071);        // Sibilancias y respiraciones (> 4.5 kHz)
    lastScMode = -1;

    const bool mixMode = pMixMode->load(std::memory_order_relaxed) > 0.5f;
    const bool isBypassed = pBypass->load(std::memory_order_relaxed) > 0.5f;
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
    bodyLpFilter.reset();
    sibHpFilter.reset();
    bodyEnvSq = 0.0f;
    sibEnvSq = 0.0f;

    if (scMode == 1) // VOCAL: 250 Hz - 3.8 kHz
    {
        hpFilter.setHighPass(currentSampleRate, 250.0);
        lpFilter.setLowPass(currentSampleRate, 3800.0);
    }
    else if (scMode == 2) // BASS: 40 Hz - 400 Hz
    {
        hpFilter.setHighPass(currentSampleRate, 40.0);
        lpFilter.setLowPass(currentSampleRate, 400.0);
    }
}

void BruceSwediensHandsAudioProcessor::updateBallisticsCache(int speedIdx, int pushMode)
{
    if (speedIdx == lastSpeedIdx && pushMode == lastPushMode)
        return;

    lastSpeedIdx = speedIdx;
    lastPushMode = pushMode;

    static constexpr float rmsMsTable[5]    = { 14.0f,  28.0f,  58.0f,  115.0f, 240.0f };
    static constexpr float atkMsTable[5]    = {  8.0f,  20.0f,  40.0f,   95.0f, 190.0f };
    static constexpr float relMsTable[5]    = { 42.0f,  90.0f, 185.0f,  350.0f, 620.0f };
    static constexpr float slewDownDbSec[5] = { 56.0f,  35.0f,  22.0f,   12.0f,   5.5f };
    static constexpr float slewUpDbSec[5]   = { 46.0f,  28.0f,  15.0f,    8.5f,   4.0f };

    const bool isPushOn = (pushMode == 1);
    const bool isLockOn = (pushMode == 2);

    cachedRmsAlpha         = 1.0f - std::exp(-1.0f / (float)(0.001 * rmsMsTable[speedIdx] * currentSampleRate));
    const float atkMs      = isLockOn ? (atkMsTable[speedIdx] * 0.68f) : atkMsTable[speedIdx];
    cachedAtkCoeff         = 1.0f - std::exp(-cachedDtControl / (0.001f * atkMs));
    cachedBaseRelMs        = relMsTable[speedIdx];
    cachedFloorReturnCoeff = 1.0f - std::exp(-cachedDtControl / (isLockOn ? 0.110f : 0.180f));
    cachedMaxDownDeltaDb   = slewDownDbSec[speedIdx] * (isLockOn ? 1.45f : 1.0f) * cachedDtControl;
    cachedMaxUpDeltaDb     = slewUpDbSec[speedIdx]   * (isLockOn ? 1.70f : (isPushOn ? 1.25f : 1.0f)) * cachedDtControl;
}

void BruceSwediensHandsAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numChannels = std::min(2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const bool isBypassed   = pBypass->load(std::memory_order_relaxed) > 0.5f;
    const bool isMixMode    = pMixMode->load(std::memory_order_relaxed) > 0.5f;
    const int pushMode      = juce::jlimit(0, 2, (int)std::round(pPush->load(std::memory_order_relaxed)));
    const bool isPushOn     = (pushMode == 1);
    const bool isLockOn     = (pushMode == 2);

    const float targetDb    = pTarget->load(std::memory_order_relaxed);
    const float rangeDb     = pRange->load(std::memory_order_relaxed);
    const float floorDb     = pFloor->load(std::memory_order_relaxed);
    const float sensitivity = pSensitivity->load(std::memory_order_relaxed) * 0.01f;
    const float faderTrimDb = pFaderTrim->load(std::memory_order_relaxed);
    const int speedIdx      = juce::jlimit(0, 4, (int)std::round(pSpeed->load(std::memory_order_relaxed)));
    const int scMode        = juce::jlimit(0, 2, (int)std::round(pScMode->load(std::memory_order_relaxed)));

    if (isMixMode != lastMixMode)
    {
        lastMixMode = isMixMode;
        setLatencySamples(isMixMode ? lookaheadSamples : 0);
    }

    updateSidechainFilters(scMode);
    updateBallisticsCache(speedIdx, pushMode);

    // Modo Sleep seguro con Lookahead: espera a vaciar la cola de 15 ms antes de dormir
    float blockPeakIn = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        blockPeakIn = std::max(blockPeakIn, buffer.getMagnitude(ch, 0, numSamples));

    const int flushLimit = lookaheadSamples + 64;
    if (blockPeakIn < 1.0e-5f)
        silenceSamplesCounter = std::min(silenceSamplesCounter + numSamples, flushLimit + numSamples);
    else
        silenceSamplesCounter = 0;

    if (silenceSamplesCounter > flushLimit
        && rmsEnvSq < 1.0e-10f
        && std::abs(currentGainDb) < 0.02f
        && std::abs(currentTrimDb) < 0.02f
        && std::abs(faderTrimDb) < 0.02f)
    {
        currentGainStep = 0.0f;
        decayStreakMs = 0.0f;
        bodyEnvSq = 0.0f;
        sibEnvSq = 0.0f;
        uiGainDb.store(0.0f, std::memory_order_relaxed);
        uiOutputDb.store(-60.0f, std::memory_order_relaxed);
        return;
    }

    const float scCompDb         = (scMode == 1) ? 2.5f : ((scMode == 2) ? 2.0f : 0.0f);
    const float rmsAlpha         = cachedRmsAlpha;
    const float sibAlpha         = cachedSibAlpha;
    const float peakRelCoeff     = cachedPeakRelCoeff;
    const float dtControl        = cachedDtControl;
    const float dtControlMs      = dtControl * 1000.0f;
    const float invDtControl     = 1.0f / std::max(dtControl, 1.0e-6f);
    const float atkCoeff         = cachedAtkCoeff;
    const float baseRelMs        = cachedBaseRelMs;
    const float floorReturnCoeff = cachedFloorReturnCoeff;
    const float phraseDriftCoeff = cachedPhraseDriftCoeff;
    const float trimSmoothCoeff  = cachedTrimSmoothCoeff;
    const float slowEnvCoeff     = cachedSlowEnvCoeff;
    const float maxDownDeltaDb   = cachedMaxDownDeltaDb;
    const float maxUpDeltaDb     = cachedMaxUpDeltaDb;
    const float blendStep        = cachedBlendStep;
    const float dcCoeff          = cachedDcCoeff;

    const float targetBlend      = isMixMode ? 1.0f : 0.0f;
    const float targetActive     = isBypassed ? 0.0f : 1.0f;

    const float kneeRatio        = isLockOn ? 0.94f : (isPushOn ? 0.78f : 0.72f);
    const float deadZoneDb       = isLockOn ? 0.15f : 0.35f;
    const bool isStereo          = (numChannels > 1);
    const bool isVocalSc         = (scMode == 1);

    auto softLimitRange = [kneeRatio](float x, float limit) noexcept -> float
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

    // Punteros crudos fuera del bucle por muestra (máxima eficiencia de CPU)
    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = isStereo ? buffer.getWritePointer(1) : nullptr;
    float* la0 = lookaheadBuffer.getWritePointer(0);
    float* la1 = lookaheadBuffer.getWritePointer(1);

    const int bufLen = lookaheadBuffer.getNumSamples();
    float peakOut = 0.0f;

    constexpr float ceiling = 0.944f;
    constexpr float thresh  = 0.820f;
    constexpr float head    = ceiling - thresh;
    constexpr float invControlBlock = 1.0f / (float)controlBlockSize;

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

        const float inL = ch0[i];
        const float inR = isStereo ? ch1[i] : inL;

        // 1. Detector de energía estéreo real (0.5*(L^2+R^2) sin cancelaciones de fase en buses anchos)
        //    + Sidechain Focus + Ponderación Perceptual tipo LUFS + Sibilance/Breath Guard en VOCAL
        float absRaw = std::abs(inL);
        float instSq = 0.0f;

        if (!isStereo)
        {
            float dL = inL;
            if (scMode != 0)
            {
                const float hpL = hpFilter.process(0, dL);
                if (isVocalSc)
                {
                    const float bodyL = bodyLpFilter.process(0, hpL);
                    const float sibL  = sibHpFilter.process(0, inL);
                    bodyEnvSq += sibAlpha * (bodyL * bodyL - bodyEnvSq);
                    sibEnvSq  += sibAlpha * (sibL  * sibL  - sibEnvSq);
                }
                dL = lpFilter.process(0, hpL);
            }
            if (scMode != 2)
                dL = kWeightShelf.process(0, dL);

            instSq = dL * dL;
        }
        else
        {
            absRaw = std::max(absRaw, std::abs(inR));

            float dL = inL;
            float dR = inR;
            if (scMode != 0)
            {
                const float hpL = hpFilter.process(0, dL);
                const float hpR = hpFilter.process(1, dR);
                if (isVocalSc)
                {
                    const float bodyL = bodyLpFilter.process(0, hpL);
                    const float bodyR = bodyLpFilter.process(1, hpR);
                    const float sibL  = sibHpFilter.process(0, inL);
                    const float sibR  = sibHpFilter.process(1, inR);
                    const float bodySq = 0.5f * (bodyL * bodyL + bodyR * bodyR);
                    const float sibSq  = 0.5f * (sibL  * sibL  + sibR  * sibR);
                    bodyEnvSq += sibAlpha * (bodySq - bodyEnvSq);
                    sibEnvSq  += sibAlpha * (sibSq  - sibEnvSq);
                }
                dL = lpFilter.process(0, hpL);
                dR = lpFilter.process(1, hpR);
            }
            if (scMode != 2)
            {
                dL = kWeightShelf.process(0, dL);
                dR = kWeightShelf.process(1, dR);
            }

            instSq = 0.5f * (dL * dL + dR * dR);
        }

        // 2. Detector RMS + Pico rápido
        const float peakCapMult = isLockOn ? 24.0f : 8.0f;
        const float cappedSq = std::min(instSq, std::max(rmsEnvSq * peakCapMult, 1.0e-5f));
        rmsEnvSq += rmsAlpha * (cappedSq - rmsEnvSq);

        if (absRaw > fastPeakEnv)
            fastPeakEnv = absRaw;
        else
            fastPeakEnv *= peakRelCoeff;

        // 3. Cálculo del Rider a Control-Rate (cada 32 samples)
        if (controlCounter == 0)
        {
            const float rmsDb  = 10.0f * std::log10(std::max(rmsEnvSq, 1.0e-12f)) + scCompDb;
            const float peakDb = 20.0f * std::log10(std::max(fastPeakEnv, 1.0e-6f));

            // Decay Freeze invariante al sampleRate (en dB/s y ms)
            const float slopeDbPerSec = (rmsDb - prevRmsDb) * invDtControl;
            prevRmsDb = rmsDb;
            if (slopeDbPerSec < -120.0f)
                decayStreakMs = std::min(decayStreakMs + dtControlMs, 150.0f);
            else if (slopeDbPerSec > 60.0f)
                decayStreakMs = 0.0f;
            else
                decayStreakMs = std::max(0.0f, decayStreakMs - 2.0f * dtControlMs);

            float effectiveDb = rmsDb;
            if (isLockOn && (peakDb - 6.0f) > rmsDb)
                effectiveDb = 0.68f * rmsDb + 0.32f * (peakDb - 6.0f);

            float desiredGainDb = 0.0f;
            float activeCoeff = atkCoeff;

            slowGainEnvDb += slowEnvCoeff * (std::abs(currentGainDb) - slowGainEnvDb);
            const float pdFactor = isLockOn ? 0.25f : 0.60f;
            const float pdRelMs = baseRelMs * (1.0f + juce::jlimit(0.0f, 1.0f, slowGainEnvDb / 10.0f) * pdFactor);

            // En modo VOCAL, congela el fader en sibilancias duras ("S/T/F") y respiraciones
            const bool isSibilantOrBreath = isVocalSc
                                         && (sibEnvSq > 1.0e-8f)
                                         && (sibEnvSq > bodyEnvSq * 0.65f);

            if (isBypassed)
            {
                desiredGainDb = 0.0f;
                activeCoeff = floorReturnCoeff;
            }
            else if (rmsDb < floorDb)
            {
                // Memoria de frase en 3 etapas:
                // 1) Pausa muy corta (respiraciones): mantiene el nivel actual intacto
                // 2) Pausa entre frases: deriva muy suave (~1.85 s) recordando la frase anterior
                // 3) Silencio largo: regresa limpiamente a 0 dB
                hangCounterMs += dtControlMs;
                const float holdLimitMs = isLockOn ? 180.0f : 350.0f;
                const float memLimitMs  = isLockOn ? 750.0f : 1350.0f;

                if (hangCounterMs <= holdLimitMs)
                {
                    desiredGainDb = currentGainDb;
                }
                else if (hangCounterMs <= memLimitMs)
                {
                    desiredGainDb = 0.0f;
                    activeCoeff = phraseDriftCoeff;
                }
                else
                {
                    desiredGainDb = 0.0f;
                    activeCoeff = floorReturnCoeff;
                }
            }
            else if (isSibilantOrBreath)
            {
                hangCounterMs = 0.0f;
                desiredGainDb = currentGainDb;
            }
            else
            {
                hangCounterMs = 0.0f;
                float diffDb = targetDb - effectiveDb;

                if (std::abs(diffDb) < deadZoneDb)
                    diffDb = 0.0f;

                float errorDb = diffDb * sensitivity;

                if (errorDb > 0.0f && (isPushOn || isLockOn))
                {
                    const float aboveFloor = juce::jlimit(0.0f, 1.0f, (rmsDb - floorDb) / 5.0f);
                    errorDb *= (0.35f + 0.65f * aboveFloor);
                }

                desiredGainDb = softLimitRange(errorDb, rangeDb);

                if (isLockOn && desiredGainDb > 0.0f)
                {
                    const float maxSafeGainDb = -3.0f - peakDb - currentTrimDb;
                    desiredGainDb = std::min(desiredGainDb, std::max(0.0f, maxSafeGainDb));
                }

                const float freezeStreakMsThresh = isLockOn ? 10.0f : 16.0f;
                if (pushMode > 0 && desiredGainDb > currentGainDb && decayStreakMs >= freezeStreakMsThresh)
                    desiredGainDb = currentGainDb;

                if (desiredGainDb < currentGainDb)
                {
                    activeCoeff = atkCoeff;
                }
                else
                {
                    const float upScale = isLockOn ? 0.45f : (isPushOn ? 0.70f : 1.0f);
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
            const float targetLinearGain = std::pow(10.0f, totalGainDb * 0.05f);
            currentGainStep = (targetLinearGain - currentLinearGain) * invControlBlock;
        }

        if (++controlCounter >= controlBlockSize)
            controlCounter = 0;

        currentLinearGain += currentGainStep;

        // 4. Lookahead sin módulo + Ganancia + Console Silk + Tape Soft-Ceiling (-0.5 dBFS)
        int readPos = writePos - lookaheadSamples;
        if (readPos < 0)
            readPos += bufLen;

        auto processChannelSample = [&](float inSample, float* laBuf, int chIdx) noexcept -> float
        {
            laBuf[writePos] = inSample;
            const float delayedSample = laBuf[readPos];
            const float mixedSource = inSample + modeMixBlend * (delayedSample - inSample);
            const float cleanOut = mixedSource * currentLinearGain;
            float processed = cleanOut;

            if (activeStageBlend > 0.0001f)
            {
                const float x = processed;
                const float x2 = x * x;
                const float silkRaw = x + 0.0045f * x2 - 0.012f * (x2 * x);

                const float dcOut = silkRaw - dcPrevIn[chIdx] + dcCoeff * dcPrevOut[chIdx];
                dcPrevIn[chIdx] = silkRaw;
                dcPrevOut[chIdx] = dcOut;
                processed = dcOut;

                const float absS = std::abs(processed);
                if (absS > thresh)
                {
                    const float excess = absS - thresh;
                    const float shaped = thresh + head * (excess / (excess + head));
                    processed = (processed >= 0.0f) ? shaped : -shaped;
                }
            }

            const float outSample = cleanOut + activeStageBlend * (processed - cleanOut);
            const float absOut = std::abs(outSample);
            if (absOut > peakOut)
                peakOut = absOut;
            return outSample;
        };

        ch0[i] = processChannelSample(inL, la0, 0);
        if (isStereo)
            ch1[i] = processChannelSample(inR, la1, 1);

        if (++writePos >= bufLen)
            writePos = 0;
    }

    uiGainDb.store(currentGainDb, std::memory_order_relaxed);
    uiOutputDb.store(20.0f * std::log10(std::max(peakOut, 1.0e-5f)), std::memory_order_relaxed);
}

void BruceSwediensHandsAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("currentPreset", currentPresetIndex.load(std::memory_order_relaxed), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void BruceSwediensHandsAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (xml->hasTagName(apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml(*xml);
            const int idx = juce::jlimit(0, getNumPrograms() - 1, (int)tree.getProperty("currentPreset", 0));
            currentPresetIndex.store(idx, std::memory_order_relaxed);
            apvts.replaceState(tree);
        }
    }
}

juce::AudioProcessorEditor* BruceSwediensHandsAudioProcessor::createEditor()
{
    return new BruceSwediensHandsAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BruceSwediensHandsAudioProcessor();
}
