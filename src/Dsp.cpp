#include "Dsp.h"

#include <algorithm>
#include <cmath>

namespace shooter
{
namespace
{
constexpr float pi = 3.14159265358979323846f;

const std::array<EffectDescriptor, 6>& descriptors()
{
    static const std::array<EffectDescriptor, 6> table = []
    {
        std::array<EffectDescriptor, 6> d {};

        d[0].type = EffectType::transientShaper;
        d[0].id = "transient";
        d[0].name = "Transient Shaper";
        d[0].numParams = 3;
        d[0].params[0] = { "attack", "ATTACK", -100.0f, 100.0f, 40.0f, 1.0f, "%" };
        d[0].params[1] = { "sustain", "SUSTAIN", -100.0f, 100.0f, 0.0f, 1.0f, "%" };
        d[0].params[2] = { "sense", "SENSITIVITY", 0.0f, 100.0f, 50.0f, 1.0f, "%" };

        d[1].type = EffectType::disperser;
        d[1].id = "disperser";
        d[1].name = "Disperser";
        d[1].numParams = 3;
        d[1].params[0] = { "amount", "AMOUNT", 0.0f, 100.0f, 35.0f, 1.0f, "%" };
        d[1].params[1] = { "freq", "FREQUENCY", 200.0f, 8000.0f, 1200.0f, 0.4f, "Hz" };
        d[1].params[2] = { "mix", "MIX", 0.0f, 100.0f, 100.0f, 1.0f, "%" };

        d[2].type = EffectType::eq3;
        d[2].id = "eq3";
        d[2].name = "3-Band EQ";
        d[2].numParams = 6;
        d[2].params[0] = { "lowGain", "LOW GAIN", -18.0f, 18.0f, 0.0f, 1.0f, "dB" };
        d[2].params[1] = { "lowFreq", "LOW FREQ", 40.0f, 400.0f, 120.0f, 0.4f, "Hz" };
        d[2].params[2] = { "midGain", "MID GAIN", -18.0f, 18.0f, 0.0f, 1.0f, "dB" };
        d[2].params[3] = { "midFreq", "MID FREQ", 200.0f, 6000.0f, 900.0f, 0.35f, "Hz" };
        d[2].params[4] = { "highGain", "HIGH GAIN", -18.0f, 18.0f, 0.0f, 1.0f, "dB" };
        d[2].params[5] = { "highFreq", "HIGH FREQ", 1500.0f, 16000.0f, 6000.0f, 0.4f, "Hz" };

        d[3].type = EffectType::comp3;
        d[3].id = "comp3";
        d[3].name = "3-Band Comp";
        d[3].numParams = 3;
        d[3].params[0] = { "depth", "DEPTH", 0.0f, 100.0f, 45.0f, 1.0f, "%" };
        d[3].params[1] = { "mix", "MIX", 0.0f, 100.0f, 100.0f, 1.0f, "%" };
        d[3].params[2] = { "speed", "SPEED", 0.0f, 100.0f, 50.0f, 1.0f, "%" };

        d[4].type = EffectType::saturation;
        d[4].id = "saturation";
        d[4].name = "Saturation";
        d[4].numParams = 2;
        d[4].params[0] = { "drive", "DRIVE", 0.0f, 36.0f, 12.0f, 1.0f, "dB" };
        d[4].params[1] = { "mix", "MIX", 0.0f, 100.0f, 100.0f, 1.0f, "%" };

        d[5].type = EffectType::noir;
        d[5].id = "noir";
        d[5].name = "Noir Print";
        d[5].numParams = 3;
        d[5].params[0] = { "drive", "DRIVE", 0, 24, 9, 1, "dB" };
        d[5].params[1] = { "age", "AGE", 0, 100, 55, 1, "%" };
        d[5].params[2] = { "mix", "MIX", 0, 100, 75, 1, "%" };
        return d;
    }();

    return table;
}

const EffectDescriptor& measuredDisperserDescriptor() noexcept
{
    static const EffectDescriptor descriptor = []
    {
        EffectDescriptor d;
        d.type = EffectType::disperser;
        d.id = "disperser";
        d.name = "Disperser";
        d.numParams = 4;
        d.params[0] = { "amount", "AMOUNT", 0.0f, 32.0f, 16.0f, 1.0f, "stages" };
        d.params[1] = { "freq", "FREQUENCY", 20.0f, 20000.0f, 200.0f, 0.25f, "Hz" };
        d.params[2] = { "mix", "MIX", 0.0f, 100.0f, 100.0f, 1.0f, "%" };
        d.params[3] = { "pinch", "PINCH", 0.5f, 16.0f, 0.5f, 1.0f, "Q" };
        return d;
    }();

    return descriptor;
}

float sanitize (float value) noexcept
{
    return std::isfinite (value) ? juce::jlimit (-8.0f, 8.0f, value) : 0.0f;
}

float finiteOr (float value, float fallback) noexcept
{
    return std::isfinite (value) ? value : fallback;
}

float mixCoefficient (double sampleRate, float seconds) noexcept
{
    if (sampleRate <= 0.0 || seconds <= 0.0f)
        return 1.0f;

    return (float) (1.0 - std::exp (-1.0 / (sampleRate * (double) seconds)));
}

float frequencyToPole (float frequency, double sampleRate) noexcept
{
    const auto nyquist = sampleRate * 0.45;
    const auto f = juce::jlimit (20.0, nyquist, (double) frequency);
    return (float) (1.0 - std::exp (-2.0 * 3.14159265358979323846 * f / sampleRate));
}

struct BiquadCoefficients
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;

