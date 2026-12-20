/*
  ==============================================================================
    Superalloy 3 — hostcheckSuperalloy3.cpp
    End-to-end check of the BUILT plugin binary, loaded the way a DAW loads it
    (JUCE's VST3 host), driven only through its exported parameters and buses.

      1. The plugin loads and exports its 13 parameters with their defaults
         (Metal Copper, Drive 0 dB = ONSET, Output 0 dB, Key Internal), and the
         host recognises Bypass as the plugin's bypass parameter (VST3 kIsBypass).
      2. Latency: 46.4 ms reported at every rate.
      3. At rest (below the GR floor) the output equals the input delayed by the
         latency, bit for bit.
      4. Compression through the host: a steady 0 dBFS 100 Hz sine gives the
         static curve's GR at Drive +12 and +24 (2.09 / 8.62 dB).
      5. Metal reaches the DSP: copper's eddy screening lets 10 kHz through with
         less GR than René 41 at the same low-frequency GR.
      6. Bypass On: after the 40 ms crossfade the output equals the input,
         delayed by exactly the reported latency, bit for bit. Bypass Off: the
         output is identical to a second instance that was never bypassed, and
         neither fade clicks. Metal changes while compressing do not click.
      7. Saved state recalls Metal, Drive, Bypass and the sidechain settings.
      8. Sidechain bus: Key External follows the sidechain input; a silent or
         absent sidechain gives no GR (bit-exact). SC Listen outputs the filtered
         key, bit-exact against the engine's own sidechain EQ.
      9. Output is a pure gain.
     10. EQ (v0.2): with no gain reduction, EQ On is Superalloy 2 at Gate Below,
         bit for bit, for the same metal (compared against the Superalloy 2 VST3
         itself when its path is given); switching EQ on mid-stream is click-free
         and lands exactly on an instance that had EQ on from the start; with EQ
         On the compression is unchanged.

    Usage: hostcheckSuperalloy3 <path/to/Superalloy 3.vst3> [<path/to/Superalloy 2.vst3>]
    Exit code 0 = all checks passed.
  ==============================================================================
*/
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "ConsoleUtf8.h"
#include "../Source/S3Dsp.h"
#include "../Source/S3Physics.h"

namespace
{
    int failures = 0;
    using Sig = std::vector<std::vector<double>>;
    constexpr double kTwoPi = 2.0 * juce::MathConstants<double>::pi;

    void check (bool ok, const char* what, const juce::String& detail)
    {
        std::printf ("  [%s] %s  %s\n", ok ? "PASS" : "FAIL", what, detail.toRawUTF8());
        std::fflush (stdout);
        if (! ok) ++failures;
    }

    juce::AudioProcessorParameter* findParam (juce::AudioPluginInstance& p, const juce::String& name)
    {
        for (auto* q : p.getParameters())
            if (q->getName (64) == name)
                return q;
        return nullptr;
    }

