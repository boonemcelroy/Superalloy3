/*
  ==============================================================================
    Superalloy 3 — Engine3.h
    The flux compressor, JUCE-free (the harness drives it directly).

    main in ─ delay D_main ─ up ×F ─ [ g · eddy screening ] − x ─ down ×F ─┐  (difference path)
             └──────────────── delay D_total ─────────────────────────────── + ─ Output
    key (raw input or external) ─ SC EQ ─ FIR Hilbert |x + jH{x}| ─ RC through the metal ─ field h
                                              h → Arrott–Noakes → g = µc/µr → eddy corners

    Alignment: the FIR Hilbert's envelope for key time t is ready at t + D_det
    (kernel half-length; the convolution itself adds no latency);
    the difference path applies g to audio time t at t + D_main + L_up; so
    D_det = D_main + L_up = D_total − L_down. At rest g = 1 exactly, every
    section is the identity, the difference is exactly zero, and the output is
    the input delayed by D_total, bit for bit.
    A stage ahead of the compression (the EQ) that delays the main input by P
    samples is absorbed: D_main and the dry delay are both shortened by P.
  ==============================================================================
*/
#pragma once

#include "S3Dsp.h"
#include <array>
#include <memory>

namespace s3
{
    struct EngineSettings
    {
        int metal = kDefaultMetal;
        double driveDb = 0.0;          // −24 … +24, ONSET = 0
        double outputDb = 0.0;         // −12 … +18
        bool keyExternal = false;
        bool listen = false;
        dsp::SidechainSettings sc;
    };

    //=========================================================================
    // Eddy screening (R2-1, R3-1): G = g · F(f; f_k/g) / F(f; f_k), as 48 first-order
    // sections (24 boosts, 24 cuts), each the identity at rest.
    class EddyTone
    {
    public:
        static constexpr int kSections = 2 * eddy::kTerms;

        void prepare (double internalRate, int channels, int updateInterval)
        {
            fs = internalRate; numCh = channels; U = std::max (1, updateInterval);
            states.assign ((size_t) numCh, {});
            lastX.assign ((size_t) numCh, 0.0);
            reset();
        }

        void reset()
        {
            for (auto& c : cur) c = Coef {};
            tgt = cur; step = {};
            remaining = 0; identity = true;
            for (auto& s : states) s = {};
            std::fill (lastX.begin(), lastX.end(), 0.0);
        }

        // Called every U internal samples. kneeHz = f_k at rest for this metal and temperature.
        void setTarget (double kneeHz, double g) noexcept
        {
            const bool targetIdentity = ! (g < 1.0) || ! (kneeHz > 0.0);
            if (targetIdentity && identity) return;                     // stay exactly on the identity
            if (identity) prime();                                      // leaving the identity: consistent states
            if (targetIdentity)
                for (auto& c : tgt) c = Coef {};
            else
            {
                const double kc = kneeHz / g;
                for (int n = 0; n < eddy::kTerms; ++n)
                {
                    const double l = eddy::lambda (n), z = eddy::kZeta[(size_t) n];
                    design (kneeHz * l, kc * l, tgt[(size_t) (2 * n)]);       // boost: zero f_k λ, pole f_kc λ
                    design (kc * z, kneeHz * z, tgt[(size_t) (2 * n + 1)]);   // cut:   zero f_kc ζ, pole f_k ζ
                }
            }
            const double inv = 1.0 / (double) U;
            for (int i = 0; i < kSections; ++i)
            {
                step[(size_t) i].b0 = (tgt[(size_t) i].b0 - cur[(size_t) i].b0) * inv;
                step[(size_t) i].b1 = (tgt[(size_t) i].b1 - cur[(size_t) i].b1) * inv;
                step[(size_t) i].a  = (tgt[(size_t) i].a  - cur[(size_t) i].a)  * inv;
            }
            remaining = U;
            identity = false;
            pendingIdentity = targetIdentity;
        }

        double process (int ch, double x) noexcept
        {
            lastX[(size_t) ch] = x;
            if (identity) return x;
            auto& s = states[(size_t) ch];
            for (int i = 0; i < kSections; ++i)
            {
                const auto& c = cur[(size_t) i];
                const double y = c.b0 * x + c.b1 * s.x1[(size_t) i] - c.a * s.y1[(size_t) i];
                s.x1[(size_t) i] = x; s.y1[(size_t) i] = y;
                x = y;
            }
            return x;
        }

