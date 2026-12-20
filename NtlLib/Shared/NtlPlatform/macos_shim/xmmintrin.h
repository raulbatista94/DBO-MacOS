// Apple Silicon has no x86 SIMD: sse2neon (https://github.com/DLTcollab/sse2neon, brew install sse2neon) maps the
// SSE intrinsics onto ARM NEON. Intel Macs use the compiler's own header.
#pragma once
#if defined(__aarch64__) || defined(__arm64__)
#	include <sse2neon.h>
#else
#	include_next <xmmintrin.h>
#endif
