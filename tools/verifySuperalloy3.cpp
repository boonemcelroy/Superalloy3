/*
  ==============================================================================
    verifySuperalloy3 — physics and engineering checks on the Superalloy 3 engine
    (JUCE-free: drives Engine3 directly, double precision).
    Usage: verifySuperalloy3 [--quick]      exit code 0 only if every check passes
  ==============================================================================
*/
#include "Engine3.h"
#include "ConsoleUtf8.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>

using namespace s3;

namespace
{
    int failures = 0, checks = 0;

    void report (bool ok, const std::string& what, const std::string& detail)
    {
        ++checks; if (! ok) ++failures;
        std::printf ("  [%s] %-62s %s\n", ok ? "PASS" : "FAIL", what.c_str(), detail.c_str());
        std::fflush (stdout);
    }

    std::string fmt (const char* f, ...)
    {
        char buf[768];
        va_list ap; va_start (ap, f); std::vsnprintf (buf, sizeof buf, f, ap); va_end (ap);
        return buf;
    }

    double db (double x) { return 20.0 * std::log10 (std::max (x, 1e-300)); }

    using Buf = std::vector<std::vector<double>>;
    Buf makeBuf (int ch, int n) { return Buf ((size_t) ch, std::vector<double> ((size_t) n, 0.0)); }

    // run the engine over whole buffers in blocks; perBlock may change the settings at a block start
    void run (Engine& e, const Buf& in, const Buf* key, Buf& out, const EngineSettings& s, int block = 512,
              const std::function<void (int, EngineSettings&)>& perBlock = {})
    {
        const int ch = (int) in.size(), n = (int) in[0].size();
        out = makeBuf (ch, n);
        EngineSettings st = s;
        for (int p = 0; p < n; p += block)
        {
            const int m = std::min (block, n - p);
            if (perBlock) perBlock (p, st);
            const double* ip[2] {}; double* op[2] {}; const double* kp[2] {};
            for (int c = 0; c < ch; ++c) { ip[c] = in[(size_t) c].data() + p; op[c] = out[(size_t) c].data() + p; }
            int kc = 0;
            if (key) { kc = (int) key->size(); for (int c = 0; c < kc; ++c) kp[c] = (*key)[(size_t) c].data() + p; }
            e.process (ip, key ? kp : nullptr, kc, op, m, st);
        }
    }

    Buf sine (int ch, int n, double fs, double f, double amp)
    {
        Buf b = makeBuf (ch, n);
        for (int i = 0; i < n; ++i)
        {
            const double v = amp * std::sin (2.0 * kPi * f * i / fs);
            for (auto& c : b) c[(size_t) i] = v;
        }
        return b;
    }

    // least-squares sinusoid fit of frequency f over x[from, to): amplitude and phase (sin reference)
    void fitSine (const std::vector<double>& x, int from, int to, double fs, double f, double& amp, double& phase)
    {
        double ss = 0, sc = 0, s2 = 0, c2 = 0, cs = 0;
        for (int i = from; i < to; ++i)
        {
            const double ph = 2.0 * kPi * f * i / fs, s = std::sin (ph), c = std::cos (ph);
            ss += x[(size_t) i] * s; sc += x[(size_t) i] * c; s2 += s * s; c2 += c * c; cs += s * c;
        }
        const double det = s2 * c2 - cs * cs;
        const double A = (ss * c2 - sc * cs) / det, B = (sc * s2 - ss * cs) / det;   // x ≈ A sin + B cos
        amp = std::sqrt (A * A + B * B);
        phase = std::atan2 (B, A);
    }
    double amplitude (const std::vector<double>& x, int from, int to, double fs, double f)
    {
        double a, p; fitSine (x, from, to, fs, f, a, p); return a;
    }

    // one DFT bin over x[from, from + N)
    std::complex<double> dftBin (const std::vector<double>& x, int from, int N, int k)
    {
        std::complex<double> acc (0.0, 0.0);
        for (int i = 0; i < N; ++i)
            acc += x[(size_t) (from + i)] * std::polar (1.0, -2.0 * kPi * (double) k * (double) i / (double) N);
        return acc;
    }

    //-------------------------------------------------------------------------
    // Truth for eddy screening: the Mittag-Leffler series with 24 exact Bessel zeros,
    // McMahon's expansion for the next 5 976, and the rest as a flat remainder.
    std::complex<double> eddyTruthF (double x)   // x = f / f_k
    {
        static std::vector<double> lam, w;
        static double rem = 0.0;
        if (lam.empty())
        {
            double sum = 0.0;
            for (int n = 1; n <= 6000; ++n)
            {
                double j;
                if (n <= eddy::kTerms) j = eddy::kJ0Zeros[(size_t) n - 1];
                else { const double bb = (n - 0.25) * kPi; j = bb + 1.0 / (8.0 * bb) - 31.0 / (384.0 * bb * bb * bb); }
                lam.push_back (0.5 * j * j);
                w.push_back (4.0 / (j * j));
                sum += 4.0 / (j * j);
            }
            rem = 1.0 - sum;
        }
        std::complex<double> F (rem, 0.0);
        for (size_t i = 0; i < lam.size(); ++i) F += w[i] / std::complex<double> (1.0, x / lam[i]);
        return F;
    }
    double truthGrDb (double kneeHz, double grLf, double f)
    {
        const double g = std::pow (10.0, -grLf / 20.0);
        const auto G = g * eddyTruthF (f / (kneeHz / g)) / eddyTruthF (f / kneeHz);
        return -db (std::abs (G));
    }

    // steady low-frequency GR read from the engine for a sine on the main input (internal key).
    // 100 ms raised-cosine fade-in: an abrupt onset lifts the analytic envelope briefly
    // (a property of the Hilbert transform) and slow metals would hold that for seconds.
    double steadyGr (double fs, int metal, double driveDb, double amp = 1.0, double f = 100.0, double seconds = 0.8)
    {
        Engine e; e.prepare (fs, 2); e.setThermalFrozen (true);
        EngineSettings s; s.metal = metal; s.driveDb = driveDb;
        const int n = (int) (seconds * fs), nf = (int) (0.1 * fs);
        Buf in = sine (2, n, fs, f, amp), out;
        for (int i = 0; i < nf; ++i) { const double w = 0.5 - 0.5 * std::cos (kPi * i / nf); in[0][(size_t) i] *= w; in[1][(size_t) i] *= w; }
        run (e, in, nullptr, out, s);
        return e.meterGrDb();
    }
    double curveGr (double driveDb) { return curve::Table::get().grDb (curve::onsetField() * std::pow (10.0, driveDb / 20.0)); }

