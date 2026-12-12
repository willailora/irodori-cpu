// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
// Checks the fastest kernels this CPU runs against the plain ones, at every precision and from every weight type:
// random weights and inputs through a linear layer, a dilated convolution and a transposed one. int8 must agree to the
// bit, since both add the same integer sums in the same order; float32, half and BF16 only to their summation order's
// rounding, since the plain kernels sum in another order.
//
// usage: kernels-check

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "kernels.h"
#include "numeric.h"

using namespace irodori;

namespace {

double snr(const std::vector<float> & a, const std::vector<float> & b) {
    double signal = 0, noise = 0;
    for (size_t i = 0; i < a.size(); i++) {
        signal += (double) b[i] * b[i];
        noise += (double) (a[i] - b[i]) * (a[i] - b[i]);
    }
    return noise == 0 ? INFINITY : 10 * std::log10(signal / noise);
}

/** A weight of `type` with values of about unit size, ne = [in, out, k], and the storage that holds it. */
struct Weight {
    std::vector<float> f32;
    std::vector<uint16_t> f16;
    std::vector<Q8Block> q8;
    Source source;
};

Weight weight(DType type, int64_t in, int64_t out, int64_t k, std::mt19937 & g) {
    std::normal_distribution<float> d(0.0f, 1.0f / std::sqrt((float) (in * k)));
    Weight w;
    w.f32.resize((size_t) (in * out * k));
    for (float & v : w.f32) v = d(g);
    w.source = {type, w.f32.data(), in, out, k};
    if (type == DType::F16) {
        for (float v : w.f32) w.f16.push_back(f16_bits(v));
        w.source.data = w.f16.data();
    } else if (type == DType::Q8_0) {
        for (size_t at = 0; at < w.f32.size(); at += kQ8Block) {
            Q8Block b;
            const float scale = quantize_block(&w.f32[at], kQ8Block, b.q);
            b.d = f16_bits(scale);
            w.q8.push_back(b);
        }
        w.source.data = w.q8.data();
    }
    return w;
}

bool check_other_kernels(const Kernels & fast) {
    const Kernels & ref = plain_kernels();
    std::mt19937 g(3);
    std::normal_distribution<float> unit;
    bool ok = true;
    auto check = [&](const char * op, const std::vector<float> & a, const std::vector<float> & b) {
        const double d = snr(a, b);
        ok = ok && d >= 100;
        std::printf("%-13s %s SNR %.2f dB\n", op, d >= 100 ? "ok" : "FAILED", d);
    };
    struct Shape { int64_t rows, keys, heads, dim, channels; };
    for (Shape s : {Shape{5, 13, 3, 16, 11}, Shape{16, 32, 2, 64, 32}, Shape{97, 1, 1, 128, 177}}) {
        auto values = [&](int64_t n) {
            std::vector<float> v(n);
            for (auto & x : v) x = unit(g);
            return v;
        };
        const int64_t width = s.heads * s.dim, n = s.rows * s.channels;
        auto q = values(s.rows * width), k = values(s.keys * width), v = values(s.keys * width);
        auto a = q, b = q;
        const float scale = 1.0f / std::sqrt((float) s.dim);
        fast.attention(q.data(), s.rows, k.data(), v.data(), s.keys, s.heads, s.dim, scale, a.data());
        ref.attention(q.data(), s.rows, k.data(), v.data(), s.keys, s.heads, s.dim, scale, b.data());
        check("attention", a, b);
        auto alpha = values(s.channels), inv = alpha;
        for (int64_t i = 0; i < s.channels; i++) {
            alpha[i] = std::fabs(alpha[i]) + 0.1f;
            inv[i] = 1.0f / alpha[i];
        }
        a = b = values(n);
        fast.snake(a.data(), s.rows, s.channels, alpha.data(), inv.data());
        ref.snake(b.data(), s.rows, s.channels, alpha.data(), inv.data());
        check("snake", a, b);
        auto gate = values(n);
        a = b = values(n);
        fast.swiglu(a.data(), gate.data(), n);
        ref.swiglu(b.data(), gate.data(), n);
        check("swiglu", a, b);
        a = b = values(n);
        fast.sigmoid_gate(a.data(), gate.data(), n);
        ref.sigmoid_gate(b.data(), gate.data(), n);
        check("sigmoid_gate", a, b);
    }
    return ok;
}

}  // namespace