    float process (BiquadState& state, float x) const noexcept
    {
        const auto y = b0 * x + state.z1;
        state.z1 = b1 * x - a1 * y + state.z2;
        state.z2 = b2 * x - a2 * y;

        if (! std::isfinite (state.z1) || ! std::isfinite (state.z2))
            state = {};

        return std::isfinite (y) ? y : 0.0f;
    }
};

BiquadCoefficients makeLowShelf (float gainDb, float frequency, double sampleRate)
{
    const auto A = std::pow (10.0, (double) juce::jlimit (-18.0f, 18.0f, gainDb) / 40.0);
    const auto w = 2.0 * 3.14159265358979323846
                   * juce::jlimit (20.0, sampleRate * 0.45, (double) frequency) / sampleRate;
    const auto cw = std::cos (w);
    const auto sw = std::sin (w);
    const auto alpha = sw * 0.5 * std::sqrt (2.0);
    const auto sqrtA = std::sqrt (A);

    const auto b0 = A * ((A + 1.0) - (A - 1.0) * cw + 2.0 * sqrtA * alpha);
    const auto b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
    const auto b2 = A * ((A + 1.0) - (A - 1.0) * cw - 2.0 * sqrtA * alpha);
    const auto a0 = (A + 1.0) + (A - 1.0) * cw + 2.0 * sqrtA * alpha;
    const auto a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
    const auto a2 = (A + 1.0) + (A - 1.0) * cw - 2.0 * sqrtA * alpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

BiquadCoefficients makeHighShelf (float gainDb, float frequency, double sampleRate)
{
    const auto A = std::pow (10.0, (double) juce::jlimit (-18.0f, 18.0f, gainDb) / 40.0);
    const auto w = 2.0 * 3.14159265358979323846
                   * juce::jlimit (20.0, sampleRate * 0.45, (double) frequency) / sampleRate;
    const auto cw = std::cos (w);
    const auto sw = std::sin (w);
    const auto alpha = sw * 0.5 * std::sqrt (2.0);
    const auto sqrtA = std::sqrt (A);

    const auto b0 = A * ((A + 1.0) + (A - 1.0) * cw + 2.0 * sqrtA * alpha);
    const auto b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
    const auto b2 = A * ((A + 1.0) + (A - 1.0) * cw - 2.0 * sqrtA * alpha);
    const auto a0 = (A + 1.0) - (A - 1.0) * cw + 2.0 * sqrtA * alpha;
    const auto a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw);
    const auto a2 = (A + 1.0) - (A - 1.0) * cw - 2.0 * sqrtA * alpha;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

BiquadCoefficients makePeak (float gainDb, float frequency, double sampleRate)
{
    const auto A = std::pow (10.0, (double) juce::jlimit (-18.0f, 18.0f, gainDb) / 40.0);
    const auto w = 2.0 * 3.14159265358979323846
                   * juce::jlimit (20.0, sampleRate * 0.45, (double) frequency) / sampleRate;
    const auto cw = std::cos (w);
    const auto sw = std::sin (w);
    const auto alpha = sw / (2.0 * 0.9);

    const auto b0 = 1.0 + alpha * A;
    const auto b1 = -2.0 * cw;
    const auto b2 = 1.0 - alpha * A;
    const auto a0 = 1.0 + alpha / A;
    const auto a1 = -2.0 * cw;
    const auto a2 = 1.0 - alpha / A;

    return { (float) (b0 / a0), (float) (b1 / a0), (float) (b2 / a0),
             (float) (a1 / a0), (float) (a2 / a0) };
}

struct MeasuredAllpass
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    double process (DispBiquadState& state, double x) const noexcept
    {
        const auto y = b0 * x + state.z1;
        state.z1 = b1 * x - a1 * y + state.z2;
        state.z2 = b2 * x - a2 * y;

        if (! std::isfinite (state.z1) || ! std::isfinite (state.z2))
            state = {};

        return std::isfinite (y) ? y : 0.0;
    }
};

MeasuredAllpass makeMeasuredAllpass (double frequency, double q, double sampleRate)
{
    const auto nyquist = sampleRate * 0.49;
    const auto f = juce::jlimit (20.0, juce::jmin (20000.0, nyquist), frequency);
    const auto quality = juce::jlimit (0.5, 16.0, q);
    const auto w = 2.0 * 3.14159265358979323846 * f / sampleRate;
    const auto cw = std::cos (w);
    const auto alpha = std::sin (w) / (2.0 * quality);
    const auto a0 = 1.0 + alpha;

    // RBJ allpass. At Q=.5 this is two real first-order sections; at higher Q
    // the poles become complex. This is the topology fitted to the reference.
    return { (1.0 - alpha) / a0,
             (-2.0 * cw) / a0,
             (1.0 + alpha) / a0,
             (-2.0 * cw) / a0,
             (1.0 - alpha) / a0 };
}

void processTransient (EffectState& state, const std::array<float, maxEffectParams>& params,
                       juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto attack = juce::jlimit (-100.0f, 100.0f, params[0]) / 100.0f;
    const auto sustain = juce::jlimit (-100.0f, 100.0f, params[1]) / 100.0f;
    const auto sense = juce::jlimit (0.0f, 100.0f, params[2]) / 100.0f;

    if (std::abs (attack) < 0.001f && std::abs (sustain) < 0.001f)
        return;

    const auto fastRelease = (float) std::exp (-1.0 / (state.sampleRate * 0.012));
    const auto slowAttack = mixCoefficient (state.sampleRate, 0.020f);
    const auto slowRelease = (float) std::exp (-1.0 / (state.sampleRate * 0.160));
    const auto gainSmooth = mixCoefficient (state.sampleRate, 0.003f);
    const auto gateThreshold = 0.02f * (1.0f - sense) + 0.0004f;

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto dryL = sanitize (left[i]);
        const auto dryR = sanitize (right[i]);

        auto envelopeStep = [] (float input, float& fastEnv, float& slowEnv,
                                float fastReleaseCoef, float slowAttackCoef,
                                float slowReleaseCoef)
        {
            const auto magnitude = std::abs (input);
            fastEnv = magnitude > fastEnv ? magnitude : fastEnv * fastReleaseCoef;

            // The slow follower must not attack instantly: if both envelopes
            // jump to the same peak, their difference is zero and the ATTACK
            // control can never do anything on an isolated transient.
            slowEnv = magnitude > slowEnv ? slowEnv + (magnitude - slowEnv) * slowAttackCoef
                                          : slowEnv * slowReleaseCoef;
            return (fastEnv - slowEnv) / (slowEnv + 0.0015f);
        };

        const auto ratioL = envelopeStep (dryL, state.fastL, state.slowL, fastRelease, slowAttack, slowRelease);
        const auto ratioR = envelopeStep (dryR, state.fastR, state.slowR, fastRelease, slowAttack, slowRelease);

        auto gainFor = [attack, sustain, gateThreshold] (float ratio, float slowEnv)
        {
            const auto gate = slowEnv / (slowEnv + gateThreshold);
            const auto up = juce::jlimit (0.0f, 2.0f, ratio);
            const auto down = juce::jlimit (0.0f, 2.0f, -ratio);
            const auto gain = (1.0f + attack * 1.5f * up * gate) * (1.0f + sustain * 0.9f * down * gate);
            return juce::jlimit (0.2f, 5.0f, gain);
        };

        const auto targetL = gainFor (ratioL, state.slowL);
        const auto targetR = gainFor (ratioR, state.slowR);

        state.gainL += (targetL - state.gainL) * gainSmooth;
        state.gainR += (targetR - state.gainR) * gainSmooth;

        left[i] = sanitize (dryL * state.gainL);
        if (right != left)
            right[i] = sanitize (dryR * state.gainR);
    }
}

