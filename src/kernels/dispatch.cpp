// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
#include <cstdlib>
#include <stdexcept>
#include <thread>

#include "cpu.h"
#include "kernels.h"

namespace irodori {

#if defined(__x86_64__) || defined(_M_X64)
const Kernels & avx512_kernels();
Kernels avx2_kernels(bool vnni);
#endif

const char * precision_name(Precision p) {
    switch (p) {
        case Precision::F32: return "f32";
        case Precision::BF16: return "bf16";
        case Precision::Int8: return "int8";
    }
    return "?";
}

Precision parse_precision(const std::string & name) {
    if (name == "f32") return Precision::F32;
    if (name == "bf16") return Precision::BF16;
    if (name == "int8") return Precision::Int8;
    throw std::runtime_error("the precisions are f32, bf16 and int8, not " + name);
}

Format format_for(Precision p, DType type, const std::string & name) {
    if (type != DType::F32 && type != DType::F16 && type != DType::Q8_0) throw std::runtime_error(name + " is neither F32, F16 nor Q8_0");
    switch (p) {
        // A Q8_0 weight's values d q, rounded to half precision: 11 bits of the 18 their product may take.
        case Precision::F32: return type == DType::F32 ? Format::F32 : Format::F16;
        case Precision::BF16: return Format::BF16;
        case Precision::Int8: return Format::Int8;
    }
    return Format::F32;
}

Kernels select_kernels(Precision p, const char ** why) {
    const char * forced = std::getenv("IRODORI_KERNELS");
    Kernels k = plain_kernels();
    if (forced && std::string(forced) == "plain") {
        if (why) *why = "IRODORI_KERNELS=plain";
        k.precision = p;
        return k;
    }
#if defined(__x86_64__) || defined(_M_X64)
    const Cpu cpu = cpu_features();
    const bool avx2_only = forced && std::string(forced) == "avx2";
    if (cpu.avx512 && !avx2_only && (p != Precision::BF16 || cpu.bf16) && (p != Precision::Int8 || cpu.vnni)) {
        if (why) *why = p == Precision::F32 ? "the CPU has AVX-512F, BW and VL"
                        : p == Precision::BF16 ? "the CPU has AVX-512F, BW, VL and BF16"
                                               : "the CPU has AVX-512F, BW, VL and VNNI";
        k = avx512_kernels();
    } else if (cpu.avx2) {
#ifdef IRODORI_AVX_VNNI
        const bool vnni = p == Precision::Int8 && cpu.avx_vnni && !avx2_only;
#else
        const bool vnni = false;
#endif
        if (why) *why = avx2_only ? "IRODORI_KERNELS=avx2, no AVX-VNNI"
                        : p == Precision::BF16 ? "no usable AVX512_BF16, rounding to BF16 then using FP32 FMA"
                        : p == Precision::Int8 ? (vnni ? "AVX2 with 256-bit AVX-VNNI" : "AVX-VNNI unavailable, using slower AVX2 integer products")
                        : "no usable AVX-512F/BW/VL, using AVX2, FMA and F16C";
        k = avx2_kernels(vnni);
    } else if (why) {
        *why = "no usable AVX-512 or AVX2/FMA/F16C, so the plain kernels run, far slower";
    }
#else
    if (why) *why = "no kernels for this ISA yet, so the plain kernels run, far slower";
#endif
    k.precision = p;
    return k;
}

Kernels kernels_from_env(const char ** why) {
    const char * precision = std::getenv("IRODORI_PRECISION");
    return select_kernels(precision ? parse_precision(precision) : Precision::F32, why);
}

namespace {

int g_threads = 0;

}  // namespace

void set_threads(int n) { g_threads = n; }

int threads() {
    if (g_threads > 0) return g_threads;
    const unsigned n = std::thread::hardware_concurrency();
    return n > 0 ? (int) n : 1;
}

}  // namespace irodori
