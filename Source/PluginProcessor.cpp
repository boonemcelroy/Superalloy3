/*
  ==============================================================================
    Superalloy 3 — PluginProcessor.cpp
  ==============================================================================
*/
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Logarithmic parameter range (frequency, Q): equal travel per octave.
    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float start, float end, float n) { return start * std::pow (end / start, n); },
                 [] (float start, float end, float v) { return std::log (v / start) / std::log (end / start); },
                 [] (float start, float end, float v) { return juce::jlimit (start, end, v); } };
    }

    juce::String hzText (float v, int)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz"
                            : juce::String (juce::roundToInt (v)) + " Hz";
    }
    juce::String dbText (float v, int)
    {
        const juce::String mag (std::abs (v), 2);
        return (v > 0.0f ? "+" : (v < 0.0f ? juce::String::fromUTF8 ("\xE2\x88\x92") : juce::String())) + mag + " dB";
    }
}

//==============================================================================
juce::StringArray Superalloy3AudioProcessor::metalNames()
{
    juce::StringArray names;
    for (const auto& m : s3::kMetals)
        names.add (juce::String::fromUTF8 (m.menuName));
    return names;
}

juce::StringArray Superalloy3AudioProcessor::slopeNames()
{
    return { "Off", "12 dB/oct", "18 dB/oct", "24 dB/oct" };
}

juce::AudioProcessorValueTreeState::ParameterLayout Superalloy3AudioProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const auto db = AudioParameterFloatAttributes().withStringFromValueFunction (dbText).withLabel ("dB");
    const auto hz = AudioParameterFloatAttributes().withStringFromValueFunction (hzText).withLabel ("Hz");

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "metal", 1 }, "Metal", metalNames(), s3::kDefaultMetal));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "drive", 1 }, "Drive",
                                                       NormalisableRange<float> ((float) s3::drive::kMinDb, (float) s3::drive::kMaxDb, 0.01f), 0.0f, db));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Output",
                                                       NormalisableRange<float> (-12.0f, 18.0f, 0.01f), 0.0f, db));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", StringArray { "Internal", "External" }, 0));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "listen", 1 }, "SC Listen", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "hp_slope", 1 }, "SC HP Slope", slopeNames(), 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "hp_freq", 1 }, "SC HP Freq", logRange (20.0f, 1000.0f), 80.0f, hz));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "lp_slope", 1 }, "SC LP Slope", slopeNames(), 0));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "lp_freq", 1 }, "SC LP Freq", logRange (1000.0f, 20000.0f), 12000.0f, hz));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "bell_freq", 1 }, "SC Bell Freq", logRange (20.0f, 20000.0f), 1000.0f, hz));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "bell_gain", 1 }, "SC Bell Gain",
                                                       NormalisableRange<float> (-18.0f, 18.0f, 0.01f), 0.0f, db));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "bell_q", 1 }, "SC Bell Q", logRange (0.3f, 10.0f), 1.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2); })));
    // v0.2: appended last, so every v0.1 parameter keeps its place
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "eq", 2 }, "EQ", false));
    return layout;
}

Superalloy3AudioProcessor::Superalloy3AudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "Superalloy3", createLayout())
{
    metalParam    = apvts.getRawParameterValue ("metal");
    driveParam    = apvts.getRawParameterValue ("drive");
    outputParam   = apvts.getRawParameterValue ("output");
    bypassRaw     = apvts.getRawParameterValue ("bypass");
    keyParam      = apvts.getRawParameterValue ("key");
    listenParam   = apvts.getRawParameterValue ("listen");
    hpSlopeParam  = apvts.getRawParameterValue ("hp_slope");
    hpFreqParam   = apvts.getRawParameterValue ("hp_freq");
    lpSlopeParam  = apvts.getRawParameterValue ("lp_slope");
    lpFreqParam   = apvts.getRawParameterValue ("lp_freq");
    bellFreqParam = apvts.getRawParameterValue ("bell_freq");
    bellGainParam = apvts.getRawParameterValue ("bell_gain");
    bellQParam    = apvts.getRawParameterValue ("bell_q");
    eqParam       = apvts.getRawParameterValue ("eq");
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));
    jassert (bypassParameter != nullptr);
}

