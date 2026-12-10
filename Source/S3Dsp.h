/*
  ==============================================================================
    Superalloy 3 — S3Dsp.h
    JUCE-free DSP building blocks (double precision, deterministic):
      FFT                  iterative radix-2 complex FFT
      PartitionedConvolver uniform-partitioned overlap-save FIR, latency = one block
      DelayLine            integer delay
      PolyphaseFIR2x       linear-phase ×2 interpolator / decimator (sparse taps)
      Oversampler          ×1 / ×2 / ×4 cascade with an integer round-trip latency
      Biquad, SidechainEQ  Butterworth high/low-pass (12/18/24 dB/oct) and a peaking bell
  ==============================================================================
*/
#pragma once

#include "S3Physics.h"
#include <complex>
#include <vector>
#include <cstdint>

namespace s3::dsp
{
    using cplx = std::complex<double>;

    //=========================================================================
    class FFT
    {
    public:
        void prepare (int size)
        {
            n = size;
            int bits = 0; while ((1 << bits) < n) ++bits;
            rev.assign ((size_t) n, 0);
            for (int i = 0; i < n; ++i)
            {
                int r = 0;
                for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
                rev[(size_t) i] = r;
            }
            tw.resize ((size_t) (n / 2));
            for (int k = 0; k < n / 2; ++k)
                tw[(size_t) k] = cplx (std::cos (2.0 * kPi * k / n), -std::sin (2.0 * kPi * k / n));
        }
        int size() const noexcept { return n; }

        void forward (cplx* x) const noexcept { transform (x, false); }
        void inverse (cplx* x) const noexcept
        {
            transform (x, true);
            const double s = 1.0 / (double) n;
            for (int i = 0; i < n; ++i) x[i] *= s;
        }

    private:
        int n = 0;
        std::vector<int> rev;
        std::vector<cplx> tw;

        void transform (cplx* x, bool inv) const noexcept
        {
            for (int i = 0; i < n; ++i)
                if (i < rev[(size_t) i]) std::swap (x[i], x[rev[(size_t) i]]);
            for (int len = 2; len <= n; len <<= 1)
            {
                const int half = len >> 1, step = n / len;
                for (int i = 0; i < n; i += len)
                    for (int j = 0; j < half; ++j)
                    {
                        cplx w = tw[(size_t) (j * step)];
                        if (inv) w = std::conj (w);
                        const cplx u = x[i + j], v = x[i + j + half] * w;
                        x[i + j] = u + v;
                        x[i + j + half] = u - v;
                    }
            }
        }
    };

    //=========================================================================
    // Uniform-partitioned overlap-save. Real input, real kernel. Output for an
    // input sample appears exactly blockSize samples later.
    class PartitionedConvolver
    {
    public:
        void prepare (const std::vector<double>& kernel, int blockSize)
        {
            B = blockSize; M = 2 * B; bins = M / 2 + 1;
            fft.prepare (M);
            P = (int) ((kernel.size() + (size_t) B - 1) / (size_t) B);
            H.assign ((size_t) P, std::vector<cplx> ((size_t) bins));
            std::vector<cplx> buf ((size_t) M);
            for (int p = 0; p < P; ++p)
            {
                std::fill (buf.begin(), buf.end(), cplx {});
                for (int i = 0; i < B; ++i)
                {
                    const size_t k = (size_t) (p * B + i);
                    if (k < kernel.size()) buf[(size_t) i] = kernel[k];
                }
                fft.forward (buf.data());
                for (int b = 0; b < bins; ++b) H[(size_t) p][(size_t) b] = buf[(size_t) b];
            }
            fdl.assign ((size_t) P, std::vector<cplx> ((size_t) bins));
            frame.assign ((size_t) M, cplx {});
            inBuf.assign ((size_t) M, 0.0);
            outBuf.assign ((size_t) B, 0.0);
            acc.assign ((size_t) bins, cplx {});
            reset();
        }