void processDisperser (EffectState& state, const std::array<float, maxEffectParams>& params,
                       juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto amount = juce::jlimit (0.0f, 100.0f, params[0]) / 100.0f;
    const auto frequency = juce::jlimit (200.0f, 8000.0f, params[1]);
    const auto mix = juce::jlimit (0.0f, 100.0f, params[2]) / 100.0f;

    if (amount < 0.005f || mix < 0.001f)
        return;

    const auto nyquist = state.sampleRate * 0.45;
    const auto f = juce::jlimit (200.0, nyquist, (double) frequency);
    const auto t = std::tan (3.14159265358979323846 * f / state.sampleRate);

    // First-order allpass H(z) = (c + z^-1) / (1 + c z^-1). A negative c puts
    // the phase transition (and the group-delay peak) at `frequency`; a
    // positive c puts it near Nyquist, which made the control inaudible.
    const auto base = juce::jlimit (-0.98, 0.98, (t - 1.0) / (t + 1.0));
    const auto coeff = (float) juce::jlimit (-0.98, 0.98, base * (double) amount);
    const auto mixSmooth = mixCoefficient (state.sampleRate, 0.005f);

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto dryL = sanitize (left[i]);
        const auto dryR = sanitize (right[i]);

        auto wetL = dryL;
        auto wetR = dryR;

        for (int stage = 0; stage < 6; ++stage)
        {
            const auto inputL = wetL;
            const auto previousL = state.dispX[0][(size_t) stage];
            wetL = coeff * (inputL - state.dispY[0][(size_t) stage]) + previousL;
            state.dispX[0][(size_t) stage] = inputL;
            state.dispY[0][(size_t) stage] = wetL;

            const auto inputR = wetR;
            const auto previousR = state.dispX[1][(size_t) stage];
            wetR = coeff * (inputR - state.dispY[1][(size_t) stage]) + previousR;
            state.dispX[1][(size_t) stage] = inputR;
            state.dispY[1][(size_t) stage] = wetR;
        }

        if (state.mixSmooth < 0.0f)
            state.mixSmooth = mix;
        state.mixSmooth += (mix - state.mixSmooth) * mixSmooth;
        const auto m = juce::jlimit (0.0f, 1.0f, state.mixSmooth);

        left[i] = sanitize ((float) (dryL + (wetL - dryL) * m));
        if (right != left)
            right[i] = sanitize ((float) (dryR + (wetR - dryR) * m));
    }
}