        // once per internal sample, after every channel has been processed
        void advance() noexcept
        {
            if (identity || remaining == 0) return;
            for (int i = 0; i < kSections; ++i)
            {
                cur[(size_t) i].b0 += step[(size_t) i].b0;
                cur[(size_t) i].b1 += step[(size_t) i].b1;
                cur[(size_t) i].a  += step[(size_t) i].a;
            }
            if (--remaining == 0)
            {
                cur = tgt;
                if (pendingIdentity) identity = true;                   // landed exactly on the identity
            }
        }

        bool isIdentity() const noexcept { return identity; }

        // Analytic response of a target state (verification): coefficients designed now.
        std::complex<double> response (double kneeHz, double g, double f) const
        {
            if (! (g < 1.0)) return { g, 0.0 };
            const auto z1 = std::polar (1.0, -2.0 * kPi * f / fs);
            std::complex<double> H (g, 0.0);
            const double kc = kneeHz / g;
            Coef c;
            for (int n = 0; n < eddy::kTerms; ++n)
            {
                const double l = eddy::lambda (n), z = eddy::kZeta[(size_t) n];
                design (kneeHz * l, kc * l, c); H *= (c.b0 + c.b1 * z1) / (1.0 + c.a * z1);
                design (kc * z, kneeHz * z, c); H *= (c.b0 + c.b1 * z1) / (1.0 + c.a * z1);
            }
            return H;
        }

    private:
        struct Coef { double b0 = 1.0, b1 = 0.0, a = 0.0; };
        struct State { std::array<double, kSections> x1 {}, y1 {}; };

        double fs = 176400.0;
        int numCh = 2, U = 32, remaining = 0;
        bool identity = true, pendingIdentity = false;
        std::array<Coef, kSections> cur {}, tgt {}, step {};
        std::vector<State> states;
        std::vector<double> lastX;

        void prime() noexcept
        {
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto& s = states[(size_t) ch];
                s.x1.fill (lastX[(size_t) ch]);
                s.y1.fill (lastX[(size_t) ch]);
            }
        }

