#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

namespace shooter
{

/** Tunables for source-sample onset detection.

    Every time value is expressed in seconds and converted with the sample's own
    rate, so a 44.1 kHz and a 48 kHz copy of the same sound report the same
    onsets. Detection runs on the decoded source channels, never on the editor's
    fixed 1200-bucket waveform thumbnail.

    The detector is a peak-envelope follower with two independent gates:

    - an absolute noise gate (frames quieter than absoluteGateDb are ignored);
    - a short-term rise test (the level must climb riseDb over the preceding
      lookbackSeconds). A decay cannot satisfy it, which is what stops one hit's
      tail being reported as a run of fake onsets.

    floorWindowSeconds only sets the adaptive gate: a frame must also sit
    floorMarginDb above the quietest frame of the preceding 250 ms. Accepted
    onsets are at least minimumSpacingSeconds apart, so a single attack is never
    reported twice.
*/
struct TransientSettings
{
    /** Peak-envelope analysis window. 5 ms sees a single-cycle click while still
        separating fast machine-gun layers. */
    double windowSeconds = 0.005;

    /** Envelope hop. The onset is refined to the exact sample inside the winning
        window, so this only sets the detection grid. */
    double hopSeconds = 0.0025;

    /** Lookback used by the short-term rise test. */
    double lookbackSeconds = 0.015;

    /** Causal window used for the adaptive noise floor. */
    double floorWindowSeconds = 0.25;

    /** Frames quieter than this are never onsets (digital silence / dither). */
    double absoluteGateDb = -60.0;

    /** A frame must sit this far above the preceding floor window. */
    double floorMarginDb = 9.0;

    /** A frame must rise this far above the level lookbackSeconds earlier. */
    double riseDb = 9.0;

    /** Accepted onsets are never closer than this. Also suppresses the tail of
        one hit from becoming a second onset. */
    double minimumSpacingSeconds = 0.030;

    /** Exact onset = first sample in the winning window reaching this fraction
        of that window's peak. */
    double halfPeakRatio = 0.5;

    /** Safety cap. The store already rejects samples longer than 120 s; this
        keeps the utility bounded if it is ever called with another buffer. */
    double maximumAnalysisSeconds = 120.0;
};

struct TransientAnalysis
{
    /** Ascending source-frame indices, one per accepted onset. */
    std::vector<int> onsetFrames;

    /** Envelope frames actually scanned. Lets tests prove the work is bounded
        by the buffer length and not repeated on every lookup. */
    int framesAnalysed = 0;
};

/** Number of discrete sensitivity levels used by the analysis cache.

    The editor knob is continuous, but a detector response is only computed and
    stored once per level, so dragging the knob can never trigger a PCM scan and
    the cache cannot grow with every knob pixel.
*/
constexpr int transientSensitivityLevels = 17;

/** Clamps a normalized sensitivity to [0, 1] and quantizes it to a cache level.

    Non-finite values fall back to the neutral 0.5 default. Out-of-range values
    are clamped, never wrapped.
*/
int transientSensitivityLevel (double sensitivity) noexcept;

/** Normalized [0, 1] value represented by a cache level. */
double transientSensitivityForLevel (int level) noexcept;

/** Detector settings for a normalized sensitivity.

    0.5 (the middle level) is exactly the historical TransientSettings default,
    so it reproduces the 0.3.3 detector. Higher values lower the absolute gate,
    the adaptive floor margin and the required rise, which lets weaker attacks
    through. Nothing here affects playback, trim, tuning or any other setting.
*/
TransientSettings makeTransientSettings (double sensitivity) noexcept;

/** Analyses the decoded source channels of `buffer`.

    Channels are linked: a frame's level is the peak magnitude across all
    channels, so an onset present on only one side is still found. Runs on the
    message thread only; the audio callback never calls this.
*/
TransientAnalysis analyseTransients (const juce::AudioBuffer<float>& buffer,
                                     double sampleRate,
                                     const TransientSettings& settings = {});

/** Index into `onsetFrames` of the first onset strictly after `afterFrame` and
    strictly before `endFrame`, or -1. Never wraps. */
int findNextOnsetIndex (const std::vector<int>& onsetFrames, int afterFrame, int endFrame);

} // namespace shooter