        void reset()
        {
            for (auto& f : fdl) std::fill (f.begin(), f.end(), cplx {});
            std::fill (inBuf.begin(), inBuf.end(), 0.0);
            std::fill (outBuf.begin(), outBuf.end(), 0.0);
            pos = 0; fdlPos = 0;
        }

        int latency() const noexcept { return B; }

        double process (double x) noexcept
        {
            inBuf[(size_t) (B + pos)] = x;
            const double y = outBuf[(size_t) pos];
            if (++pos == B) { computeBlock(); pos = 0; }
            return y;
        }

    private:
        int B = 1, M = 2, bins = 2, P = 1, pos = 0, fdlPos = 0;
        FFT fft;
        std::vector<std::vector<cplx>> H, fdl;
        std::vector<cplx> frame, acc;
        std::vector<double> inBuf, outBuf;

        void computeBlock() noexcept
        {
            for (int i = 0; i < M; ++i) frame[(size_t) i] = cplx (inBuf[(size_t) i], 0.0);
            fft.forward (frame.data());
            auto& slot = fdl[(size_t) fdlPos];
            for (int b = 0; b < bins; ++b) slot[(size_t) b] = frame[(size_t) b];

            std::fill (acc.begin(), acc.end(), cplx {});
            for (int p = 0; p < P; ++p)
            {
                const auto& X = fdl[(size_t) ((fdlPos - p + P) % P)];
                const auto& Hp = H[(size_t) p];
                for (int b = 0; b < bins; ++b) acc[(size_t) b] += X[(size_t) b] * Hp[(size_t) b];
            }
            for (int b = 0; b < bins; ++b) frame[(size_t) b] = acc[(size_t) b];
            for (int b = bins; b < M; ++b) frame[(size_t) b] = std::conj (acc[(size_t) (M - b)]);
            fft.inverse (frame.data());
            for (int i = 0; i < B; ++i) outBuf[(size_t) i] = frame[(size_t) (B + i)].real();
            for (int i = 0; i < B; ++i) inBuf[(size_t) i] = inBuf[(size_t) (B + i)];
            fdlPos = (fdlPos + 1) % P;
        }
    };

    //=========================================================================
    // Zero-latency FIR: the first blockSize taps run direct-form (non-zero taps
    // only), the rest through the uniform-partitioned convolver, whose one-block
    // latency lines up exactly with the tail's first tap.
    class ZeroLatencyConvolver
    {
    public:
        void prepare (const std::vector<double>& kernel, int blockSize)
        {
            B = std::max (1, blockSize);
            head.clear();
            const int nHead = std::min (B, (int) kernel.size());
            for (int k = 0; k < nHead; ++k)
                if (! exactlyEqual (kernel[(size_t) k], 0.0)) head.push_back ({ k, kernel[(size_t) k] });
            hasTail = (int) kernel.size() > B;
            if (hasTail) body.prepare (std::vector<double> (kernel.begin() + B, kernel.end()), B);
            hist.assign ((size_t) (2 * B), 0.0);
            reset();
        }
        void reset()
        {
            if (hasTail) body.reset();
            std::fill (hist.begin(), hist.end(), 0.0);
            pos = 0;
        }
        int latency() const noexcept { return 0; }

        double process (double x) noexcept
        {
            pos = (pos == 0 ? B : pos) - 1;
            hist[(size_t) pos] = hist[(size_t) (pos + B)] = x;          // hist[pos + k] = x[n − k], k < B
            double y = 0.0;
            for (const auto& t : head) y += t.c * hist[(size_t) (pos + t.i)];
            if (hasTail) y += body.process (x);                       // Σ_{k ≥ B} h[k] x[n − k]
            return y;
        }

    private:
        struct Tap { int i; double c; };
        int B = 1, pos = 0;
        bool hasTail = false;
        std::vector<Tap> head;
        std::vector<double> hist;
        PartitionedConvolver body;
    };

