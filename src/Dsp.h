#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

namespace shooter
{
/** Native insert effects. All five are original implementations written for
    this project; none is a port, wrapper or preset clone of a commercial
    product.
*/
enum class EffectType
{
    none = 0,
    transientShaper,
    disperser,
    eq3,
    comp3,
    saturation,
    noir
};

constexpr int maxEffectParams = 6;
constexpr int maxFxSlots = 8;
constexpr int maxDisperserStages = 32;

struct EffectParamInfo
{
    const char* id = "";
    const char* label = "";
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float defaultValue = 0.0f;
    float skew = 1.0f; // 1 = linear; < 1 biases resolution to the low end
    const char* unit = "";
};

struct EffectDescriptor
{
    EffectType type = EffectType::none;
    const char* id = "";
    const char* name = "";
    int numParams = 0;
    std::array<EffectParamInfo, maxEffectParams> params {};
};

/** Descriptor for a type; never null. Unsupported types return "none".

    This is the legacy/native UI descriptor. Disperser model 1 uses
    getEffectDescriptorForModel(type, 1), whose parameter layout is:
    0 amount (0..32 stages), 1 frequency (20..20000 Hz), 2 mix (0..100 %),
    3 pinch (0.5..16 Q). Keeping the legacy descriptor unchanged means old
    saved slots and the current native card keep their three-parameter
    behavior until the UI integration chooses the measured model.
*/
const EffectDescriptor& getEffectDescriptor (EffectType type) noexcept;

/** Descriptor for a stored slot model. For non-disperser effects the model is
    ignored. Disperser model 0 is the legacy three-parameter effect; model 1 is
    the measured Kilohearts-matching four-parameter effect. */
const EffectDescriptor& getEffectDescriptorForModel (EffectType type, int modelVersion) noexcept;

/** Clamps using getEffectDescriptorForModel. */
float clampEffectParamForModel (EffectType type, int modelVersion, int paramIndex, float value) noexcept;

/** Looks a type up by its stable state id (e.g. "transient"). */
EffectType effectTypeFromId (const juce::String& id) noexcept;

/** Clamps a parameter to the descriptor's range and rejects non-finite input. */
float clampEffectParam (EffectType type, int paramIndex, float value) noexcept;

/** A full chain slot as published to the audio thread.

    Trivially copyable: the message thread copies it into a preallocated chain
    buffer and publishes an index, so no allocation, free or refcount happens in
    the callback.
*/
struct FxSlotRuntime
{
    int stateIndex = 0;   // stable per-lane slot id, indexes EffectState
    EffectType type = EffectType::none;
    bool bypassed = false;
    int modelVersion = 0; // 0 = legacy effect model, 1 = measured Disperser
    std::array<float, maxEffectParams> params {};
};

struct FxChainSnapshot
{
    int count = 0;
    std::array<FxSlotRuntime, maxFxSlots> slots {};
};

struct BiquadState
{
    float z1 = 0.0f;
    float z2 = 0.0f;
};

struct DispBiquadState
{
    double z1 = 0.0;
    double z2 = 0.0;
};

struct SvfState
{
    float ic1 = 0.0f;
    float ic2 = 0.0f;
};

/** Bounded per-slot DSP memory. Fixed size, no heap use after prepare. */
struct EffectState
{
    EffectType type = EffectType::none;
    double sampleRate = 48000.0;

    // Transient shaper envelopes and smoothed gains.
    float fastL = 0.0f, fastR = 0.0f;
    float slowL = 0.0f, slowR = 0.0f;
    float gainL = 1.0f, gainR = 1.0f;

    // Disperser legacy model: six first-order all-pass stages per channel.
    std::array<std::array<float, 6>, 2> dispX {};
    std::array<std::array<float, 6>, 2> dispY {};

    // Measured Disperser model: up to 32 RBJ allpass biquads per channel.
    // The previous bank is used only during a short stage-count crossfade.
    std::array<std::array<DispBiquadState, maxDisperserStages>, 2> dispMeas {};
    std::array<std::array<DispBiquadState, maxDisperserStages>, 2> dispMeasPrev {};
    std::array<double, 5> dispMeasPrevCoeffs {};
    int dispMeasCount = 0;
    int dispMeasPrevCount = 0;
    int dispMeasFadeRemaining = 0;
    int dispMeasFadeLength = 0;
    float dispMeasFreq = -1.0f;
    float dispMeasQ = -1.0f;
    int modelVersion = 0;

    // Three-band EQ biquads per channel.
    std::array<std::array<BiquadState, 3>, 2> eq {};

    // Three-band compressor crossover and envelopes.
    std::array<SvfState, 2> svfLow {};
    std::array<SvfState, 2> svfHigh {};
    std::array<std::array<float, 3>, 2> bandEnv {};
    std::array<std::array<float, 3>, 2> compGain {};

    float noirBass = 0, noirAir = 0, noirPrint = 0;

    // DC blocker for the saturation stage.
    float dcInL = 0.0f, dcInR = 0.0f;
    float dcOutL = 0.0f, dcOutR = 0.0f;

    // Last applied mix, smoothed to avoid clicks when a control moves.
    float mixSmooth = 0.0f;
};

/** Clears every state field and records the sample rate. Real-time safe. */
void prepareEffect (EffectState& state, double sampleRate) noexcept;

/** Clears filter/envelope memory without changing the sample rate. */
void resetEffect (EffectState& state) noexcept;

/** Processes an in-place stereo buffer.

    `type` comes from the chain snapshot and must match `state.type`. The effect
    never allocates, never locks and never touches a file. Non-finite input is
    replaced by silence and output is bounded.
*/
void processEffect (EffectState& state, EffectType type,
                    const std::array<float, maxEffectParams>& params,
                    juce::AudioBuffer<float>& buffer, int numSamples,
                    int modelVersion = 0) noexcept;

} // namespace shooter
