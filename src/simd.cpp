#include "simd.hpp"

#include <immintrin.h>

#include <cstdint>

namespace fb {
namespace {

float hsumSse(__m128 v) {
    __m128 shuf = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1));
    __m128 sums = _mm_add_ps(v, shuf);
    shuf = _mm_movehl_ps(shuf, sums);
    sums = _mm_add_ss(sums, shuf);
    return _mm_cvtss_f32(sums);
}

#if defined(__GNUC__) || defined(__clang__)
#define FB_AVX2 __attribute__((target("avx2,fma"), noinline))
#else
#define FB_AVX2
#endif

FB_AVX2 double simdAvx2Body(uint64_t iters) {
    __m256 b = _mm256_set1_ps(1.000000119f);
    __m256 c = _mm256_set1_ps(0.999999881f);
    __m256 a0 = _mm256_set1_ps(0.20f);
    __m256 a1 = _mm256_set1_ps(0.31f);
    __m256 a2 = _mm256_set1_ps(0.42f);
    __m256 a3 = _mm256_set1_ps(0.53f);
    __m256 a4 = _mm256_set1_ps(0.64f);
    __m256 a5 = _mm256_set1_ps(0.75f);
    __m256 a6 = _mm256_set1_ps(0.86f);
    __m256 a7 = _mm256_set1_ps(0.97f);
    for (uint64_t i = 0; i < iters; ++i) {
        a0 = _mm256_fmadd_ps(a0, b, c);
        a1 = _mm256_fmadd_ps(a1, b, c);
        a2 = _mm256_fmadd_ps(a2, b, c);
        a3 = _mm256_fmadd_ps(a3, b, c);
        a4 = _mm256_fmadd_ps(a4, c, b);
        a5 = _mm256_fmadd_ps(a5, c, b);
        a6 = _mm256_fmadd_ps(a6, c, b);
        a7 = _mm256_fmadd_ps(a7, c, b);
    }
    __m256 s = _mm256_add_ps(_mm256_add_ps(a0, a1), _mm256_add_ps(a2, a3));
    s = _mm256_add_ps(s, _mm256_add_ps(_mm256_add_ps(a4, a5), _mm256_add_ps(a6, a7)));
    __m128 lo = _mm256_castps256_ps128(s);
    __m128 hi = _mm256_extractf128_ps(s, 1);
    const float out = hsumSse(_mm_add_ps(lo, hi));
    _mm256_zeroupper();
    return out;
}

FB_AVX2 uint64_t memReadAvx2Body(const void* src, size_t bytes) {
    const auto* p = static_cast<const __m256i*>(src);
    const size_t n = bytes / 32;
    __m256i acc = _mm256_setzero_si256();
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 1));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 2));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 3));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 4));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 5));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 6));
        acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i + 7));
    }
    for (; i < n; ++i) acc = _mm256_xor_si256(acc, _mm256_load_si256(p + i));
    alignas(32) uint64_t tmp[4];
    _mm256_store_si256(reinterpret_cast<__m256i*>(tmp), acc);
    _mm256_zeroupper();
    return tmp[0] ^ tmp[1] ^ tmp[2] ^ tmp[3];
}

FB_AVX2 void memWriteAvx2Body(void* dst, size_t bytes) {
    auto* p = static_cast<__m256i*>(dst);
    const size_t n = bytes / 32;
    const __m256i v = _mm256_set_epi64x(
        static_cast<long long>(0x243F6A8885A308D3ull),
        static_cast<long long>(0x13198A2E03707344ull),
        static_cast<long long>(0xA4093822299F31D0ull),
        static_cast<long long>(0x082EFA98EC4E6C89ull));
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        _mm256_stream_si256(p + i, v);
        _mm256_stream_si256(p + i + 1, v);
        _mm256_stream_si256(p + i + 2, v);
        _mm256_stream_si256(p + i + 3, v);
        _mm256_stream_si256(p + i + 4, v);
        _mm256_stream_si256(p + i + 5, v);
        _mm256_stream_si256(p + i + 6, v);
        _mm256_stream_si256(p + i + 7, v);
    }
    for (; i < n; ++i) _mm256_stream_si256(p + i, v);
    _mm_sfence();
    _mm256_zeroupper();
}

FB_AVX2 void memCopyAvx2Body(void* dst, const void* src, size_t bytes) {
    auto* d = static_cast<__m256i*>(dst);
    const auto* s = static_cast<const __m256i*>(src);
    const size_t n = bytes / 32;
    size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        _mm256_stream_si256(d + i, _mm256_load_si256(s + i));
        _mm256_stream_si256(d + i + 1, _mm256_load_si256(s + i + 1));
        _mm256_stream_si256(d + i + 2, _mm256_load_si256(s + i + 2));
        _mm256_stream_si256(d + i + 3, _mm256_load_si256(s + i + 3));
    }
    for (; i < n; ++i) _mm256_stream_si256(d + i, _mm256_load_si256(s + i));
    _mm_sfence();
    _mm256_zeroupper();
}