void processDisperserMeasured (EffectState& state, const std::array<float, maxEffectParams>& params,
                               juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto amount = juce::jlimit (0.0f, (float) maxDisperserStages,
                                      finiteOr (params[0], 0.0f));
    const auto targetCount = juce::jlimit (0, maxDisperserStages,
                                           (int) std::lround (amount));
    const auto frequency = juce::jlimit (20.0f, 20000.0f,
                                         finiteOr (params[1], 200.0f));
    const auto mix = juce::jlimit (0.0f, 100.0f, finiteOr (params[2], 100.0f)) / 100.0f;
    const auto pinch = juce::jlimit (0.5f, 16.0f, finiteOr (params[3], 0.5f));

    if (targetCount == 0 || mix < 0.001f)
        return;

    const auto nyquist = (float) juce::jmin (20000.0, state.sampleRate * 0.49);
    const auto targetFrequency = juce::jlimit (20.0f, nyquist, frequency);
    const auto targetQ = pinch;

    if (state.dispMeasFreq < 0.0f)
    {
        // First measured block: adopt the target exactly, so a static setting
        // starts at the reference coefficients rather than ramping from zero.
        state.dispMeasFreq = targetFrequency;
        state.dispMeasQ = targetQ;
        state.dispMeasCount = targetCount;
        state.dispMeasFadeRemaining = 0;
        state.dispMeasFadeLength = 0;
    }
    else if (targetCount != state.dispMeasCount)
    {
        // Keep the old chain for a short crossfade. The current bank keeps its
        // filter memory; only the newly active stages start from zero.
        const auto old = makeMeasuredAllpass ((double) state.dispMeasFreq,
                                      (double) state.dispMeasQ, state.sampleRate);
        state.dispMeasPrevCoeffs = { old.b0, old.b1, old.b2, old.a1, old.a2 };
        state.dispMeasPrev = state.dispMeas;
        state.dispMeasPrevCount = state.dispMeasCount;
        state.dispMeasCount = targetCount;
        state.dispMeasFadeLength = juce::jmax (1, (int) std::lround (state.sampleRate * 0.010));
        state.dispMeasFadeRemaining = state.dispMeasFadeLength;
    }

    // Smooth frequency and Q in parameter space, then derive stable RBJ
    // coefficients from the smoothed values. Static runs settle immediately on
    // the first block and then remain bit-stable for the same parameters.
    const auto smooth = (float) (1.0 - std::exp (-(double) numSamples
                                                 / (state.sampleRate * 0.020)));
    state.dispMeasFreq += (targetFrequency - state.dispMeasFreq) * smooth;
    state.dispMeasQ += (targetQ - state.dispMeasQ) * smooth;

    const auto current = makeMeasuredAllpass ((double) state.dispMeasFreq,
                                      (double) state.dispMeasQ, state.sampleRate);
    const auto previous = MeasuredAllpass {
        state.dispMeasPrevCoeffs[0], state.dispMeasPrevCoeffs[1],
        state.dispMeasPrevCoeffs[2], state.dispMeasPrevCoeffs[3],
        state.dispMeasPrevCoeffs[4]
    };

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;
    const auto mixSmooth = mixCoefficient (state.sampleRate, 0.005f);

    auto processBank = [] (std::array<DispBiquadState, maxDisperserStages>& states,
                           int count, const MeasuredAllpass& coefficients,
                           double input) noexcept
    {
        auto wet = input;

        for (int stage = 0; stage < count; ++stage)
            wet = coefficients.process (states[(size_t) stage], wet);

        return wet;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const auto dryL = sanitize (left[i]);
        const auto dryR = sanitize (right[i]);

        auto wetL = processBank (state.dispMeas[0], state.dispMeasCount, current, dryL);
        auto wetR = processBank (state.dispMeas[1], state.dispMeasCount, current, dryR);

        if (state.dispMeasFadeRemaining > 0)
        {
            const auto previousL = processBank (state.dispMeasPrev[0],
                                                state.dispMeasPrevCount, previous, dryL);
            const auto previousR = processBank (state.dispMeasPrev[1],
                                                state.dispMeasPrevCount, previous, dryR);
            const auto t = 1.0f - (float) state.dispMeasFadeRemaining
                                    / (float) state.dispMeasFadeLength;
            wetL = previousL + (wetL - previousL) * t;
            wetR = previousR + (wetR - previousR) * t;
            --state.dispMeasFadeRemaining;
        }

        if (state.mixSmooth < 0.0f)
            state.mixSmooth = mix;
        state.mixSmooth += (mix - state.mixSmooth) * mixSmooth;
        const auto m = juce::jlimit (0.0f, 1.0f, state.mixSmooth);

        left[i] = sanitize ((float) (dryL + (wetL - dryL) * m));
        if (right != left)
            right[i] = sanitize ((float) (dryR + (wetR - dryR) * m));
    }
}

