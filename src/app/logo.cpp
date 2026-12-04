#include "app/logo.h"

#include <algorithm>
#include <cmath>

#include "app/com.h"

namespace p2t {

namespace {
D2D1_COLOR_F rgb(unsigned v, float a = 1.0f) {
  return D2D1::ColorF(((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f, a);
}

struct Box {
  float l, t, r, b;
};
}  // namespace

// Composition (unit square): a screen with a pink hit circle above a touchpad whose finger point
// sits at the same relative position, joined by a faint pink beam: the touchpad maps absolutely
// onto the screen. The hit circle and approach circle are osu! gameplay elements; the osu! logo
// itself is not used (the osu! brand guidelines do not allow modifying it). Small sizes drop the
// fine parts; the smallest snap their edges to whole pixels so they stay crisp.
void drawLogo(ID2D1RenderTarget* rt, ID2D1Factory* factory, const D2D1_RECT_F& box, float pixels) {
  const float s = std::min(box.right - box.left, box.bottom - box.top);
  const float ox = box.left, oy = box.top;
  const bool tiny = pixels < 24.5f;
  const bool small = pixels < 40.5f;
  auto P = [&](float x, float y) { return D2D1::Point2F(ox + x * s, oy + y * s); };
  auto RR = [&](const Box& r, float rad) {
    return D2D1::RoundedRect(D2D1::RectF(ox + r.l * s, oy + r.t * s, ox + r.r * s, oy + r.b * s), rad * s, rad * s);
  };
  auto circle = [&](float x, float y, float r) { return D2D1::Ellipse(P(x, y), r * s, r * s); };
  auto snap = [&](float v) { return tiny ? std::round(v * pixels) / pixels : v; };
  auto inset = [](const Box& r, float d) { return Box{r.l + d, r.t + d, r.r - d, r.b - d}; };
  auto gradient = [&](D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_COLOR_F c0, D2D1_COLOR_F c1) {
    Com<ID2D1GradientStopCollection> stops;
    D2D1_GRADIENT_STOP gs[2] = {{0.0f, c0}, {1.0f, c1}};
    rt->CreateGradientStopCollection(gs, 2, stops.put());
    Com<ID2D1LinearGradientBrush> brush;
    rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a, b), stops.get(), brush.put());
    return brush;
  };

  // Tile: graphite with a violet tint, lighter at the top.
  const Box tile = tiny ? Box{0, 0, 1, 1} : Box{0.03f, 0.03f, 0.97f, 0.97f};
  const float tileRad = tiny ? 0.20f : 0.225f;
  rt->FillRoundedRectangle(RR(tile, tileRad), gradient(P(0, 0), P(0, 1), rgb(0x3D3654), rgb(0x1C1928)).get());
  Com<ID2D1SolidColorBrush> b;
  rt->CreateSolidColorBrush(rgb(0xFFFFFF), b.put());
  if (!tiny) {
    const float e = 0.5f / s;  // half a pixel: a hairline rim inside the edge
    b->SetColor(rgb(0xFFFFFF, 0.10f));
    rt->DrawRoundedRectangle(RR(inset(tile, e), tileRad - e), b.get(), 1.0f);
  }

  // Layout: screen above, touchpad below; stroke widths in unit lengths.
  Box scr, pad;
  float sw;
  if (tiny) {
    scr = {snap(0.08f), snap(0.09f), snap(0.92f), snap(0.60f)};
    pad = {snap(0.25f), snap(0.70f), snap(0.75f), snap(0.91f)};
    sw = (pixels < 20.5f ? 1.0f : 2.0f) / pixels;
  } else if (small) {
    scr = {0.14f, 0.15f, 0.86f, 0.575f};
    pad = {0.285f, 0.665f, 0.715f, 0.865f};
    sw = 0.055f;
  } else {
    scr = {0.16f, 0.16f, 0.84f, 0.555f};
    pad = {0.31f, 0.665f, 0.69f, 0.85f};
    sw = 0.036f;
  }
  const float rx = 0.63f, ry = 0.47f;  // the target's relative position on screen and pad

