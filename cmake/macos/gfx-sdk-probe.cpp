// Refuse to treat the SDK's pre-Apple-Silicon architecture guesses as a usable ABI.
#include "GTypes.h"
#include "GAtomic.h"

static_assert(sizeof(void*) == sizeof(UPInt), "GFx pointer integer must match native pointer width");
static_assert(sizeof(SInt32) == 4 && sizeof(UInt32) == 4, "GFx 32-bit integers must be 32-bit");
#if defined(__arm64__) && !defined(GFC_CPU_ARM64)
#error "GFx 3.3 does not recognize Apple Silicon or provide its atomic implementation"
#endif