        // First-order shelf (1 + s/ωz)/(1 + s/ωp) matched in magnitude at DC, at
        // min(√(fz·fp), 12 kHz) and at Nyquist; minimum phase.
        void design (double fz, double fp, Coef& c) const noexcept
        {
            if (! (std::abs (fp / fz - 1.0) > 1.0e-12)) { c = Coef {}; return; }
            auto mag2 = [fz, fp] (double f) { const double u = f / fz, v = f / fp; return (1.0 + u * u) / (1.0 + v * v); };
            const double GN = std::sqrt (mag2 (0.5 * fs));
            const double fm = std::min ({ std::sqrt (fz * fp), eddy::kMidMatchCapHz, 0.45 * fs });
            const double Gm2 = mag2 (fm), cs = std::cos (2.0 * kPi * fm / fs);
            const double P = 0.5 * (1.0 + cs), Q = 0.5 * GN * GN * (1.0 - cs);
            const double A2 = Gm2 - (P + Q), A1 = 2.0 * Gm2 * cs - 2.0 * (P - Q);   // A0 = A2: reciprocal roots
            double a;
            const double disc = A1 * A1 - 4.0 * A2 * A2;
            if (std::abs (A2) < 1.0e-300 || disc < 0.0)
                a = -std::exp (-2.0 * kPi * fp / fs);                            // fallback: matched pole
            else
            {
                const double sq = std::sqrt (disc);
                const double r1 = (-A1 + sq) / (2.0 * A2), r2 = (-A1 - sq) / (2.0 * A2);
                a = std::abs (r1) < 1.0 ? r1 : r2;
                if (! (std::abs (a) < 1.0)) a = -std::exp (-2.0 * kPi * fp / fs);
            }
            c.b0 = 0.5 * ((1.0 + a) + GN * (1.0 - a));
            c.b1 = 0.5 * ((1.0 + a) - GN * (1.0 - a));
            c.a = a;
        }
    };

    //=========================================================================
    // Winding temperature (R2-7, R3-5): normalised Joule heating, Stefan–Boltzmann
    // plus convective cooling; dull red (525 °C) on a steady 0 dBFS sine at Drive +12;
    // time constant 0.2 s at that point; capped below each metal's melting point.
    class Thermal
    {
    public:
        static constexpr double kKr = 1.0e-12;                    // radiative coefficient (normalised units)
        static constexpr double kRefK = 798.15;                   // 525 °C
        static constexpr double kTau = 0.2;                       // s at kRefK (R2-7)
        static constexpr double kConvectiveShare = 0.1;           // [A] of the loss at kRefK
        static constexpr double kRefDriveDb = 12.0, kRefMeanSquare = 0.5;

        static double kc() noexcept
        {
            const double Ta = temp::kAmbientK;
            const double rad = kKr * (std::pow (kRefK, 4) - std::pow (Ta, 4));
            return kConvectiveShare / (1.0 - kConvectiveShare) * rad / (kRefK - Ta);
        }
        static double loss (double T) noexcept
        {
            const double Ta = temp::kAmbientK;
            return kKr * (T * T * T * T - Ta * Ta * Ta * Ta) + kc() * (T - Ta);
        }
        static double heatScale() noexcept { return loss (kRefK) / (kRefMeanSquare * std::pow (10.0, kRefDriveDb / 10.0)); }
        static double capacity() noexcept { return kTau * (4.0 * kKr * kRefK * kRefK * kRefK + kc()); }

        void prepare (double sampleRate)
        {
            dt = 1.0 / sampleRate;
            Kc = kc(); invC = 1.0 / capacity(); Kh = heatScale();
            reset();
        }
        void reset() { T.fill (temp::kAmbientK); }

        // instantaneous mean square at the winding, already scaled by the bus voltage
        // squared (10^(Drive/10)): i²R with the current set by the step-up
        void heat (int m, double busMeanSquare) noexcept
        {
            if (isSuperconductor (m)) return;
            step (m, Kh * busMeanSquare, dt);
        }
        void coolIdle (int active, double seconds) noexcept
        {
            const int sub = std::max (1, (int) std::ceil (seconds / 0.001));
            const double h = seconds / (double) sub;
            for (int m = 1; m < kNumMetals; ++m)
                if (m != active && T[(size_t) m] > temp::kAmbientK)
                    for (int k = 0; k < sub; ++k) step (m, 0.0, h);
        }
        double tempC (int m) const noexcept { return temp::kToC (T[(size_t) std::clamp (m, 0, kNumMetals - 1)]); }
        void setTempC (int m, double c) noexcept { T[(size_t) m] = temp::cToK (c); }

        // steady state for a constant power (verification / documentation)
        static double steadyStateC (double meanSquare, double driveDb)
        {
            const double P = heatScale() * meanSquare * std::pow (10.0, driveDb / 10.0);
            double lo = temp::kAmbientK, hi = 6000.0;
            for (int i = 0; i < 200; ++i) { const double mid = 0.5 * (lo + hi); (loss (mid) < P ? lo : hi) = mid; }
            return temp::kToC (0.5 * (lo + hi));
        }

    private:
        std::array<double, kNumMetals> T {};
        double dt = 1.0 / 48000.0, Kc = 0.0, invC = 1.0, Kh = 1.0;

        void step (int m, double P, double h) noexcept
        {
            double t = T[(size_t) m];
            const double Ta = temp::kAmbientK;
            const double L = kKr * (t * t * t * t - Ta * Ta * Ta * Ta) + Kc * (t - Ta);
            t += (P - L) * h * invC;
            T[(size_t) m] = std::clamp (t, Ta, temp::cToK (maxTempC (m)));
        }
    };

    //=========================================================================
    class Engine
    {
    public:
        static constexpr double kFadeSeconds = 0.040;
        static constexpr double kGrFloorDb = 1.0e-6;   // GR below this is exactly zero (identity path)
        static constexpr double kFieldFloor = 1.0e-30; // field below this has fully bled away
        static constexpr int kSubBlock = 32;           // timing refresh and idle cooling cadence (samples)

        // mainPreLatency: samples by which the main input already lags the raw input
        // (a stage ahead of the compression, e.g. the EQ). It is taken out of the main
        // path's delays, so the total latency and the detector are unchanged.
        void prepare (double sampleRate, int channels, int mainPreLatency = 0)
        {
            fs = sampleRate;
            numCh = std::clamp (channels, 1, 2);
            dTotal = detector::latencySamples (fs);

            // oversampled difference path
            os.assign ((size_t) numCh, dsp::Oversampler {});
            for (auto& o : os) o.prepare (fs);
            F = os[0].factor();
            const int osTrip = os[0].roundTripLatency();
            const int lDown = (int) std::floor (os[0].upLatency());
            preLatency = std::clamp (mainPreLatency, 0, dTotal - osTrip);
            dMain = dTotal - osTrip - preLatency;
            const int dDet = dTotal - lDown;

            // FIR Hilbert (type III, Kaiser), centred on dDet; zero-latency partitioned
            // convolution, so the whole detector delay is kernel half-length
            blockB = 64;
            {
                const int e = (int) std::lround (std::log2 (fs / 44100.0));
                blockB = e >= 0 ? (64 << e) : std::max (8, 64 >> (-e));
            }
            dKernel = dDet;
            hilbert = makeHilbertKernel (dKernel);

            conv.assign ((size_t) numCh, dsp::ZeroLatencyConvolver {});
            for (auto& c : conv) c.prepare (hilbert, blockB);
            auto delays = [&] (std::vector<dsp::DelayLine>& v, int d) { v.assign ((size_t) numCh, dsp::DelayLine {}); for (auto& x : v) x.prepare (d); };
            delays (inPhase, dDet);
            delays (listenDelay, dTotal);
            delays (mainDelay, dMain);
            delays (dryDelay, dTotal - preLatency);
            delays (heatDelay, dTotal);
            scEq.assign ((size_t) numCh, dsp::SidechainEQ {});
            for (auto& q : scEq) q.prepare (fs);

            const double fsInt = fs * (double) F;
            const int U = std::max (1, (int) std::lround (fsInt * 0.18e-3));
            for (auto& s : slots) s.tone.prepare (fsInt, numCh, U);
            updateInterval = U;

            thermal.prepare (fs);
            fadeLen = std::max (1, (int) std::lround (kFadeSeconds * fs));
            smoothLen = std::max (1, (int) std::lround (0.020 * fs));
            hOnset = curve::onsetField();
            (void) curve::Table::get();

            xos.assign ((size_t) numCh * 4, 0.0);
            dos.assign ((size_t) numCh * 4, 0.0);
            reset();
        }

        void reset()
        {
            for (auto& c : conv) c.reset();
            for (auto* v : { &inPhase, &listenDelay, &mainDelay, &dryDelay, &heatDelay }) for (auto& d : *v) d.reset();
            for (auto& q : scEq) q.reset();
            for (auto& o : os) o.reset();
            thermal.reset();
            for (auto& s : slots) { s.tone.reset(); s.h = 0.0; s.g = s.gPrev = 1.0; s.gr = 0.0; s.metal = -1; }
            a = 0; b = 1; fading = false; t = 0.0; queuedMetal = -1;
            slots[0].metal = pendingMetal >= 0 ? pendingMetal : kDefaultMetal;
            initialised = false; gainsValid = false;
            updateCounter = 0; subCounter = 0;
            listenMix = 0.0;
            meterGr = meterGrPeak = 0.0;
        }

        int latencySamples() const noexcept { return dTotal; }
        int mainPreLatency() const noexcept { return preLatency; }
        int oversamplingFactor() const noexcept { return F; }
        int hilbertLength() const noexcept { return (int) hilbert.size(); }
        int convolverBlock() const noexcept { return blockB; }
        double onsetField() const noexcept { return hOnset; }
        const EddyTone& toneOf (int slot) const noexcept { return slots[(size_t) slot].tone; }

        double meterGrDb() const noexcept { return meterGr; }                 // at the last sample processed
        double meterGrPeakDb() const noexcept { return meterGrPeak; }         // highest within the last process() call
        double meterTempC() const noexcept { return thermal.tempC (slots[(size_t) (fading ? b : a)].metal); }
        double tempC (int m) const noexcept { return thermal.tempC (m); }
        void setTempC (int m, double c) noexcept { thermal.setTempC (m, c); }
        int activeMetal() const noexcept { return slots[(size_t) (fading ? b : a)].metal; }
        bool isFading() const noexcept { return fading; }
        // verification hooks
        double fieldOfActive() const noexcept { return slots[(size_t) (fading ? b : a)].h; }
        void setThermalFrozen (bool f) noexcept { thermalFrozen = f; }

        // main: numCh channels; key: external sidechain channels (may be null / 0); out: numCh
        // channels; rawIn: the input before any stage ahead of the compression, used as the
        // internal key (null: the main input is the internal key).
        void process (const double* const* mainIn, const double* const* keyIn, int numKeyCh,
                      double* const* out, int n, const EngineSettings& s,
                      const double* const* rawIn = nullptr)
        {
            const double* const* internalKey = rawIn != nullptr ? rawIn : mainIn;
            if (! initialised)
            {
                driveDb = driveTarget = s.driveDb; outDb = outTarget = s.outputDb;
                driveStep = outStep = 0.0;
                slots[(size_t) a].metal = std::clamp (s.metal, 0, kNumMetals - 1);
                listenMix = s.listen ? 1.0 : 0.0;
                initialised = true;
            }
            for (auto& q : scEq) q.configure (s.sc);
            requestMetal (std::clamp (s.metal, 0, kNumMetals - 1));

            // glides are linear over 20 ms from the moment a new value arrives, so the
            // result does not depend on how the host cuts its blocks
            if (! exactlyEqual (s.driveDb, driveTarget)) { driveTarget = s.driveDb; driveStep = (driveTarget - driveDb) / (double) smoothLen; }
            if (! exactlyEqual (s.outputDb, outTarget))  { outTarget = s.outputDb;  outStep = (outTarget - outDb) / (double) smoothLen; }
            const double listenTarget = s.listen ? 1.0 : 0.0;
            const bool useKey = s.keyExternal;
            meterGrPeak = 0.0;

            for (int i = 0; i < n; ++i)
            {
                // parameter glides (gains recomputed only while a value moves)
                if (! exactlyEqual (driveDb, driveTarget) || ! gainsValid)
                {
                    if (! exactlyEqual (driveDb, driveTarget)) driveDb = std::abs (driveTarget - driveDb) <= std::abs (driveStep) ? driveTarget : driveDb + driveStep;
                    driveScale = hOnset * std::pow (10.0, driveDb / 20.0);
                    heatFactor = std::pow (10.0, driveDb / 10.0);
                }
                if (! exactlyEqual (outDb, outTarget) || ! gainsValid)
                {
                    if (! exactlyEqual (outDb, outTarget)) outDb = std::abs (outTarget - outDb) <= std::abs (outStep) ? outTarget : outDb + outStep;
                    outGain = std::pow (10.0, outDb / 20.0);
                }
                gainsValid = true;
                if (! exactlyEqual (listenMix, listenTarget))
                    listenMix = std::clamp (listenMix + (listenTarget > listenMix ? 1.0 : -1.0) / (double) fadeLen, 0.0, 1.0);

                if (subCounter == 0)
                {
                    refreshTiming();
                    if (! thermalFrozen) thermal.coolIdle (heatingMetal(), (double) kSubBlock / fs);   // fixed cadence: block-size independent
                }
                subCounter = (subCounter + 1) % kSubBlock;

                // 1) key → SC EQ → FIR Hilbert envelope (linked: the larger channel)
                double env = 0.0;
                for (int ch = 0; ch < numCh; ++ch)
                {
                    double k;
                    if (useKey) k = (keyIn != nullptr && numKeyCh > 0) ? keyIn[std::min (ch, numKeyCh - 1)][i] : 0.0;
                    else k = internalKey[ch][i];
                    const double kf = scEq[(size_t) ch].process (k);
                    listenOut[ch] = listenDelay[(size_t) ch].process (kf);
                    const double xi = inPhase[(size_t) ch].process (kf);
                    const double xq = conv[(size_t) ch].process (kf);
                    env = std::max (env, std::sqrt (xi * xi + xq * xq));
                }

                // 2) field: RC charge/bleed through the metal; g from the static curve
                const double target = env * driveScale;
                for (int si = 0; si < 2; ++si)
                {
                    auto& sl = slots[(size_t) si];
                    if (! slotLive (si)) continue;
                    sl.gPrev = sl.g;
                    if (isSuperconductor (sl.metal)) { sl.h = 0.0; sl.g = 1.0; sl.gr = 0.0; continue; }
                    sl.h += (target - sl.h) * (target > sl.h ? sl.ca : sl.cr);
                    if (sl.h < kFieldFloor) sl.h = 0.0;                          // fully bled: no denormals
                    double gr = curve::Table::get().grDb (sl.h);
                    if (gr < kGrFloorDb) gr = 0.0;
                    sl.gr = gr;
                    sl.g = exactlyEqual (gr, 0.0) ? 1.0 : std::pow (10.0, -gr / 20.0);
                }

                // 3) main path: delay, oversample
                for (int ch = 0; ch < numCh; ++ch)
                    os[(size_t) ch].up (mainDelay[(size_t) ch].process (mainIn[ch][i]), &xos[(size_t) ch * 4]);

                const double wB = fading ? t : 0.0, wA = 1.0 - wB;
                for (int k = 0; k < F; ++k)
                {
                    const double frac = (double) (k + 1) / (double) F;
                    double gk[2] = { 1.0, 1.0 };
                    for (int si = 0; si < 2; ++si)
                    {
                        if (! slotLive (si)) continue;
                        auto& sl = slots[(size_t) si];
                        gk[si] = sl.gPrev + (sl.g - sl.gPrev) * frac;
                        if (updateCounter == 0) sl.tone.setTarget (kneeOf (sl.metal), gk[si]);
                    }
                    updateCounter = (updateCounter + 1) % updateInterval;

                    for (int ch = 0; ch < numCh; ++ch)
                    {
                        const double x = xos[(size_t) ch * 4 + (size_t) k];
                        double d = 0.0;
                        for (int si = 0; si < 2; ++si)
                        {
                            if (! slotLive (si)) continue;
                            const double w = si == a ? wA : wB;
                            const double y = slots[(size_t) si].tone.process (ch, gk[si] * x);
                            d += w * (y - x);
                        }
                        dos[(size_t) ch * 4 + (size_t) k] = d;
                    }
                    for (int si = 0; si < 2; ++si) if (slotLive (si)) slots[(size_t) si].tone.advance();
                }

                // 4) back down; add to the delayed input; output gain; listen
                double msq = 0.0;
                for (int ch = 0; ch < numCh; ++ch)
                {
                    const double delta = os[(size_t) ch].down (&dos[(size_t) ch * 4]);
                    const double dry = dryDelay[(size_t) ch].process (mainIn[ch][i]);
                    // heat comes from the raw programme (the EQ never changes the winding's state)
                    const double hv = rawIn != nullptr ? heatDelay[(size_t) ch].process (rawIn[ch][i]) : dry;
                    msq += hv * hv;
                    double y = (dry + delta) * outGain;
                    if (listenMix >= 1.0) y = listenOut[ch];                     // Listen: the filtered key, exactly
                    else if (listenMix > 0.0) y += listenMix * (listenOut[ch] - y);
                    out[ch][i] = y;
                }

                // 5) heat: the winding carries the (aligned) programme at the bus voltage
                if (! thermalFrozen) thermal.heat (heatingMetal(), msq / (double) numCh * heatFactor);

                // 6) metal crossfade
                if (fading)
                {
                    t += 1.0 / (double) fadeLen;
                    if (t >= 1.0) finishFade();
                }
                meterGr = fading ? (1.0 - t) * slots[(size_t) a].gr + t * slots[(size_t) b].gr : slots[(size_t) a].gr;
                meterGrPeak = std::max (meterGrPeak, meterGr);
            }
        }

        // design data exposed for the harness
        // Type III FIR Hilbert transformer, ideal 2/(πm) on odd offsets, Kaiser window
        // (β = 5.65: smallest worst-case quadrature error from 20 Hz at this length).
        static std::vector<double> makeHilbertKernel (int centre)
        {
            const int N = 2 * centre + 1;
            std::vector<double> h ((size_t) N, 0.0);
            const double i0b = dsp::besselI0 (detector::kKaiserBeta);
            for (int k = 0; k < N; ++k)
            {
                const int m = k - centre;
                if ((m & 1) == 0) continue;
                const double r = (double) m / (double) centre;
                const double w = dsp::besselI0 (detector::kKaiserBeta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
                h[(size_t) k] = 2.0 / (kPi * m) * w;
            }
            return h;
        }
        double kneeOf (int m) const noexcept { return isSuperconductor (m) ? 0.0 : eddy::restKneeHz (m, thermal.tempC (m)); }

    private:
        struct Slot
        {
            int metal = -1;
            double h = 0.0, g = 1.0, gPrev = 1.0, gr = 0.0, ca = 0.0, cr = 0.0;
            EddyTone tone;
        };

        double fs = 48000.0;
        int numCh = 2, F = 1, dTotal = 0, dMain = 0, dKernel = 0, blockB = 64, updateInterval = 32, preLatency = 0;
        std::vector<double> hilbert;
        std::vector<dsp::ZeroLatencyConvolver> conv;
        std::vector<dsp::DelayLine> inPhase, listenDelay, mainDelay, dryDelay, heatDelay;
        std::vector<dsp::SidechainEQ> scEq;
        std::vector<dsp::Oversampler> os;
        std::vector<double> xos, dos;
        double listenOut[2] {};
        Thermal thermal;
        std::array<Slot, 2> slots;
        int a = 0, b = 1, queuedMetal = -1, pendingMetal = -1;
        bool fading = false, initialised = false, thermalFrozen = false;
        double t = 0.0;
        int fadeLen = 1, smoothLen = 1, updateCounter = 0, subCounter = 0;
        double driveDb = 0.0, outDb = 0.0, listenMix = 0.0, hOnset = 0.0, meterGr = 0.0;
        double driveTarget = 0.0, outTarget = 0.0, driveStep = 0.0, outStep = 0.0;
        double driveScale = 0.0, heatFactor = 1.0, outGain = 1.0, meterGrPeak = 0.0;
        bool gainsValid = false;

        bool slotLive (int si) const noexcept { return si == a || (fading && si == b); }
        int heatingMetal() const noexcept { return slots[(size_t) (fading ? b : a)].metal; }

        void refreshTiming() noexcept
        {
            for (int si = 0; si < 2; ++si)
            {
                if (! slotLive (si)) continue;
                auto& sl = slots[(size_t) si];
                if (isSuperconductor (sl.metal)) continue;
                const double r = resistanceRatio (sl.metal, thermal.tempC (sl.metal));   // hotter → higher R → slower
                sl.ca = 1.0 - std::exp (-1.0 / (fs * timing::attackSeconds (sl.metal) * r));
                sl.cr = 1.0 - std::exp (-1.0 / (fs * timing::releaseSeconds (sl.metal) * r));
            }
        }

        void requestMetal (int m) noexcept
        {
            pendingMetal = m;
            if (fading) { if (m != slots[(size_t) b].metal) queuedMetal = m; else queuedMetal = -1; return; }
            if (m != slots[(size_t) a].metal) startFade (m);
        }
        void startFade (int m) noexcept
        {
            auto& nb = slots[(size_t) b];
            nb.metal = m;
            nb.h = slots[(size_t) a].h;                      // the sidechain carries on
            nb.g = nb.gPrev = slots[(size_t) a].g;
            nb.gr = slots[(size_t) a].gr;
            nb.tone.reset();
            fading = true; t = 0.0;
            refreshTiming();
        }
        void finishFade() noexcept
        {
            std::swap (a, b);
            fading = false; t = 0.0;
            slots[(size_t) b].tone.reset();
            slots[(size_t) b].metal = -1;
            if (queuedMetal >= 0 && queuedMetal != slots[(size_t) a].metal) { const int q = queuedMetal; queuedMetal = -1; startFade (q); }
            else queuedMetal = -1;
        }
    };
}
