// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
#include "codec.h"

#include <cmath>
#include <stdexcept>

#include "stages.h"
#ifdef _WIN32
#include <exception>
#include <memory>

#include "parallel.h"
#endif

namespace irodori {

namespace {

constexpr int kResidualUnits = 3;

}  // namespace

Codec::Codec(const Gguf & model, const Kernels & kernels) : m_(model), k_(kernels) {
    latent_dim_ = (int) m_.u64("irodori-tts.latent_dim");
    hop_ = (int) m_.u64("irodori-tts.codec.hop_length");
    sample_rate_ = (int) m_.u64("speech.sample_rate");
    rates_ = m_.ints("irodori-tts.codec.decoder_rates");
    int64_t product = 1;
    for (int64_t r : rates_) {
        if (r % 2 != 0) throw std::runtime_error("the decoder's rates must be even, as its transposed convolutions pad by half");
        product *= r;
    }
    if (product != hop_) throw std::runtime_error("the decoder's rates do not multiply to its hop");
    add_conv("codec.dec.in_proj");
    add_conv("codec.dec.conv_in");
    for (size_t b = 0; b < rates_.size(); b++) {
        const std::string blk = "codec.dec.blk." + std::to_string(b);
        add_conv(blk + ".up");
        for (int j = 0; j < kResidualUnits; j++) {
            add_conv(blk + ".res." + std::to_string(j) + ".conv1");
            add_conv(blk + ".res." + std::to_string(j) + ".conv2");
        }
    }
    add_conv("codec.dec.conv_out");

    // From the last layer to the first, the samples beyond a frame's own that a layer's output depends on: a convolution
    // of width k and dilation d adds (k - 1) d / 2, and a transposed convolution of stride s, which gives each half of an
    // output frame from its input frame and one neighbour, turns r samples into ceil((r + s / 2) / s) input frames.
    int64_t reach = (conv("codec.dec.conv_out").k - 1) / 2;
    for (size_t b = rates_.size(); b-- > 0;) {
        const std::string blk = "codec.dec.blk." + std::to_string(b);
        for (int j = 0, dilation = 1; j < kResidualUnits; j++, dilation *= 3) {
            reach += (conv(blk + ".res." + std::to_string(j) + ".conv1").k - 1) * dilation / 2;
            reach += (conv(blk + ".res." + std::to_string(j) + ".conv2").k - 1) / 2;
        }
        reach = (reach + rates_[b] / 2 + rates_[b] - 1) / rates_[b];
    }
    reach_ = (int) (reach + (conv("codec.dec.conv_in").k - 1) / 2 + (conv("codec.dec.in_proj").k - 1) / 2);
}

void Codec::add_conv(const std::string & name) {
    const Tensor & w = m_.tensor(name + ".weight");
    if (w.ne.size() != 3) throw std::runtime_error(name + ".weight is not [in, out, k]");
    Conv & c = convs_[name];
    c.in = w.ne[0];
    c.out = w.ne[1];
    c.k = w.ne[2];
    c.bias = m_.tensor(name + ".bias").f32();
    k_.pack({w.type, w.data, c.in, c.out, c.k}, format_for(k_.precision, w.type, name + ".weight"), c.w);
}

const Codec::Conv & Codec::conv(const std::string & name) const {
    const auto it = convs_.find(name);
    if (it == convs_.end()) throw std::logic_error(name + " was not loaded");
    return it->second;
}

Codec::Snake Codec::snake(const std::string & name) const {
    return {m_.tensor(name + ".alpha").f32(), m_.tensor(name + ".inv_alpha").f32()};
}

#ifdef _WIN32
// At 20.68 s the last two blocks each have 95 million floats. Keep the upsample and all three residual
// units together so that their intermediates never have to be written out for the whole sentence.
std::vector<float> Codec::decode_tiles(const std::vector<float> & x, int64_t t, const std::string & blk,
                                       const Conv & up, int64_t rate, bool samples) const {
    struct Unit {
        Snake s1, s2;
        const Conv * a, * b;
        int64_t dilation;
    };
    const int64_t c = up.out;
    if (c <= 0) throw std::runtime_error(blk + " has no output channels");
    const Conv & out = conv("codec.dec.conv_out");
    const Snake last = snake("codec.dec.out_snake");
    if (samples && (out.in != c || out.out != 1)) throw std::runtime_error("codec.dec.conv_out does not fit its input or output");
    int64_t reach = samples ? out.k / 2 : 0;
    std::vector<Unit> units;
    count_macs((double) t * rate * 2 * up.in * c);
    for (int j = 0, d = 1; j < kResidualUnits; j++, d *= 3) {
        const std::string res = blk + ".res." + std::to_string(j);
        const Conv & a = conv(res + ".conv1"), & b = conv(res + ".conv2");
        if (a.in != c || a.out != c || b.in != c || b.out != c) throw std::runtime_error(res + " has inconsistent channels");
        units.push_back({snake(res + ".snake1"), snake(res + ".snake2"), &a, &b, d});
        reach += ((a.k - 1) * d + 1) / 2 + b.k / 2;
        count_macs((double) t * rate * c * c * (a.k + b.k));
    }
    if (samples) count_macs((double) t * rate * c * out.k);
    // Start on a phase boundary and include both neighbours of every output retained from the tile.
    const int64_t margin = (reach + rate / 2 + rate - 1) / rate;
    // Aim for three 576 KiB buffers per worker, with at least 384 output rows to amortize overlap.
    const int64_t rows = std::max<int64_t>(384, 144 * 1024 / c);
    const int64_t step = std::max<int64_t>(1, rows / rate);
    const int64_t width = samples ? 1 : c;
    std::vector<float> result(t * rate * width);
    std::atomic<int64_t> next{0};
    const int workers = (int) std::min<int64_t>(threads(), (t + step - 1) / step);
    std::vector<std::exception_ptr> errors(workers);
    parallel_for(workers, [&](int64_t worker) {
        try {
            const int64_t size = (step + 2 * margin) * rate * c;
            std::unique_ptr<float[]> storage(new float[3 * size]);
            float * v = storage.get(), * h = v + size, * tmp = h + size;
            for (int64_t i; (i = next.fetch_add(step)) < t;) {
                const int64_t start = std::max<int64_t>(0, i - margin), end = std::min(t, i + step + margin);
                const int64_t n = (end - start) * rate;
                k_.conv_transpose(x.data() + start * up.in, end - start, up.w, up.bias, rate, v);
                for (const Unit & u : units) {
                    std::copy_n(v, n * c, h);
                    k_.snake(h, n, c, u.s1.alpha, u.s1.inv_alpha);
                    k_.conv1d(h, n, u.a->w, u.a->bias, u.dilation, tmp);
                    k_.snake(tmp, n, c, u.s2.alpha, u.s2.inv_alpha);
                    k_.conv1d(tmp, n, u.b->w, u.b->bias, 1, h);
                    for (int64_t e = 0; e < n * c; e++) v[e] += h[e];
                }
                if (samples) {
                    k_.snake(v, n, c, last.alpha, last.inv_alpha);
                    k_.conv1d(v, n, out.w, out.bias, 1, h);
                }
                const float * src = (samples ? h : v) + (i - start) * rate * width;
                float * dst = result.data() + i * rate * width;
                const int64_t count = std::min(step, t - i) * rate * width;
                if (samples) {
                    for (int64_t e = 0; e < count; e++) dst[e] = std::tanh(src[e]);
                } else {
                    std::copy_n(src, count, dst);
                }
            }
        } catch (...) {
            errors[worker] = std::current_exception();
        }
    });
    for (const auto & error : errors) if (error) std::rethrow_exception(error);
    return result;
}
#endif

std::vector<float> Codec::decode(const std::vector<float> & latent, const Stage & stage) const {
    if (latent.size() % latent_dim_ != 0) throw std::runtime_error("the latent is not whole frames");
    int64_t t = (int64_t) latent.size() / latent_dim_;
    auto run = [&](const Conv & c, const std::vector<float> & x, int64_t dilation = 1) {
        std::vector<float> y((size_t) (t * c.out));
        count_macs((double) t * c.in * c.out * c.k);
        k_.conv1d(x.data(), t, c.w, c.bias, dilation, y.data());
        return y;
    };
    auto apply = [&](const Snake & s, std::vector<float> & x, int64_t c) { k_.snake(x.data(), t, c, s.alpha, s.inv_alpha); };
    auto report = [&](const char * name, const std::vector<float> & x, int64_t c) {
        if (stage) stage(name, x, t, c);
    };

    const Conv & in_proj = conv("codec.dec.in_proj");
    if (in_proj.in != latent_dim_) throw std::runtime_error("codec.dec.in_proj does not read the latent");
    std::vector<float> x = run(in_proj, latent);
    report("codec_in", x, in_proj.out);
    const Conv & conv_in = conv("codec.dec.conv_in");
    x = run(conv_in, x);
    int64_t c = conv_in.out;
    report("codec_conv_in", x, c);

    for (size_t b = 0; b < rates_.size(); b++) {
        const std::string blk = "codec.dec.blk." + std::to_string(b);
        apply(snake(blk + ".snake"), x, c);
        const Conv & up = conv(blk + ".up");
        if (up.in != c || up.k != 2 * rates_[b]) throw std::runtime_error(blk + ".up does not fit its input or its rate");
#ifdef _WIN32
        if (t * rates_[b] >= 384LL * threads() && k_.conv1d != plain_kernels().conv1d) {
            const bool samples = b + 1 == rates_.size() && !stage;
            x = decode_tiles(x, t, blk, up, rates_[b], samples);
            if (samples) return x;
            t *= rates_[b];
            c = up.out;
            report(("codec_block" + std::to_string(b)).c_str(), x, c);
            continue;
        }
#endif
        std::vector<float> u((size_t) (t * rates_[b] * up.out));
        count_macs((double) t * rates_[b] * 2 * c * up.out);
        k_.conv_transpose(x.data(), t, up.w, up.bias, rates_[b], u.data());
        x.swap(u);
        t *= rates_[b];
        c = up.out;
        std::vector<float> h;
        for (int j = 0, dilation = 1; j < kResidualUnits; j++, dilation *= 3) {
            const std::string res = blk + ".res." + std::to_string(j);
            h = x;
            apply(snake(res + ".snake1"), h, c);
            h = run(conv(res + ".conv1"), h, dilation);
            apply(snake(res + ".snake2"), h, c);
            h = run(conv(res + ".conv2"), h);
            for (size_t i = 0; i < x.size(); i++) x[i] += h[i];
        }
        report(("codec_block" + std::to_string(b)).c_str(), x, c);
    }

    apply(snake("codec.dec.out_snake"), x, c);
    const Conv & out = conv("codec.dec.conv_out");
    if (out.out != 1) throw std::runtime_error("codec.dec.conv_out does not give one channel");
    std::vector<float> samples = run(out, x);
    for (float & s : samples) s = std::tanh(s);
    return samples;
}

}  // namespace irodori
