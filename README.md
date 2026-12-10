# Superalloy 3 — v0.1

**wavRely Mastering Systems** · VST3 · Audio Unit (macOS) · AAX when the Avid SDK is supplied · Windows, macOS (universal), Linux · JUCE 9.0.6

Superalloy 3 is the suite's compressor. Superalloy and Superalloy 2 never change dynamics; Superalloy 3 does, and its gain reduction comes from the metal itself. The signal is carried on the winding's own magnetic flux through a current-driven step-up / step-down transformer pair. Drive is the step-up ratio: it sets the bus voltage, up to 950.9 kV. The bus field magnetises the gated metal, its permeability falls, and the coupled level falls with it. Attack and release are the winding's resistance charging the timing capacitance, so they belong to the metal. The winding heats with the programme and glows like hot metal, and the hotter it runs the slower it gets.

The face: **Metal**, **Drive** (calibrated to 0 dBFS: 0 dB is ONSET), **Output**, **Bypass**. The **Sidechain** fold-out: Key Internal / External, SC Listen, high-pass and low-pass at 12 / 18 / 24 dB/oct, and a bell with variable Q.

![Superalloy 3 v0.1, René 41 at Drive +18, winding at a cherry glow](docs/Superalloy3_v0.1_gui_cherry.png)

---

## 1. The physics, and what we changed about it

Kept: Ohm, Joule heating, RC charging, Curie–Weiss, Arrott–Noakes critical behaviour, Stoner enhancement, eddy screening, Stefan–Boltzmann cooling, blackbody colour.

| ID | Law | Edit | Why |
|---|---|---|---|
| DEL-0 | Gate supply inductance | Zero (from S2) | The gate follows instantly |
| DEL-1 | Electrostatic screening | Deleted (from S2) | The gate reaches the whole winding |
| DEL-2 | Static-charge side effects | Force and leakage deleted; the charge on the timing capacitance is kept | It is the envelope |
| DEL-3 | Breakdown, Paschen, corona | Deleted (from S2) | Up to 950.9 kV |
| — | S2's DEL-4, self-heating | **Lifted**: Joule heating kept (magnetocaloric still deleted) | Heat is a feature in S3 |
| DEL-5 | Barkhausen noise, magnetostriction | Deleted (from S2) | Mastering grade |
| DEL-6 | Winding Johnson noise and self-capacitance | Deleted | No added noise, no HF resonance |
| DEL-7 | Melting and failure | The winding stops 15 K below its melting point | The glow tops out where the metal would melt |
| DEL-8 | Field limit of the current route | Deleted | The envelope magnetises the metal directly |
| DEL-9 | Per-metal heating power and emissivity | Normalised: the same temperature at the same drive | Every metal reaches its glow range |

## 2. The engine

```
main ─ delay ─ up ×F ─ [ g · eddy screening ] − x ─ down ×F ─┐   (difference path)
     └────────────────── delay 46.4 ms ───────────────────── + ─ Output ─ out
key (Internal = main / External) ─ SC EQ ─ FIR Hilbert |x + jH{x}| ─ RC through the metal ─ field h
h → Arrott–Noakes → g = µc/µr → eddy corners          heat: i²R → winding temperature → R(T), corners, glow, gate
```

