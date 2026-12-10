/*
  ==============================================================================
    Superalloy 3 — S3Physics.h
    The metal menu and every physical constant the flux compressor uses.
    JUCE-free: the verification harness compiles this file directly.

    Per metal, the numbers that enter the model:
      rho          resistivity (Ω·m, room temperature)            — Superalloy 1 / 2
      magneticGap  distance from magnetic onset at 25 °C          — Superalloy 2
      theta / S    Curie point θ (K) or Stoner enhancement S: how the gap
                   moves with temperature (the gate re-locks, ruling 5)
      r(T)         resistance ratio R(T)/R(25 °C): a published linear slope,
                   or a published resistivity table (Haynes 188, Inconel 625)
      melt         solidus / melting point: the winding's temperature cap (DEL-7)

    Source key:
      [HO]  rev 1–5 HANDOFF §3 (datasheet-sourced)        [HER] Heraeus property tables
      [ZAP] Zapp MP35N wire datasheet                     [FWM] Fort Wayne Metals Haynes 188
      [SM6] Special Metals Inconel 625 bulletin           [SMB] Special Metals bulletins
      [HAY] Haynes datasheets (R-41, 188, C-276)          [LU]  Lu et al., arXiv 1704.04275
      [ZW]  Zwierzycki et al., cond-mat/0402088           [D45] Metal Dossier rev4/rev5
      [NBS] Swanger, J. Res. NBS 3, 1029 (1929): rhodium, α(0–100 °C) = 0.00436 /K
      [HIR] Heraeus material database, iridium: α(0–100 °C) = 43×10⁻⁴ /K (annealed)
      [DN]  Deringer-Ney Pt10Ir: TCR 1.8×10⁻³ /K
      [CFW] California Fine Wire MP35N: TCR(0–100 °C) 0.000245 /K
      [ULB] Ulbrich Haynes 188: ρ at 200–900 °C          [AM]  Aerospace Metals Haynes 188: ρ at RT, 100 °C
      [SMT] Special Metals Inconel 625, Table 3: ρ from 21 to 1093 °C
      [AN]  Arrott & Noakes, PRL 19, 786 (1967)           [CAM] Campostrini et al., PRB 65, 144520 (2002)

    Labels: [D] published value  [P] derived by standard equation  [A] assumption
            [INV] invention  [DEL] physical law deleted on purpose
  ==============================================================================
*/
#pragma once