//==============================================================================
void Superalloy3AudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    numChannels = juce::jlimit (1, 2, getMainBusNumOutputChannels());
    maxBlock = juce::jmax (1, samplesPerBlock);

    // EQ first: its latency is absorbed into the engine's main-path delay
    const int metal = juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load()));
    eq.prepare (sampleRate, numChannels, maxBlock, metal, eqParam->load() >= 0.5f);
    engine.prepare (sampleRate, numChannels, eq.latencySamples());
    latency = engine.latencySamples();
    osFactor.store (engine.oversamplingFactor());
    eqLatency.store (eq.latencySamples());

    rawBuf.assign ((size_t) numChannels, std::vector<double> ((size_t) maxBlock, 0.0));
    mainBuf.assign ((size_t) numChannels, std::vector<double> ((size_t) maxBlock, 0.0));
    outBuf.assign ((size_t) numChannels, std::vector<double> ((size_t) maxBlock, 0.0));
    keyBuf.assign (2, std::vector<double> ((size_t) maxBlock, 0.0));
    dryDelay.assign ((size_t) numChannels, std::vector<double> ((size_t) juce::jmax (1, latency), 0.0));
    delayPos = 0;

    bypassLen = juce::jmax (1, (int) std::lround (s3::Engine::kFadeSeconds * sampleRate));
    bypassTarget = bypassRaw->load() >= 0.5f;
    bypassMix = bypassTarget ? 1.0 : 0.0;
    bypassPos = -1;

    grPeak.store (0.0f);
    tempNow.store ((float) s3::temp::kToC (s3::temp::kAmbientK));
    setLatencySamples (latency);
}

void Superalloy3AudioProcessor::releaseResources() {}

void Superalloy3AudioProcessor::reset()
{
    eq.reset();
    engine.reset();
    for (auto& d : dryDelay)
        std::fill (d.begin(), d.end(), 0.0);
    delayPos = 0;
    bypassPos = -1;                                   // a reset settles any bypass fade
    bypassMix = bypassTarget ? 1.0 : 0.0;
}

bool Superalloy3AudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.getMainInputChannelSet() != out)
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

//==============================================================================
s3::EngineSettings Superalloy3AudioProcessor::readSettings() const noexcept
{
    s3::EngineSettings s;
    s.metal = juce::jlimit (0, s3::kNumMetals - 1, (int) std::lround (metalParam->load()));
    s.driveDb = (double) driveParam->load();
    s.outputDb = (double) outputParam->load();
    s.keyExternal = keyParam->load() >= 0.5f;
    s.listen = listenParam->load() >= 0.5f;
    s.sc.hpSlope = juce::jlimit (0, 3, (int) std::lround (hpSlopeParam->load()));
    s.sc.hpFreq = (double) hpFreqParam->load();
    s.sc.lpSlope = juce::jlimit (0, 3, (int) std::lround (lpSlopeParam->load()));
    s.sc.lpFreq = (double) lpFreqParam->load();
    s.sc.bellFreq = (double) bellFreqParam->load();
    s.sc.bellGainDb = (double) bellGainParam->load();
    s.sc.bellQ = (double) bellQParam->load();
    return s;
}