- **Static curve.** Arrott–Noakes, (h/m)^(1/γ) = ε + m^(1/β), 3D Heisenberg exponents β = 0.3689, γ = 1.3960 (δ = 4.784), ε = 0.01. GR = −20·log10(m / χ0·h). The ratio rises toward δ and never reaches it.
- **ONSET.** Drive 0 dB = first touch: 0.100 dB of GR on a steady 0 dBFS 100 Hz sine, SC EQ off, 60 kV on the bus.
- **Detector.** FIR Hilbert transformer (type III, Kaiser β = 5.65), zero-latency partitioned convolution; the analytic envelope; linked stereo (the larger channel). The main path is delayed by the same 46.4 ms, so detector and audio line up at every frequency.
- **Timing.** Attack τa = R(T)·C, one release τr = k·R(T)·C, anchored at René 41 = 30 ms / 5 s and scaled by resistivity: 81× from silver to René 41.
- **Literal tone.** Eddy screening of a round conductor, G = g·F(f; f_k/g)/F(f; f_k), F the exact Mittag-Leffler (Bessel) form. Copper, silver and gold compress fully below their corners and about half as many dB above; the superalloys compress evenly to 20 kHz. Implemented as 48 first-order sections on an oversampled difference path (×4 at 44.1/48 kHz, ×2 at 88.2/96 kHz, none at 176.4 kHz and above). At rest the difference is exactly zero.
- **Heat.** Normalised Joule heating at the bus voltage, Stefan–Boltzmann plus convective cooling, τ = 0.2 s at 525 °C. A steady 0 dBFS sine reaches 525 °C (Draper point, dull red) at Drive +12. Each metal has its own winding; idle windings cool toward 25 °C.
- **Gate.** The S2 ladder, re-locked as the winding heats (Curie metals' gap grows; Stoner metals' gap is fixed). A readout; Drive sets the compression.

## 3. Numbers

GR on a steady 0 dBFS sine, by Drive (ONSET = first touch):

| Drive (dB) | −24 | −12 | 0 | +6 | +12 | +18 | +24 |
|---|---|---|---|---|---|---|---|
| GR (dB) | 0.00 | 0.00 | 0.10 | 0.55 | 2.09 | 4.94 | 8.62 |
| Bus at 0 dBFS (kV) | 3.79 | 15.07 | 60.00 | 119.7 | 238.9 | 476.6 | 950.9 |
| Steady winding (°C) | 26 | 34 | 130 | 284 | 525 | 868 | 1,347 (capped per metal) |

Per metal (25 °C; release lengthens with heat by R(T)/R(25 °C)):

| Metal | Attack | Release | Eddy corner | Gate 25 °C | Gate 525 °C | Cap (°C) | ×R at 525 / 800 / 1,100 °C |
|---|---|---|---|---|---|---|---|
| Superconductor | — | — | — | not gated | — | — | null reference |
| Silver | 0.37 ms | 62 ms | 331 Hz | +54.49 kV | +54.49 kV | 946.8 | 2.90 / 3.94 / 4.50 |
| Copper | 0.39 ms | 65 ms | 350 Hz | +54.49 kV | +54.49 kV | 1,069.6 | 2.95 / 4.02 / 5.07 |
| Gold | 0.51 ms | 86 ms | 462 Hz | +54.49 kV | +54.49 kV | 1,049.2 | 2.70 / 3.63 / 4.48 |
| Rhodium | 1.00 ms | 167 ms | 897 Hz | +33.07 kV | +33.07 kV | 1,949 | 3.18 / 4.38 / 5.69 |
| Iridium | 1.14 ms | 190 ms | 1.02 kHz | +46.02 kV | +46.02 kV | 2,431 | 3.15 / 4.33 / 5.62 |
| Pt-Ir 10 | 5.81 ms | 969 ms | 5.21 kHz | +29.70 kV | +29.70 kV | 1,765 | 1.90 / 2.40 / 2.94 |
| Monel 400 | 12.3 ms | 2.05 s | 11.1 kHz | −2.63 kV | +36.60 kV | 1,285 | 1.26 / 1.41 / 1.57 |
| Haynes 188 | 23.5 ms | 3.92 s | 21.1 kHz | +58.70 kV | +59.51 kV | 1,285 | 1.12 / 1.16 / 1.17 |
| MP35N | 24.0 ms | 3.99 s | 21.5 kHz | +58.70 kV | +59.51 kV | 1,300 | 1.12 / 1.19 / 1.26 |
| Waspaloy | 28.4 ms | 4.73 s | 25.4 kHz | +8.29 kV | +40.68 kV | 1,315 | 1.09 / 1.13 / 1.19 |
| Inconel 718 | 28.8 ms | 4.81 s | 25.9 kHz | +27.25 kV | +47.76 kV | 1,245 | 1.09 / 1.14 / 1.19 |
| Hastelloy C-276 | 29.3 ms | 4.88 s | 26.3 kHz | +60.00 kV | +60.00 kV | 1,308 | 1.05 / 1.08 / 1.11 |
| Inconel 625 | 30.0 ms | 5.00 s | 26.9 kHz | +58.68 kV | +59.51 kV | 1,275 | 1.07 / 1.06 / 1.04 |
| René 41 | 30.0 ms | 5.00 s | 26.9 kHz | +17.18 kV | +44.01 kV | 1,301 | 1.08 / 1.13 / 1.18 |