    //=========================================================================
    class DelayLine
    {
    public:
        void prepare (int samples) { d = std::max (0, samples); buf.assign ((size_t) std::max (1, d), 0.0); p = 0; }
        void reset() { std::fill (buf.begin(), buf.end(), 0.0); p = 0; }
        double process (double x) noexcept
        {
            if (d == 0) return x;
            const double y = buf[(size_t) p];
            buf[(size_t) p] = x;
            if (++p == d) p = 0;
            return y;
        }
        int delay() const noexcept { return d; }
    private:
        int d = 0, p = 0;
        std::vector<double> buf;
    };

    //=========================================================================
    // Kaiser-windowed sinc low-pass, cutoff at a quarter of the high rate
    // (a half-band filter): odd length N, linear phase, delay (N−1)/2 high-rate samples.
    inline double besselI0 (double x)
    {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 64; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1e-18 * s) break; }
        return s;
    }
    inline std::vector<double> halfbandKernel (int N, double attenuationDb)
    {
        const double a = attenuationDb;
        const double beta = a > 50.0 ? 0.1102 * (a - 8.7) : (a >= 21.0 ? 0.5842 * std::pow (a - 21.0, 0.4) + 0.07886 * (a - 21.0) : 0.0);
        std::vector<double> h ((size_t) N);
        const int c = (N - 1) / 2;
        const double i0b = besselI0 (beta);
        double oddSum = 0.0;
        for (int i = 0; i < N; ++i)
        {
            const int m = i - c;
            if (m == 0) { h[(size_t) i] = 0.5; continue; }
            if ((m % 2) == 0) { h[(size_t) i] = 0.0; continue; }   // exact half-band zeros
            const double sinc = std::sin (0.5 * kPi * m) / (kPi * m);
            const double r = (double) m / (double) c;
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            h[(size_t) i] = sinc * w;
            oddSum += h[(size_t) i];
        }
        // each polyphase branch exactly unity at DC: centre 0.5, odd-offset taps sum to 0.5
        for (int i = 0; i < N; ++i)
            if (((i - c) % 2) != 0) h[(size_t) i] *= 0.5 / oddSum;
        return h;
    }

    class PolyphaseFIR2x
    {
    public:
        void prepare (const std::vector<double>& h)
        {
            N = (int) h.size();
            evenTaps.clear(); oddTaps.clear(); allTaps.clear();
            for (int k = 0; k < N; ++k)
            {
                if (exactlyEqual (h[(size_t) k], 0.0)) continue;
                allTaps.push_back ({ k, h[(size_t) k] });
                if ((k & 1) == 0) evenTaps.push_back ({ k / 2, 2.0 * h[(size_t) k] });
                else              oddTaps.push_back  ({ (k - 1) / 2, 2.0 * h[(size_t) k] });
            }
            histLen = N + 2;
            upHist.assign ((size_t) (2 * histLen), 0.0);
            downHist.assign ((size_t) (2 * histLen), 0.0);
            reset();
        }
        void reset()
        {
            std::fill (upHist.begin(), upHist.end(), 0.0);
            std::fill (downHist.begin(), downHist.end(), 0.0);
            up = 0; dn = 0;
        }
        int highRateDelay() const noexcept { return (N - 1) / 2; }

        // one low-rate sample in, two high-rate samples out
        void interpolate (double x, double& y0, double& y1) noexcept
        {
            up = (up == 0 ? histLen : up) - 1;
            upHist[(size_t) up] = upHist[(size_t) (up + histLen)] = x;   // mirrored ring: contiguous reads
            const double* hx = &upHist[(size_t) up];                     // hx[i] = x[n − i]
            double a = 0.0, b = 0.0;
            for (const auto& t : evenTaps) a += t.c * hx[t.i];
            for (const auto& t : oddTaps)  b += t.c * hx[t.i];
            y0 = a; y1 = b;
        }

        // two high-rate samples in (v[2n], v[2n+1]), one low-rate sample out, evaluated
        // on the even sample so the interpolate→decimate round trip is a whole delay
        double decimate (double v0, double v1) noexcept
        {
            push (v0);
            const double* hv = &downHist[(size_t) dn];                   // hv[k] = v[2n − k]
            double y = 0.0;
            for (const auto& t : allTaps) y += t.c * hv[t.i];
            push (v1);
            return y;
        }

    private:
        struct Tap { int i; double c; };
        int N = 1, histLen = 3, up = 0, dn = 0;
        std::vector<Tap> evenTaps, oddTaps, allTaps;
        std::vector<double> upHist, downHist;

        void push (double v) noexcept
        {
            dn = (dn == 0 ? histLen : dn) - 1;
            downHist[(size_t) dn] = downHist[(size_t) (dn + histLen)] = v;
        }
    };

    // ×4 at 44.1/48 kHz, ×2 at 88.2/96 kHz, none at ≥ 176.4 kHz (as Superalloy 2).
    class Oversampler
    {
    public:
        static int log2FactorFor (double fs) noexcept
        {
            int k = 0;
            while (k < 2 && fs * (double) (1 << k) < 170000.0) ++k;
            return k;
        }

        void prepare (double fs)
        {
            log2Factor = log2FactorFor (fs);
            const auto wide = halfbandKernel (33, 122.0);    // transition 20 kHz … (high Nyquist − 20 kHz)
            const auto narrow = halfbandKernel (179, 122.0); // transition 20 kHz … 24.1 kHz at 44.1 kHz
            if (log2Factor == 2) { s1.prepare (narrow); s2.prepare (wide); }
            else if (log2Factor == 1) { s1.prepare (wide); }
            reset();
        }
        void reset() { s1.reset(); s2.reset(); }
        int factor() const noexcept { return 1 << log2Factor; }

        // round-trip latency in host samples (integer by construction: 97, 16 or 0)
        double upLatency() const noexcept
        {
            if (log2Factor == 0) return 0.0;
            if (log2Factor == 1) return 0.5 * s1.highRateDelay();
            return 0.5 * s1.highRateDelay() + 0.25 * s2.highRateDelay();
        }
        int roundTripLatency() const noexcept { return (int) std::lround (2.0 * upLatency()); }

        // host sample → factor() internal samples
        void up (double x, double* out) noexcept
        {
            if (log2Factor == 0) { out[0] = x; return; }
            double a, b;
            s1.interpolate (x, a, b);
            if (log2Factor == 1) { out[0] = a; out[1] = b; return; }
            s2.interpolate (a, out[0], out[1]);
            s2.interpolate (b, out[2], out[3]);
        }
        // factor() internal samples → host sample
        double down (const double* in) noexcept
        {
            if (log2Factor == 0) return in[0];
            if (log2Factor == 1) return s1.decimate (in[0], in[1]);
            const double a = s2.decimate (in[0], in[1]);
            const double b = s2.decimate (in[2], in[3]);
            return s1.decimate (a, b);
        }

    private:
        int log2Factor = 0;
        PolyphaseFIR2x s1, s2;
    };

    //=========================================================================
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        void reset() noexcept { z1 = z2 = 0; }
        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void setIdentity() noexcept { b0 = 1; b1 = b2 = a1 = a2 = 0; }
        void setNormalised (double B0, double B1, double B2, double A0, double A1, double A2) noexcept
        {
            b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
        }
        void setLowpass (double fs, double f, double q) noexcept
        {
            const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
            setNormalised ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
        }
        void setHighpass (double fs, double f, double q) noexcept
        {
            const double w = 2.0 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
            setNormalised ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
        }
        void setLowpass1 (double fs, double f) noexcept
        {
            const double k = std::tan (kPi * f / fs);
            setNormalised (k, k, 0, k + 1, k - 1, 0);
        }
        void setHighpass1 (double fs, double f) noexcept
        {
            const double k = std::tan (kPi * f / fs);
            setNormalised (1, -1, 0, k + 1, k - 1, 0);
        }
        void setPeak (double fs, double f, double gainDb, double q) noexcept
        {
            const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * f / fs;
            const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
            setNormalised (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
        }
    };

    struct SidechainSettings
    {
        int hpSlope = 0;  double hpFreq = 80.0;     // slope: 0 off, 1 = 12, 2 = 18, 3 = 24 dB/oct
        int lpSlope = 0;  double lpFreq = 12000.0;
        double bellFreq = 1000.0, bellGainDb = 0.0, bellQ = 1.0;
        bool operator== (const SidechainSettings& o) const noexcept
        {
            return hpSlope == o.hpSlope && exactlyEqual (hpFreq, o.hpFreq) && lpSlope == o.lpSlope && exactlyEqual (lpFreq, o.lpFreq)
                && exactlyEqual (bellFreq, o.bellFreq) && exactlyEqual (bellGainDb, o.bellGainDb) && exactlyEqual (bellQ, o.bellQ);
        }
    };

    // Butterworth sections: 2nd order Q 0.7071; 3rd = 1st + Q 1.0; 4th = Q 0.5412 + Q 1.3066.
    class SidechainEQ
    {
    public:
        void prepare (double sampleRate) { fs = sampleRate; configure (SidechainSettings {}, true); reset(); }
        void reset() { for (auto& b : st) b.reset(); }

        void configure (const SidechainSettings& s, bool force = false)
        {
            if (! force && s == cur) return;
            cur = s;
            const double nyq = 0.49 * fs;
            for (auto& b : st) b.setIdentity();
            active = 0;
            auto hp = [&] (int order, double f)
            {
                f = std::min (f, nyq);
                if (order == 2) st[(size_t) active++].setHighpass (fs, f, 0.70710678118654752);
                if (order == 3) { st[(size_t) active++].setHighpass1 (fs, f); st[(size_t) active++].setHighpass (fs, f, 1.0); }
                if (order == 4) { st[(size_t) active++].setHighpass (fs, f, 0.54119610014619698); st[(size_t) active++].setHighpass (fs, f, 1.3065629648763766); }
            };
            auto lp = [&] (int order, double f)
            {
                f = std::min (f, nyq);
                if (order == 2) st[(size_t) active++].setLowpass (fs, f, 0.70710678118654752);
                if (order == 3) { st[(size_t) active++].setLowpass1 (fs, f); st[(size_t) active++].setLowpass (fs, f, 1.0); }
                if (order == 4) { st[(size_t) active++].setLowpass (fs, f, 0.54119610014619698); st[(size_t) active++].setLowpass (fs, f, 1.3065629648763766); }
            };
            if (s.hpSlope > 0) hp (s.hpSlope + 1, s.hpFreq);
            if (s.lpSlope > 0) lp (s.lpSlope + 1, s.lpFreq);
            if (std::abs (s.bellGainDb) > 1.0e-6) st[(size_t) active++].setPeak (fs, std::min (s.bellFreq, nyq), s.bellGainDb, s.bellQ);
        }

        double process (double x) noexcept
        {
            for (int i = 0; i < active; ++i) x = st[(size_t) i].process (x);
            return x;
        }

        // analytic response (verification)
        std::complex<double> response (double f) const
        {
            const auto z1 = std::polar (1.0, -2.0 * kPi * f / fs), z2 = z1 * z1;
            std::complex<double> H (1.0, 0.0);
            for (int i = 0; i < active; ++i)
            {
                const auto& b = st[(size_t) i];
                H *= (b.b0 + b.b1 * z1 + b.b2 * z2) / (1.0 + b.a1 * z1 + b.a2 * z2);
            }
            return H;
        }

    private:
        double fs = 48000.0;
        std::array<Biquad, 5> st;
        int active = 0;
        SidechainSettings cur;
    };
}