int main() {
    const char * why = nullptr;
    bool ok = true;
    std::mt19937 g(7);
    std::normal_distribution<float> unit(0.0f, 1.0f);
    for (Precision p : {Precision::F32, Precision::BF16, Precision::Int8}) {
        Kernels fast;
        try {
            fast = select_kernels(p, &why);
        } catch (const std::exception & e) {
            std::printf("%s: %s\n", precision_name(p), e.what());
            continue;
        }
        if (std::string(fast.name) == "plain") {
            std::printf("%s: the plain kernels are the fastest here; nothing to compare\n", precision_name(p));
            continue;
        }
        std::printf("%s: %s (%s)\n", precision_name(p), fast.name, why);
        const Kernels & plain = plain_kernels();
        if (p == Precision::F32) ok = check_other_kernels(fast) && ok;
        for (DType type : {DType::F32, DType::F16, DType::Q8_0}) {
            // in 96 and 1280 are whole blocks; 70 is not, as the speaker encoder's 1996 is not.
            struct Shape {
                const char * name;
                int64_t in, out, k, dilation, stride, t;
                bool extremes = false;
            };
            for (const Shape & s : {Shape{"linear", 1280, 200, 1, 1, 0, 37}, Shape{"linear", 70, 33, 1, 1, 0, 13}, Shape{"conv k7 d3", 96, 64, 7, 3, 0, 50},
                                    Shape{"transposed s4", 96, 48, 8, 0, 4, 21}, Shape{"transposed s2", 7, 1, 4, 0, 2, 3},
                                    Shape{"extremes", 32, 9, 1, 1, 0, 7, true}}) {
                if (type == DType::Q8_0 && (s.in * s.out * s.k) % kQ8Block != 0) continue;
                if (type == DType::Q8_0 && s.in % kQ8Block != 0) continue;
                Weight w = weight(type, s.in, s.out, s.k, g);
                if (s.extremes && type == DType::Q8_0) {
                    for (size_t i = 0; i < w.q8.size(); i++) {
                        std::fill_n(w.q8[i].q, kBlock, (int8_t) (i % 2 ? -128 : 127));
                        w.q8[i].d = f16_bits(0.125f);
                    }
                }
                const Format f = format_for(p, type, "weight");
                Packed a, b;
                fast.pack(w.source, f, a);
                plain.pack(w.source, f, b);
                std::vector<float> x((size_t) (s.t * s.in)), bias((size_t) s.out);
                for (float & v : x) v = unit(g);
                if (s.extremes) {
                    for (int64_t r = 0; r < s.t; r++) std::fill_n(&x[r * s.in], s.in, (float) (r % 3 - 1));
                }
                for (float & v : bias) v = 0.1f * unit(g);
                const int64_t rows = s.stride ? s.t * s.stride : s.t;
                std::vector<float> ya((size_t) (rows * s.out)), yb(ya.size());
                if (s.stride) {
                    fast.conv_transpose(x.data(), s.t, a, bias.data(), s.stride, ya.data());
                    plain.conv_transpose(x.data(), s.t, b, bias.data(), s.stride, yb.data());
                } else {
                    fast.conv1d(x.data(), s.t, a, bias.data(), s.dilation, ya.data());
                    plain.conv1d(x.data(), s.t, b, bias.data(), s.dilation, yb.data());
                }
                const double d = snr(ya, yb);
                // The summation order alone leaves float32 sums of a thousand products about 120 dB apart; int8's blocks
                // add in the same order in both, but a transposed convolution's taps do not.
                const double bound = f == Format::Int8 && !s.stride ? INFINITY : 100;
                const bool pass = d >= bound;
                ok = ok && pass;
                std::printf("%-5s from %-4s %-14s %s SNR %s\n", precision_name(p), type == DType::F32 ? "F32" : type == DType::F16 ? "F16" : "Q8_0", s.name,
                            pass ? "ok    " : "FAILED", std::isinf(d) ? "equal" : (std::to_string(d) + " dB").c_str());
            }
        }
    }
    std::printf(ok ? "ok\n" : "FAILED\n");
    return ok ? 0 : 1;
}
