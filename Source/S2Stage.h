/*
  ==============================================================================
    Superalloy 3 — S2Stage.h
    The EQ button: Superalloy 2 at Gate Below, full sound (curve and harmonics),
    run exactly as Superalloy 2 runs it — the same oversampling (JUCE half-band
    equiripple FIR, whole-sample latency), the same Channel2 per channel, the same
    metal bank — with the metal following Superalloy 3's Metal.

    Placement (see the v0.2 build record): at Superalloy 3's input, ahead of the
    compression; the detector keys from the raw input. Its latency is taken out of
    Superalloy 3's main-path delay, so the total latency and the detector are the
    same with EQ on or off.

    The stage always runs, so its transformer cores stay magnetised by the
    programme exactly as in Superalloy 2. EQ Off: the input delayed by the same
    latency, exactly. EQ On: exactly Superalloy 2's processed output. A change is
    a 40 ms linear crossfade between the two (they are time-aligned).
  ==============================================================================
*/
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "S2/Channel2.h"
#include <map>
#include <memory>
#include <mutex>
#include <vector>

class S2Stage
{
public:
    static constexpr int kGatePosition = superalloy::field::kBelow;
    static constexpr double kFadeSeconds = 0.040;

    void prepare (double sampleRate, int numChannels, int maxBlockSize, int metalIndex, bool eqOn);
    void reset();

    int latencySamples() const noexcept { return latency; }
    int oversamplingFactor() const noexcept { return 1 << osLog2; }

    // In place on numCh channels of n samples (n <= maxBlockSize).
    void process (double* const* io, int numCh, int n, int metalIndex, bool eqOn) noexcept;

    // Superalloy 2's own rule: the smallest power-of-two factor (≤ 4) that lifts the
    // host rate to ≥ 170 kHz.
    static int oversamplingLog2For (double sampleRate) noexcept;

private:
    static std::shared_ptr<const superalloy::MetalBank> bankForRate (double sampleRate);

    std::unique_ptr<juce::dsp::Oversampling<double>> oversampler;
    std::shared_ptr<const superalloy::MetalBank> bank;
    std::vector<superalloy::Channel2> channels;
    juce::AudioBuffer<double> wet;
    std::vector<std::vector<double>> dryDelay;
    int latency = 0, delayPos = 0, osLog2 = 0, maxBlock = 0, numChannels = 0;

    // EQ crossfade (weight of the S2 output): settled = exactly 0 or exactly 1
    bool target = false;
    double mix = 0.0, from = 0.0;
    int fadeLen = 1, fadePos = -1;
};
