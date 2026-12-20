# Superalloy 3 — v0.2

**wavRely Mastering Systems** · VST3 · Audio Unit (macOS) · AAX when the Avid SDK is supplied · Windows, macOS (universal), Linux · JUCE 9.0.6

Superalloy 3 is the suite's compressor. Superalloy and Superalloy 2 never change dynamics; Superalloy 3 does, and its gain reduction comes from the metal itself. The signal is carried on the winding's own magnetic flux through a current-driven step-up / step-down transformer pair. Drive is the step-up ratio: it sets the bus voltage, up to 950.9 kV. The bus field magnetises the gated metal, its permeability falls, and the coupled level falls with it. Attack and release are the winding's resistance charging the timing capacitance, so they belong to the metal. The winding heats with the programme and glows like hot metal, and the hotter it runs the slower it gets.

The face: **Metal**, **EQ** (Superalloy 2 at Gate Below, in full, ahead of the compressor), **Drive** (calibrated to 0 dBFS: 0 dB is ONSET), **Output**, **Bypass**. The **Sidechain** fold-out: Key Internal / External, SC Listen, high-pass and low-pass at 12 / 18 / 24 dB/oct, and a bell with variable Q.

![Superalloy 3 v0.2, René 41 at Drive +18, the windings at a cherry glow](docs/Superalloy3_v0.2_gui_cherry.jpg)

### New in v0.2

- **EQ.** Superalloy 2 at Gate Below, its curve and its harmonics, run from Superalloy 2's own code, placed in front of the compressor (section 2). Total latency unchanged.
- **The face.** Rendered in Blender (Cycles): the full chain, T1 step-up, the gated metal and T2 step-down, at 1000 × 360 in the window. The windings take the selected metal's colour and glow in real time from the winding temperature the engine computes, with their light on the stage and the porcelain. A machined graphite faceplate, rendered fader caps, a 24-lamp gain-reduction display. Resizable 70–160 %, saved with the session.
- **Drive resolution.** 13.7 px per dB at 100 % (21.9 px at 160 %), Shift-drag for fine (one fifth of the speed), click either display window to type a value (0.01 dB steps).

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
in ─┬─ EQ: Superalloy 2 at Gate Below (EQ off: the same latency, a pure delay) ─┐
    │                                                                           │
    │   ┌───────────────────────────────────────────────────────────────────────┘
    │   └─ delay ─ up ×F ─ [ g · eddy screening ] − x ─ down ×F ─┐   (difference path)
    │   └──────────── delay 46.4 ms − L(EQ) ─────────────────── + ─ Output ─ out
    │
    └─ key (Internal = the raw input / External) ─ SC EQ ─ FIR Hilbert |x + jH{x}| ─ RC through the metal ─ field h
       h → Arrott–Noakes → g = µc/µr → eddy corners        heat (raw input): i²R → winding temperature → R(T), corners, glow, gate
