/*
  ==============================================================================
    Superalloy 3 — PluginProcessor.h
    The 60 kV flux compressor. Host rate → EQ (Superalloy 2 at Gate Below, full
    sound, or the same latency as a pure delay) → s3::Engine (FIR Hilbert detector
    keyed from the raw input, RC timing through the metal, Arrott–Noakes gain,
    eddy screening on an oversampled difference path, winding heat) → true bypass
    (40 ms crossfade, dry path = the raw input delayed by the reported 46.4 ms).

    Face: Metal, Drive, Output, EQ, Bypass.
    Sidechain fold-out: Key (Internal / External), SC Listen, high-pass and
    low-pass (Off / 12 / 18 / 24 dB/oct), peaking bell with variable Q.
    Buses: main stereo (or mono) in/out; optional stereo/mono sidechain input.
  ==============================================================================
*/
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine3.h"
#include "S2Stage.h"
#include <atomic>
#include <vector>

class Superalloy3AudioProcessor final : public juce::AudioProcessor
{
public:
    Superalloy3AudioProcessor();
    ~Superalloy3AudioProcessor() override = default;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    // Hosts normally drive bypass through getBypassParameter(); if one calls the
    // bypassed path anyway, the engine keeps running and the output crossfades to dry.
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParameter; }
    bool supportsDoublePrecisionProcessing() const override { return true; }

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Superalloy 3"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    juce::AudioProcessorValueTreeState apvts;
    static juce::StringArray metalNames();
    static juce::StringArray slopeNames();                  // Off, 12, 18, 24 dB/oct

    // Meters for the editor (written by the audio thread, read on the message thread)
    float takeGainReductionPeak() noexcept { return grPeak.exchange (0.0f); }   // dB, highest since the last read
    float windingTemperature() const noexcept { return tempNow.load(); }        // °C, the active winding
    bool externalKeyPresent() const noexcept { return keyPresent.load(); }       // a sidechain bus with channels
    int oversamplingFactor() const noexcept { return osFactor.load(); }
    int eqLatencySamples() const noexcept { return eqLatency.load(); }
    double latencySeconds() const noexcept { return s3::detector::kLatencySeconds; }

    // The editor's width (its height follows the aspect ratio); saved with the session.
    int getEditorWidth() const noexcept { return editorWidth.load(); }
    void setEditorWidth (int w) noexcept { editorWidth.store (w); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    template <typename Sample>
    void processSamples (juce::AudioBuffer<Sample>& buffer, bool forceBypass);
    s3::EngineSettings readSettings() const noexcept;

    std::atomic<float>* metalParam = nullptr;
    std::atomic<float>* driveParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* bypassRaw = nullptr;
    std::atomic<float>* keyParam = nullptr;
    std::atomic<float>* listenParam = nullptr;
    std::atomic<float>* hpSlopeParam = nullptr;
    std::atomic<float>* hpFreqParam = nullptr;
    std::atomic<float>* lpSlopeParam = nullptr;
    std::atomic<float>* lpFreqParam = nullptr;
    std::atomic<float>* bellFreqParam = nullptr;
    std::atomic<float>* bellGainParam = nullptr;
    std::atomic<float>* bellQParam = nullptr;
    std::atomic<float>* eqParam = nullptr;
    juce::AudioParameterBool* bypassParameter = nullptr;

    s3::Engine engine;
    S2Stage eq;
    int numChannels = 2, maxBlock = 0, latency = 0;
    std::vector<std::vector<double>> rawBuf, mainBuf, keyBuf, outBuf;

    // dry path delayed by the latency, so bypass is time-aligned and bit-exact
    std::vector<std::vector<double>> dryDelay;
    int delayPos = 0;

    // true bypass: 40 ms crossfade at the host rate; settled = exactly dry or exactly wet
    bool bypassTarget = false;
    double bypassMix = 0.0, bypassFrom = 0.0;
    int bypassLen = 1, bypassPos = -1;

    std::atomic<float> grPeak { 0.0f }, tempNow { 25.0f };
    std::atomic<bool> keyPresent { false };
    std::atomic<int> osFactor { 1 }, eqLatency { 0 };
    std::atomic<int> editorWidth { 1000 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Superalloy3AudioProcessor)
};