    // Drive at which a unit envelope gives grDb of low-frequency GR
    double requiredDrive (double grDb)
    {
        double lo = -60.0, hi = 60.0;
        for (int i = 0; i < 100; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            const double h = curve::onsetField() * std::pow (10.0, mid / 20.0);
            (curve::Table::get().grDb (h) < grDb ? lo : hi) = mid;
        }
        return 0.5 * (lo + hi);
    }

    const double kRates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0, 384000.0 };

    //-------------------------------------------------------------------------
    // Timing run: mono engine, key = 10 kHz burst (0.25 → 1.0 → silence), one sample per call.
    // Returns the engine's field trace and a reference: the same detector blocks feeding the
    // RC law written out independently (τ = law × R(T)/R(25 °C)).
    struct TimingRun
    {
        std::vector<double> h, href;
        int stepAt = 0, stopAt = 0, dDet = 0, Dk = 0;
        double hHigh = 0.0;
    };

    TimingRun timingRun (int m, double tempC, double fs)
    {
        TimingRun r;
        Engine e; e.prepare (fs, 1); e.setThermalFrozen (true); e.setTempC (m, tempC);
        EngineSettings s; s.metal = m; s.driveDb = 0.0;
        const double ratio = resistanceRatio (m, tempC);
        const double ta = timing::attackSeconds (m) * ratio, tr = timing::releaseSeconds (m) * ratio;
        const int B = e.convolverBlock();
        r.Dk = (e.hilbertLength() - 1) / 2;
        r.dDet = r.Dk;
        const int n1 = (int) (std::max (0.3, 12.0 * ta) * fs);
        const int n2 = (int) (std::max (0.3, 12.0 * ta) * fs);
        const int n3 = r.dDet + r.Dk + (int) (std::max (0.3, 3.0 * tr) * fs);
        r.stepAt = n1; r.stopAt = n1 + n2;
        const int n = n1 + n2 + n3;

        // reference detector: identical blocks, independent follower
        dsp::DelayLine inPhase; inPhase.prepare (r.dDet);
        dsp::ZeroLatencyConvolver q; q.prepare (Engine::makeHilbertKernel (r.Dk), B);
        const double ca = 1.0 - std::exp (-1.0 / (fs * ta)), cr = 1.0 - std::exp (-1.0 / (fs * tr));
        const double scale = curve::onsetField();   // Drive 0
        r.hHigh = scale;
        double hr = 0.0;

        r.h.resize ((size_t) n); r.href.resize ((size_t) n);
        double x = 0.0, y = 0.0;
        const double* ip[1] = { &x }; double* op[1] = { &y };
        for (int i = 0; i < n; ++i)
        {
            const double amp = i < n1 ? 0.25 : (i < n1 + n2 ? 1.0 : 0.0);
            x = amp * std::sin (2.0 * kPi * 10000.0 * i / fs);
            e.process (ip, nullptr, 0, op, 1, s);
            r.h[(size_t) i] = e.fieldOfActive();

            const double xi = inPhase.process (x), xq = q.process (x);
            const double target = std::sqrt (xi * xi + xq * xq) * scale;
            hr += (target - hr) * (target > hr ? ca : cr);
            if (hr < Engine::kFieldFloor) hr = 0.0;
            r.href[(size_t) i] = hr;
        }
        return r;
    }

    // straight-line fit y = a + b x; returns b, and the largest residual
    double lineFit (const std::vector<double>& xs, const std::vector<double>& ys, double& maxResid)
    {
        const double n = (double) xs.size();
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (size_t i = 0; i < xs.size(); ++i) { sx += xs[i]; sy += ys[i]; sxx += xs[i] * xs[i]; sxy += xs[i] * ys[i]; }
        const double b = (n * sxy - sx * sy) / (n * sxx - sx * sx), a = (sy - b * sx) / n;
        maxResid = 0.0;
        for (size_t i = 0; i < xs.size(); ++i) maxResid = std::max (maxResid, std::abs (ys[i] - (a + b * xs[i])));
        return b;
    }
}

