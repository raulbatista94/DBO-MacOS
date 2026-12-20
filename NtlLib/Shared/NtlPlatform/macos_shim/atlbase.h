// macOS stand-in for <atlbase.h>: the surface comes from win32_client.h (which includes NtlPlatform.h);
// the ATL string macros (USES_CONVERSION, A2W, W2A) are the server's.
#pragma once
#include "win32_client.h"
#include "../linux_shim/atlbase.h"