template <typename Sample>
void Superalloy3AudioProcessor::processSamples (juce::AudioBuffer<Sample>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;

    const int total = buffer.getNumSamples();
    auto mainIO = getBusBuffer (buffer, true, 0);           // in place: the main output uses the same channels
    const int numCh = juce::jmin (mainIO.getNumChannels(), numChannels);

    const Sample* keyPtr[2] = { nullptr, nullptr };
    int keyCh = 0;
    if (getBusCount (true) > 1)
        if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled())
        {
            auto sc = getBusBuffer (buffer, true, 1);
            keyCh = juce::jmin (2, sc.getNumChannels());
            for (int c = 0; c < keyCh; ++c) keyPtr[c] = sc.getReadPointer (c);
        }
    keyPresent.store (keyCh > 0);

    const auto settings = readSettings();
    const bool bypass = forceBypass || bypassRaw->load() >= 0.5f;
    const bool eqOn = eqParam->load() >= 0.5f;
    double peak = 0.0;

    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - start);
        const double* rp[2] = { nullptr, nullptr };
        double* mw[2] = { nullptr, nullptr };
        const double* mp[2] = { nullptr, nullptr };
        const double* kp[2] = { nullptr, nullptr };
        double* op[2] = { nullptr, nullptr };
        for (int ch = 0; ch < numCh; ++ch)
        {
            const Sample* src = mainIO.getReadPointer (ch, start);
            double* r = rawBuf[(size_t) ch].data();
            double* m = mainBuf[(size_t) ch].data();
            for (int i = 0; i < n; ++i) r[i] = m[i] = (double) src[i];
            rp[ch] = r;
            mw[ch] = m;
            mp[ch] = m;
            op[ch] = outBuf[(size_t) ch].data();
        }

        // EQ (in place on the main path); the detector keeps the raw input
        eq.process (mw, numCh, n, settings.metal, eqOn);
        for (int c = 0; c < keyCh; ++c)
        {
            double* k = keyBuf[(size_t) c].data();
            for (int i = 0; i < n; ++i) k[i] = (double) keyPtr[c][start + i];
            kp[c] = k;
        }

        engine.process (mp, keyCh > 0 ? kp : nullptr, keyCh, op, n, settings, rp);
        peak = std::max (peak, engine.meterGrPeakDb());

        // true bypass against the input delayed by the latency (exact copies of the input samples)
        if (bypass != bypassTarget)
        {
            bypassTarget = bypass;
            bypassFrom = bypassMix;
            bypassPos = 0;
        }
        int pos = delayPos;
        for (int i = 0; i < n; ++i)
        {
            double mix;
            if (bypassPos < 0)
                mix = bypassTarget ? 1.0 : 0.0;
            else
            {
                const double t = (double) (bypassPos + 1) / (double) bypassLen;
                bypassMix = bypassFrom + ((bypassTarget ? 1.0 : 0.0) - bypassFrom) * t;
                mix = bypassMix;
                if (++bypassPos >= bypassLen) { bypassPos = -1; bypassMix = mix = bypassTarget ? 1.0 : 0.0; }
            }
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto& line = dryDelay[(size_t) ch];
                const double dry = latency > 0 ? line[(size_t) pos] : rp[ch][i];
                if (latency > 0) line[(size_t) pos] = rp[ch][i];
                double& w = op[ch][i];
                if (mix >= 1.0)      w = dry;                         // settled bypass: exactly the (delayed) input
                else if (mix > 0.0)  w = w + mix * (dry - w);
            }
            if (latency > 0 && ++pos == latency) pos = 0;
        }
        delayPos = pos;

        for (int ch = 0; ch < numCh; ++ch)
        {
            Sample* dst = buffer.getWritePointer (ch, start);
            const double* w = op[ch];
            for (int i = 0; i < n; ++i) dst[i] = (Sample) w[i];
        }
    }

    for (int ch = numCh; ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, total);

    float prev = grPeak.load();
    const float p = (float) peak;
    while (p > prev && ! grPeak.compare_exchange_weak (prev, p)) {}
    tempNow.store ((float) engine.meterTempC());
}

void Superalloy3AudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processSamples (buffer, false);
}

void Superalloy3AudioProcessor::processBlock (juce::AudioBuffer<double>& buffer, juce::MidiBuffer&)
{
    processSamples (buffer, false);
}

void Superalloy3AudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processSamples (buffer, true);
}

void Superalloy3AudioProcessor::processBlockBypassed (juce::AudioBuffer<double>& buffer, juce::MidiBuffer&)
{
    processSamples (buffer, true);
}

//==============================================================================
juce::AudioProcessorEditor* Superalloy3AudioProcessor::createEditor()
{
    return new Superalloy3AudioProcessorEditor (*this);
}

void Superalloy3AudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("uiWidth", editorWidth.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void Superalloy3AudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            if (xml->hasAttribute ("uiWidth"))
                editorWidth.store (juce::jlimit (700, 1600, xml->getIntAttribute ("uiWidth", 1000)));
            // A parameter missing from the saved state takes its default, so a session
            // recalls exactly as saved even into an instance that was set otherwise.
            for (auto* p : getParameters())
                if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                    if (xml->getChildByAttribute ("id", rp->paramID) == nullptr)
                        rp->setValueNotifyingHost (rp->getDefaultValue());
        }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Superalloy3AudioProcessor();
}
