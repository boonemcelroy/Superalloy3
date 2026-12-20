/*
  ==============================================================================
    Superalloy 2 — Channel2.h
    One audio channel, running at the internal rate (≥ 176.4 kHz; the plugin
    oversamples lower host rates):

        DC-free drive → 1:10 transformer pair wound in the selected metal
        (Superalloy 6.4 engine) → field-effect gate on the HV windings
        → skin shelf → programme-level match

    Seamless metal and Gate changes, as in Superalloy 6.4: every metal's two
    cores are kept magnetised in the background by a small-signal shadow model,
    so the incoming engine starts from its own flux state; the incoming gated
    winding (new metal and/or new Gate position) is primed from the same input;
    the two are equal-gain crossfaded over 40 ms.
    Bypass lives in the plugin, at the host rate (true bypass with latency
    compensation).
  ==============================================================================
*/
#pragma once

#include "TransformerEngine.h"
#include "SkinShelf.h"
#include "FieldEffect.h"
#include <array>
#include <cmath>
#include <algorithm>

namespace superalloy
{
    //==========================================================================
    // Per-sample-rate design data for every metal (shared by all channels).
    struct MetalBank
    {
        std::array<SkinShelf, kNumMetals> shelf;
        // [position][metal]: the Gate switch only moves the gated winding's operating point
        std::array<std::array<field::Params, kNumMetals>, field::kNumPositions> gate;
        std::array<std::array<double, kNumMetals>, field::kNumPositions> makeup {};
        // shadow model: inverse of the constant 2×2 small-signal matrix
        std::array<double, kNumMetals> i11 {}, i12 {}, i22 {}, g1 {};
        double h = 0.0, fs = 0.0;

        // Small-signal magnitude of the whole chain for one metal, before the level match.
        double rawMagnitude (int m, double hz, int pos = field::kOnset) const noexcept
        {
            return std::abs (design::networkTransfer (m, design::warpedHz (hz, fs)))
                 * std::abs (gate[(size_t) pos][(size_t) m].smallSignal (design::warpedHz (hz, fs)))
                 * shelf[(size_t) m].magnitudeAt (hz, fs);
        }

        double magnitude (int m, double hz, int pos = field::kOnset) const noexcept
        {
            return rawMagnitude (m, hz, pos) * makeup[(size_t) pos][(size_t) m];
        }

        // [P] Programme-level match: exact 1/f (pink) power over 20 Hz – 20 kHz,
        // integrated on a log-frequency grid (equal energy per octave).
        double pinkPower (int m, int pos = field::kOnset) const noexcept
        {
            constexpr int kN = 4000;
            const double a = std::log (20.0), b = std::log (20000.0);
            double sum = 0.0;
            for (int k = 0; k <= kN; ++k)
            {
                const double hz = std::exp (a + (b - a) * k / kN);
                const double g = rawMagnitude (m, hz, pos);
                sum += (k == 0 || k == kN ? 0.5 : 1.0) * g * g;
            }
            return sum / kN;
        }

        void prepare (double sampleRate)
        {
            fs = sampleRate;
            h = 0.5 / sampleRate;
            const double c = h / design::kLmInitial;
            for (int m = 0; m < kNumMetals; ++m)
            {
                const auto w = design::windingFor (m);
                const double G1 = 1.0 / w.Rp, G2 = 1.0 / (w.Rs + w.Rp), G3 = 1.0 / (w.Rs + design::kRLoad);
                const double a11 = G1 + G2 + c, a12 = -G2, a22 = G2 + G3 + c;
                const double det = a11 * a22 - a12 * a12;
                i11[(size_t) m] = a22 / det; i12[(size_t) m] = -a12 / det; i22[(size_t) m] = a11 / det;
                g1[(size_t) m] = G1;

                shelf[(size_t) m].design (m, fs);
                for (int p = 0; p < field::kNumPositions; ++p)
                {
                    gate[(size_t) p][(size_t) m].prepare (m, fs, field::kPositionD[p]);
                    makeup[(size_t) p][(size_t) m] = 1.0 / std::sqrt (pinkPower (m, p));
                }
            }
        }
    };

    //==========================================================================
    class Channel2
    {
    public:
        static constexpr double kCrossfadeSeconds = 0.040;

        void prepare (const MetalBank& sharedBank, int metalIndex, int position = field::kDefaultPosition) noexcept
        {
            bank = &sharedBank;
            const double fs = bank->fs;
            metalIndex = std::clamp (metalIndex, 0, kNumMetals - 1);
            position = field::clampPosition (position);
            for (int s = 0; s < 2; ++s)
            {
                eng[s].prepare (fs, metalIndex);
                shelf[s] = bank->shelf[(size_t) metalIndex];
                shelf[s].reset();
                fe[s].configure (bank->gate[(size_t) position][(size_t) metalIndex]);
                fe[s].reset();
                slotPos[s] = position;
            }
            active = 0;
            fadeLen = std::max (1, (int) std::lround (kCrossfadeSeconds * fs));
            fadePos = -1;
            target = metalIndex;
            targetPos = position;
            shadow.fill (CoreStates {});

            const double K = std::tan (design::kPi * design::kDcBlockHz / fs);
            hpB0 = 1.0 / (1.0 + K);
            hpA1 = (1.0 - K) / (1.0 + K);
            hpX1 = hpY1 = 0.0;
            lastIn = 0.0;
        }

