// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
#include "codec.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "parallel.h"
#include "stages.h"

namespace irodori {

namespace {

constexpr int kResidualUnits = 3;

thread_local Pages<float> t_chunk_buf[2];
thread_local int64_t t_chunk_cap = 0;

}  // namespace

std::vector<std::string> codec_decoders(const Gguf & m) {
    std::vector<std::string> names = {kOwnDecoder};
    const std::string key = "irodori-tts.codec.distilled_decoders";
    if (m.has(key)) names.insert(names.end(), m.strings(key).begin(), m.strings(key).end());
    return names;
}

std::map<std::string, DecoderSpec> external_decoders(const Gguf & file) {
    if (file.str("general.architecture") != "irodori-tts-codec-decoders" || file.u64("irodori-tts.latent_dim") != 32)
        throw std::runtime_error("--codec-decoders takes a codec decoder GGUF with 32 latent channels");
    std::map<std::string, DecoderSpec> result;
    for (const std::string & name : file.strings("irodori-tts.codec.distilled_decoders")) {
        const std::string prefix = "codec.distilled." + name + ".";
        const std::string key = "irodori-tts." + prefix;
        const uint64_t hz = file.u64(key + "sample_rate"), hop = file.u64(key + "hop_length");
        const auto rates = file.ints(key + "decoder_rates");
        if ((hz != 24000 && hz != 48000) || hop != hz / 25 ||
            rates != std::vector<int64_t>{12, 10, hz == 24000 ? 4 : 8, 2})
            throw std::runtime_error(name + " has an invalid sample rate, hop length or upsampling ratio");
        if (name.empty() || name == kOwnDecoder || !result.emplace(name, DecoderSpec{file, (int) hop, (int) hz, rates}).second)
            throw std::runtime_error("invalid or duplicate external decoder name: " + name);

        // Check the layers against the header alone so the kernels never see a residual or Snake of the wrong width.
        const auto check = [&](const std::string & layer, std::vector<int64_t> shape) {
            const Tensor & t = file.tensor(prefix + layer);
            if (t.type != DType::F32 || t.ne != shape) throw std::runtime_error(t.name + " must be F32 and match the layer's shape");
        };
        const auto conv = [&](const std::string & layer, int64_t in, int64_t out, int64_t k) {
            check(layer + ".weight", {in, out, k});
            check(layer + ".bias", {out});
        };
        const auto snake = [&](const std::string & layer, int64_t c) {
            check(layer + ".alpha", {c});
            check(layer + ".inv_alpha", {c});
        };
        conv("in_proj", 32, 1024, 1);
        const auto & width = file.tensor(prefix + "conv_in.bias").ne;
        if (width.size() != 1 || (width[0] != 384 && width[0] != 768) ||
            name != "w" + std::to_string(width[0]) + "-" + std::to_string(hz / 1000) + "k")
            throw std::runtime_error(name + " does not match the decoder width or sample rate");
        int64_t c = width[0];
        conv("conv_in", 1024, c, 7);
        for (size_t b = 0; b < rates.size(); b++) {
            const std::string blk = "blk." + std::to_string(b);
            snake(blk + ".snake", c);
            conv(blk + ".up", c, c / 2, rates[b] * 2);
            c /= 2;
            for (int j = 0; j < kResidualUnits; j++) {
                const std::string res = blk + ".res." + std::to_string(j);
                snake(res + ".snake1", c);
                conv(res + ".conv1", c, c, 7);
                snake(res + ".snake2", c);
                conv(res + ".conv2", c, c, 1);
            }
        }
        snake("out_snake", c);
        conv("conv_out", c, 1, 7);
    }
    if (result.empty()) throw std::runtime_error("--codec-decoders requires at least one decoder in the GGUF");
    return result;
}

Codec::Codec(const Codec & other)
    : m_(other.m_), k_(other.k_), prefix_(other.prefix_), latent_dim_(other.latent_dim_), hop_(other.hop_),
      sample_rate_(other.sample_rate_), reach_(other.reach_), rates_(other.rates_), split_block_(other.split_block_), halo_in_(other.halo_in_),
      weights_(other.weights_) {}

Codec::Codec(const Gguf & model, const Kernels & kernels, const std::string & decoder)
    : Codec(DecoderSpec{model, (int) model.u64("irodori-tts.codec.hop_length"), (int) model.u64("speech.sample_rate"),
                        model.ints("irodori-tts.codec.decoder_rates")}, kernels, decoder) {}

Codec::Codec(const DecoderSpec & spec, const Kernels & kernels, const std::string & decoder)
    : m_(spec.file), k_(kernels), prefix_(decoder == kOwnDecoder ? "codec.dec." : "codec.distilled." + decoder + "."),
      latent_dim_((int) m_.u64("irodori-tts.latent_dim")), hop_(spec.hop), sample_rate_(spec.sample_rate), rates_(spec.rates) {
    int64_t product = 1;
    for (int64_t r : rates_) {
        if (r % 2 != 0) throw std::runtime_error("the decoder's rates must be even, as its transposed convolutions pad by half");
        product *= r;
    }
    if (product != hop_) throw std::runtime_error("the decoder's rates do not multiply to its hop");
    add_conv(prefix_ + "in_proj");
    add_conv(prefix_ + "conv_in");
    for (size_t b = 0; b < rates_.size(); b++) {
        const std::string blk = prefix_ + "blk." + std::to_string(b);
        add_snake(blk + ".snake");
        add_conv(blk + ".up", CodecConv::Use::Upsampling);
        for (int j = 0; j < kResidualUnits; j++) {
            const std::string res = blk + ".res." + std::to_string(j);
            add_snake(res + ".snake1");
            add_conv(res + ".conv1", CodecConv::Use::Residual);
            add_snake(res + ".snake2");
            add_conv(res + ".conv2");
        }
    }
    add_snake(prefix_ + "out_snake");
    add_conv(prefix_ + "conv_out");

    // From the last layer to the first, the samples beyond a frame's own that a layer's output depends on: a convolution
    // of width k and dilation d adds (k - 1) d / 2, and a transposed convolution of stride s, which gives each half of an
    // output frame from its input frame and one neighbour, turns r samples into ceil((r + s / 2) / s) input frames.
    halo_in_.resize(rates_.size() + 1);
    int64_t reach = (conv(prefix_ + "conv_out").k - 1) / 2;
    halo_in_[rates_.size()] = reach;
    for (size_t b = rates_.size(); b-- > 0;) {
        const std::string blk = prefix_ + "blk." + std::to_string(b);
        for (int j = 0, dilation = 1; j < kResidualUnits; j++, dilation *= 3) {
            reach += (conv(blk + ".res." + std::to_string(j) + ".conv1").k - 1) * dilation / 2;
            reach += (conv(blk + ".res." + std::to_string(j) + ".conv2").k - 1) / 2;
        }
        reach = (reach + rates_[b] / 2 + rates_[b] - 1) / rates_[b];
        halo_in_[b] = reach;
    }
    reach_ = (int) (reach + (conv(prefix_ + "conv_in").k - 1) / 2 + (conv(prefix_ + "in_proj").k - 1) / 2);
    // The last blocks (blk.2, blk.3, conv_out and tanh on v5, 76% of the codec's time and about 18 MB of float32
    // activations a second of speech) run in time chunks that stay in the cache, from the first block whose upsampling
    // to the end is at most 32 and whose halo is at most 16 frames (idunafu, Ryzen 9 9950X, 2026-12-14).
    split_block_ = rates_.size();
    for (size_t b = 1; b < rates_.size(); b++) {
        int64_t stride = 1;
        for (size_t k = b; k < rates_.size(); k++) stride *= rates_[k];
        if (stride <= 32 && halo_in_[b] <= 16) {
            split_block_ = b;
            break;
        }
    }
}

void Codec::add_snake(const std::string & name) {
    const Tensor & alpha = m_.tensor(name + ".alpha");
    const Tensor & inv = m_.tensor(name + ".inv_alpha");
    const float * a = alpha.f32(), * ia = inv.f32();
    weights_->snakes.emplace(name, SnakeParams{{a, a + alpha.elements()}, {ia, ia + inv.elements()}});
}

void Codec::add_conv(const std::string & name, CodecConv::Use use) {
    weights_->convs.emplace(name, CodecConv(m_, k_, name, use));
}

/** The snake of x[t, in], then the transposed convolution `up`, to y; `work` takes the snake where the products multiply float32. */
void Codec::upsample(const CodecConv & up, const Snake & s, int64_t rate, const float * x, int64_t t, float * work, float * y) const {
    if (up.products.empty()) k_.snake_conv_transpose(x, t, s, work, up.w, up.bias.data(), rate, y);
    else k_.upsample(x, t, &s, up.products.data(), up.products_bias.data(), y);
}

const CodecConv & Codec::conv(const std::string & name) const {
    const auto it = weights_->convs.find(name);
    if (it == weights_->convs.end()) throw std::logic_error(name + " was not loaded");
    return it->second;
}

Snake Codec::snake(const std::string & name) const {
    const SnakeParams & s = weights_->snakes.at(name);
    return {s.alpha.data(), s.inv_alpha.data()};
}

void Codec::release_buffers() {
    for (auto & b : buffers_) b.reset();
    kept_ = 0;
    parallel_each([&](int64_t) {
        for (auto & b : t_chunk_buf) b.reset();
        t_chunk_cap = 0;
        if (k_.release_scratch) k_.release_scratch();
    });
}

std::vector<float> Codec::decode(const std::vector<float> & latent, const Stage & stage, const Emit & emit,
                                 const std::function<bool()> & cancelled) const {
    if (latent.size() % latent_dim_ != 0) throw std::runtime_error("the latent is not whole frames");
    int64_t t = (int64_t) latent.size() / latent_dim_;
    if (t == 0) return {};
    const CodecConv & in_proj = conv(prefix_ + "in_proj");
    if (in_proj.in != latent_dim_) throw std::runtime_error(prefix_ + "in_proj does not read the latent");
    const CodecConv & conv_in = conv(prefix_ + "conv_in");
    const size_t prefix_blocks = (!stage && split_block_ < rates_.size()) ? split_block_ : rates_.size();
    int64_t most = t * std::max(in_proj.out, conv_in.out);
    for (size_t b = 0, s = 1; b < prefix_blocks; b++) {
        s *= rates_[b];
        most = std::max(most, t * (int64_t) s * conv(prefix_ + "blk." + std::to_string(b) + ".up").out);
    }
    // Two buffers of the largest unchunked layer's output, reused by every layer and left uninitialized, since each
    // kernel writes all of its output: a zero-filled vector for each layer took 23% of the codec's time at int8 under
    // 1.5 CPUs. They are kept between sentences and grown as needed: allocated for each, they were faulted in afresh, 5%
    // of the codec's time there (2026-12-13).
    if (most > kept_) {
        for (auto & b : buffers_) b = allocate_pages<float>((size_t) most);
        kept_ = most;
    }
    float * x = buffers_[0].get();
    float * a = buffers_[1].get();
    auto run = [&](const CodecConv & c, const float * in, float * y) {
        count_macs((double) t * c.in * c.out * c.k);
        k_.conv1d(in, t, c.w, c.bias.data(), 1, y);
    };
    // The snake of `in`, then the convolution; work takes the snake where the products multiply float32.
    auto snake_run = [&](const Snake & s, const CodecConv & c, const float * in, float * work, float * y) {
        count_macs((double) t * c.in * c.out * c.k);
        k_.snake_conv1d(in, t, s, work, c.w, c.bias.data(), 1, y);
    };
    auto report = [&](const char * name, const float * y, int64_t c) {
        if (stage) stage(name, y, t, c);
    };

    run(in_proj, latent.data(), a);
    report("codec_in", a, in_proj.out);
    run(conv_in, a, x);
    int64_t c = conv_in.out;
    report("codec_conv_in", x, c);

    for (size_t b = 0; b < prefix_blocks; b++) {
        if (cancelled && cancelled()) return {};
        const std::string blk = prefix_ + "blk." + std::to_string(b);
        const CodecConv & up = conv(blk + ".up");
        if (up.in != c || up.k != 2 * rates_[b]) throw std::runtime_error(blk + ".up does not fit its input or its rate");
        count_macs(up.macs(t));
        upsample(up, snake(blk + ".snake"), rates_[b], x, t, x, a);
        std::swap(x, a);
        t *= rates_[b];
        c = up.out;
        ResidualUnit units[kResidualUnits];
        for (int j = 0, dilation = 1; j < kResidualUnits; j++, dilation *= 3) {
            const std::string res = blk + ".res." + std::to_string(j);
            const CodecConv & conv1 = conv(res + ".conv1"), & conv2 = conv(res + ".conv2");
            count_macs(conv1.macs(t, dilation) + (double) t * conv2.in * conv2.out * conv2.k);
            units[j] = {snake(res + ".snake1"), &conv1.w, conv1.bias.data(), dilation, snake(res + ".snake2"), &conv2.w,
                        conv2.bias.data(), conv1.bins()};
        }
        if (k_.residual_units(x, t, units, kResidualUnits, a) == a) std::swap(x, a);
        report(("codec_block" + std::to_string(b)).c_str(), x, c);
    }

    const CodecConv & out = conv(prefix_ + "conv_out");
    if (out.out != 1) throw std::runtime_error(prefix_ + "conv_out does not give one channel");
    if (prefix_blocks == rates_.size()) {
        std::vector<float> samples((size_t) t);
        snake_run(snake(prefix_ + "out_snake"), out, x, x, samples.data());
        k_.tanh(samples.data(), t);
        if (emit) emit(samples.data(), t);
        return samples;
    }

    // Prepare the suffix blocks' metadata and count their true (unpadded) multiply-adds once.
    struct SuffixBlock {
        int64_t rate;
        Snake up_snake;
        const CodecConv * up;
        ResidualUnit units[kResidualUnits];
    };
    std::vector<SuffixBlock> suffix;
    int64_t suffix_t = t, suffix_c = c;
    for (size_t b = prefix_blocks; b < rates_.size(); b++) {
        const std::string blk = prefix_ + "blk." + std::to_string(b);
        const CodecConv & up = conv(blk + ".up");
        if (up.in != suffix_c || up.k != 2 * rates_[b]) throw std::runtime_error(blk + ".up does not fit its input or its rate");
        count_macs(up.macs(suffix_t));
        suffix_t *= rates_[b];
        suffix_c = up.out;
        SuffixBlock sb{rates_[b], snake(blk + ".snake"), &up, {}};
        for (int j = 0, dilation = 1; j < kResidualUnits; j++, dilation *= 3) {
            const std::string res = blk + ".res." + std::to_string(j);
            const CodecConv & conv1 = conv(res + ".conv1"), & conv2 = conv(res + ".conv2");
            count_macs(conv1.macs(suffix_t, dilation) + (double) suffix_t * conv2.in * conv2.out * conv2.k);
            sb.units[j] = {snake(res + ".snake1"), &conv1.w, conv1.bias.data(), dilation, snake(res + ".snake2"), &conv2.w,
                           conv2.bias.data(), conv1.bins()};
        }
        suffix.push_back(sb);
    }
    count_macs((double) suffix_t * out.in * out.out * out.k);
    const Snake out_snake = snake(prefix_ + "out_snake");

    // Choose a time chunk in prefix_blocks' output frames that keeps all threads' working buffers inside L3 while
    // keeping halo overlap small: at most 384 frames, and a multiple of 4 chunks of at least 64 frames, so that 1, 2 or 4
    // threads get the same number each. The chunks follow from the sentence alone, not from the threads, as the spectral
    // residual units round a chunk's blocks apart from the whole layer's: the audio is the same on any number of threads.
    // Each thread keeps its two chunk buffers (about 2.5 MB each at 384 frames) for the run.
    const int64_t halo0 = halo_in_[prefix_blocks];
#ifdef _WIN32
    // The Windows build takes chunks of at most 192 frames: on a Core i9-14900K with 32 threads, whose 8 P and 16 E
    // cores take the chunks at different rates and whose L2 is about 1 MB a thread, the 20 s sentence's codec ran in
    // 0.72 to 0.75 s with them, 0.71 to 0.74 with 128, 0.75 to 0.78 with 256, 0.78 to 0.83 with 384 and 0.78 to 0.80 with
    // 96 (MF, int8, 2026-12-17). The chunks still follow from the sentence alone.
    constexpr int64_t chunk_most = 192, chunk_least = 64, chunk_group = 4;
#else
    constexpr int64_t chunk_most = 384, chunk_least = 64, chunk_group = 4;
#endif
    int64_t n_chunks = std::max<int64_t>(1, (t + chunk_most - 1) / chunk_most);
    if (t >= chunk_least * chunk_group) {
        n_chunks = std::min((n_chunks + chunk_group - 1) / chunk_group * chunk_group, t / chunk_least / chunk_group * chunk_group);
    }
    const int64_t chunk_max_in = (t + n_chunks - 1) / n_chunks;
    int64_t max_chunk_elems = (chunk_max_in + 2 * halo0) * c;
    {
        int64_t max_len = chunk_max_in + 2 * halo0;
        for (size_t i = 0; i < suffix.size(); i++) {
            max_len *= suffix[i].rate;
            max_chunk_elems = std::max(max_chunk_elems, max_len * suffix[i].up->out);
        }
    }

    std::vector<float> samples((size_t) suffix_t);
    const float * base_x = x;
    // The chunks are taken in order, so each is passed on once those before it are done, by the thread that finishes
    // the last of them: a worker sends its first audio after the first chunks rather than the whole sentence, and the
    // decoding waits for nothing.
    const int64_t upsampled = suffix_t / t;
    std::mutex emitting;
    std::vector<char> done(emit ? (size_t) n_chunks : 0);
    int64_t emitted = 0;
    parallel_for(n_chunks, [&](int64_t ch) {
        if (cancelled && cancelled()) return;
        if (max_chunk_elems > t_chunk_cap) {
            for (auto & b : t_chunk_buf) b = allocate_pages<float>((size_t) max_chunk_elems);
            t_chunk_cap = max_chunk_elems;
        }
        float * ca = t_chunk_buf[0].get();
        float * cb = t_chunk_buf[1].get();
        const int64_t i0 = ch * t / n_chunks;
        const int64_t i1 = (ch + 1) * t / n_chunks;
        int64_t want_lo = i0, want_hi = i1, full_T = t;
        int64_t cur_lo = std::max<int64_t>(0, want_lo - halo0);
        int64_t cur_hi = std::min<int64_t>(full_T, want_hi + halo0);
        const float * cur_ptr = base_x + cur_lo * c;
        float * active_buf = nullptr;  // which of ca/cb cur_ptr points into (nullptr for base_x)
        int64_t cur_c = c;

        for (size_t i = 0; i < suffix.size(); i++) {
            const SuffixBlock & sb = suffix[i];
            const int64_t len = cur_hi - cur_lo;
            // For the first block, base_x is shared across threads, so stage f32 snake in cb and write up to ca.
            float * dst = active_buf == ca ? cb : ca;
            float * work = active_buf ? const_cast<float *>(cur_ptr) : cb;
            upsample(*sb.up, sb.up_snake, sb.rate, cur_ptr, len, work, dst);
            cur_lo *= sb.rate;
            cur_hi *= sb.rate;
            want_lo *= sb.rate;
            want_hi *= sb.rate;
            full_T *= sb.rate;
            cur_c = sb.up->out;

            float * other = dst == ca ? cb : ca;
            float * res_out = k_.residual_units(dst, cur_hi - cur_lo, sb.units, kResidualUnits, other);
            // Trim to the exact halo needed by the next block (or conv_out) to eliminate unnecessary halo work.
            const int64_t next_halo = halo_in_[prefix_blocks + i + 1];
            const int64_t next_lo = std::max<int64_t>(0, want_lo - next_halo);
            const int64_t next_hi = std::min<int64_t>(full_T, want_hi + next_halo);
            cur_ptr = res_out + (next_lo - cur_lo) * cur_c;
            active_buf = res_out;
            cur_lo = next_lo;
            cur_hi = next_hi;
        }

        float * out_buf = active_buf == ca ? cb : ca;
        k_.snake_conv1d(cur_ptr, cur_hi - cur_lo, out_snake, const_cast<float *>(cur_ptr), out.w, out.bias.data(), 1, out_buf);
        const int64_t out_n = want_hi - want_lo;
        float * dst_samples = samples.data() + want_lo;
        std::memcpy(dst_samples, out_buf + (want_lo - cur_lo), (size_t) out_n * sizeof(float));
        k_.tanh(dst_samples, out_n);
        if (!emit) return;
        std::lock_guard<std::mutex> lock(emitting);
        done[(size_t) ch] = 1;
        for (; emitted < n_chunks && done[(size_t) emitted]; emitted++) {
            const int64_t from = emitted * t / n_chunks * upsampled, to = (emitted + 1) * t / n_chunks * upsampled;
            emit(samples.data() + from, to - from);
        }
    });
    if (cancelled && cancelled()) return {};
    return samples;
}

}  // namespace irodori