```

- **Static curve.** Arrott–Noakes, (h/m)^(1/γ) = ε + m^(1/β), 3D Heisenberg exponents β = 0.3689, γ = 1.3960 (δ = 4.784), ε = 0.01. GR = −20·log10(m / χ0·h). The ratio rises toward δ and never reaches it.
- **ONSET.** Drive 0 dB = first touch: 0.100 dB of GR on a steady 0 dBFS 100 Hz sine, SC EQ off, 60 kV on the bus.
- **Detector.** FIR Hilbert transformer (type III, Kaiser β = 5.65), zero-latency partitioned convolution; the analytic envelope; linked stereo (the larger channel). The main path is delayed by the same 46.4 ms, so detector and audio line up at every frequency.
- **Timing.** Attack τa = R(T)·C, one release τr = k·R(T)·C, anchored at René 41 = 30 ms / 5 s and scaled by resistivity: 81× from silver to René 41.
- **Literal tone.** Eddy screening of a round conductor, G = g·F(f; f_k/g)/F(f; f_k), F the exact Mittag-Leffler (Bessel) form. Copper, silver and gold compress fully below their corners and about half as many dB above; the superalloys compress evenly to 20 kHz. Implemented as 48 first-order sections on an oversampled difference path (×4 at 44.1/48 kHz, ×2 at 88.2/96 kHz, none at 176.4 kHz and above). At rest the difference is exactly zero.
- **Heat.** Normalised Joule heating at the bus voltage, Stefan–Boltzmann plus convective cooling, τ = 0.2 s at 525 °C. A steady 0 dBFS sine reaches 525 °C (Draper point, dull red) at Drive +12. Each metal has its own winding; idle windings cool toward 25 °C.
- **Gate.** The S2 ladder, re-locked as the winding heats (Curie metals' gap grows; Stoner metals' gap is fixed). A readout; Drive sets the compression.

### EQ (v0.2)

- **What it is.** Superalloy 2 at Gate Below, in full: its curve and its harmonics. The code is Superalloy 2 v0.2.0's own, vendored unmodified (`Source/S2`, SHA-256 in `Source/S2/VENDORED.md`), with Superalloy 2's oversampler, metal bank and gate position, for the metal selected in Superalloy 3.
- **Where it sits: in front of the compressor.** Superalloy 2 then sees exactly the source it sees on its own, so the EQ is Superalloy 2, bit for bit (proved in the host check). The compressor controls everything it outputs, the EQ's harmonics included. Output stays a pure level control (after the compressor, Output and the gain reduction would change the EQ's harmonics). The detector, its kernel and the latency are untouched.
- **How it switches.** Superalloy 2 runs all the time, so its cores stay magnetised by the programme exactly as in Superalloy 2. The button crossfades over 40 ms between its output and the same input delayed by its latency (101 samples at 44.1/48 kHz, 87 at 88.2/96 kHz, 0 at 176.4 kHz and above), which the compressor's own delay absorbs: total latency stays 46.4 ms at every rate. Once the fade is out, each path is exact.
- **What it does not touch.** The detector (internal key) and the winding's heat take the raw input, so the gain reduction is computed from the same signal with EQ on or off: the EQ changes the tone, never the compression.

## 3. Numbers

GR on a steady 0 dBFS sine, by Drive (ONSET = first touch):

| Drive (dB) | −24 | −12 | 0 | +6 | +12 | +18 | +24 |
|---|---|---|---|---|---|---|---|
| GR (dB) | 0.00 | 0.00 | 0.10 | 0.55 | 2.09 | 4.94 | 8.62 |
| Bus at 0 dBFS (kV) | 3.79 | 15.07 | 60.00 | 119.7 | 238.9 | 476.6 | 950.9 |
| Steady winding (°C) | 26 | 34 | 130 | 284 | 525 | 868 | 1,347 (capped per metal) |

**Range and resolution.** In this model they are independent. There is no noise floor to resolve against (64-bit maths; the paramagnetic rest state is exactly 0 dB of GR) and no breakdown, so the top of the range is simply where Drive stops: +24 dB, 950.9 kV. Raising it would cost no resolution, only slider travel per dB. +24 gives 8.62 dB of GR on a 0 dBFS sine and 2.09 dB where the envelope sits at −12 dBFS; +48 would give 26.2 dB and 17.1 dB. The local ratio never exceeds δ = 4.78:1 (2.98 at +24, 3.89 at +36, 4.36 at +48). Owner ruling: keep +24.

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

- **Header.** METAL (the full menu), **EQ** with its lamp (amber, "S2 · BELOW"), **BYPASS** with its lamp (red).
- **The chain.** T1 shows the step-up ratio and the bus voltage at 0 dBFS; the gated metal shows the gate voltage, re-locked to the winding's heat (NOT GATED on the superconductor); T2 shows the step-down ratio and the 17.37 V line; below, the winding temperature, in the colour of its glow once it glows. The windings take the metal's colour, and from the winding temperature the engine computes they glow: invisible below 480 °C, dull red at the Draper point (525 °C, Drive +12 on a 0 dBFS sine), cherry near +18, orange to yellow-white toward each metal's cap. The glow is Planck's law through the CIE 1931 observer, added in linear light over the render together with its light on the stage and the porcelain and the camera's bloom; it follows each hit (thermal τ 0.2 s), up to 30 frames a second.
- **Drive** rides a slotted bed; the scale is printed above it (ONSET at 0) and the zones below: **GREEN** below ONSET (no compression), **VERGE** from ONSET to +12 (compressing, winding below a visible glow), **GLOW** above. ONSET is a detent; double-click returns to it. Shift-drag for fine; click the display to type.
- **Output**: the same, 0 dB detent.
- **Gain reduction**: the number, 24 one-dB lamps with a 1.5 s peak hold, and the zone the programme is actually in (GREEN, VERGE, GLOW; NULL on the superconductor).
- **Sidechain**: the button shows the key (KEY INTERNAL, KEY EXTERNAL, or KEY EXT · NO INPUT when the host has not connected the sidechain bus); it opens the fold-out over the chain.

![Superalloy 3 v0.2 at rest, copper](docs/Superalloy3_v0.2_gui_rest.jpg)
![Superalloy 3 v0.2, iridium at 1,900 °C](docs/Superalloy3_v0.2_gui_whitehot.jpg)
![Superalloy 3 v0.2, the sidechain fold-out](docs/Superalloy3_v0.2_gui_sidechain.jpg)

How the face is made (`render/`, Blender 5.3 through `bpy`, Cycles on the CPU):

- `hero_scene.py` builds the chain (EI-core transformers with copper-wound bobbins, porcelain bushings, a toroidal winding on a porcelain post, two gate electrodes, the bus) and renders four passes at 2000 × 720: base (windings black), white (windings of F0 = 1), emit (lights off, windings emitting) and direct (only the windings, for the bloom).
- `make_assets.py` turns them into three layers at 2× and 1×: the base, what a winding of F0 = 1 adds (scaled by each metal's F0 at run time), and the glow (spill plus bloom, stored as code = 255·n^(1/3) and dithered, so the darkest spill keeps its precision); it also writes `Source/HeroLayout.h` (the glow scale and the chain's points, projected through the camera, for the callouts).
- `panel_plate.py` renders the faceplate straight on (1 px = 1 mm) and writes `Source/PanelLayout.h`, which places every control, so the controls and the plate cannot drift apart. `fader_cap.py` renders the cap. `blackbody_lut.py` writes `Source/BlackbodyTable.h`.
- At run time the editor composes in linear light at the screen's own density (the 2× layers on high-density screens): 0.8 ms per glow frame at 1×, 3.6 ms at 2× (Linux build machine), and nothing while the winding does not glow.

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
| EQ (v0.2) | Superalloy 2 at Gate Below, full sound (curve and harmonics), at the best place in the chain |
| Drive range (v0.2) | Keep +24 dB |
| Face (v0.2) | The full chain, rendered, with live glowing windings |

## 6. Verification (this build, Linux x86_64)

- `verifySuperalloy3`: **71 of 71 checks** ([report](reports/verifySuperalloy3_linux.txt)). Static curve and ONSET; bit-exact null at rest and on the superconductor at all 8 rates (44.1–384 kHz, latency 46.417 ms each); matched depth across all 14 metals; attack and release equal the RC law sample for sample, release a single exponential, slowdown with heat; eddy screening within 0.045 dB of the Bessel truth to 20 kHz (designed response at 176.4–384 kHz, and end to end through the oversampled path at 44.1, 96 and 352.8 kHz); Hilbert quadrature within 0.0175 dB from 20 Hz at every rate; Butterworth SC EQ; external key and SC Listen bit-exact; monotonic static curve; no clicks on metal changes; bit-identical across block sizes; thermal 525 °C and τ 0.2 s; caps; gate ladder and re-lock. New in v0.2: with the main input arriving late by the EQ's latency (101, 87 and 0 samples) and the key and heat taken from the raw input, the output is bit-identical and the latency unchanged.
- `hostcheckSuperalloy3` (the built VST3 in JUCE's VST3 host, 44.1 / 48 / 96 / 352.8 kHz, single and double precision): **all checks passed** ([report](reports/hostcheckSuperalloy3_linux.txt)). New in v0.2, against the Superalloy 2 VST3 in the same host: EQ on with no gain reduction equals Superalloy 2 at Gate Below, bit for bit, for copper, Pt-Ir, Inconel 718 and René 41; EQ switched on mid-stream equals EQ on from the start, bit for bit, once its fade is out; no click on the switch; on the static curve with EQ on.
- pluginval strictness 10, 44.1–352.8 kHz, blocks 1–4096, the editor included: **SUCCESS** ([report](reports/pluginval_linux.txt)).
- CPU, stereo, steady compression, on the shared Linux build machine (it varies by about 10 % between runs): the compressor 8.4 % of one core at 44.1 kHz, 10.6 % at 96 kHz, 18.8 % at 192 kHz, 39.6 % at 352.8 kHz; Superalloy 2 (the EQ, always running) adds 10.2 %, 11.1 %, 11.1 % and 20.4 %. The face: 0.8 ms per glow frame at 1×, 3.6 ms at 2×, at up to 30 frames a second, only while the winding glows.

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
12. **The EQ is subtle by design.** Superalloy 2 has no "Subtle" position: its Gate positions are Below, Onset and Past, and Below is its quietest. At Below its curve is within 0.1 dB of flat for every metal (René 41 −0.062 dB at 20 Hz and −0.039 dB at 20 kHz; Pt-Ir −0.095 dB at 20 kHz; copper +0.005 / −0.008 dB), and most of what it adds is its second harmonic, about −83 dB at 0 dBFS (roughly ten times cleaner than Onset). At that size no placement can sound better "by far"; front of the compressor wins on correctness (section 2).
13. Superalloy 2 runs all the time, also with EQ off, so switching it on is seamless and its cores are already magnetised by the programme: it adds about 10 % of a core (stereo) at 44.1–96 kHz and 20 % at 352.8 kHz.
14. The glow follows the winding temperature the engine computes; the render's lighting, the windings' colour per metal (F0) and the glow's on-screen gain are chosen for the look.

## 8. Build

- **Windows (VS2026):** `build_windows.cmd` (builds, runs `verifySuperalloy3`, `hostcheckSuperalloy3` and pluginval if found; `install` copies the tested VST3). JUCE from `C:\Dev\JUCE` by default. When Superalloy 2 is installed (`C:\Program Files\Common Files\VST3\Superalloy 2.vst3`), the host check also proves the EQ equals it, bit for bit.
- **macOS:** `.github/workflows/macos.yml` builds universal VST3 + AU, signs, runs the harness, host check, auval and pluginval, and packages with `Install.command`.
- **Linux / any CMake:** `cmake -B build -DWAVRELY_JUCE_DIR=<JUCE 9.0.6> -DWAVRELY_BUILD_HOSTCHECK=ON && cmake --build build --config Release`.
- The rendered face is checked in (`Resources/`); `render/` regenerates it with Blender 5.3's Python module (`pip install bpy`, plus numpy and opencv).

Plugin code `Sal3`, manufacturer `Wvry`, bundle `com.wavrely.superalloy3`: loads alongside Superalloy and Superalloy 2.

## Sources

- A. Arrott and J. E. Noakes, *Phys. Rev. Lett.* 19, 786 (1967) — equation of state near the Curie point.
- M. Campostrini et al., *Phys. Rev. B* 65, 144520 (2002) — 3D Heisenberg critical exponents.
- Special Metals, Haynes, Ulbrich, Aerospace Metals, California Fine Wire, Deringer-Ney, Heraeus datasheets; Swanger, *J. Res. NBS* 3, 1029 (1929) — resistivities, slopes, Curie points, melting ranges.
- Superalloy 2 metal table and gate ladder; wavRely 630 Metal Dossier rev4/rev5.
- C. Wyman, P.-P. Sloan and P. Shirley, *JCGT* 2(2), 2013 — analytic fit of the CIE 1931 colour-matching functions (the glow colour).
- Barlow Semi Condensed by Jeremy Tribby, SIL Open Font License 1.1 (`Resources/Fonts/OFL.txt`).