    // set a parameter by its real value, through the host's normalised value
    void setReal (juce::AudioPluginInstance& p, const juce::String& name, float realValue, float lo, float hi)
    {
        if (auto* q = findParam (p, name))
            q->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (realValue - lo) / (hi - lo)));
    }
    void setChoice (juce::AudioPluginInstance& p, const juce::String& name, int index)
    {
        if (auto* q = findParam (p, name))
            q->setValueNotifyingHost ((float) index / (float) juce::jmax (1, q->getNumSteps() - 1));
    }

    double curveGr (double driveDb)
    {
        const double h = s3::curve::onsetField() * std::pow (10.0, driveDb / 20.0);
        return s3::curve::grFromM (s3::curve::mFromH (h));
    }

    // Two independent channels of band-limited pink noise at `rmsDb` dBFS RMS
    Sig makeNoise (int n, double fs, unsigned seed, double rmsDb)
    {
        Sig out (2, std::vector<double> ((size_t) n, 0.0));
        std::mt19937_64 rng (seed);
        std::uniform_real_distribution<double> ph (0.0, kTwoPi);
        for (auto& ch : out)
        {
            constexpr int kTones = 400;
            for (int k = 0; k < kTones; ++k)
            {
                const double f = 20.0 * std::pow (18000.0 / 20.0, (double) k / (kTones - 1));
                const double p = ph (rng), w = kTwoPi * f / fs, c = std::cos (w), s1 = std::sin (w);
                double re = std::cos (p), im = std::sin (p);
                for (auto& v : ch) { v += re; const double nre = re * c - im * s1; im = re * s1 + im * c; re = nre; }
            }
            double ss = 0; for (auto v : ch) ss += v * v;
            const double k = std::pow (10.0, rmsDb / 20.0) / std::sqrt (ss / n);
            for (auto& v : ch) v *= k;
        }
        return out;
    }

    Sig makeSine (int n, double fs, double f, double amp, double fadeSeconds = 0.1)
    {
        Sig s (2, std::vector<double> ((size_t) n));
        const int nf = (int) (fadeSeconds * fs);
        for (int i = 0; i < n; ++i)
        {
            const double w = i < nf ? 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * i / nf) : 1.0;
            s[0][(size_t) i] = s[1][(size_t) i] = w * amp * std::sin (kTwoPi * f * i / fs);
        }
        return s;
    }

    template <typename Sample>
    void quantise (Sig& s) { for (auto& c : s) for (auto& v : c) v = (double) (Sample) v; }

    // one host block; main = 2 channels, key (optional) = channels 2 and 3 of the buffer
    template <typename Sample>
    void runBlock (juce::AudioPluginInstance& p, const Sig& in, const Sig* key, Sig& out, int start, int n)
    {
        const int chans = juce::jmax (2, juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()));
        juce::AudioBuffer<Sample> buf (chans, n);
        buf.clear();
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample (c, i, (Sample) in[(size_t) c][(size_t) (start + i)]);
        if (key != nullptr && p.getTotalNumInputChannels() >= 4)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    buf.setSample (2 + c, i, (Sample) (*key)[(size_t) c][(size_t) (start + i)]);
        juce::MidiBuffer midi;
        p.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                out[(size_t) c][(size_t) (start + i)] = (double) buf.getSample (c, i);
    }

    template <typename Sample>
    Sig runAll (juce::AudioPluginInstance& p, const Sig& in, int block, const Sig* key = nullptr)
    {
        const int n = (int) in[0].size();
        Sig out (2, std::vector<double> ((size_t) n));
        for (int start = 0; start < n; start += block)
            runBlock<Sample> (p, in, key, out, start, std::min (block, n - start));
        return out;
    }

    double maxAbsDiff (const Sig& a, const Sig& b, int from, int to, int lag = 0)
    {
        double m = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = std::max (from, lag); i < to; ++i)
                m = std::max (m, std::abs (a[(size_t) c][(size_t) i] - b[(size_t) c][(size_t) (i - lag)]));
        return m;
    }

    double maxStep (const Sig& a, int from, int to)
    {
        double m = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = std::max (1, from); i < to; ++i)
                m = std::max (m, std::abs (a[(size_t) c][(size_t) i] - a[(size_t) c][(size_t) (i - 1)]));
        return m;
    }

    // least-squares amplitude of frequency f in x[from, to)
    double amplitude (const std::vector<double>& x, int from, int to, double fs, double f)
    {
        double ss = 0, sc = 0, s2 = 0, c2 = 0, cs = 0;
        for (int i = from; i < to; ++i)
        {
            const double ph = kTwoPi * f * i / fs, s = std::sin (ph), c = std::cos (ph);
            ss += x[(size_t) i] * s; sc += x[(size_t) i] * c; s2 += s * s; c2 += c * c; cs += s * c;
        }
        const double det = s2 * c2 - cs * cs, A = (ss * c2 - sc * cs) / det, B = (sc * s2 - ss * cs) / det;
        return std::sqrt (A * A + B * B);
    }

    std::unique_ptr<juce::AudioPluginInstance> load (juce::VST3PluginFormat& fmt, const juce::PluginDescription& d,
                                                     double fs, int block, bool dbl, bool sidechain = false,
                                                     const std::function<void (juce::AudioPluginInstance&)>& setup = {})
    {
        juce::String err;
        auto p = fmt.createInstanceFromDescription (d, fs, block, err);
        if (p == nullptr) { std::printf ("  load failed: %s\n", err.toRawUTF8()); return nullptr; }
        if (sidechain)
        {
            auto layout = p->getBusesLayout();
            if (layout.inputBuses.size() > 1)
            {
                layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
                p->setBusesLayout (layout);
            }
        }
        if (dbl) p->setProcessingPrecision (juce::AudioProcessor::doublePrecision);
        if (setup) setup (*p);
        p->prepareToPlay (fs, block);
        return p;
    }

    template <typename Sample>
    void runSuite (juce::VST3PluginFormat& fmt, const juce::PluginDescription& desc, double fs, int block,
                   const juce::PluginDescription* s2desc)
    {
        const bool dbl = std::is_same_v<Sample, double>;
        std::printf ("\n%.1f kHz, block %d, %s precision\n", fs / 1000.0, block, dbl ? "double" : "single");

        auto a = load (fmt, desc, fs, block, dbl);
        if (a == nullptr) { check (false, "Plugin loads", "createInstanceFromDescription failed"); return; }
        if (dbl && ! a->isUsingDoublePrecision()) { std::printf ("  (host path is single precision only; skipped)\n"); return; }

        // ---- 1. parameters
        const juce::StringArray names { "Metal", "Drive", "Output", "Bypass", "Key", "SC Listen", "SC HP Slope", "SC HP Freq",
                                        "SC LP Slope", "SC LP Freq", "SC Bell Freq", "SC Bell Gain", "SC Bell Q", "EQ" };
        bool all = a->getParameters().size() == names.size();
        for (auto& nm : names) all = all && findParam (*a, nm) != nullptr;
        check (all, "Exports Metal, Drive, Output, Bypass, Key, SC Listen, the SC EQ and EQ", juce::String (a->getParameters().size()) + " parameters");
        if (! all) return;
        auto* bypA = a->getBypassParameter();
        check (bypA != nullptr && bypA->getName (64) == "Bypass", "Host sees Bypass as the plugin's bypass (VST3 kIsBypass)", bypA != nullptr ? bypA->getName (64) : "none");
        const auto metalText = findParam (*a, "Metal")->getCurrentValueAsText(), driveText = findParam (*a, "Drive")->getCurrentValueAsText();
        check (metalText.startsWith ("Copper") && driveText == "0.00 dB" && findParam (*a, "Output")->getCurrentValueAsText() == "0.00 dB"
                   && findParam (*a, "Key")->getCurrentValueAsText() == "Internal" && findParam (*a, "SC HP Slope")->getCurrentValueAsText() == "Off"
                   && findParam (*a, "EQ")->getValue() < 0.5f,
               "Defaults: Copper, Drive 0 dB (ONSET), Output 0 dB, Key Internal, SC EQ off, EQ off", metalText + " / " + driveText);
        if (bypA == nullptr) return;

        // ---- 2. latency
        const int L = a->getLatencySamples();
        check (L == (int) std::lround (s3::detector::kLatencySeconds * fs), "Reports 46.4 ms latency",
               juce::String (L) + " samples = " + juce::String (1000.0 * L / fs, 3) + " ms");

        // ---- 3. null at rest
        {
            auto in = makeNoise ((int) (1.0 * fs), fs, 7u, -60.0); quantise<Sample> (in);
            auto out = runAll<Sample> (*a, in, block);
            const double d = maxAbsDiff (out, in, L, (int) in[0].size(), L);
            check (d == 0.0, "At rest (-60 dBFS, Drive 0): output == input delayed, bit for bit", "max |out - in| = " + juce::String (d));
        }

        // ---- 4. compression through the host
        auto staticGr = [&] (double driveDb, int metalIndex)
        {
            auto p = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q)
            {
                setReal (q, "Drive", (float) driveDb, -24.0f, 24.0f);
                setChoice (q, "Metal", metalIndex);
            });
            const int n = (int) (1.2 * fs);
            auto in = makeSine (n, fs, 100.0, 1.0); quantise<Sample> (in);
            auto out = runAll<Sample> (*p, in, block);
            const int w = (int) (0.2 * fs);
            return -20.0 * std::log10 (amplitude (out[0], n - w, n, fs, 100.0) / amplitude (in[0], n - w - L, n - L, fs, 100.0));
        };
        const double g12 = staticGr (12.0, 11), g24 = staticGr (24.0, 11);
        check (std::abs (g12 - curveGr (12.0)) < 0.01 && std::abs (g24 - curveGr (24.0)) < 0.01,
               "0 dBFS 100 Hz sine: GR at Drive +12 / +24 on the static curve",
               juce::String (g12, 3) + " / " + juce::String (g24, 3) + " dB (curve " + juce::String (curveGr (12.0), 3) + " / " + juce::String (curveGr (24.0), 3) + ")");

        // ---- 5. Metal reaches the DSP: eddy screening at 10 kHz
        auto hfGr = [&] (int metalIndex)
        {
            auto p = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q)
            {
                setReal (q, "Drive", 12.0f, -24.0f, 24.0f);
                setChoice (q, "Metal", metalIndex);
            });
            const int n = (int) (1.2 * fs);
            auto in = makeSine (n, fs, 100.0, 0.97);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) in[(size_t) c][(size_t) i] += 0.01 * std::sin (kTwoPi * 10000.0 * i / fs);
            quantise<Sample> (in);
            auto out = runAll<Sample> (*p, in, block);
            const int w = (int) (0.2 * fs);
            return -20.0 * std::log10 (amplitude (out[0], n - w, n, fs, 10000.0) / amplitude (in[0], n - w - L, n - L, fs, 10000.0));
        };
        const double cu = hfGr (2), rene = hfGr (14);
        check (cu < rene - 0.5, "Metal reaches the DSP: 10 kHz GR, Copper < René 41 (eddy screening)",
               juce::String (cu, 3) + " dB vs " + juce::String (rene, 3) + " dB");

        // ---- 6/7. bypass, metal changes, state
        {
            auto setup = [&] (juce::AudioPluginInstance& q) { setReal (q, "Drive", 18.0f, -24.0f, 24.0f); };
            auto b = load (fmt, desc, fs, block, dbl, false, setup);     // under test
            auto r = load (fmt, desc, fs, block, dbl, false, setup);     // reference: never bypassed
            const int n = (int) (4.0 * fs);
            auto in = makeNoise (n, fs, 2026u, -14.0); quantise<Sample> (in);
            Sig ob (2, std::vector<double> ((size_t) n)), orf = ob;
            const int fade = (int) std::lround (0.040 * fs);
            auto blockStart = [block] (double t) { return ((int) t / block) * block; };
            const int t1 = blockStart (fs), t2 = blockStart (2.0 * fs), t3 = blockStart (3.0 * fs), tState = blockStart (2.5 * fs);
            std::unique_ptr<juce::AudioPluginInstance> c;
            for (int start = 0; start < n; start += block)
            {
                const int len = std::min (block, n - start);
                if (start == t1) for (auto* p : { b.get(), r.get() }) setChoice (*p, "Metal", 14);   // René 41, while compressing
                if (start == t2) b->getBypassParameter()->setValueNotifyingHost (1.0f);
                if (start == t3) b->getBypassParameter()->setValueNotifyingHost (0.0f);
                if (start == tState)
                {
                    for (auto* p : { b.get(), r.get() }) setChoice (*p, "SC HP Slope", 2);   // both, so they stay comparable
                    juce::MemoryBlock state;
                    b->getStateInformation (state);
                    juce::String err;
                    c = fmt.createInstanceFromDescription (desc, fs, block, err);
                    if (c != nullptr) c->setStateInformation (state.getData(), (int) state.getSize());
                }
                runBlock<Sample> (*b, in, nullptr, ob, start, len);
                runBlock<Sample> (*r, in, nullptr, orf, start, len);
            }
            const double byp = maxAbsDiff (ob, in, t2 + fade + block, t3, L);
            check (byp == 0.0, "Bypass On: output == input delayed by the latency, bit for bit", "max |out - in| = " + juce::String (byp));
            const double re = maxAbsDiff (ob, orf, t3 + fade + block, n);
            check (re == 0.0, "Bypass Off: identical to an instance never bypassed", "max |diff| = " + juce::String (re));
            const double stepFade = std::max ({ maxStep (ob, t1 - block, t1 + fade + 2 * block), maxStep (ob, t2 - block, t2 + fade + 2 * block),
                                                maxStep (ob, t3 - block, t3 + fade + 2 * block) });
            const double stepRef = std::max (maxStep (orf, (int) (0.3 * fs), n), maxStep (in, 0, n));
            check (stepFade <= stepRef * 1.05, "No click on a Metal change, entering or leaving bypass",
                   "max step in fades " + juce::String (stepFade, 5) + " vs programme " + juce::String (stepRef, 5));

            if (c != nullptr)
            {
                auto* bc = c->getBypassParameter();
                const bool ok = bc != nullptr && bc->getValue() >= 0.5f && findParam (*c, "Metal")->getCurrentValueAsText().contains ("41")
                             && findParam (*c, "Drive")->getCurrentValueAsText() == "+18.00 dB"
                             && findParam (*c, "SC HP Slope")->getCurrentValueAsText().startsWith ("18");
                check (ok, "Saved state recalls Metal, Drive, Bypass and the SC EQ",
                       findParam (*c, "Metal")->getCurrentValueAsText() + " / " + findParam (*c, "Drive")->getCurrentValueAsText()
                       + " / HP " + findParam (*c, "SC HP Slope")->getCurrentValueAsText() + " / Bypass " + juce::String (bc != nullptr ? bc->getValue() : -1.0f, 0));
                if (dbl) c->setProcessingPrecision (juce::AudioProcessor::doublePrecision);
                c->prepareToPlay (fs, block);
                Sig in1 (2, std::vector<double> (in[0].begin(), in[0].begin() + (int) fs));
                in1[1].assign (in[1].begin(), in[1].begin() + (int) fs);
                auto oc = runAll<Sample> (*c, in1, block);
                const int Lc = c->getLatencySamples();
                const double d = maxAbsDiff (oc, in1, Lc, (int) fs, Lc);
                check (d == 0.0, "Recalled instance is bypassed from its first sample", "max |out - in| = " + juce::String (d));
            }
            else
                check (false, "Saved state recalls Metal, Drive, Bypass and the SC EQ", "could not create a third instance");
        }

        // ---- 8. sidechain bus, Key External, SC Listen
        {
            auto ext = [&] (juce::AudioPluginInstance& q) { setChoice (q, "Key", 1); setReal (q, "Drive", 12.0f, -24.0f, 24.0f); setChoice (q, "Metal", 14); };
            auto s = load (fmt, desc, fs, block, dbl, true, ext);
            check (s != nullptr && s->getTotalNumInputChannels() == 4, "Sidechain bus: stereo main + stereo sidechain accepted",
                   s != nullptr ? juce::String (s->getTotalNumInputChannels()) + " input channels" : juce::String ("no instance"));
            if (s != nullptr && s->getTotalNumInputChannels() == 4)
            {
                const int n = (int) (1.2 * fs);
                auto main = makeSine (n, fs, 1000.0, 0.01, 0.0); quantise<Sample> (main);
                auto key = makeSine (n, fs, 100.0, 1.0); quantise<Sample> (key);
                auto out = runAll<Sample> (*s, main, block, &key);
                const int w = (int) (0.2 * fs);
                const double gr = -20.0 * std::log10 (amplitude (out[0], n - w, n, fs, 1000.0) / amplitude (main[0], n - w - L, n - L, fs, 1000.0));
                check (std::abs (gr - curveGr (12.0)) < 0.01, "Key External: a 0 dBFS sidechain compresses a -40 dBFS main (René 41, Drive +12)",
                       juce::String (gr, 3) + " dB (curve " + juce::String (curveGr (12.0), 3) + ")");

                auto s2 = load (fmt, desc, fs, block, dbl, true, ext);
                auto loud = makeSine (n, fs, 100.0, 1.0, 0.0); quantise<Sample> (loud);
                Sig silent (2, std::vector<double> ((size_t) n, 0.0));
                auto o2 = runAll<Sample> (*s2, loud, block, &silent);
                const double d2 = maxAbsDiff (o2, loud, L, n, L);
                check (d2 == 0.0, "Key External, silent sidechain: no GR on a 0 dBFS main, bit for bit", "max |out - in| = " + juce::String (d2));
            }
            auto noBus = load (fmt, desc, fs, block, dbl, false, ext);
            if (noBus != nullptr)
            {
                const int n = (int) (0.8 * fs);
                auto loud = makeSine (n, fs, 100.0, 1.0, 0.0); quantise<Sample> (loud);
                auto o3 = runAll<Sample> (*noBus, loud, block);
                const double d3 = maxAbsDiff (o3, loud, L, n, L);
                check (d3 == 0.0, "Key External with the sidechain bus off: no GR, bit for bit", "max |out - in| = " + juce::String (d3));
            }

            // SC Listen: the filtered key (internal), against the engine's own SC EQ, delayed by the latency
            auto lis = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q)
            {
                setChoice (q, "SC Listen", 1);
                setChoice (q, "SC HP Slope", 3);                  // 24 dB/oct at the default 80 Hz
            });
            if (lis != nullptr)
            {
                const int n = (int) (0.8 * fs);
                auto in = makeNoise (n, fs, 99u, -20.0); quantise<Sample> (in);
                auto out = runAll<Sample> (*lis, in, block);
                s3::dsp::SidechainEQ ref; ref.prepare (fs);
                s3::dsp::SidechainSettings st; st.hpSlope = 3; st.hpFreq = 80.0; ref.configure (st);
                Sig expect (2, std::vector<double> ((size_t) n, 0.0));
                for (int c = 0; c < 2; ++c)
                {
                    ref.reset();
                    for (int i = 0; i < n; ++i) expect[(size_t) c][(size_t) i] = (double) (Sample) ref.process (in[(size_t) c][(size_t) i]);
                }
                const double d = maxAbsDiff (out, expect, L, n, L);
                check (d == 0.0, "SC Listen: output == SC-EQ'd key (HP 24 dB/oct, 80 Hz), delayed, bit for bit", "max |diff| = " + juce::String (d));
            }
        }

        // ---- 9. Output is a pure gain
        {
            auto o = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q) { setChoice (q, "Metal", 0); setReal (q, "Output", 6.0f, -12.0f, 18.0f); });
            const int n = (int) (0.5 * fs);
            auto in = makeSine (n, fs, 1000.0, 0.25, 0.0); quantise<Sample> (in);
            auto out = runAll<Sample> (*o, in, block);
            const int w = (int) (0.2 * fs);
            const double gdb = 20.0 * std::log10 (amplitude (out[0], n - w, n, fs, 1000.0) / amplitude (in[0], n - w - L, n - L, fs, 1000.0));
            check (std::abs (gdb - 6.0) < 1e-3, "Output +6 dB is a pure gain (superconductor)", juce::String (gdb, 5) + " dB");
        }

        // ---- 10. EQ: Superalloy 2 at Gate Below, full sound
        {
            const int n = (int) (1.5 * fs);
            auto prog = makeNoise (n, fs, 404u, -10.0);                 // loud enough to make S2's harmonics
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    prog[(size_t) c][(size_t) i] += 0.35 * std::sin (kTwoPi * 997.0 * i / fs);
            quantise<Sample> (prog);
            Sig silent (2, std::vector<double> ((size_t) n, 0.0));

            if (s2desc != nullptr)
            {
                double worst = 0.0; juce::String detail;
                for (int m : { 2, 6, 11, 14 })
                {
                    auto s3i = load (fmt, desc, fs, block, dbl, true, [&] (juce::AudioPluginInstance& q)
                    {
                        setChoice (q, "Key", 1);                         // silent external key: no GR at any level
                        setChoice (q, "Metal", m);
                        setChoice (q, "EQ", 1);
                    });
                    auto s2i = load (fmt, *s2desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q)
                    {
                        setChoice (q, "Metal", m);
                        setChoice (q, "Gate", 0);                        // Below
                    });
                    if (s3i == nullptr || s2i == nullptr) { worst = 1.0; detail = "could not load both plugins"; break; }
                    auto o3 = runAll<Sample> (*s3i, prog, block, &silent);
                    auto o2 = runAll<Sample> (*s2i, prog, block);
                    const int L3 = s3i->getLatencySamples(), L2 = s2i->getLatencySamples();
                    const double d = maxAbsDiff (o3, o2, L3, n, L3 - L2);
                    if (d >= worst) { worst = d; detail = findParam (*s3i, "Metal")->getCurrentValueAsText().upToFirstOccurrenceOf (" ", false, false)
                                                         + ": max |S3 - S2| = " + juce::String (d) + " (S3 " + juce::String (L3) + ", S2 " + juce::String (L2) + " samples)"; }
                }
                check (worst == 0.0, "EQ On, no GR: output == Superalloy 2 at Gate Below, bit for bit (4 metals)", detail);
            }
            else
                std::printf ("  (Superalloy 2 VST3 not given: S2 comparison skipped)\n");

            // switching EQ on mid-stream: click-free, then exactly an instance that had EQ on from the start
            auto onFromStart = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q) { setChoice (q, "EQ", 1); setReal (q, "Drive", 12.0f, -24.0f, 24.0f); });
            auto switched    = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q) { setReal (q, "Drive", 12.0f, -24.0f, 24.0f); });
            Sig oa (2, std::vector<double> ((size_t) n)), ob = oa;
            const int tOn = ((int) (0.6 * fs) / block) * block, fade = (int) std::lround (0.040 * fs);
            for (int start = 0; start < n; start += block)
            {
                const int len = std::min (block, n - start);
                if (start == tOn) setChoice (*switched, "EQ", 1);
                runBlock<Sample> (*onFromStart, prog, nullptr, oa, start, len);
                runBlock<Sample> (*switched, prog, nullptr, ob, start, len);
            }
            // the switch happens at the compressor's input, so it reaches the output up to one latency later
            const int Lsw = switched->getLatencySamples();
            const int from = tOn + Lsw + fade + block, tenth = (int) (0.1 * fs);
            const double land = maxAbsDiff (ob, oa, from, n);
            const double early = maxAbsDiff (ob, oa, from, from + tenth), late = maxAbsDiff (ob, oa, n - tenth, n);
            // Single precision: bit-identical. Double: the difference path's filters remember the
            // 40 ms fade and forget it exponentially, so what is left is rounding, and shrinking.
            if (dbl)
                check (land <= 1.0e-12 && late <= early, "EQ switched on mid-stream: equal to EQ on from the start once the fade is out (below 1e-12, decaying)",
                       "max |diff| = " + juce::String (land) + ", first 100 ms " + juce::String (early) + ", last 100 ms " + juce::String (late));
            else
                check (land == 0.0, "EQ switched on mid-stream: identical to EQ on from the start once the fade is out", "max |diff| = " + juce::String (land));
            const double stepFade = maxStep (ob, tOn, tOn + Lsw + fade + 2 * block), stepProg = std::max (maxStep (oa, (int) (0.2 * fs), n), maxStep (prog, 0, n));
            check (stepFade <= stepProg * 1.05, "No click switching EQ on", "max step " + juce::String (stepFade, 5) + " vs programme " + juce::String (stepProg, 5));

            // compression unchanged with EQ On (the detector keys from the raw input)
            auto c1 = load (fmt, desc, fs, block, dbl, false, [&] (juce::AudioPluginInstance& q) { setChoice (q, "EQ", 1); setChoice (q, "Metal", 11); setReal (q, "Drive", 12.0f, -24.0f, 24.0f); });
            const int ns = (int) (1.2 * fs);
            auto sine = makeSine (ns, fs, 100.0, 1.0); quantise<Sample> (sine);
            auto os = runAll<Sample> (*c1, sine, block);
            const int w = (int) (0.2 * fs);
            const double grEq = -20.0 * std::log10 (amplitude (os[0], ns - w, ns, fs, 100.0) / amplitude (sine[0], ns - w - L, ns - L, fs, 100.0));
            check (std::abs (grEq - curveGr (12.0)) < 0.02, "EQ On: 0 dBFS 100 Hz at Drive +12 still on the curve (Inconel 718)",
                   juce::String (grEq, 3) + " dB (curve " + juce::String (curveGr (12.0), 3) + "; S2's curve at 100 Hz is within 0.01 dB)");
        }
    }
}

