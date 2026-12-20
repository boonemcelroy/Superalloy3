/*
  ==============================================================================
    Superalloy 3 — S2Stage.cpp
    Superalloy 2 at Gate Below, as Superalloy 2 runs it. The oversampler set-up and
    the processed path below are Superalloy 2 v0.2.0's (PluginProcessor.cpp,
    prepareToPlay and processChunk step 1), unchanged.
  ==============================================================================
*/
#include "S2Stage.h"

int S2Stage::oversamplingLog2For (double sampleRate) noexcept
{
    int k = 0;
    while (k < 2 && sampleRate * (double) (1 << k) < 170000.0)
        ++k;
    return k;
}

std::shared_ptr<const superalloy::MetalBank> S2Stage::bankForRate (double sampleRate)
{
    // The bank (skin shelves, gate operating points, level matches) depends only on
    // the internal rate: built once per rate and shared by every instance.
    static std::mutex lock;
    static std::map<double, std::shared_ptr<const superalloy::MetalBank>> cache;
    const std::lock_guard<std::mutex> guard (lock);
    if (auto it = cache.find (sampleRate); it != cache.end())
        return it->second;
    auto b = std::make_shared<superalloy::MetalBank>();
    b->prepare (sampleRate);
    cache[sampleRate] = b;
    return b;
}

void S2Stage::prepare (double sampleRate, int numCh, int maxBlockSize, int metalIndex, bool eqOn)
{
    numChannels = juce::jmax (1, numCh);
    maxBlock = juce::jmax (1, maxBlockSize);
    osLog2 = oversamplingLog2For (sampleRate);

    oversampler.reset();
    latency = 0;
    if (osLog2 > 0)
    {
        // Superalloy 2's linear-phase half-band FIR stages: first stage flat to 0.455·fs,
        // stopbands −120 dB or deeper; the second stage's down filter is deepened until
        // the total latency is a whole number of host samples (no Thiran all-pass).
        for (int extra = 0; extra <= 40; ++extra)
        {
            auto os = std::make_unique<juce::dsp::Oversampling<double>> ((size_t) numChannels);
            for (int k = 0; k < osLog2; ++k)
            {
                const float tw = k == 0 ? 0.045f : 0.15f;
                const float down = k == osLog2 - 1 && k > 0 ? -120.0f - (float) extra : -120.0f;
                os->addOversamplingStage (juce::dsp::Oversampling<double>::filterHalfBandFIREquiripple,
                                          tw, -120.0f, tw, down);
            }
            os->setUsingIntegerLatency (false);
            const double l = os->getLatencyInSamples();
            oversampler = std::move (os);
            if (std::abs (l - std::round (l)) < 1.0e-9)
                break;
        }
        jassert (std::abs (oversampler->getLatencyInSamples() - std::round (oversampler->getLatencyInSamples())) < 1.0e-9);
        oversampler->initProcessing ((size_t) maxBlock);
        latency = (int) std::lround (oversampler->getLatencyInSamples());
    }

    bank = bankForRate (sampleRate * (double) (1 << osLog2));
    const int metal = juce::jlimit (0, superalloy::kNumMetals - 1, metalIndex);
    channels.assign ((size_t) numChannels, superalloy::Channel2 {});
    for (auto& c : channels)
        c.prepare (*bank, metal, kGatePosition);

    wet.setSize (numChannels, maxBlock, false, true, false);
    dryDelay.assign ((size_t) numChannels, std::vector<double> ((size_t) juce::jmax (1, latency), 0.0));
    delayPos = 0;

    fadeLen = juce::jmax (1, (int) std::lround (kFadeSeconds * sampleRate));
    target = eqOn;
    mix = eqOn ? 1.0 : 0.0;
    fadePos = -1;
}

void S2Stage::reset()
{
    for (auto& c : channels)
        c.reset();
    if (oversampler != nullptr)
        oversampler->reset();
    for (auto& d : dryDelay)
        std::fill (d.begin(), d.end(), 0.0);
    delayPos = 0;
    fadePos = -1;                                    // a reset settles any EQ fade
    mix = target ? 1.0 : 0.0;
}

void S2Stage::process (double* const* io, int numCh, int n, int metalIndex, bool eqOn) noexcept
{
    numCh = juce::jmin (numCh, numChannels);
    if (numCh <= 0 || n <= 0)
        return;

    const int metal = juce::jlimit (0, superalloy::kNumMetals - 1, metalIndex);
    for (auto& c : channels)
        c.select (metal, kGatePosition);              // Superalloy 2's own 40 ms crossfade

    // 1) Superalloy 2's processed path, at the internal rate
    for (int ch = 0; ch < numCh; ++ch)
        std::copy (io[ch], io[ch] + n, wet.getWritePointer (ch));
    if (oversampler != nullptr)
    {
        juce::dsp::AudioBlock<double> block (wet.getArrayOfWritePointers(), (size_t) numCh, 0, (size_t) n);
        auto up = oversampler->processSamplesUp (block);
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto& c = channels[(size_t) ch];
            double* d = up.getChannelPointer ((size_t) ch);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = c.process (d[i]);
        }
        oversampler->processSamplesDown (block);
    }
    else
    {
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto& c = channels[(size_t) ch];
            double* d = wet.getWritePointer (ch);
            for (int i = 0; i < n; ++i)
                d[i] = c.process (d[i]);
        }
    }

    // 2) the input delayed by the same latency (exact copies), in place in io
    if (latency > 0)
    {
        int pos = delayPos;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto& line = dryDelay[(size_t) ch];
            double* d = io[ch];
            pos = delayPos;
            for (int i = 0; i < n; ++i)
            {
                const double delayed = line[(size_t) pos];
                line[(size_t) pos] = d[i];
                d[i] = delayed;
                if (++pos == latency) pos = 0;
            }
        }
        delayPos = pos;
    }

    // 3) EQ: a 40 ms linear crossfade; settled, exactly one path
    if (eqOn != target)
    {
        target = eqOn;
        from = mix;
        fadePos = 0;
    }
    for (int i = 0; i < n; ++i)
    {
        double w;
        if (fadePos < 0)
            w = target ? 1.0 : 0.0;
        else
        {
            const double t = (double) (fadePos + 1) / (double) fadeLen;
            mix = from + ((target ? 1.0 : 0.0) - from) * t;
            w = mix;
            if (++fadePos >= fadeLen) { fadePos = -1; mix = w = target ? 1.0 : 0.0; }
        }
        for (int ch = 0; ch < numCh; ++ch)
        {
            const double s2 = wet.getSample (ch, i);
            double& y = io[ch][i];
            if (w >= 1.0)      y = s2;                          // settled On: exactly Superalloy 2
            else if (w > 0.0)  y = y + w * (s2 - y);            // fading
        }                                                       // settled Off: exactly the delayed input
    }
}
