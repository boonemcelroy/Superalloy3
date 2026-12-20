/*
  ==============================================================================
    Superalloy 2 — MetalTable.h
    The metal menu. Two published numbers per metal enter the model:
      rho          resistivity (Ω·m, room temperature)          — as in Superalloy 1
      magneticGap  how far the metal sits from becoming magnetic at the
                   virtual operating temperature (25 °C), dimensionless:
                     g = 0  the metal is exactly at its magnetic onset
                     g = 1  no tendency to order at all
                     g < 0  already magnetic with no gate (Monel)
                   Ni / Co alloys:  g = (T − θ) / T   from the Curie point θ
                   pure metals:     g = 1 / S          from the Stoner enhancement S
                   (both are the inverse exchange enhancement in mean field)

    Source key (full references in README.md):
      [HO]  rev 1–5 HANDOFF §3 (datasheet-sourced in the earlier chats)
      [HER] Heraeus Precious Metals property table (annealed, 20 °C)
      [ZAP] Zapp MP35N precision-wire datasheet (annealed)
      [FWM] Fort Wayne Metals HAYNES 188 datasheet (22 °C)
      [SM6] Special Metals INCONEL 625 bulletin (via Aerospace Metals)
      [SMB] Special Metals bulletins: Monel 400, Inconel 718 (SMC-045),
            Inconel 625, Waspaloy (SMC-011) — Curie points and permeability
      [HAY] Haynes R-41 datasheet — permeability < 1.002 at 200 Oe
      [LU]  Lu et al., arXiv 1704.04275 — MP35N Curie–Weiss fit, θ 6.4 K, C 0.175 K
      [ZW]  Zwierzycki et al., cond-mat/0402088 Table III — Stoner enhancement
            Cu 1.1, Pt 2.2

    Labels: [D] published value  [P] derived by standard equation  [A] assumption
  ==============================================================================
*/
#pragma once

#include <array>

namespace superalloy
{
    namespace gap
    {
        inline constexpr double kOperatingK = 298.15;       // [A] virtual operating temperature, 25 °C
        inline constexpr double kCurieConstantProxy = 0.175; // [D] MP35N Curie constant (K) [LU], used as proxy [A]

        // [P] Ni/Co alloy with a known (paramagnetic) Curie point θ in kelvin.
        constexpr double curie (double thetaK) { return (kOperatingK - thetaK) / kOperatingK; }
        // [P] Curie–Weiss, chi = C / (T − θ): only the permeability at room
        // temperature is published, so θ comes from it with the proxy Curie constant.
        constexpr double curieWeiss (double muR) { return (kCurieConstantProxy / (muR - 1.0)) / kOperatingK; }
        // [P] exchange-enhanced paramagnet: 1 − I·N(E_F) = 1 / S.
        constexpr double stoner (double S) { return 1.0 / S; }
    }

    struct Metal
    {
        const char* menuName;     // exactly as shown in the "Metal" dropdown
        double rho;               // Ω·m; 0 = superconducting reference
        const char* source;       // provenance tag for rho
        double magneticGap;       // see header; ignored for the superconductor (never gated)
        const char* gapBasis;     // provenance of the gap, shown in docs and harness
    };

    inline constexpr int kNumMetals = 15;
    inline constexpr int kSuperconductor = 0;

    inline constexpr std::array<Metal, kNumMetals> kMetals {{
        { "Superconductor (NbTi, 0 \xCE\xA9 reference)", 0.0,      "physics",
          0.0,                       "not gated: a superconductor expels flux (Meissner); the null reference" },
        { "Silver \xE2\x80\x94 Ohno Continuous Cast 7N",  15.87e-9, "[HO]",
          gap::stoner (1.1),         "[A] Stoner S = 1.1, taken equal to copper (s-band noble metal)" },
        { "Copper \xE2\x80\x94 Grade 1 6N OFC",           16.78e-9, "[HO]",
          gap::stoner (1.1),         "[D] Stoner S = 1.1 [ZW]" },
        { "Gold \xE2\x80\x94 pure",                        22.14e-9, "[HO]",
          gap::stoner (1.1),         "[A] Stoner S = 1.1, taken equal to copper (s-band noble metal)" },
        { "Rhodium",                                       43.0e-9,  "[HER]",
          gap::stoner (1.8),         "[A] Stoner S = 1.8, between Pt and Cu by measured susceptibility (Pt > Rh > Ir)" },
        { "Iridium",                                       49.0e-9,  "[HER]",
          gap::stoner (1.3),         "[A] Stoner S = 1.3, same reasoning as rhodium" },
        { "Platinum-Iridium 10 (kilogram-prototype alloy)",250.0e-9, "[HER]",
          gap::stoner (2.0),         "[D]+[A] Pt S = 2.2 [ZW], diluted 10 % by iridium: S = 2.0" },
        { "Monel 400",                                     0.53e-6,  "[HO]",
          gap::curie (273.15 + 35.0),"[D] Curie point 21–49 °C [SMB]; midpoint 35 °C: magnetic at 25 °C with no gate" },
        { "Haynes 188",                                    1.01e-6,  "[FWM]",
          gap::curie (6.4),          "[A] 'non-magnetic', no number published; Co-Ni-Cr base like MP35N, so MP35N's θ = 6.4 K" },
        { "MP35N",                                         1.03e-6,  "[ZAP]",
          gap::curie (6.4),          "[D] Curie–Weiss θ = 6.4 K [LU]" },
        { "Waspaloy",                                      1.22e-6,  "[HO]",
          gap::curieWeiss (1.004),   "[D]+[A] permeability 1.004 at 200 Oe [SMB]; θ ≈ 254 K via Curie–Weiss with the proxy C" },
        { "Inconel 718",                                   1.24e-6,  "[HO]",
          gap::curie (273.15 - 112.0),"[D] Curie point −112 °C, annealed and aged [SMB]" },
        { "Hastelloy C-276",                               1.26e-6,  "[HO]",
          1.0,                       "[D]+[A] permeability 1.0002 (Special Metals); the proxy C gives θ < 0, so θ = 0 taken" },
        { "Inconel 625",                                   1.29e-6,  "[SM6]",
          gap::curieWeiss (1.0006),  "[D]+[A] Curie point below −196 °C [SMB]; permeability 1.0006 gives θ ≈ 6.5 K" },
        { "Ren\xC3\xA9 41",                                1.29e-6,  "[HO]",
          gap::curieWeiss (1.002),   "[D]+[A] permeability < 1.002 [HAY], an upper bound used as the value: θ ≈ 211 K" },
    }};

    inline constexpr int kDefaultMetal = 2; // Copper (reference)
}
