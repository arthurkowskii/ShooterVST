#include "TransientDetector.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>

namespace shooter
{
namespace
{
bool settingsAreValid (const TransientSettings& settings) noexcept
{
    return settings.windowSeconds > 0.0
           && settings.hopSeconds > 0.0
           && settings.lookbackSeconds > 0.0
           && settings.floorWindowSeconds > 0.0
           && settings.absoluteGateDb < 0.0
           && settings.floorMarginDb >= 0.0
           && settings.riseDb > 0.0
           && settings.minimumSpacingSeconds > 0.0
           && settings.halfPeakRatio > 0.0
           && settings.halfPeakRatio <= 1.0
           && settings.maximumAnalysisSeconds > 0.0;
}

float peakMagnitude (const juce::AudioBuffer<float>& buffer, int start, int end) noexcept
{
    float peak = 0.0f;

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        const auto* data = buffer.getReadPointer (channel);

        for (int i = start; i < end; ++i)
            peak = juce::jmax (peak, std::abs (data[i]));
    }

    return peak;
}
} // namespace

int transientSensitivityLevel (double sensitivity) noexcept
{
    if (! std::isfinite (sensitivity))
        sensitivity = 0.5;

    sensitivity = juce::jlimit (0.0, 1.0, sensitivity);

    return juce::jlimit (0, transientSensitivityLevels - 1,
                         juce::roundToInt (sensitivity
                                           * (double) (transientSensitivityLevels - 1)));
}

double transientSensitivityForLevel (int level) noexcept
{
    level = juce::jlimit (0, transientSensitivityLevels - 1, level);
    return (double) level / (double) (transientSensitivityLevels - 1);
}

TransientSettings makeTransientSettings (double sensitivity) noexcept
{
    // Level 8 of 17 is the exact centre. The linear ranges are 10 dB for the
    // rise/floor tests and 40 dB for the absolute gate across the 16 intervals,
    // so the centre is bit-for-bit the historical default.
    const auto offset = (double) transientSensitivityLevel (sensitivity)
                        - (double) (transientSensitivityLevels / 2);
    constexpr double interval = (double) transientSensitivityLevels - 1.0;

    TransientSettings settings;
    settings.riseDb = 9.0 - offset * (10.0 / interval);
    settings.floorMarginDb = 9.0 - offset * (10.0 / interval);
    settings.absoluteGateDb = -60.0 - offset * (40.0 / interval);
    return settings;
}

TransientAnalysis analyseTransients (const juce::AudioBuffer<float>& buffer,
                                     double sampleRate,
                                     const TransientSettings& settings)
{
    TransientAnalysis result;

    const auto length = buffer.getNumSamples();
    const auto channels = buffer.getNumChannels();

    if (length <= 0 || channels <= 0 || sampleRate <= 0.0 || ! settingsAreValid (settings))
        return result;

    const auto window = juce::jmax (1, juce::roundToInt (settings.windowSeconds * sampleRate));
    const auto hop = juce::jmax (1, juce::roundToInt (settings.hopSeconds * sampleRate));
    const auto lookbackFrames = juce::jmax (1, juce::roundToInt (settings.lookbackSeconds / settings.hopSeconds));
    const auto floorFrames = juce::jmax (1, juce::roundToInt (settings.floorWindowSeconds / settings.hopSeconds));
    const auto spacingSamples = juce::jmax (1, juce::roundToInt (settings.minimumSpacingSeconds * sampleRate));

    const auto cappedFrames = settings.maximumAnalysisSeconds * sampleRate;
    const auto analysisEnd = cappedFrames >= (double) length ? length : (int) std::floor (cappedFrames);

    if (analysisEnd <= 0)
        return result;

    const auto numFrames = (analysisEnd + hop - 1) / hop;

    // Peak envelope. A forward window of `window` frames is evaluated every
    // `hop` frames; the last window may be partial so the tail is covered.
    std::vector<float> peaks ((size_t) numFrames, 0.0f);
    std::vector<float> levelDb ((size_t) numFrames, -120.0f);

    for (int frame = 0; frame < numFrames; ++frame)
    {
        const auto start = frame * hop;
        const auto end = juce::jmin (start + window, analysisEnd);
        const auto peak = peakMagnitude (buffer, start, end);

        peaks[(size_t) frame] = peak;
        levelDb[(size_t) frame] = juce::Decibels::gainToDecibels (peak, -120.0f);
    }

    result.framesAnalysed = numFrames;

    // Causal local floor: minimum level of the previous floorFrames frames.
    // A monotonic deque keeps the whole pass O(numFrames).
    std::vector<float> floorDb ((size_t) numFrames, -120.0f);
    std::deque<int> floorQueue;

    for (int frame = 0; frame < numFrames; ++frame)
    {
        while (! floorQueue.empty() && floorQueue.front() <= frame - floorFrames)
            floorQueue.pop_front();

        floorDb[(size_t) frame] = floorQueue.empty()
                                      ? -120.0f
                                      : levelDb[(size_t) floorQueue.front()];

        while (! floorQueue.empty()
               && levelDb[(size_t) floorQueue.back()] >= levelDb[(size_t) frame])
            floorQueue.pop_back();

        floorQueue.push_back (frame);
    }

    const auto gateDb = (float) settings.absoluteGateDb;
    const auto floorMarginDb = (float) settings.floorMarginDb;
    const auto riseDb = (float) settings.riseDb;
    const auto halfPeakRatio = (float) settings.halfPeakRatio;

    int lastOnsetFrame = std::numeric_limits<int>::min() / 2;

    for (int frame = 0; frame < numFrames; ++frame)
    {
        const auto level = levelDb[(size_t) frame];

        // Noise gate: absolute floor and adaptive floor.
        if (level < gateDb || level - floorDb[(size_t) frame] < floorMarginDb)
            continue;

        // Short-term rise. A decay is lower than 15 ms earlier, so it cannot
        // pass this test and its tail is never reported as another onset.
        const auto lookbackIndex = frame - lookbackFrames;
        const auto earlier = lookbackIndex >= 0 ? levelDb[(size_t) lookbackIndex] : -120.0f;

        if (level - earlier < riseDb)
            continue;

        const auto frameStart = frame * hop;
        const auto frameEnd = juce::jmin (frameStart + window, analysisEnd);
        const auto halfPeak = peaks[(size_t) frame] * halfPeakRatio;

        // Refine to the exact source sample: first sample in the winning
        // window that reaches half of that window's peak.
        int onset = frameStart;

        for (int sample = frameStart; sample < frameEnd; ++sample)
        {
            float magnitude = 0.0f;

            for (int channel = 0; channel < channels; ++channel)
                magnitude = juce::jmax (magnitude, std::abs (buffer.getSample (channel, sample)));

            if (magnitude >= halfPeak)
            {
                onset = sample;
                break;
            }
        }

        if (onset - lastOnsetFrame < spacingSamples)
            continue;

        result.onsetFrames.push_back (onset);
        lastOnsetFrame = onset;
    }

    return result;
}

int findNextOnsetIndex (const std::vector<int>& onsetFrames, int afterFrame, int endFrame)
{
    if (onsetFrames.empty() || endFrame <= afterFrame)
        return -1;

    const auto found = std::upper_bound (onsetFrames.begin(), onsetFrames.end(), afterFrame);

    if (found == onsetFrames.end() || *found >= endFrame)
        return -1;

    return (int) std::distance (onsetFrames.begin(), found);
}

} // namespace shooter