int main (int argc, char** argv)
{
    superalloy::tools::useUtf8Console();
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::printf ("usage: hostcheckSuperalloy3 <Superalloy 3.vst3> [<Superalloy 2.vst3>]\n"); return 2; }
    const juce::String path = juce::File (juce::String (argv[1])).getFullPathName();

    juce::VST3PluginFormat fmt;
    juce::OwnedArray<juce::PluginDescription> types;
    fmt.findAllTypesForFile (types, path);
    std::printf ("Superalloy 3 host check: %s\n", path.toRawUTF8());
    check (types.size() == 1, "VST3 found and described", types.isEmpty() ? juce::String ("no types")
                                                          : types[0]->name + " " + types[0]->version + " by " + types[0]->manufacturerName);
    if (types.isEmpty()) return 1;

    juce::OwnedArray<juce::PluginDescription> s2types;
    if (argc > 2)
    {
        const juce::String s2path = juce::File (juce::String (argv[2])).getFullPathName();
        fmt.findAllTypesForFile (s2types, s2path);
        check (s2types.size() == 1, "Superalloy 2 VST3 found (EQ reference)", s2types.isEmpty() ? juce::String ("no types")
                                    : s2types[0]->name + " " + s2types[0]->version);
    }
    const juce::PluginDescription* s2 = s2types.isEmpty() ? nullptr : s2types[0];

    runSuite<float>  (fmt, *types[0], 44100.0, 441, s2);
    runSuite<float>  (fmt, *types[0], 96000.0, 512, s2);
    runSuite<double> (fmt, *types[0], 48000.0, 480, s2);
    runSuite<float>  (fmt, *types[0], 352800.0, 512, s2);
    runSuite<double> (fmt, *types[0], 352800.0, 512, s2);

    std::printf ("\nRESULT: %s (%d failure%s)\n", failures == 0 ? "ALL CHECKS PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