void processEq3 (EffectState& state, const std::array<float, maxEffectParams>& params,
                 juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto lowGain = juce::jlimit (-18.0f, 18.0f, params[0]);
    const auto midGain = juce::jlimit (-18.0f, 18.0f, params[2]);
    const auto highGain = juce::jlimit (-18.0f, 18.0f, params[4]);

    if (std::abs (lowGain) < 0.01f && std::abs (midGain) < 0.01f && std::abs (highGain) < 0.01f)
        return;

    const auto low = makeLowShelf (lowGain, params[1], state.sampleRate);
    const auto mid = makePeak (midGain, params[3], state.sampleRate);
    const auto high = makeHighShelf (highGain, params[5], state.sampleRate);

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        auto l = sanitize (left[i]);
        auto r = sanitize (right[i]);

        l = low.process (state.eq[0][0], l);
        l = mid.process (state.eq[0][1], l);
        l = high.process (state.eq[0][2], l);

        r = low.process (state.eq[1][0], r);
        r = mid.process (state.eq[1][1], r);
        r = high.process (state.eq[1][2], r);

        left[i] = sanitize (l);
        if (right != left)
            right[i] = sanitize (r);
    }
}

void processComp3 (EffectState& state, const std::array<float, maxEffectParams>& params,
                   juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto depth = juce::jlimit (0.0f, 100.0f, params[0]) / 100.0f;
    const auto mix = juce::jlimit (0.0f, 100.0f, params[1]) / 100.0f;
    const auto speed = juce::jlimit (0.0f, 100.0f, params[2]) / 100.0f;

    if (depth < 0.005f || mix < 0.001f)
        return;

    const auto lowPole = frequencyToPole (220.0f, state.sampleRate);
    const auto highPole = frequencyToPole (2800.0f, state.sampleRate);

    const auto attackCoef = mixCoefficient (state.sampleRate, 0.0015f + 0.02f * (1.0f - speed));
    const auto releaseCoef = mixCoefficient (state.sampleRate, 0.035f + 0.25f * (1.0f - speed));
    const auto gainSmooth = mixCoefficient (state.sampleRate, 0.006f);
    const auto mixSmooth = mixCoefficient (state.sampleRate, 0.006f);

    constexpr float threshold = 0.18f;

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto dryL = sanitize (left[i]);
        const auto dryR = sanitize (right[i]);

        auto wetL = 0.0f;
        auto wetR = 0.0f;

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto input = ch == 0 ? dryL : dryR;
            auto& lowState = state.svfLow[(size_t) ch];
            auto& highState = state.svfHigh[(size_t) ch];

            // Two-pole one-pole cascade; the split is reconstructed by
            // subtraction so the three bands sum to the input exactly.
            lowState.ic1 += lowPole * (input - lowState.ic1);
            lowState.ic2 += lowPole * (lowState.ic1 - lowState.ic2);
            const auto lowBand = lowState.ic2;
            const auto rest = input - lowBand;

            highState.ic1 += highPole * (rest - highState.ic1);
            highState.ic2 += highPole * (highState.ic1 - highState.ic2);
            const auto midBand = highState.ic2;
            const auto highBand = rest - midBand;

            const float bands[3] = { lowBand, midBand, highBand };

            for (int b = 0; b < 3; ++b)
            {
                auto& env = state.bandEnv[(size_t) ch][(size_t) b];
                const auto magnitude = std::abs (bands[b]);
                const auto coef = magnitude > env ? attackCoef : releaseCoef;
                env += (magnitude - env) * coef;

                auto target = 1.0f;

                if (env > threshold)
                    target = std::pow (threshold / env, depth * 0.6f);
                else if (env > 1.0e-5f)
                    target = std::pow (env / threshold, -depth * 0.4f);

                target = juce::jlimit (0.03f, 4.0f, target);
                auto& gain = state.compGain[(size_t) ch][(size_t) b];
                gain += (target - gain) * gainSmooth;
                gain = juce::jlimit (0.03f, 4.0f, gain);
            }

            auto sum = 0.0f;

            for (int b = 0; b < 3; ++b)
                sum += bands[b] * state.compGain[(size_t) ch][(size_t) b];

            if (ch == 0)
                wetL = sum;
            else
                wetR = sum;
        }

        if (state.mixSmooth < 0.0f)
            state.mixSmooth = mix;
        state.mixSmooth += (mix - state.mixSmooth) * mixSmooth;
        const auto m = juce::jlimit (0.0f, 1.0f, state.mixSmooth);

        left[i] = sanitize ((float) (dryL + (wetL - dryL) * m));
        if (right != left)
            right[i] = sanitize ((float) (dryR + (wetR - dryR) * m));
    }
}

