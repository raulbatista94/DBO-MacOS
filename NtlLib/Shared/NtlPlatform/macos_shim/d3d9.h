// RenderWare builds with -Dd3d9 (its platform selector); DXVK's d3d9.h has a parameter called d3d9.
#pragma push_macro("d3d9")
#undef d3d9
#include_next <d3d9.h>
#pragma pop_macro("d3d9")
