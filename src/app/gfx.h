// Direct2D / DirectWrite drawing for the panel. All coordinates are DIPs; the render target's
// DPI maps them to device pixels.
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <map>
#include <string>
#include <tuple>

#include "app/com.h"

namespace p2t {

using Color = D2D1_COLOR_F;
using RectF = D2D1_RECT_F;

inline Color rgb(unsigned v, float a = 1.0f) {
  return D2D1::ColorF(((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f, a);
}
inline Color withAlpha(Color c, float a) {
  c.a = a;
  return c;
}
inline Color mix(Color a, Color b, float t) {
  return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}
inline RectF rectF(float l, float t, float r, float b) { return D2D1::RectF(l, t, r, b); }
inline RectF inflate(RectF r, float dx, float dy) { return D2D1::RectF(r.left - dx, r.top - dy, r.right + dx, r.bottom + dy); }
inline bool contains(const RectF& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
inline float width(const RectF& r) { return r.right - r.left; }
inline float height(const RectF& r) { return r.bottom - r.top; }

enum class Weight { Regular = 400, Medium = 500, Semibold = 600, Bold = 700 };
enum class HAlign { Left, Center, Right };
enum class VAlign { Top, Center, Bottom };

class Gfx {
 public:
  bool init();
  // Begin a frame for `hwnd` (creates or resizes the render target as needed).
  bool begin(HWND hwnd, UINT dpi);
  // Begin a frame on an external target (offscreen rendering); end() finishes it.
  bool beginOn(ID2D1RenderTarget* target);
  bool end();  // false if the device was lost: the frame was not shown, paint again
  void discard();  // device lost / window resized drastically

  ID2D1RenderTarget* rt() const { return rt_.get(); }
  ID2D1Factory* factory() const { return factory_.get(); }

  void clear(Color c) { rt_->Clear(c); }
  void fill(const RectF& r, Color c);
  void fillRound(const RectF& r, float radius, Color c);
  void strokeRound(const RectF& r, float radius, Color c, float w);
  void strokeRect(const RectF& r, Color c, float w);
  void line(float x0, float y0, float x1, float y1, Color c, float w);
  void fillCircle(float cx, float cy, float r, Color c);
  void strokeCircle(float cx, float cy, float r, Color c, float w);
  void hatch(const RectF& r, Color c, float spacing, float w);  // diagonal lines clipped to r
  void dashedRound(const RectF& r, float radius, Color c, float w);

  // Text. Returns nothing; use measure() for layout. `wrap` allows multiple lines.
  void text(const std::wstring& s, const RectF& r, float size, Weight wt, Color c, HAlign h = HAlign::Left,
            VAlign v = VAlign::Center, bool wrap = false);
  float measure(const std::wstring& s, float size, Weight wt, float maxWidth = 10000.0f, float* outHeight = nullptr);
  // Segoe Fluent Icons / Segoe MDL2 Assets glyph centred in r.
  void icon(wchar_t glyph, const RectF& r, float size, Color c);
  bool hasIconFont() const { return !iconFamily_.empty(); }

  void pushClip(const RectF& r) { rt_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED); }
  void popClip() { rt_->PopAxisAlignedClip(); }

 private:
  IDWriteTextFormat* format(const wchar_t* family, float size, Weight wt);
  ID2D1SolidColorBrush* brush(Color c);

  Com<ID2D1Factory> factory_;
  Com<IDWriteFactory> dwrite_;
  Com<ID2D1RenderTarget> rt_;
  Com<ID2D1HwndRenderTarget> hwndRt_;
  Com<ID2D1SolidColorBrush> brush_;
  Com<ID2D1StrokeStyle> dash_, round_;
  std::map<IDWriteTextFormat*, Com<IDWriteInlineObject>> ellipses_;  // "…" in each format's size
  std::map<std::tuple<std::wstring, int, int>, Com<IDWriteTextFormat>> formats_;
  std::wstring textFamily_ = L"Segoe UI Variable Text";
  std::wstring iconFamily_;
  HWND hwnd_ = nullptr;
  UINT dpi_ = 96;
};

// Writes a WIC bitmap as PNG.
bool savePng(const wchar_t* path, IUnknown* wicBitmap);

}  // namespace p2t