#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace s3
{
    inline constexpr double kPi = 3.14159265358979323846;

    // Exact comparison, on purpose: identity tests that keep the bit-exact paths exact
    // (zero taps, unchanged settings, a glide that has landed, GR that is exactly zero).
   #if defined (__GNUC__) || defined (__clang__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wfloat-equal"
   #endif
    template <typename T>
    constexpr bool exactlyEqual (T a, T b) noexcept { return a == b; }
   #if defined (__GNUC__) || defined (__clang__)
    #pragma GCC diagnostic pop
   #endif

    //=========================================================================
    // Temperatures
    namespace temp
    {
        inline constexpr double kAmbientK = 298.15;          // [A] 25 °C, as in Superalloy 2
        inline constexpr double kDraperC  = 525.0;           // [D] visible glow begins (Draper point)
        inline double cToK (double c) noexcept { return c + 273.15; }
        inline double kToC (double k) noexcept { return k - 273.15; }
    }

    //=========================================================================
    // Resistance against temperature
    struct RhoPoint { double c, rho; };                      // °C, any consistent unit

    // [D] [AM]+[ULB] Haynes 188, µΩ·cm. Held flat beyond 900 °C [A].
    inline constexpr std::array<RhoPoint, 8> kHaynes188Table {{
        { 22.0, 101.0 }, { 100.0, 103.0 }, { 200.0, 105.0 }, { 400.0, 110.5 },
        { 600.0, 114.8 }, { 700.0, 116.4 }, { 800.0, 117.5 }, { 900.0, 118.3 } }};

    // [D] [SMT] Inconel 625, µΩ·cm: rises to 600 °C, then falls (real, non-monotonic).
    inline constexpr std::array<RhoPoint, 12> kInconel625Table {{
        { 21.0, 129.0 }, { 38.0, 130.0 }, { 93.0, 132.0 }, { 204.0, 134.0 }, { 316.0, 135.0 },
        { 427.0, 136.0 }, { 538.0, 138.0 }, { 649.0, 138.0 }, { 760.0, 137.0 }, { 871.0, 136.0 },
        { 982.0, 135.0 }, { 1093.0, 134.0 } }};

    template <size_t N>
    inline double tableRho (const std::array<RhoPoint, N>& t, double c) noexcept
    {
        if (c <= t[0].c) return t[0].rho;
        for (size_t i = 1; i < N; ++i)
            if (c <= t[i].c)
            {
                const double f = (c - t[i - 1].c) / (t[i].c - t[i - 1].c);
                return t[i - 1].rho + f * (t[i].rho - t[i - 1].rho);
            }
        return t[N - 1].rho;
    }

    enum class RModel { none, linear, haynes188, inconel625 };

    //=========================================================================
    struct Metal
    {
        const char* menuName;      // as shown in the Metal dropdown
        double rho;                // Ω·m at room temperature; 0 = superconducting reference
        const char* rhoSource;
        double magneticGap;        // Superalloy 2 gap at 25 °C (ignored for the superconductor)
        bool   stoner;             // true: gap fixed (exchange-enhanced paramagnet, temperature-independent)
        double thetaK;             // Curie or Curie–Weiss θ (K) when !stoner
        const char* gapBasis;
        RModel rModel;
        double alpha;              // 1/K, when rModel == linear
        const char* alphaSource;
        double meltC;              // solidus / melting point, °C
        const char* meltSource;
    };

    inline constexpr int kNumMetals = 15;
    inline constexpr int kSuperconductor = 0;
    inline constexpr int kCopper = 2;
    inline constexpr int kDefaultMetal = kCopper;           // the suite's reference

    // Curie–Weiss θ from room-temperature permeability with the MP35N Curie constant (S2) [P]+[A]
    inline constexpr double kCurieConstantProxy = 0.175;    // K [LU]
    inline constexpr double thetaFromMu (double muR) { return temp::kAmbientK - kCurieConstantProxy / (muR - 1.0); }
    inline constexpr double gapFromTheta (double thetaK) { return (temp::kAmbientK - thetaK) / temp::kAmbientK; }

    inline constexpr std::array<Metal, kNumMetals> kMetals {{
        { "Superconductor (NbTi, 0 \xCE\xA9 reference)", 0.0, "physics",
          0.0, true, 0.0, "not gated: the null reference",
          RModel::none, 0.0, "-", 0.0, "-" },
        { "Silver \xE2\x80\x94 Ohno Continuous Cast 7N", 15.87e-9, "[HO]",
          1.0 / 1.1, true, 0.0, "[A] Stoner S = 1.1, as copper",
          RModel::linear, 3.8e-3, "[D] [D45] textbook", 961.8, "[D]" },
        { "Copper \xE2\x80\x94 Grade 1 6N OFC", 16.78e-9, "[HO]",
          1.0 / 1.1, true, 0.0, "[D] Stoner S = 1.1 [ZW]",
          RModel::linear, 3.9e-3, "[D] [D45] textbook", 1084.6, "[D]" },
        { "Gold \xE2\x80\x94 pure", 22.14e-9, "[HO]",
          1.0 / 1.1, true, 0.0, "[A] Stoner S = 1.1, as copper",
          RModel::linear, 3.4e-3, "[D] [D45] textbook", 1064.2, "[D]" },
        { "Rhodium", 43.0e-9, "[HER]",
          1.0 / 1.8, true, 0.0, "[A] Stoner S = 1.8",
          RModel::linear, 4.36e-3, "[D] [NBS]", 1964.0, "[D]" },
        { "Iridium", 49.0e-9, "[HER]",
          1.0 / 1.3, true, 0.0, "[A] Stoner S = 1.3",
          RModel::linear, 4.3e-3, "[D] [HIR]", 2446.0, "[D]" },
        { "Platinum-Iridium 10 (kilogram-prototype alloy)", 250.0e-9, "[HER]",
          1.0 / 2.0, true, 0.0, "[D]+[A] Pt S = 2.2 [ZW], diluted by Ir: S = 2.0",
          RModel::linear, 1.8e-3, "[D] [DN]", 1780.0, "[A] Pt-10Ir solidus" },
        { "Monel 400", 0.53e-6, "[HO]",
          gapFromTheta (273.15 + 35.0), false, 273.15 + 35.0, "[D] Curie point 21-49 \xC2\xB0" "C [SMB]; midpoint 35 \xC2\xB0" "C",
          RModel::linear, 2.8e-10 / 0.53e-6, "[D] [D45] bulk d\xCF\x81/dT 2.8e-10 \xCE\xA9\xC2\xB7m/K", 1300.0, "[D] [SMB]" },
        { "Haynes 188", 1.01e-6, "[FWM]",
          gapFromTheta (6.4), false, 6.4, "[A] MP35N's \xCE\xB8 = 6.4 K",
          RModel::haynes188, 0.0, "[D] [AM]+[ULB] table", 1300.0, "[D] [HAY]" },
        { "MP35N", 1.03e-6, "[ZAP]",
          gapFromTheta (6.4), false, 6.4, "[D] Curie-Weiss \xCE\xB8 = 6.4 K [LU]",
          RModel::linear, 2.45e-4, "[D] [CFW]", 1315.0, "[A] melting range start" },
        { "Waspaloy", 1.22e-6, "[HO]",
          gapFromTheta (thetaFromMu (1.004)), false, thetaFromMu (1.004), "[D]+[A] \xCE\xBCr 1.004 [SMB], proxy C",
          RModel::linear, 2.1e-10 / 1.22e-6, "[A] Haynes 282 slope as proxy [D45]", 1330.0, "[D] [SMB]" },
        { "Inconel 718", 1.24e-6, "[HO]",
          gapFromTheta (273.15 - 112.0), false, 273.15 - 112.0, "[D] Curie point -112 \xC2\xB0" "C [SMB]",
          RModel::linear, 2.2e-10 / 1.24e-6, "[D] [D45] d\xCF\x81/dT 2.2e-10 \xCE\xA9\xC2\xB7m/K", 1260.0, "[D] [SMB]" },
        { "Hastelloy C-276", 1.26e-6, "[HO]",
          1.0, false, 0.0, "[D]+[A] \xCE\xBCr 1.0002; \xCE\xB8 = 0 taken",
          RModel::linear, 1.3e-10 / 1.26e-6, "[D] [D45] d\xCF\x81/dT 1.3e-10 \xCE\xA9\xC2\xB7m/K", 1323.0, "[D] [HAY]" },
        { "Inconel 625", 1.29e-6, "[SM6]",
          gapFromTheta (thetaFromMu (1.0006)), false, thetaFromMu (1.0006), "[D]+[A] \xCE\xBCr 1.0006, proxy C",
          RModel::inconel625, 0.0, "[D] [SMT] table", 1290.0, "[D] [SMB]" },
        { "Ren\xC3\xA9 41", 1.29e-6, "[HO]",
          gapFromTheta (thetaFromMu (1.002)), false, thetaFromMu (1.002), "[D]+[A] \xCE\xBCr < 1.002 [HAY], bound used",
          RModel::linear, 2.1e-10 / 1.29e-6, "[A] no published slope: Haynes 282 slope as proxy", 1316.0, "[D] [HAY]" },
    }};

    inline const Metal& metal (int m) noexcept { return kMetals[(size_t) std::clamp (m, 0, kNumMetals - 1)]; }
    inline bool isSuperconductor (int m) noexcept { return m == kSuperconductor; }

    // R(T) / R(25 °C)
    inline double resistanceRatio (int m, double tempC) noexcept
    {
        const auto& mt = metal (m);
        switch (mt.rModel)
        {
            case RModel::linear:     return 1.0 + mt.alpha * (tempC - 25.0);
            case RModel::haynes188:  return tableRho (kHaynes188Table, tempC) / tableRho (kHaynes188Table, 25.0);
            case RModel::inconel625: return tableRho (kInconel625Table, tempC) / tableRho (kInconel625Table, 25.0);
            case RModel::none:       break;
        }
        return 1.0;
    }

    // DEL-7: the winding never melts; its temperature stops 15 K short of the melting point.
    inline double maxTempC (int m) noexcept { return isSuperconductor (m) ? 25.0 : metal (m).meltC - 15.0; }

    //=========================================================================
    // Timing (ruling 3): every resistive path is wound in the metal, so τ ∝ ρ.
    namespace timing
    {
        inline constexpr double kAnchorRho     = 1.29e-6;   // René 41 / Inconel 625
        inline constexpr double kAnchorAttack  = 0.030;     // [A: anchor] s
        inline constexpr double kAnchorRelease = 5.0;       // [A: anchor] s
        inline double attackSeconds (int m) noexcept  { return kAnchorAttack  * metal (m).rho / kAnchorRho; }
        inline double releaseSeconds (int m) noexcept { return kAnchorRelease * metal (m).rho / kAnchorRho; }
    }

    //=========================================================================
    // Gate (Superalloy 2 ladder; ruling 5: re-locks as the winding heats). Readout only.
    namespace gate
    {
        inline constexpr double kMaxVolts = 60000.0;
        inline constexpr double kLockT = 1.01;
        inline constexpr double lockMargin() noexcept { return 1.0 - 1.0 / kLockT; }
        inline constexpr double coupling() noexcept { return kMaxVolts / (1.0 - lockMargin()); }   // V per unit gap (max gap 1.0, C-276)

        inline double gapAt (int m, double tempK) noexcept
        {
            const auto& mt = metal (m);
            if (mt.stoner) return mt.magneticGap;
            return (tempK - mt.thetaK) / tempK;
        }
        inline double kilovolts (int m, double tempC) noexcept
        {
            if (isSuperconductor (m)) return 0.0;
            return coupling() * (gapAt (m, temp::cToK (tempC)) - lockMargin()) / 1000.0;
        }
    }

    //=========================================================================
    // Drive (ruling 1): the step-up ratio. 0 dBFS = 17.37 V peak on the line; ONSET = 60 kV.
    namespace drive
    {
        inline constexpr double kLineVoltsAt0dBFS = 17.37;  // [REC] Superalloy 1/2 (0 dBFS = +24 dBu)
        inline constexpr double kOnsetKV = 60.0;            // ruling 2: ONSET at 60 kV for every metal
        inline constexpr double kMinDb = -24.0, kMaxDb = 24.0;
        inline double kilovoltsAt0dBFS (double driveDb) noexcept { return kOnsetKV * std::pow (10.0, driveDb / 20.0); }
        inline double stepUpRatio (double driveDb) noexcept { return kilovoltsAt0dBFS (driveDb) * 1000.0 / kLineVoltsAt0dBFS; }
    }

    //=========================================================================
    // Static curve (R2-2): Arrott–Noakes equation of state with 3D Heisenberg exponents.
    //   (h/m)^(1/γ) = ε + m^(1/β)    →   h = m (ε + m^(1/β))^γ
    //   low-frequency GR = −20 log10( m / (χ0 h) ) = γ · 20 log10(1 + m^(1/β) / ε)
    namespace curve
    {
        inline constexpr double kBeta    = 0.3689;          // [D] [CAM]
        inline constexpr double kGamma   = 1.3960;          // [D] [CAM]
        inline constexpr double kEpsilon = 0.01;            // [A] lock point T/T_C = 1.01 (S2)
        inline constexpr double kOnsetGrDb = 0.1;           // R2-3: ONSET = first touch

        inline double hFromM (double m) noexcept { return m * std::pow (kEpsilon + std::pow (m, 1.0 / kBeta), kGamma); }
        inline double grFromM (double m) noexcept { return kGamma * 20.0 * std::log10 (1.0 + std::pow (m, 1.0 / kBeta) / kEpsilon); }

        // m from h: monotonic, bisection in log m (table build only).
        inline double mFromH (double h) noexcept
        {
            if (h <= 0.0) return 0.0;
            double lo = std::log (1.0e-40), hi = std::log (1.0e6);
            for (int i = 0; i < 200; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                (hFromM (std::exp (mid)) < h ? lo : hi) = mid;
            }
            return std::exp (0.5 * (lo + hi));
        }

        // [P] field at which a steady 0 dBFS sine gives exactly 0.1 dB of GR (Drive 0 = ONSET)
        inline double onsetField() noexcept
        {
            const double u = std::pow (10.0, kOnsetGrDb / (20.0 * kGamma)) - 1.0;
            const double m = std::pow (kEpsilon * u, kBeta);
            return hFromM (m);
        }

        // GR (dB) against log10(h), tabulated once; linear interpolation.
        class Table
        {
        public:
            static const Table& get() { static const Table t; return t; }

            double grDb (double h) const noexcept
            {
                if (! (h > 0.0)) return 0.0;                              // silence: exactly no GR
                const double x = std::log10 (h);
                if (x <= kLo)                                             // far below: χ0 h regime, closed form
                {
                    const double m = h * std::pow (kEpsilon, -kGamma);
                    return grFromM (m);
                }
                const double pos = (std::min (x, kHi) - kLo) * kInvStep;
                const int i = std::min ((int) pos, kN - 2);
                const double f = pos - (double) i;
                const double v = gr[(size_t) i] + f * (gr[(size_t) i + 1] - gr[(size_t) i]);
                if (x > kHi) return v + (x - kHi) * slopeHi;              // beyond the table: asymptote
                return v;
            }

        private:
            static constexpr double kLo = -10.0, kHi = 4.0;
            static constexpr int kN = 8193;
            static constexpr double kInvStep = (double) (kN - 1) / (kHi - kLo);
            std::vector<double> gr;
            double slopeHi = 0.0;

            Table()
            {
                gr.resize ((size_t) kN);
                for (int i = 0; i < kN; ++i)
                    gr[(size_t) i] = grFromM (mFromH (std::pow (10.0, kLo + (double) i / kInvStep)));
                slopeHi = (gr[(size_t) kN - 1] - gr[(size_t) kN - 2]) * kInvStep;
            }
        };
    }

    //=========================================================================
    // Eddy screening (R2-1, R3-1): exact Mittag-Leffler form of the round-conductor
    // response, F(f) = Σ wₙ / (1 + j f / (f_k λₙ)),  wₙ = 4 / j₀ₙ²,  λₙ = j₀ₙ² / 2.
    // Product form used by the filter: F = Π(1 + s/(ω_k ζᵢ)) / Π(1 + s/(ω_k λₙ)),
    // ζᵢ the zeros of the truncated sum (24 terms plus the flat remainder).
    namespace eddy
    {
        inline constexpr int kTerms = 24;
        inline constexpr std::array<double, kTerms> kJ0Zeros {{
            2.4048255576957724, 5.5200781102863106, 8.6537279129110125, 11.791534439014281,
            14.930917708487787, 18.071063967910924, 21.211636629879258, 24.352471530749302,
            27.493479132040253, 30.634606468431976, 33.775820213573567, 36.917098353664045,
            40.05842576462824,  43.19979171317673,  46.341188371661815, 49.482609897397815,
            52.624051841114998, 55.765510755019982, 58.90698392608094,  62.048469190227166,
            65.189964800206866, 68.331469329856802, 71.472981603593738, 74.614500643701831 }};
        // [P] zeros of the 24-term sum plus remainder (computed by root bracketing, design_check.py)
        inline constexpr std::array<double, kTerms> kZeta {{
            7.341088840686889,  24.610395762322341, 51.754919987742248, 88.775782497224597,
            135.67715703934724, 192.46496351164186, 259.14688845413986, 335.73264029469431,
            422.23434390583247, 518.66709229523246, 625.04971099436887, 741.40582788607003,
            867.76539752312908, 1004.166924517323,  1150.6608020042634, 1307.3145056014826,
            1474.2210360646748, 1651.5134197223319, 1839.3914524447823, 2038.1759961464636,
            2248.435447404047,  2471.351342521742,  2710.3054961589328, 4157.0386238277042 }};
        inline double lambda (int n) noexcept { const double j = kJ0Zeros[(size_t) n]; return 0.5 * j * j; }

        // Skin-knee parameter f_k = ρ/(π µ r²), anchored so copper reads 350 Hz at 25 °C
        // (the value approved in round 3; S2's "350 Hz" was its first diffusion pole,
        // which here sits at 2.89 × f_k). [A: anchor]
        inline constexpr double kCopperKneeHz = 350.0;
        inline double restKneeHz (int m, double tempC) noexcept
        {
            return kCopperKneeHz * metal (m).rho / metal (kCopper).rho * resistanceRatio (m, tempC);
        }
        inline constexpr double kMidMatchCapHz = 12000.0;   // first-order sections matched at DC, min(√(fz·fp), 12 kHz), Nyquist
    }

    //=========================================================================
    // Latency and detector (R3-2): FIR Hilbert, linear phase, aligned with the audio.
    namespace detector
    {
        inline constexpr double kLatencySeconds = 2047.0 / 44100.0;    // 46.42 ms at every rate
        inline constexpr double kKaiserBeta = 5.65;                     // [P] minimises the worst quadrature error from 20 Hz
        inline int latencySamples (double fs) noexcept { return (int) std::lround (kLatencySeconds * fs); }
    }
}
