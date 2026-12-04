// The Pad2Tab logo, drawn with Direct2D. Used for the in-app header and by tools/make_icon to
// produce the .ico, so both always match.
#pragma once
#include <d2d1.h>

namespace p2t {

// Draws the logo into `box` (a square, in render-target units). `pixels` is the rendered size in
// device pixels and selects the level of detail (tiny icons drop fine strokes).
void drawLogo(ID2D1RenderTarget* rt, ID2D1Factory* factory, const D2D1_RECT_F& box, float pixels);

}  // namespace p2t