Eddy screening, GR in dB at each frequency when the low-frequency GR is 6 dB (cold):

| Metal | 30 Hz | 100 Hz | 300 Hz | 1 kHz | 3 kHz | 10 kHz | 20 kHz |
|---|---|---|---|---|---|---|---|
| Silver | 6.00 | 5.97 | 5.74 | 4.26 | 3.01 | 3.16 | 3.11 |
| Copper | 6.00 | 5.97 | 5.77 | 4.36 | 3.01 | 3.17 | 3.12 |
| Gold | 6.00 | 5.98 | 5.86 | 4.86 | 3.10 | 3.19 | 3.13 |
| Rhodium | 6.00 | 6.00 | 5.96 | 5.62 | 4.06 | 3.06 | 3.19 |
| Iridium | 6.00 | 6.00 | 5.97 | 5.70 | 4.31 | 3.02 | 3.19 |
| Pt-Ir 10 | 6.00 | 6.00 | 6.00 | 5.99 | 5.89 | 5.05 | 3.80 |
| Monel 400 | 6.00 | 6.00 | 6.00 | 6.00 | 5.98 | 5.74 | 5.13 |
| Haynes 188 | 6.00 | 6.00 | 6.00 | 6.00 | 5.99 | 5.93 | 5.72 |
| Inconel 718 | 6.00 | 6.00 | 6.00 | 6.00 | 6.00 | 5.95 | 5.81 |
| René 41 | 6.00 | 6.00 | 6.00 | 6.00 | 6.00 | 5.95 | 5.82 |

## 4. The face

- **Drive** carries its zones on the track: **GREEN** below ONSET (no compression), **VERGE** from ONSET to +12 (compressing, winding below a visible glow), **GLOW** above (dull red at +12, cherry near +18, orange near +24, on a steady 0 dBFS sine). Beside it: the bus voltage at 0 dBFS and the step-up ratio. Double-click returns to ONSET; ONSET is a detent.
- **Gain reduction** with the zone the programme is actually in (GREEN, VERGE, GLOW; NULL on the superconductor).
- **Winding**: a transformer emblem lit by the winding temperature as hot metal, the temperature, and the gate voltage re-locked to that heat.
- **Sidechain**: the button shows the key (KEY INTERNAL, KEY EXTERNAL, or KEY EXT · NO INPUT when the host has not connected the sidechain bus).

![Superalloy 3 v0.1, the sidechain fold-out](docs/Superalloy3_v0.1_gui_sidechain.png)

## 5. Owner rulings (December 2026)

| | Ruling |
|---|---|
| Panel | Drive slider; gate locked at each metal's onset; level-neutral. Face: Metal, Drive, Output, Bypass |
| Threshold | Matched threshold, depth and band for every metal |
| Speed | Physics: τ ∝ ρ, 81×, anchored at René 41 = 30 ms / 5 s |
| Heat | Real temperature slopes ("we can tune further later"); heat only slows timing; the gate re-locks |
| Tone | Literal physics (eddy screening, computed) |
| Curve | Arrott–Noakes with 3D Heisenberg exponents; ONSET = first touch; Drive ±24 dB |
| Detector | Hilbert (FIR, linear phase, 46.4 ms at every rate) |
| Release | Single exponential ("dual release is counterproductive to hearing these metals and alloys in their true fashion") |
| Sidechain | Open sidechain, internal by default, SC EQ (HP and LP 12/18/24, bell with variable Q), SC Listen, external key |
| Glow | Heat response about 0.2 s, glows on each hit; every metal heats into its glow range at the same drive, capped below melting |
| Meter | One GR number (low-frequency GR) |

## 6. Verification (this build, Linux x86_64)

