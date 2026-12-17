#pragma once

#include <cstddef>
#include <cstdint>

namespace fb {

// FLOPs performed by one iteration of the matching kernel.
constexpr int kAvx2FlopsPerIter = 128;
constexpr int kSse2FlopsPerIter = 64;
constexpr int kFp64FlopsPerIter = 16;

double simdAvx2Fp32(uint64_t iters);
double simdSse2Fp32(uint64_t iters);

uint64_t memReadAvx2(const void* src, size_t bytes);
uint64_t memReadSse2(const void* src, size_t bytes);
void memWriteAvx2(void* dst, size_t bytes);
void memWriteSse2(void* dst, size_t bytes);
void memCopyAvx2(void* dst, const void* src, size_t bytes);
void memCopySse2(void* dst, const void* src, size_t bytes);

}  // namespace fb