// Parallel mono print. Shape the bandwidth on both sides of the nonlinearity.
void processNoir (EffectState& s, const std::array<float, maxEffectParams>& p,
                  juce::AudioBuffer<float>& buffer, int n) noexcept
{
    const auto pole = [&] (float hz) { return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * hz / (float) s.sampleRate); };
    const auto age = clampEffectParam (EffectType::noir, 1, p[1]) * 0.01f;
    const auto drive = std::pow (10.0f, clampEffectParam (EffectType::noir, 0, p[0]) / 20.0f);
    const auto trim = 1.0f / std::sqrt (drive);
    const auto bass = pole (65 + age * 195), air = pole (8500 - age * 5600);
    const auto mix = clampEffectParam (EffectType::noir, 2, p[2]) * 0.01f;
    const auto smooth = mixCoefficient (s.sampleRate, 0.005f);
    if (s.mixSmooth < 0) s.mixSmooth = mix;
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : l;
    for (int i = 0; i < n; ++i)
    {
        const float a = sanitize (l[i]), b = sanitize (r[i]), mid = (a + b) * 0.5f;
        s.noirBass += bass * (mid - s.noirBass);
        s.noirAir += air * (mid - s.noirBass - s.noirAir);
        s.noirPrint += air * (std::tanh (s.noirAir * drive) * trim - s.noirPrint);
        s.mixSmooth += smooth * (mix - s.mixSmooth);
        l[i] = a * (1 - s.mixSmooth) + s.noirPrint * s.mixSmooth;
        r[i] = b * (1 - s.mixSmooth) + s.noirPrint * s.mixSmooth;
    }
}