- `verifySuperalloy3`: **68 of 68 checks** ([report](reports/verifySuperalloy3_linux.txt)). Static curve and ONSET; bit-exact null at rest and on the superconductor at all 8 rates (44.1–384 kHz, latency 46.417 ms each); matched depth across all 14 metals; attack and release equal the RC law sample for sample, release a single exponential, slowdown with heat; eddy screening within 0.045 dB of the Bessel truth to 20 kHz (designed response at 176.4–384 kHz, and end to end through the oversampled path at 44.1, 96 and 352.8 kHz); Hilbert quadrature within 0.0175 dB from 20 Hz at every rate; Butterworth SC EQ; external key and SC Listen bit-exact; monotonic static curve; no clicks on metal changes; bit-identical across block sizes; thermal 525 °C and τ 0.2 s; caps; gate ladder and re-lock.
- `hostcheckSuperalloy3` (the built VST3 in JUCE's VST3 host, 44.1 / 48 / 96 / 352.8 kHz, single and double precision): **all checks passed** ([report](reports/hostcheckSuperalloy3_linux.txt)).
- pluginval strictness 10, 44.1–352.8 kHz, blocks 1–4096: **SUCCESS** ([report](reports/pluginval_linux.txt)).
- CPU, stereo, steady compression, on the shared Linux build machine (it varies by about 10 % between runs): 8 % of one core at 44.1 kHz, 12 % at 96 kHz, 17 % at 192 kHz, 41 % at 352.8 kHz.

## 7. Disclosed in writing

1. The copper "rest corner" of 350 Hz anchors the skin-knee parameter f_k. Superalloy 2's 350 Hz was its first diffusion pole, which here sits at 2.89·f_k.
2. René 41 and Waspaloy have no published resistivity slope: Haynes 282's is used [A].
3. Linear slopes (0–100 °C) are extrapolated; real copper and silver bend upward near melting, so their hot slowdown is understated.
4. The eddy cascade's phase on the superalloys is about 1.3° short of the Bessel truth at 20 kHz (magnitude within 0.045 dB).
5. GR below 1×10⁻⁶ dB is exactly zero, so the path is bit-exact below about −37 dBFS at Drive 0.
6. One thermal time constant for every metal (per-metal heat capacity is a later refinement).
7. An abrupt onset lifts the analytic envelope briefly (a property of the Hilbert transform); slow metals hold it through their long release.
8. The detector holds the peak of its own ripple: at 100 Hz the GR reads 0.001 dB above the ideal curve at Drive +12, 0.002 dB at +24.
9. Temperatures move only while the host processes audio.
10. A mono main with a stereo key uses the first key channel.
11. Rates below 44.1 kHz run with reduced tone accuracy (internal rate below 176.4 kHz).

## 8. Build

- **Windows (VS2026):** `build_windows.cmd` (builds, runs `verifySuperalloy3`, `hostcheckSuperalloy3` and pluginval if found; `install` copies the tested VST3). JUCE from `C:\Dev\JUCE` by default.
- **macOS:** `.github/workflows/macos.yml` builds universal VST3 + AU, signs, runs the harness, host check, auval and pluginval, and packages with `Install.command`.
- **Linux / any CMake:** `cmake -B build -DWAVRELY_JUCE_DIR=<JUCE 9.0.6> -DWAVRELY_BUILD_HOSTCHECK=ON && cmake --build build --config Release`.

Plugin code `Sal3`, manufacturer `Wvry`, bundle `com.wavrely.superalloy3`: loads alongside Superalloy and Superalloy 2.

## Sources

- A. Arrott and J. E. Noakes, *Phys. Rev. Lett.* 19, 786 (1967) — equation of state near the Curie point.
- M. Campostrini et al., *Phys. Rev. B* 65, 144520 (2002) — 3D Heisenberg critical exponents.
- Special Metals, Haynes, Ulbrich, Aerospace Metals, California Fine Wire, Deringer-Ney, Heraeus datasheets; Swanger, *J. Res. NBS* 3, 1029 (1929) — resistivities, slopes, Curie points, melting ranges.
- Superalloy 2 metal table and gate ladder; wavRely 630 Metal Dossier rev4/rev5.