uint64_t memReadSse2Body(const void* src, size_t bytes) {
    const auto* p = static_cast<const __m128i*>(src);
    const size_t n = bytes / 16;
    __m128i acc = _mm_setzero_si128();
    size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        acc = _mm_xor_si128(acc, _mm_load_si128(p + i));
        acc = _mm_xor_si128(acc, _mm_load_si128(p + i + 1));
        acc = _mm_xor_si128(acc, _mm_load_si128(p + i + 2));
        acc = _mm_xor_si128(acc, _mm_load_si128(p + i + 3));
    }
    for (; i < n; ++i) acc = _mm_xor_si128(acc, _mm_load_si128(p + i));
    alignas(16) uint64_t tmp[2];
    _mm_store_si128(reinterpret_cast<__m128i*>(tmp), acc);
    return tmp[0] ^ tmp[1];
}

void memWriteSse2Body(void* dst, size_t bytes) {
    auto* p = static_cast<__m128i*>(dst);
    const size_t n = bytes / 16;
    const __m128i v = _mm_set_epi64x(static_cast<long long>(0x243F6A8885A308D3ull),
                                     static_cast<long long>(0x13198A2E03707344ull));
    for (size_t i = 0; i < n; ++i) _mm_stream_si128(p + i, v);
    _mm_sfence();
}

void memCopySse2Body(void* dst, const void* src, size_t bytes) {
    auto* d = static_cast<__m128i*>(dst);
    const auto* s = static_cast<const __m128i*>(src);
    const size_t n = bytes / 16;
    for (size_t i = 0; i < n; ++i) _mm_stream_si128(d + i, _mm_load_si128(s + i));
    _mm_sfence();
}

double simdSse2Body(uint64_t iters) {
    __m128 b = _mm_set1_ps(1.000000119f);
    __m128 c = _mm_set1_ps(0.999999881f);
    __m128 a0 = _mm_set1_ps(0.20f);
    __m128 a1 = _mm_set1_ps(0.31f);
    __m128 a2 = _mm_set1_ps(0.42f);
    __m128 a3 = _mm_set1_ps(0.53f);
    __m128 a4 = _mm_set1_ps(0.64f);
    __m128 a5 = _mm_set1_ps(0.75f);
    __m128 a6 = _mm_set1_ps(0.86f);
    __m128 a7 = _mm_set1_ps(0.97f);
    for (uint64_t i = 0; i < iters; ++i) {
        a0 = _mm_add_ps(_mm_mul_ps(a0, b), c);
        a1 = _mm_add_ps(_mm_mul_ps(a1, b), c);
        a2 = _mm_add_ps(_mm_mul_ps(a2, b), c);
        a3 = _mm_add_ps(_mm_mul_ps(a3, b), c);
        a4 = _mm_add_ps(_mm_mul_ps(a4, c), b);
        a5 = _mm_add_ps(_mm_mul_ps(a5, c), b);
        a6 = _mm_add_ps(_mm_mul_ps(a6, c), b);
        a7 = _mm_add_ps(_mm_mul_ps(a7, c), b);
    }
    __m128 s = _mm_add_ps(_mm_add_ps(a0, a1), _mm_add_ps(a2, a3));
    s = _mm_add_ps(s, _mm_add_ps(_mm_add_ps(a4, a5), _mm_add_ps(a6, a7)));
    return hsumSse(s);
}

}  // namespace

double simdAvx2Fp32(uint64_t iters) { return simdAvx2Body(iters); }
double simdSse2Fp32(uint64_t iters) { return simdSse2Body(iters); }
uint64_t memReadAvx2(const void* src, size_t bytes) { return memReadAvx2Body(src, bytes); }
uint64_t memReadSse2(const void* src, size_t bytes) { return memReadSse2Body(src, bytes); }
void memWriteAvx2(void* dst, size_t bytes) { memWriteAvx2Body(dst, bytes); }
void memWriteSse2(void* dst, size_t bytes) { memWriteSse2Body(dst, bytes); }
void memCopyAvx2(void* dst, const void* src, size_t bytes) { memCopyAvx2Body(dst, src, bytes); }
void memCopySse2(void* dst, const void* src, size_t bytes) { memCopySse2Body(dst, src, bytes); }

}  // namespace fb
