#pragma once

#include <cmath>
#include <rwcore.h>

namespace gui
{
// The GUI uses layout units. Only rendering and native input cross into
// framebuffer pixels; the 3D camera always uses framebuffer pixels.
#ifdef __APPLE__
SIZE SetGuiLayoutSize(HWND window, int width, int height);
float GetGuiScale();
#else
inline SIZE SetGuiLayoutSize(HWND, int width, int height) { return {width, height}; }
inline constexpr float GetGuiScale() { return 1.0f; }
#endif

inline int GuiToPixel(int position)
{
#ifdef __APPLE__
	return static_cast<int>(std::lround(position * GetGuiScale()));
#else
	return position;
#endif
}

inline int PixelToGui(int position)
{
#ifdef __APPLE__
	return static_cast<int>(std::floor((position + 0.5f) / GetGuiScale()));
#else
	return position;
#endif
}

inline float PixelDeltaToGui(float delta)
{
	return delta / GetGuiScale();
}

inline RECT GuiToPixelRect(const RECT& bounds)
{
	return {GuiToPixel(bounds.left), GuiToPixel(bounds.top),
		GuiToPixel(bounds.right), GuiToPixel(bounds.bottom)};
}

inline void ScaleGuiVertices(RwIm2DVertex* vertices, int count)
{
#ifdef __APPLE__
	const float scale = GetGuiScale();
	if (scale == 1.0f)
		return;

	// The D3D9 half-pixel offset is in framebuffer pixels.
	for (int index = 0; index < count; ++index)
	{
		auto* vertex = &vertices[index];
		RwIm2DVertexSetScreenX(vertex, (RwIm2DVertexGetScreenX(vertex) + 0.5f) * scale - 0.5f);
		RwIm2DVertexSetScreenY(vertex, (RwIm2DVertexGetScreenY(vertex) + 0.5f) * scale - 0.5f);
	}
#endif
}
}