  // The beam projecting the pad onto the screen.
  if (!tiny) {
    Com<ID2D1PathGeometry> beam;
    factory->CreatePathGeometry(beam.put());
    Com<ID2D1GeometrySink> sink;
    beam->Open(sink.put());
    sink->BeginFigure(P(pad.l, pad.t), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(P(pad.r, pad.t));
    sink->AddLine(P(scr.r, scr.b));
    sink->AddLine(P(scr.l, scr.b));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    rt->FillGeometry(beam.get(),
                     gradient(P(0, pad.t), P(0, scr.b), rgb(0xFF6FB1, 0.05f), rgb(0xFF6FB1, 0.30f)).get());
  }

  // Screen: a dark panel in a white bezel.
  const float scrRad = tiny ? 0.07f : 0.05f;
  rt->FillRoundedRectangle(RR(scr, scrRad),
                           gradient(P(0, scr.t), P(0, scr.b), rgb(0x1D1929), rgb(0x110E19)).get());
  b->SetColor(rgb(0xFFFFFF));
  rt->DrawRoundedRectangle(RR(inset(scr, sw / 2), scrRad - sw / 2), b.get(), sw * s);

  // Hit circle on the screen (centred when tiny), with its approach circle at large sizes.
  const float hx = tiny ? 0.5f : scr.l + (scr.r - scr.l) * rx;
  const float hy = tiny ? (scr.t + scr.b) / 2 : scr.t + (scr.b - scr.t) * ry;
  const float hr = tiny ? 0.15f : small ? 0.105f : 0.09f;
  const float ringW = tiny ? std::max(sw * 0.75f, 1.0f / pixels) : small ? 0.032f : 0.024f;
  if (!small) {
    const float aw = 0.018f, ar = hr * 1.5f;
    b->SetColor(rgb(0xFF9CCD));
    rt->DrawEllipse(circle(hx, hy, ar - aw / 2), b.get(), aw * s);
  }
  {
    Com<ID2D1GradientStopCollection> stops;
    D2D1_GRADIENT_STOP gs[2] = {{0.0f, rgb(0xFF8DC2)}, {1.0f, rgb(0xE8448E)}};
    rt->CreateGradientStopCollection(gs, 2, stops.put());
    Com<ID2D1RadialGradientBrush> pink;
    rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(P(hx - hr * 0.35f, hy - hr * 0.4f),
                                                                      D2D1::Point2F(0, 0), hr * 1.6f * s,
                                                                      hr * 1.6f * s),
                                  stops.get(), pink.put());
    rt->FillEllipse(circle(hx, hy, hr), pink.get());
  }
  b->SetColor(rgb(0xFFFFFF));
  rt->DrawEllipse(circle(hx, hy, hr - ringW / 2), b.get(), ringW * s);

  // Touchpad, with the finger point and its touch halo.
  const float padRad = tiny ? 0.06f : 0.04f;
  if (tiny) {  // a solid pad reads better than a two-pixel outline
    rt->FillRoundedRectangle(RR(pad, padRad), b.get());
  } else {
    const float psw = sw * 0.9f;
    rt->DrawRoundedRectangle(RR(inset(pad, psw / 2), padRad), b.get(), psw * s);
  }
  if (!tiny || pixels > 19.5f) {
    const float dx = tiny ? 0.5f : pad.l + (pad.r - pad.l) * rx;
    const float dy = tiny ? (pad.t + pad.b) / 2 : pad.t + (pad.b - pad.t) * ry;
    const float dr = tiny ? 1.4f / pixels : small ? 0.038f : 0.03f;
    if (!small) {
      b->SetColor(rgb(0xFF6FB1, 0.30f));
      rt->FillEllipse(circle(dx, dy, dr * 1.9f), b.get());
    }
    b->SetColor(rgb(tiny ? 0xE8448E : 0xFF7DB8));
    rt->FillEllipse(circle(dx, dy, dr), b.get());
  }
}

}  // namespace p2t
