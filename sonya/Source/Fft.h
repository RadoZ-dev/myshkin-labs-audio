#pragma once
#include <cmath>
#include <cstring>
#include <vector>

// Real FFT for power-of-two sizes: radix-4 Stockham on separate real and imaginary arrays, written so
// that the compiler can vectorise it. JUCE's own FFT is slow on Windows without extra libraries.
namespace sonya
{
#if defined (_MSC_VER)
 #define SONYA_RESTRICT __restrict
#else
 #define SONYA_RESTRICT __restrict__
#endif

class RealFft
{
public:
    void prepare (int size)
    {
        n = size; h = n / 2;
        for (auto* v : { &ar, &ai, &br, &bi })  v->assign ((size_t) h, 0.0f);
        splitC.resize ((size_t) h + 1); splitS.resize ((size_t) h + 1);

        for (int k = 0; k <= h; ++k)
        {
            const double a = 2.0 * pi * k / n;
            splitC[(size_t) k] = (float) std::cos (a);
            splitS[(size_t) k] = (float) std::sin (a);
        }

        tw.clear();
        for (int len = h; len >= 4; len /= 4)
            for (int j = 0; j < len / 4; ++j)
                for (int m = 1; m <= 3; ++m)
                {
                    const double a = -2.0 * pi * j * m / len;
                    tw.push_back ((float) std::cos (a));
                    tw.push_back ((float) std::sin (a));
                }
    }

    int size() const    { return n; }

    // n reals to n/2 + 1 bins
    void forward (const float* x, float* re, float* im)
    {
        for (int i = 0; i < h; ++i) { ar[(size_t) i] = x[2 * i]; ai[(size_t) i] = x[2 * i + 1]; }

        const auto [zr, zi] = run();

        for (int k = 0; k <= h; ++k)
        {
            const int a = k == h ? 0 : k, b = k == 0 ? 0 : h - k;
            const float er = 0.5f * (zr[a] + zr[b]), ei = 0.5f * (zi[a] - zi[b]);
            const float dr = 0.5f * (zi[a] + zi[b]), di = 0.5f * (zr[b] - zr[a]);
            const float c = splitC[(size_t) k], s = splitS[(size_t) k];
            re[k] = er + dr * c + di * s;
            im[k] = ei + di * c - dr * s;
        }
    }

    // n/2 + 1 bins to n reals, scaled so that it undoes forward()
    void inverse (const float* re, const float* im, float* x)
    {
        // the inverse is the forward transform of the conjugate, conjugated
        for (int k = 0; k < h; ++k)
        {
            const float er = 0.5f * (re[k] + re[h - k]), ei = 0.5f * (im[k] - im[h - k]);
            const float dr = 0.5f * (re[k] - re[h - k]), di = 0.5f * (im[k] + im[h - k]);
            const float c = splitC[(size_t) k], s = splitS[(size_t) k];
            const float o_r = dr * c - di * s, o_i = dr * s + di * c;
            ar[(size_t) k] = er - o_i;
            ai[(size_t) k] = -(ei + o_r);
        }

        const auto [zr, zi] = run();
        const float g = 1.0f / (float) h;
        for (int i = 0; i < h; ++i) { x[2 * i] = zr[i] * g; x[2 * i + 1] = -zi[i] * g; }
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    struct Split { const float* re; const float* im; };

    Split run()
    {
        float *xr = ar.data(), *xi = ai.data(), *yr = br.data(), *yi = bi.data();
        const float* w = tw.data();
        int len = h, stride = 1;

        for (; len >= 4; len /= 4, stride *= 4)
        {
            const int q = len / 4;
            for (int j = 0; j < q; ++j, w += 6)
                butterfly (xr + stride * j, xi + stride * j, yr + 4 * stride * j, yi + 4 * stride * j, stride * q, stride, w);

            std::swap (xr, yr); std::swap (xi, yi);
        }

        if (len == 2)
        {
            for (int i = 0; i < stride; ++i)
            {
                yr[i] = xr[i] + xr[i + stride];          yi[i] = xi[i] + xi[i + stride];
                yr[i + stride] = xr[i] - xr[i + stride]; yi[i + stride] = xi[i] - xi[i + stride];
            }
            std::swap (xr, yr); std::swap (xi, yi);
        }

        return { xr, xi };
    }

    static void butterfly (const float* SONYA_RESTRICT xr, const float* SONYA_RESTRICT xi,
                           float* SONYA_RESTRICT yr, float* SONYA_RESTRICT yi, int d, int s, const float* w)
    {
        const float w1r = w[0], w1i = w[1], w2r = w[2], w2i = w[3], w3r = w[4], w3i = w[5];

        for (int i = 0; i < s; ++i)
        {
            const float r0 = xr[i], r1 = xr[i + d], r2 = xr[i + 2 * d], r3 = xr[i + 3 * d];
            const float i0 = xi[i], i1 = xi[i + d], i2 = xi[i + 2 * d], i3 = xi[i + 3 * d];
            const float ar = r0 + r2, ai = i0 + i2, br = r0 - r2, bi = i0 - i2;
            const float cr = r1 + r3, ci = i1 + i3, dr = i1 - i3, di = r3 - r1;         // d = -i (x1 - x3)
            const float t1r = br + dr, t1i = bi + di, t2r = ar - cr, t2i = ai - ci, t3r = br - dr, t3i = bi - di;
            yr[i] = ar + cr;                            yi[i] = ai + ci;
            yr[i + s]     = t1r * w1r - t1i * w1i;      yi[i + s]     = t1r * w1i + t1i * w1r;
            yr[i + 2 * s] = t2r * w2r - t2i * w2i;      yi[i + 2 * s] = t2r * w2i + t2i * w2r;
            yr[i + 3 * s] = t3r * w3r - t3i * w3i;      yi[i + 3 * s] = t3r * w3i + t3i * w3r;
        }
    }

    int n = 0, h = 0;
    std::vector<float> ar, ai, br, bi, splitC, splitS, tw;
};
} // namespace sonya