void processSaturation (EffectState& state, const std::array<float, maxEffectParams>& params,
                        juce::AudioBuffer<float>& buffer, int numSamples)
{
    const auto driveDb = juce::jlimit (0.0f, 36.0f, params[0]);
    const auto mix = juce::jlimit (0.0f, 100.0f, params[1]) / 100.0f;

    if (driveDb < 0.01f || mix < 0.001f)
        return;

    const auto drive = std::pow (10.0f, driveDb / 20.0f);
    const auto mixSmooth = mixCoefficient (state.sampleRate, 0.005f);
    constexpr float dcPole = 0.995f;

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto dryL = sanitize (left[i]);
        const auto dryR = sanitize (right[i]);

        auto wetL = std::tanh (dryL * drive);
        auto wetR = std::tanh (dryR * drive);

        // Symmetric tanh should not create DC, but a cheap blocker keeps a
        // pathological DC offset out of the lane mix.
        const auto blockedL = wetL - state.dcInL + dcPole * state.dcOutL;
        state.dcInL = wetL;
        state.dcOutL = blockedL;
        wetL = blockedL;

        const auto blockedR = wetR - state.dcInR + dcPole * state.dcOutR;
        state.dcInR = wetR;
        state.dcOutR = blockedR;
        wetR = blockedR;

        if (state.mixSmooth < 0.0f)
            state.mixSmooth = mix;
        state.mixSmooth += (mix - state.mixSmooth) * mixSmooth;
        const auto m = juce::jlimit (0.0f, 1.0f, state.mixSmooth);

        left[i] = sanitize ((float) (dryL + (wetL - dryL) * m));
        if (right != left)
            right[i] = sanitize ((float) (dryR + (wetR - dryR) * m));
    }
}
} // namespace