        void reset() noexcept
        {
            for (int s = 0; s < 2; ++s) { eng[s].reset(); shelf[s].reset(); fe[s].reset(); }
            shadow.fill (CoreStates {});
            fadePos = -1;
            hpX1 = hpY1 = 0.0;
            lastIn = 0.0;
        }

        // Safe to call at any time (the plugin calls it at block boundaries).
        // A change of metal, of Gate position, or both, is one 40 ms crossfade.
        void select (int metalIndex, int position) noexcept
        {
            metalIndex = std::clamp (metalIndex, 0, kNumMetals - 1);
            position = field::clampPosition (position);
            if (metalIndex == target && position == targetPos)
                return;

            if (fadePos >= 0)              // change during a fade: incoming slot becomes the source
            {
                active = 1 - active;
                fadePos = -1;
            }
            target = metalIndex;
            targetPos = position;
            if (metalIndex == eng[active].getMetal() && position == slotPos[active])
                return;

            const int in = 1 - active;
            eng[in].setMetal (metalIndex);
            eng[in].setStates (shadow[(size_t) metalIndex]);   // its own magnetised state
            shelf[in] = bank->shelf[(size_t) metalIndex];
            shelf[in].copyStateFrom (shelf[active]);
            fe[in].configure (bank->gate[(size_t) position][(size_t) metalIndex]);
            fe[in].primeFrom (lastIn);
            slotPos[in] = position;
            fadePos = 0;
        }

        void selectMetal (int metalIndex) noexcept    { select (metalIndex, targetPos); }
        void selectPosition (int position) noexcept   { select (target, position); }

        int  getTargetMetal() const noexcept { return target; }
        int  getTargetPosition() const noexcept { return targetPos; }
        bool isFading() const noexcept       { return fadePos >= 0; }
        TransformerEngine& getActiveEngine() noexcept { return eng[active]; }

        // x: sample value (1.0 = 0 dBFS). Returns sample value.
        double process (double x) noexcept
        {
            const double y = hpB0 * (x - hpX1) + hpA1 * hpY1;   // DC-free drive
            hpX1 = x; hpY1 = y;
            const double vIn = y * design::kVoltsAtFullScale;
            lastIn = vIn;

            updateShadows (vIn);

            const double outA = runSlot (active, vIn);
            shadow[(size_t) eng[active].getMetal()] = eng[active].getStates();
            if (fadePos < 0)
                return outA;

            const double outB = runSlot (1 - active, vIn);
            shadow[(size_t) eng[1 - active].getMetal()] = eng[1 - active].getStates();
            const double w = (double) (fadePos + 1) / (double) fadeLen;
            const double out = outA + w * (outB - outA);
            if (++fadePos >= fadeLen)
            {
                active = 1 - active;
                fadePos = -1;
            }
            return out;
        }

    private:
        double runSlot (int s, double vIn) noexcept
        {
            const int m = eng[s].getMetal();
            const double vLoad = eng[s].processVolts (vIn);
            const double vGated = fe[s].process (vLoad);
            return shelf[s].process (vGated * bank->makeup[(size_t) slotPos[s]][(size_t) m] / design::kVoltsAtFullScale);
        }

        void updateShadows (double vIn) noexcept
        {
            const double h = bank->h, invL = 1.0 / design::kLmInitial;
            for (int m = 0; m < kNumMetals; ++m)
            {
                auto& s = shadow[(size_t) m];
                const double b1 = s.phi1 + h * s.x1, b2 = s.phi2 + h * s.x2;
                const double r1 = vIn * bank->g1[(size_t) m] - b1 * invL;
                const double r2 = -b2 * invL;
                const double x1 = bank->i11[(size_t) m] * r1 + bank->i12[(size_t) m] * r2;
                const double x2 = bank->i12[(size_t) m] * r1 + bank->i22[(size_t) m] * r2;
                s.phi1 = b1 + h * x1; s.x1 = x1;
                s.phi2 = b2 + h * x2; s.x2 = x2;
            }
        }

        const MetalBank* bank = nullptr;
        TransformerEngine eng[2];
        SkinShelf shelf[2];
        field::Winding fe[2];
        std::array<CoreStates, kNumMetals> shadow {};
        int active = 0, target = kDefaultMetal, targetPos = field::kDefaultPosition;
        int slotPos[2] = { field::kDefaultPosition, field::kDefaultPosition };
        int fadeLen = 1, fadePos = -1;
        double hpB0 = 1.0, hpA1 = 1.0, hpX1 = 0.0, hpY1 = 0.0;
        double lastIn = 0.0;
    };
}