int main (int argc, char** argv)
{
    superalloy::tools::useUtf8Console();
    const bool quick = argc > 1 && std::strcmp (argv[1], "--quick") == 0;
    std::printf ("verifySuperalloy3 — Superalloy 3 v0.1 engine%s\n\n", quick ? " (quick)" : "");
    const auto tStart = std::chrono::steady_clock::now();

    //=====================================================================
    std::printf ("A  Static curve (Arrott-Noakes, 3D Heisenberg exponents) and ONSET\n");
    {
        double worst = 0.0;
        std::mt19937_64 rng (7);
        std::uniform_real_distribution<double> u (-9.5, 3.5);
        for (int i = 0; i < 20000; ++i)
        {
            const double h = std::pow (10.0, u (rng));
            worst = std::max (worst, std::abs (curve::Table::get().grDb (h) - curve::grFromM (curve::mFromH (h))));
        }
        report (worst < 1e-5, "A1 GR table vs closed form, 20 000 random fields", fmt ("max error %.2e dB", worst));

        const double g0 = steadyGr (44100.0, kCopper, 0.0), g6 = steadyGr (44100.0, kCopper, 6.0),
                     g12 = steadyGr (44100.0, kCopper, 12.0), g18 = steadyGr (44100.0, kCopper, 18.0),
                     g24 = steadyGr (44100.0, kCopper, 24.0), gm12 = steadyGr (44100.0, kCopper, -12.0);
        report (std::abs (g0 - 0.10) < 0.0005, "A2 ONSET: steady 0 dBFS 100 Hz sine at Drive 0 = 0.100 dB GR", fmt ("%.5f dB", g0));
        report (std::abs (g6 - curveGr (6)) < 0.003 && std::abs (g12 - curveGr (12)) < 0.003 && std::abs (g18 - curveGr (18)) < 0.003 && std::abs (g24 - curveGr (24)) < 0.003,
                "A3 Drive +6/+12/+18/+24 on the curve (brief 4.4: 0.55/2.09/4.94/8.62)",
                fmt ("%.4f / %.4f / %.4f / %.4f dB (curve %.4f / %.4f / %.4f / %.4f)", g6, g12, g18, g24, curveGr (6), curveGr (12), curveGr (18), curveGr (24)));
        report (gm12 < 0.005, "A4 Drive -12 = 0.00 dB (brief 4.4)", fmt ("%.5f dB", gm12));

        Engine e; e.prepare (44100.0, 2); e.setThermalFrozen (true);
        EngineSettings s; s.metal = 11; s.driveDb = 12.0;
        const int n = 44100;
        Buf in = sine (2, n, 44100.0, 100.0, 1.0), out;
        run (e, in, nullptr, out, s);
        const double meas = -db (amplitude (out[0], n - 22050, n, 44100.0, 100.0));
        report (std::abs (meas - e.meterGrDb()) < 0.01, "A5 GR measured at 100 Hz equals the GR readout (Inconel 718)",
                fmt ("measured %.4f, readout %.4f dB", meas, e.meterGrDb()));
    }

    //=====================================================================
    std::printf ("\nB  Latency, null at rest, superconductor (every supported rate)\n");
    for (double fs : kRates)
    {
        if (quick && fs > 100000.0) continue;
        Engine e; e.prepare (fs, 2);
        const int D = e.latencySamples();
        const int n = D + (int) (0.25 * fs);
        std::mt19937_64 rng (11);
        std::normal_distribution<double> g (0.0, 0.001);                // −60 dBFS noise: under the GR floor at Drive 0
        Buf in = makeBuf (2, n), out;
        for (auto& c : in) for (auto& v : c) v = g (rng);
        EngineSettings s; s.metal = 11; s.driveDb = 0.0;
        run (e, in, nullptr, out, s, 333);
        bool exact = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                if (out[(size_t) c][(size_t) i] != (i >= D ? in[(size_t) c][(size_t) (i - D)] : 0.0)) exact = false;
        report (exact && std::abs ((double) D / fs - 2047.0 / 44100.0) <= 0.5 / fs,
                fmt ("B1 %.1f kHz: below the GR floor, output = input delayed %d", fs / 1000, D),
                fmt ("%s, %.3f ms, x%d oversampling", exact ? "bit-exact" : "NOT exact", 1000.0 * D / fs, e.oversamplingFactor()));

        Engine e2; e2.prepare (fs, 2);
        Buf in2 = sine (2, n, fs, 997.0, 1.0), out2;
        EngineSettings s2; s2.metal = kSuperconductor; s2.driveDb = 24.0;
        run (e2, in2, nullptr, out2, s2, 512);
        bool exact2 = true;
        for (int i = 0; i < n; ++i) if (out2[0][(size_t) i] != (i >= D ? in2[0][(size_t) (i - D)] : 0.0)) exact2 = false;
        report (exact2, fmt ("B2 %.1f kHz: superconductor at Drive +24, 0 dBFS", fs / 1000), exact2 ? "bit-exact null reference" : "NOT exact");
    }

    //=====================================================================
    std::printf ("\nC  Matched threshold and depth (ruling 2): steady 0 dBFS 100 Hz, Drive +12\n");
    {
        double lo = 1e9, hi = -1e9;
        for (int m = 1; m < kNumMetals; ++m)
        {
            const double g = steadyGr (44100.0, m, 12.0, 1.0, 100.0, 0.6 + 12.0 * timing::attackSeconds (m));
            lo = std::min (lo, g); hi = std::max (hi, g);
        }
        report (hi - lo < 0.002, "C1 all 14 metals reach the same low-frequency GR", fmt ("%.4f … %.4f dB", lo, hi));
    }

    //=====================================================================
    std::printf ("\nD  Timing through the metal (ruling 3), one release (R2-5), slower when hot (ruling 4)\n");
    {
        const double fs = 44100.0;
        struct Case { int m; double tempC; };
        std::vector<Case> cases;
        for (int m = 1; m < kNumMetals; ++m) cases.push_back ({ m, 25.0 });
        cases.push_back ({ kCopper, 525.0 });
        cases.push_back ({ kCopper, maxTempC (kCopper) });
        cases.push_back ({ 11, 525.0 });
        cases.push_back ({ 13, 600.0 });
        cases.push_back ({ 8, 600.0 });
        cases.push_back ({ 7, 800.0 });

        double worstConf = 0.0, worstRel = 0.0, worstResid = 0.0, worstAtt = 0.0;
        int ran = 0;
        std::string wConf, wRel, wAtt;
        for (const auto& c : cases)
        {
            if (quick && c.tempC == 25.0 && c.m >= 8 && c.m != 11) continue;
            const auto r = timingRun (c.m, c.tempC, fs);
            ++ran;
            const double ratio = resistanceRatio (c.m, c.tempC);
            const double ta = timing::attackSeconds (c.m) * ratio, tr = timing::releaseSeconds (c.m) * ratio;

            // D1 conformance with the law, every sample
            double peak = 0.0, err = 0.0;
            for (size_t i = 0; i < r.h.size(); ++i) { peak = std::max (peak, r.href[i]); err = std::max (err, std::abs (r.h[i] - r.href[i])); }
            if (err / peak > worstConf) { worstConf = err / peak; wConf = fmt ("%s %.0f °C", metal (c.m).menuName, c.tempC); }

            // D2/D3 release: clean region after the envelope is exactly zero
            std::vector<double> xs, ys;
            for (int i = r.stopAt + r.dDet + r.Dk + 8; i < (int) r.h.size(); ++i)
                if (r.h[(size_t) i] > 0.0) { xs.push_back ((double) i / fs); ys.push_back (std::log (r.h[(size_t) i])); }
            double resid = 0.0;
            const double tauR = -1.0 / lineFit (xs, ys, resid);
            const double relR = std::abs (tauR / tr - 1.0);
            if (relR > worstRel) { worstRel = relR; wRel = fmt ("%s %.0f °C", metal (c.m).menuName, c.tempC); }
            worstResid = std::max (worstResid, resid);

            // D4 attack fit where the attack is long against the detector transient (>= 5 ms)
            double tauA = 0.0;
            if (ta >= 0.005)
            {
                const double h0 = 0.25 * r.hHigh, h1 = r.hHigh;
                std::vector<double> ax, ay;
                for (int i = r.stepAt + r.dDet; i < r.stopAt; ++i)
                {
                    const double rem = (h1 - r.h[(size_t) i]) / (h1 - h0);
                    if (rem < 0.02 || rem > 0.8) continue;
                    ax.push_back ((double) i / fs); ay.push_back (std::log (rem));
                }
                double res2 = 0.0;
                tauA = -1.0 / lineFit (ax, ay, res2);
                const double relA = std::abs (tauA / ta - 1.0);
                if (relA > worstAtt) { worstAtt = relA; wAtt = fmt ("%s %.0f °C", metal (c.m).menuName, c.tempC); }
            }
            std::printf ("      %-46s %6.0f °C  R x%.4f  attack %9.3f ms%s  release %9.1f ms (law %9.1f)\n",
                         metal (c.m).menuName, c.tempC, ratio, 1e3 * (tauA > 0.0 ? tauA : ta), tauA > 0.0 ? " meas" : " law ",
                         1e3 * tauR, 1e3 * tr);
        }
        report (worstConf < 1e-9, "D1 field = RC law on the Hilbert envelope, every sample",
                worstConf == 0.0 ? fmt ("bit-identical in all %d cases", ran) : fmt ("max deviation %.1e of peak (%s)", worstConf, wConf.c_str()));
        report (worstRel < 1e-6, "D2 release time constant = k R(T) C, measured", fmt ("max deviation %.1e (%s)", worstRel, wRel.c_str()));
        report (worstResid < 1e-8, "D3 release is a single exponential (log-linear residual)", fmt ("max %.1e", worstResid));
        report (worstAtt < 0.01, "D4 attack time constant = R(T) C, measured (attacks >= 5 ms)", fmt ("max deviation %.3f %% (%s)", 100.0 * worstAtt, wAtt.c_str()));
        report (std::abs (resistanceRatio (kCopper, 525.0) - 2.95) < 1e-9 && std::abs (resistanceRatio (11, 525.0) - 1.0887) < 1e-4
                && std::abs (resistanceRatio (kCopper, maxTempC (kCopper)) - 5.074) < 1e-3,
                "D5 slowdown factors: copper x2.95 dull red, x5.07 at cap; 718 x1.09", "matches brief 4.8");
    }

    //=====================================================================
    std::printf ("\nE  Eddy screening (R2-1, R3-1) against the Bessel truth (Mittag-Leffler series)\n");
    {
        const double rates[] = { 176400.0, 192000.0, 352800.0, 384000.0 };
        const double fq[] = { 20, 30, 50, 100, 200, 300, 500, 1000, 2000, 3000, 5000, 7000, 10000, 14000, 20000 };
        double worst = 0.0; std::string where;
        for (double fsi : rates)
        {
            EddyTone t; t.prepare (fsi, 1, 32);
            for (int m = 1; m < kNumMetals; ++m)
                for (double tc : { 25.0, 525.0, maxTempC (m) })
                    for (double gr : { 0.05, 0.5, 1.0, 3.0, 6.0, 9.0, 12.0, 18.0, 24.0 })
                    {
                        const double knee = eddy::restKneeHz (m, tc), g = std::pow (10.0, -gr / 20.0);
                        for (double f : fq)
                        {
                            const double e = std::abs (-db (std::abs (t.response (knee, g, f))) - truthGrDb (knee, gr, f));
                            if (e > worst) { worst = e; where = fmt ("%s, %.0f °C, GR %.1f, %.0f Hz, %.1f kHz", metal (m).menuName, tc, gr, f, fsi / 1000); }
                        }
                    }
        }
        report (worst < 0.05, "E1 designed response vs truth, 20 Hz-20 kHz, GR <= 24 dB, 25 °C-cap", fmt ("max %.4f dB (%s)", worst, where.c_str()));

        for (double fs : { 44100.0, 96000.0, 352800.0 })
        {
            if (quick && fs > 100000.0) continue;
            double worstE = 0.0; std::string w2;
            const int N = (int) std::lround (16384.0 * fs / 44100.0);
            const double want[] = { 31.25, 125.0, 500.0, 1000.0, 3000.0, 10000.0, 19000.0 };
            int bins[7]; double freqs[7];
            for (int k = 0; k < 7; ++k) { bins[k] = (int) std::lround (want[k] * N / fs); freqs[k] = bins[k] * fs / N; }
            for (int m : { 1, 2, 3, 4, 6, 7, 11, 14 })
                for (double gr : { 3.0, 6.0 })
                {
                    Engine e; e.prepare (fs, 2); e.setThermalFrozen (true);
                    EngineSettings s; s.metal = m; s.keyExternal = true; s.driveDb = requiredDrive (gr);
                    const int D = e.latencySamples();
                    const int n = D + (int) ((0.05 + 12.0 * timing::attackSeconds (m)) * fs) + N + N / 4;
                    Buf in = makeBuf (2, n), key = makeBuf (2, n), out;
                    for (int i = 0; i < n; ++i)
                    {
                        double v = 0.0;
                        for (int k = 0; k < 7; ++k) v += 0.003 * std::sin (2.0 * kPi * (double) bins[k] * (double) (i % N) / (double) N + k);
                        in[0][(size_t) i] = in[1][(size_t) i] = v;
                        key[0][(size_t) i] = key[1][(size_t) i] = std::sin (2.0 * kPi * 100.0 * i / fs);
                    }
                    run (e, in, &key, out, s);
                    const double grLf = e.meterGrDb();
                    for (int k = 0; k < 7; ++k)
                    {
                        const auto Xi = dftBin (in[0], n - N - D, N, bins[k]);
                        const auto Xo = dftBin (out[0], n - N, N, bins[k]);
                        const double meas = -db (std::abs (Xo) / std::abs (Xi));
                        const double tru = truthGrDb (eddy::restKneeHz (m, 25.0), grLf, freqs[k]);
                        const double err = std::abs (meas - tru);
                        if (err > worstE) { worstE = err; w2 = fmt ("%s, GR %.2f, %.0f Hz", metal (m).menuName, grLf, freqs[k]); }
                    }
                }
            report (worstE < 0.06, fmt ("E2 %.1f kHz end to end (x%d), 8 metals, GR 3 and 6 dB", fs / 1000, 1 << dsp::Oversampler::log2FactorFor (fs)),
                    fmt ("max %.4f dB (%s)", worstE, w2.c_str()));
        }

        // E3 the brief's table (4.6): low-frequency GR 6 dB, cold
        struct Row { int m; double v[7]; };
        const double tf[7] = { 30, 100, 300, 1000, 3000, 10000, 20000 };
        const Row rows[] = {
            { 1,  { 6.00, 5.97, 5.74, 4.26, 3.01, 3.16, 3.11 } }, { 2,  { 6.00, 5.97, 5.77, 4.36, 3.01, 3.17, 3.12 } },
            { 3,  { 6.00, 5.98, 5.86, 4.86, 3.10, 3.19, 3.13 } }, { 4,  { 6.00, 6.00, 5.96, 5.62, 4.06, 3.06, 3.19 } },
            { 5,  { 6.00, 6.00, 5.97, 5.70, 4.31, 3.02, 3.19 } }, { 6,  { 6.00, 6.00, 6.00, 5.99, 5.89, 5.05, 3.80 } },
            { 7,  { 6.00, 6.00, 6.00, 6.00, 5.98, 5.74, 5.13 } }, { 8,  { 6.00, 6.00, 6.00, 6.00, 5.99, 5.93, 5.72 } },
            { 11, { 6.00, 6.00, 6.00, 6.00, 6.00, 5.95, 5.81 } }, { 14, { 6.00, 6.00, 6.00, 6.00, 6.00, 5.95, 5.82 } } };
        double worst3 = 0.0; std::string w3;
        for (const auto& r : rows)
        {
            std::printf ("      %-46s corner %7.0f Hz:", metal (r.m).menuName, eddy::restKneeHz (r.m, 25.0));
            for (int k = 0; k < 7; ++k)
            {
                const double v = truthGrDb (eddy::restKneeHz (r.m, 25.0), 6.0, tf[k]);
                std::printf (" %5.2f", v);
                if (std::abs (v - r.v[k]) > worst3) { worst3 = std::abs (v - r.v[k]); w3 = fmt ("%s at %.0f Hz: %.3f vs brief %.2f", metal (r.m).menuName, tf[k], v, r.v[k]); }
            }
            std::printf ("\n");
        }
        report (worst3 < 0.0051, "E3 truth reproduces table 4.6 (Pt-Ir row corrected, see record)", fmt ("max %.4f dB (%s)", worst3, w3.c_str()));
    }

    //=====================================================================
    std::printf ("\nF  FIR Hilbert detector (R2-4, R3-2), convolver, oversampler\n");
    for (double fs : kRates)
    {
        if (quick && fs > 100000.0) continue;
        Engine e; e.prepare (fs, 1);
        const int Dk = (e.hilbertLength() - 1) / 2;
        const auto h = Engine::makeHilbertKernel (Dk);
        double worst = 0.0, at = 0.0;
        std::vector<double> grid;
        for (double f = 20.0; f < 400.0; f += 0.25) grid.push_back (f);
        for (double f = 400.0; f <= 20000.0; f *= 1.01) grid.push_back (f);
        double e100 = 0.0, e1k = 0.0;
        for (double f : grid)
        {
            // type III: A(f) = 2 Σ_{m odd > 0} h[c − m] sin(2π f m / fs)
            double A = 0.0;
            for (int m = 1; m <= Dk; m += 2) A += 2.0 * h[(size_t) (Dk - m)] * std::sin (2.0 * kPi * f * m / fs);
            A = -A;                                   // h[c − m] = −2/(πm)·w: sign convention of the kernel
            const double err = std::abs (db (std::abs (A)));
            if (err > worst) { worst = err; at = f; }
            if (std::abs (f - 100.0) < 0.126) e100 = err;
            if (std::abs (f - 1000.0) < 5.0) e1k = std::max (e1k, err);
        }
        report (worst < 0.018, fmt ("F1 %.1f kHz: quadrature gain 20 Hz-20 kHz (N %d)", fs / 1000, e.hilbertLength()),
                fmt ("max |error| %.4f dB at %.1f Hz; 100 Hz %.4f, 1 kHz %.4f", worst, at, e100, e1k));
    }
    {
        std::mt19937_64 rng (3); std::normal_distribution<double> g (0.0, 1.0);
        std::vector<double> k (1531); for (auto& v : k) v = g (rng);
        dsp::PartitionedConvolver pc; pc.prepare (k, 64);
        std::vector<double> x (6000), y (6000); for (auto& v : x) v = g (rng);
        for (size_t i = 0; i < x.size(); ++i) y[i] = pc.process (x[i]);
        double worst = 0.0;
        for (int i = 64; i < 6000; ++i)
        {
            double d = 0.0; const int j = i - 64;
            for (int t = 0; t < (int) k.size() && t <= j; ++t) d += k[(size_t) t] * x[(size_t) (j - t)];
            worst = std::max (worst, std::abs (d - y[(size_t) i]));
        }
        report (worst < 1e-10, "F2 partitioned convolver = direct FIR, one block late", fmt ("max error %.2e", worst));

        dsp::ZeroLatencyConvolver zc; zc.prepare (k, 64);
        double worstZ = 0.0;
        for (int i = 0; i < 6000; ++i)
        {
            const double yz = zc.process (x[(size_t) i]);
            double d = 0.0;
            for (int t = 0; t < (int) k.size() && t <= i; ++t) d += k[(size_t) t] * x[(size_t) (i - t)];
            worstZ = std::max (worstZ, std::abs (d - yz));
        }
        report (worstZ < 1e-10, "F3 zero-latency convolver (detector) = direct FIR, no delay", fmt ("max error %.2e", worstZ));
    }
    for (double fs : { 44100.0, 96000.0 })
    {
        dsp::Oversampler o; o.prepare (fs);
        const int trip = o.roundTripLatency(), n = (int) (0.5 * fs);
        double worstG = 0.0, worstD = 0.0;
        for (double f : { 100.0, 1000.0, 10000.0, 19000.0 })
        {
            o.reset();
            std::vector<double> x ((size_t) n), y ((size_t) n);
            double buf[4];
            for (int i = 0; i < n; ++i) { x[(size_t) i] = 0.5 * std::sin (2.0 * kPi * f * i / fs); o.up (x[(size_t) i], buf); y[(size_t) i] = o.down (buf); }
            double ai, pi, ao, po;
            fitSine (x, n / 2, n, fs, f, ai, pi);
            fitSine (y, n / 2, n, fs, f, ao, po);
            double res = po - (pi - 2.0 * kPi * f * trip / fs);       // what is left after the whole-sample delay
            res = std::remainder (res, 2.0 * kPi);
            worstG = std::max (worstG, std::abs (db (ao / ai)));
            worstD = std::max (worstD, std::abs (res) / (2.0 * kPi * f / fs));
        }
        report (worstG < 1e-4 && worstD < 1e-6, fmt ("F4 %.1f kHz: x%d round trip is a whole %d-sample delay", fs / 1000, o.factor(), trip),
                fmt ("gain error %.1e dB, residual delay %.1e samples (100 Hz-19 kHz)", worstG, worstD));
    }

    //=====================================================================
    std::printf ("\nG  Sidechain EQ (R2-6): Butterworth 12/18/24 dB/oct, bell\n");
    {
        const double fs = 48000.0;
        double worst = 0.0; std::string w;
        for (int slope = 1; slope <= 3; ++slope)
            for (int lp = 0; lp < 2; ++lp)
                for (double fc : { 20.0, 200.0, 1000.0, 5000.0, 15000.0 })
                {
                    if (lp && fc < 1000.0) continue;
                    if (! lp && fc > 1000.0) continue;
                    dsp::SidechainEQ q; q.prepare (fs);
                    dsp::SidechainSettings s;
                    if (lp) { s.lpSlope = slope; s.lpFreq = fc; } else { s.hpSlope = slope; s.hpFreq = fc; }
                    q.configure (s);
                    const int order = slope + 1;
                    for (double f = 10.0; f < 0.49 * fs; f *= 1.0233)
                    {
                        const double r = std::tan (kPi * f / fs) / std::tan (kPi * fc / fs);
                        const double ideal = -10.0 * std::log10 (1.0 + std::pow (lp ? r : 1.0 / r, 2.0 * order));
                        if (ideal < -60.0) continue;
                        const double e = std::abs (db (std::abs (q.response (f))) - ideal);
                        if (e > worst) { worst = e; w = fmt ("%s %d dB/oct at %.0f Hz, f %.0f Hz", lp ? "LP" : "HP", 6 * order, fc, f); }
                    }
                }
        report (worst < 1e-6, "G1 HP/LP = bilinear Butterworth of order 2/3/4 (to -60 dB)", fmt ("max deviation %.1e dB (%s)", worst, w.c_str()));
        dsp::SidechainEQ q; q.prepare (fs);
        dsp::SidechainSettings s; s.hpSlope = 2; s.hpFreq = 200.0; q.configure (s);
        const double c = db (std::abs (q.response (200.0)));
        report (std::abs (c + 3.0103) < 1e-6, "G2 -3.01 dB at the corner", fmt ("%.5f dB", c));
        dsp::SidechainEQ b; b.prepare (fs);
        dsp::SidechainSettings sb; sb.bellFreq = 2000.0; sb.bellGainDb = 9.0; sb.bellQ = 2.0; b.configure (sb);
        dsp::SidechainEQ b2; b2.prepare (fs);
        dsp::SidechainSettings sb2; sb2.bellFreq = 300.0; sb2.bellGainDb = -18.0; sb2.bellQ = 10.0; b2.configure (sb2);
        report (std::abs (db (std::abs (b.response (2000.0))) - 9.0) < 1e-9 && std::abs (db (std::abs (b2.response (300.0))) + 18.0) < 1e-9,
                "G3 bell: +9 dB at 2 kHz (Q 2), -18 dB at 300 Hz (Q 10)", fmt ("%.6f / %.6f dB", db (std::abs (b.response (2000.0))), db (std::abs (b2.response (300.0)))));
    }

    //=====================================================================
    std::printf ("\nH  Open sidechain: internal, external key, Listen (R3-3)\n");
    {
        const double fs = 44100.0; const int n = (int) (0.6 * fs);
        Engine e; e.prepare (fs, 2); e.setThermalFrozen (true);
        EngineSettings s; s.metal = kCopper; s.driveDb = 24.0; s.keyExternal = true;
        Buf in = sine (2, n, fs, 200.0, 1.0), key = makeBuf (2, n), out;
        run (e, in, &key, out, s);
        bool exact = true; const int D = e.latencySamples();
        for (int i = D; i < n; ++i) if (out[0][(size_t) i] != in[0][(size_t) (i - D)]) exact = false;
        report (e.meterGrDb() == 0.0 && exact, "H1 loud main, silent external key: no GR, output exact", fmt ("GR %.6f dB, %s", e.meterGrDb(), exact ? "bit-exact" : "NOT exact"));

        Engine e2; e2.prepare (fs, 2); e2.setThermalFrozen (true);
        Buf in2 = sine (2, n, fs, 200.0, 0.001), key2 = sine (2, n, fs, 100.0, 1.0), out2;
        run (e2, in2, &key2, out2, s);
        report (std::abs (e2.meterGrDb() - curveGr (24)) < 0.003, "H2 quiet main, 0 dBFS external key at Drive +24: 8.62 dB", fmt ("GR %.4f dB (curve %.4f)", e2.meterGrDb(), curveGr (24)));

        Engine e3; e3.prepare (fs, 2);
        EngineSettings sL = s; sL.listen = true; sL.keyExternal = false; sL.sc.hpSlope = 3; sL.sc.hpFreq = 500.0;
        Buf in3 = sine (2, n, fs, 1000.0, 0.5), out3;
        run (e3, in3, nullptr, out3, sL);
        dsp::SidechainEQ ref; ref.prepare (fs); ref.configure (sL.sc);
        std::vector<double> filt ((size_t) n);
        for (int i = 0; i < n; ++i) filt[(size_t) i] = ref.process (in3[0][(size_t) i]);
        bool exact3 = true; const int D3 = e3.latencySamples();
        for (int i = 0; i < n; ++i) if (out3[0][(size_t) i] != (i >= D3 ? filt[(size_t) (i - D3)] : 0.0)) exact3 = false;
        report (exact3, "H3 Listen: output = SC-EQ'd key, delayed by the latency", exact3 ? "bit-exact" : "NOT exact");

        // H4 linked stereo: GR follows the louder channel, applied to both
        Engine e4; e4.prepare (fs, 2); e4.setThermalFrozen (true);
        Buf in4 = makeBuf (2, n), out4;
        for (int i = 0; i < n; ++i) { in4[0][(size_t) i] = 0.1 * std::sin (2.0 * kPi * 100.0 * i / fs); in4[1][(size_t) i] = std::sin (2.0 * kPi * 100.0 * i / fs); }
        EngineSettings s4; s4.metal = 11; s4.driveDb = 12.0;
        run (e4, in4, nullptr, out4, s4);
        const double gL = db (amplitude (out4[0], n - 8820, n, fs, 100.0) / 0.1), gR = db (amplitude (out4[1], n - 8820, n, fs, 100.0));
        report (std::abs (gL - gR) < 1e-6 && std::abs (-gR - 2.09) < 0.01, "H4 linked stereo: both channels take the louder one's GR", fmt ("L %.4f dB, R %.4f dB", gL, gR));
    }

    //=====================================================================
    std::printf ("\nI  Output never falls as input rises (P7)\n");
    {
        double prev = 0.0, prevIn = 0.0, minStep = 1e9, maxRatio = 0.0;
        for (int L = -40; L <= 20; ++L)
        {
            const double gr = steadyGr (44100.0, kCopper, 12.0, std::pow (10.0, L / 20.0), 100.0, 0.5);
            const double outL = L - gr;
            if (L > -40) { minStep = std::min (minStep, outL - prev); if (outL > prev) maxRatio = std::max (maxRatio, (L - prevIn) / (outL - prev)); }
            prev = outL; prevIn = L;
        }
        report (minStep > 0.0, "I1 static curve monotonic, -40 … +20 dBFS (copper, Drive +12)", fmt ("smallest 1 dB step out %.4f dB", minStep));
        report (maxRatio < 4.784, "I2 ratio below the critical exponent δ = 4.78", fmt ("steepest 1 dB step %.2f:1", maxRatio));
    }

    //=====================================================================
    std::printf ("\nJ  Switching, bounds, determinism\n");
    {
        const double fs = 44100.0; const int n = (int) (5.0 * fs);
        Buf in = sine (2, n, fs, 100.0, 0.9), out, ref;
        EngineSettings s; s.driveDb = 18.0;
        const int period = (int) (0.11 * fs), mid = (int) (0.02 * fs);
        Engine e; e.prepare (fs, 2);
        run (e, in, nullptr, out, s, 256, [&] (int p, EngineSettings& st)
        {
            const int idx = p / period, ph = p % period;
            st.metal = ph < mid ? 1 + (idx * 5) % 14 : 1 + (idx * 5 + 3) % 14;     // a second change lands mid-fade
        });
        Engine e1; e1.prepare (fs, 2); s.metal = 11; run (e1, in, nullptr, ref, s, 256);
        auto worstSecondDiff = [&] (const Buf& b)
        {
            double w = 0;
            for (int i = e.latencySamples() + 2; i < n; ++i) w = std::max (w, std::abs (b[0][(size_t) i] - 2 * b[0][(size_t) i - 1] + b[0][(size_t) i - 2]));
            return w;
        };
        const double sw = worstSecondDiff (out), st = worstSecondDiff (ref);
        bool finite = true; for (auto& c : out) for (double v : c) if (! std::isfinite (v)) finite = false;
        report (finite && sw < 1.25 * st, "J1 metal changed every 110 ms, second change mid-fade: no clicks", fmt ("max 2nd difference %.3e vs steady %.3e", sw, st));

        Engine e2; e2.prepare (fs, 2);
        Buf hot = sine (2, (int) (1.0 * fs), fs, 60.0, 100.0), o2;                // +40 dBFS
        EngineSettings s2; s2.metal = 4; s2.driveDb = 24.0;
        run (e2, hot, nullptr, o2, s2);
        double peak = 0; bool fin = true;
        for (auto& c : o2) for (double v : c) { peak = std::max (peak, std::abs (v)); if (! std::isfinite (v)) fin = false; }
        report (fin && peak <= 100.0, "J2 +40 dBFS at Drive +24: finite, never above the input", fmt ("peak %.4f (input 100)", peak));

        Engine a1, a2; a1.prepare (fs, 2); a2.prepare (fs, 2);
        Buf x = sine (2, (int) (0.7 * fs), fs, 440.0, 0.8), y1, y2;
        EngineSettings sd; sd.metal = 7; sd.driveDb = 15.0;
        auto change = [&] (int p, EngineSettings& sc) { if (p >= 12000) { sc.driveDb = 6.0; sc.outputDb = -3.0; sc.metal = 2; } };
        run (a1, x, nullptr, y1, sd, 100, change); run (a2, x, nullptr, y2, sd, 400, change);
        report (y1 == y2, "J3 bit-identical across block sizes (100 / 400) incl. glides", y1 == y2 ? "identical" : "DIFFERENT");

        Engine b1; b1.prepare (fs, 2); Buf y3; run (b1, x, nullptr, y3, sd, 100, change);
        report (y1 == y3, "J4 bit-identical on rerun", y1 == y3 ? "identical" : "DIFFERENT");

        // J5 Output gain is level only: output = input × gain with no GR
        Engine o; o.prepare (fs, 2); EngineSettings so; so.metal = kSuperconductor; so.outputDb = 6.0;
        Buf xo = sine (2, (int) (0.3 * fs), fs, 1000.0, 0.25), yo; run (o, xo, nullptr, yo, so);
        const double go = db (amplitude (yo[0], 4096, (int) (0.3 * fs), fs, 1000.0) / 0.25);
        report (std::abs (go - 6.0) < 1e-9, "J5 Output +6 dB is a pure gain", fmt ("%.10f dB", go));
    }

    //=====================================================================
    std::printf ("\nK  Heat, glow and gate readout (R2-7, R3-5, ruling 5)\n");
    {
        const double c12 = Thermal::steadyStateC (0.5, 12.0), c18 = Thermal::steadyStateC (0.5, 18.0), c24 = Thermal::steadyStateC (0.5, 24.0);
        report (std::abs (c12 - 525.0) < 0.01, "K1 steady 0 dBFS sine at Drive +12 = 525 °C (Draper point)", fmt ("%.2f °C; +18: %.0f °C, +24: %.0f °C", c12, c18, c24));

        const double fs = 44100.0;
        auto quad = [&] (int n, double amp)       // L = sin, R = cos: constant mean square, no thermal ripple
        {
            Buf b = makeBuf (2, n);
            for (int i = 0; i < n; ++i) { const double ph = 2.0 * kPi * 100.0 * i / fs; b[0][(size_t) i] = amp * std::sin (ph); b[1][(size_t) i] = amp * std::cos (ph); }
            return b;
        };
        Engine e; e.prepare (fs, 2);
        EngineSettings s; s.metal = 11; s.driveDb = 12.0;
        Buf in = quad ((int) (5.0 * fs), 1.0), out; run (e, in, nullptr, out, s, 512);
        const double Tss = e.meterTempC();
        const double a2 = std::pow (10.0, -0.05 / 20.0);           // small step: the small-signal time constant
        Buf in2 = quad ((int) (2.0 * fs), a2), o = makeBuf (2, 16);
        std::vector<double> T;
        for (int p = 0; p < (int) in2[0].size(); p += 16)
        {
            const double* ip[2] = { in2[0].data() + p, in2[1].data() + p }; double* op[2] = { o[0].data(), o[1].data() };
            e.process (ip, nullptr, 0, op, 16, s); T.push_back (e.meterTempC());
        }
        const double Tend = T.back(), Tq = Tss + (Tend - Tss) * (1.0 - std::exp (-1.0));
        size_t k = 0; while (k < T.size() && T[k] > Tq) ++k;
        const double tk = k > 0 ? (k - 1 + (T[k - 1] - Tq) / (T[k - 1] - T[k])) : 0.0;
        const double tau = (tk + 1.0) * 16.0 / fs - (double) e.latencySamples() / fs;
        report (std::abs (Tss - 525.0) < 0.05 && std::abs (tau - 0.2) < 0.003, "K2 running engine: 525 °C, thermal time constant 0.2 s (R2-7)",
                fmt ("%.3f °C, tau %.4f s (step to %.1f °C)", Tss, tau, Tend));

        Engine ec; ec.prepare (fs, 2); EngineSettings sc = s; sc.metal = kCopper; Buf oc; run (ec, in, nullptr, oc, sc, 512);
        report (std::abs (ec.meterTempC() - Tss) < 1e-6, "K3 every metal heats into its range at the same drive (R3-5)", fmt ("copper %.3f °C, Inconel 718 %.3f °C", ec.meterTempC(), Tss));

        Engine eh; eh.prepare (fs, 2); EngineSettings sh; sh.metal = 1; sh.driveDb = 24.0;
        Buf hotIn = quad ((int) (3.0 * fs), 1.4), oh; run (eh, hotIn, nullptr, oh, sh, 512);
        report (std::abs (eh.meterTempC() - maxTempC (1)) < 1e-9, "K4 silver stops 15 K below its melting point (DEL-7)", fmt ("%.2f °C (melts 961.8 °C)", eh.meterTempC()));

        Engine ez; ez.prepare (fs, 2); EngineSettings sz; sz.metal = kSuperconductor; sz.driveDb = 24.0; Buf oz; run (ez, hotIn, nullptr, oz, sz, 512);
        report (ez.meterTempC() == 25.0, "K5 superconductor never heats", fmt ("%.2f °C", ez.meterTempC()));

        // idle cooling: heat copper, switch to 718, copper cools toward 25 °C
        Engine ei; ei.prepare (fs, 2); EngineSettings si; si.metal = kCopper; si.driveDb = 12.0;
        Buf h1 = quad ((int) (3.0 * fs), 1.0), oi; run (ei, h1, nullptr, oi, si, 512);
        const double cuHot = ei.tempC (kCopper);
        si.metal = 11; Buf sil = makeBuf (2, (int) (3.0 * fs)); run (ei, sil, nullptr, oi, si, 512);
        report (cuHot > 520.0 && ei.tempC (kCopper) < 150.0 && ei.tempC (kCopper) > 25.0, "K6 an idle winding cools toward 25 °C", fmt ("copper %.1f °C, 3 s later %.1f °C", cuHot, ei.tempC (kCopper)));

        const double c276 = gate::kilovolts (12, 25.0), i718 = gate::kilovolts (11, 25.0), mon = gate::kilovolts (7, 25.0),
                     cu = gate::kilovolts (kCopper, 25.0), wasp = gate::kilovolts (10, 25.0), hot718 = gate::kilovolts (11, 525.0);
        report (std::abs (c276 - 60.00) < 0.005 && std::abs (i718 - 27.25) < 0.005 && std::abs (mon + 2.63) < 0.005 && std::abs (cu - 54.49) < 0.005 && std::abs (wasp - 8.29) < 0.005,
                "K7 gate at 25 °C = Superalloy 2 ladder", fmt ("C-276 %.2f, 718 %.2f, Waspaloy %.2f, Cu %.2f, Monel %.2f kV", c276, i718, wasp, cu, mon));
        report (std::abs (hot718 - 47.76) < 0.005 && gate::kilovolts (kCopper, 525.0) == cu, "K8 gate re-locks with heat: 718 47.76 kV at 525 °C; Cu fixed", fmt ("%.3f kV", hot718));
        report (std::abs (drive::kilovoltsAt0dBFS (24.0) - 950.9) < 0.05 && std::abs (drive::stepUpRatio (24.0) - 54746.0) < 1.0 && std::abs (drive::stepUpRatio (0.0) - 3454.0) < 1.0,
                "K9 bus: 60 kV at ONSET, 950.9 kV at +24; step-up 1:3,454 … 1:54,746", fmt ("%.1f kV, 1:%.0f, 1:%.0f", drive::kilovoltsAt0dBFS (24.0), drive::stepUpRatio (0.0), drive::stepUpRatio (24.0)));
    }

    //=====================================================================
    std::printf ("\nL  Rate independence\n");
    {
        double lo = 1e9, hi = -1e9;
        for (double fs : kRates)
        {
            if (quick && fs > 100000.0) continue;
            const double g = steadyGr (fs, 11, 12.0, 1.0, 100.0, 0.5);
            lo = std::min (lo, g); hi = std::max (hi, g);
        }
        report (hi - lo < 0.002, "L1 steady GR at Drive +12 across 44.1-384 kHz", fmt ("%.4f … %.4f dB", lo, hi));
    }

    //=====================================================================
    std::printf ("\nN  EQ placement (v0.2): a stage ahead of the compression is absorbed\n");
    for (double fs : { 44100.0, 96000.0, 352800.0 })
    {
        if (quick && fs > 100000.0) continue;
        const int pre = fs < 60000.0 ? 101 : (fs < 170000.0 ? 87 : 0);     // Superalloy 2's latency at these rates
        Engine ea, eb; ea.prepare (fs, 2); eb.prepare (fs, 2, pre);
        const int n = (int) (1.2 * fs);
        std::mt19937_64 rng (5); std::normal_distribution<double> g (0.0, 0.25);
        Buf x = makeBuf (2, n), xd = makeBuf (2, n), ya = makeBuf (2, n), yb = makeBuf (2, n);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                x[(size_t) c][(size_t) i] = g (rng) + 0.5 * std::sin (2.0 * kPi * 120.0 * i / fs);
        for (int c = 0; c < 2; ++c)
            for (int i = pre; i < n; ++i)
                xd[(size_t) c][(size_t) i] = x[(size_t) c][(size_t) (i - pre)];
        EngineSettings st; st.metal = kCopper; st.driveDb = 18.0;
        for (int p = 0; p < n; p += 256)
        {
            const int m = std::min (256, n - p);
            if (p >= n / 2) st.metal = 14;                                        // a metal change mid-run
            const double* xa[2] = { x[0].data() + p, x[1].data() + p };
            const double* xb[2] = { xd[0].data() + p, xd[1].data() + p };
            double* oa[2] = { ya[0].data() + p, ya[1].data() + p };
            double* ob[2] = { yb[0].data() + p, yb[1].data() + p };
            ea.process (xa, nullptr, 0, oa, m, st);
            eb.process (xb, nullptr, 0, ob, m, st, xa);
        }
        const bool same = ya == yb && ea.latencySamples() == eb.latencySamples();
        report (same, fmt ("N1 %.1f kHz: main input %d samples late, raw-input key: same output", fs / 1000, pre),
                same ? std::string ("bit-identical, latency unchanged") : std::string ("DIFFERENT"));
    }

    //=====================================================================
    std::printf ("\nM  CPU (this machine; stereo, steady compression, copper)\n");
    for (double fs : { 44100.0, 96000.0, 192000.0, 352800.0 })
    {
        if (quick && fs > 100000.0) continue;
        Engine e; e.prepare (fs, 2);
        const int n = (int) (1.0 * fs);
        Buf in = sine (2, n, fs, 200.0, 0.9), out; EngineSettings s; s.driveDb = 12.0;
        run (e, in, nullptr, out, s, 512);
        const auto t0 = std::chrono::steady_clock::now();
        run (e, in, nullptr, out, s, 512);
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("      %6.1f kHz (x%d): %5.0f ns per sample per channel, %5.1f %% of one core\n", fs / 1000, e.oversamplingFactor(), 1e9 * sec / (2.0 * n), 100.0 * sec);
    }

    const double total = std::chrono::duration<double> (std::chrono::steady_clock::now() - tStart).count();
    std::printf ("\nRESULT: %s (%d checks, %d failed, %.0f s)\n", failures == 0 ? "ALL TESTS PASSED" : "FAILURES", checks, failures, total);
    return failures == 0 ? 0 : 1;
}