const EffectDescriptor& getEffectDescriptor (EffectType type) noexcept
{
    for (const auto& descriptor : descriptors())
        if (descriptor.type == type)
            return descriptor;

    return descriptors()[0];
}

const EffectDescriptor& getEffectDescriptorForModel (EffectType type, int modelVersion) noexcept
{
    if (type == EffectType::disperser && modelVersion >= 1)
        return measuredDisperserDescriptor();

    return getEffectDescriptor (type);
}

float clampEffectParamForModel (EffectType type, int modelVersion, int paramIndex, float value) noexcept
{
    const auto& descriptor = getEffectDescriptorForModel (type, modelVersion);

    if (! juce::isPositiveAndBelow (paramIndex, descriptor.numParams))
        return 0.0f;

    const auto& info = descriptor.params[(size_t) paramIndex];

    if (! std::isfinite (value))
        return info.defaultValue;

    return juce::jlimit (info.minValue, info.maxValue, value);
}

EffectType effectTypeFromId (const juce::String& id) noexcept
{
    for (const auto& descriptor : descriptors())
        if (id.equalsIgnoreCase (descriptor.id))
            return descriptor.type;

    return EffectType::none;
}

float clampEffectParam (EffectType type, int paramIndex, float value) noexcept
{
    const auto& descriptor = getEffectDescriptor (type);

    if (! juce::isPositiveAndBelow (paramIndex, descriptor.numParams))
        return 0.0f;

    const auto& info = descriptor.params[(size_t) paramIndex];

    if (! std::isfinite (value))
        return info.defaultValue;

    return juce::jlimit (info.minValue, info.maxValue, value);
}

void prepareEffect (EffectState& state, double sampleRate) noexcept
{
    state = EffectState {};
    state.sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    state.mixSmooth = -1.0f; // sentinel: adopt the first target instead of gliding
}

void resetEffect (EffectState& state) noexcept
{
    const auto rate = state.sampleRate;
    state = EffectState {};
    state.sampleRate = rate;
    state.mixSmooth = -1.0f;
}

void processEffect (EffectState& state, EffectType type,
                    const std::array<float, maxEffectParams>& params,
                    juce::AudioBuffer<float>& buffer, int numSamples,
                    int modelVersion) noexcept
{
    if (type == EffectType::none || numSamples <= 0 || buffer.getNumChannels() <= 0)
        return;

    if (state.type != type || state.modelVersion != modelVersion)
    {
        const auto rate = state.sampleRate;
        state = EffectState {};
        state.sampleRate = rate;
        state.mixSmooth = -1.0f;
        state.type = type;
        state.modelVersion = modelVersion;
    }

    numSamples = juce::jmin (numSamples, buffer.getNumSamples());

    switch (type)
    {
        case EffectType::transientShaper: processTransient (state, params, buffer, numSamples); break;
        case EffectType::disperser:
            if (modelVersion >= 1)
                processDisperserMeasured (state, params, buffer, numSamples);
            else
                processDisperser (state, params, buffer, numSamples);
            break;
        case EffectType::eq3: processEq3 (state, params, buffer, numSamples); break;
        case EffectType::comp3: processComp3 (state, params, buffer, numSamples); break;
        case EffectType::noir: processNoir (state, params, buffer, numSamples); break;
        case EffectType::saturation: processSaturation (state, params, buffer, numSamples); break;
        case EffectType::none: break;
    }
}

} // namespace shooter
