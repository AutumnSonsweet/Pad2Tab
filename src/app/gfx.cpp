#include "app/gfx.h"

#include <wincodec.h>

#include <algorithm>
#include <cmath>

namespace p2t {

namespace {
bool fontExists(IDWriteFactory* dw, const wchar_t* family) {
  Com<IDWriteFontCollection> sys;
  if (FAILED(dw->GetSystemFontCollection(sys.put(), FALSE))) return false;
  UINT32 index = 0;
  BOOL exists = FALSE;
  sys->FindFamilyName(family, &index, &exists);
  return exists != FALSE;
}
}  // namespace

bool Gfx::init() {
  if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.put()))) return false;
  if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(dwrite_.put()))))
    return false;
  if (!fontExists(dwrite_.get(), textFamily_.c_str())) textFamily_ = L"Segoe UI";
  if (fontExists(dwrite_.get(), L"Segoe Fluent Icons"))
    iconFamily_ = L"Segoe Fluent Icons";
  else if (fontExists(dwrite_.get(), L"Segoe MDL2 Assets"))
    iconFamily_ = L"Segoe MDL2 Assets";
  const float dashes[] = {3.0f, 3.0f};
  factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                                          D2D1_LINE_JOIN_MITER, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f),
                              dashes, 2, dash_.put());
  factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0,
                              round_.put());
  return true;
}

bool Gfx::begin(HWND hwnd, UINT dpi) {
  RECT rc;
  GetClientRect(hwnd, &rc);
  const D2D1_SIZE_U size = D2D1::SizeU(UINT32(std::max<LONG>(1, rc.right)), UINT32(std::max<LONG>(1, rc.bottom)));
  if (hwndRt_ && (hwnd != hwnd_)) discard();
  if (!hwndRt_) {
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = props.dpiY = float(dpi);
    if (FAILED(factory_->CreateHwndRenderTarget(
            props, D2D1::HwndRenderTargetProperties(hwnd, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY), hwndRt_.put())))
      return false;
    hwndRt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    hwnd_ = hwnd;
    dpi_ = dpi;
    brush_.reset();
  } else {
    if (hwndRt_->GetPixelSize().width != size.width || hwndRt_->GetPixelSize().height != size.height)
      hwndRt_->Resize(size);
    if (dpi != dpi_) {
      hwndRt_->SetDpi(float(dpi), float(dpi));
      dpi_ = dpi;
    }
  }
  if (rt_.get() != hwndRt_.get()) {
    rt_ = hwndRt_.as<ID2D1RenderTarget>();
    brush_.reset();
  }
  if (!brush_) rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), brush_.put());
  rt_->BeginDraw();
  rt_->SetTransform(D2D1::Matrix3x2F::Identity());
  return true;
}

bool Gfx::beginOn(ID2D1RenderTarget* target) {
  hwndRt_.reset();
  hwnd_ = nullptr;
  rt_.reset();
  target->AddRef();
  *rt_.put() = target;
  brush_.reset();
  rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), brush_.put());
  rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  rt_->BeginDraw();
  rt_->SetTransform(D2D1::Matrix3x2F::Identity());
  return true;
}

bool Gfx::end() {
  if (!rt_) return true;
  if (rt_->EndDraw() != D2DERR_RECREATE_TARGET) return true;
  discard();
  return false;
}

void Gfx::discard() {
  brush_.reset();
  rt_.reset();
  hwndRt_.reset();
}

ID2D1SolidColorBrush* Gfx::brush(Color c) {
  brush_->SetColor(c);
  return brush_.get();
}

void Gfx::fill(const RectF& r, Color c) { rt_->FillRectangle(r, brush(c)); }
void Gfx::fillRound(const RectF& r, float radius, Color c) {
  rt_->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush(c));
}
void Gfx::strokeRound(const RectF& r, float radius, Color c, float w) {
  rt_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush(c), w);
}
void Gfx::strokeRect(const RectF& r, Color c, float w) { rt_->DrawRectangle(r, brush(c), w); }
void Gfx::line(float x0, float y0, float x1, float y1, Color c, float w) {
  rt_->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), brush(c), w, round_.get());
}
void Gfx::fillCircle(float cx, float cy, float r, Color c) {
  rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush(c));
}
void Gfx::strokeCircle(float cx, float cy, float r, Color c, float w) {
  rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush(c), w);
}
void Gfx::dashedRound(const RectF& r, float radius, Color c, float w) {
  rt_->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush(c), w, dash_.get());
}

void Gfx::hatch(const RectF& r, Color c, float spacing, float w) {
  if (width(r) <= 0 || height(r) <= 0) return;
  pushClip(r);
  const float h = height(r);
  for (float x = r.left - h; x < r.right; x += spacing)
    rt_->DrawLine(D2D1::Point2F(x, r.bottom), D2D1::Point2F(x + h, r.top), brush(c), w);
  popClip();
}

IDWriteTextFormat* Gfx::format(const wchar_t* family, float size, Weight wt) {
  const auto key = std::make_tuple(std::wstring(family), int(std::lround(size * 100)), int(wt));
  auto it = formats_.find(key);
  if (it != formats_.end()) return it->second.get();
  Com<IDWriteTextFormat> f;
  dwrite_->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT(int(wt)), DWRITE_FONT_STYLE_NORMAL,
                            DWRITE_FONT_STRETCH_NORMAL, size, L"zh-cn", f.put());
  if (!f) return nullptr;
  IDWriteTextFormat* raw = f.get();
  formats_.emplace(key, std::move(f));
  return raw;
}

void Gfx::text(const std::wstring& s, const RectF& r, float size, Weight wt, Color c, HAlign h, VAlign v, bool wrap) {
  if (s.empty() || width(r) <= 0) return;
  IDWriteTextFormat* f = format(textFamily_.c_str(), size, wt);
  if (!f) return;
  Com<IDWriteTextLayout> layout;
  if (FAILED(dwrite_->CreateTextLayout(s.c_str(), UINT32(s.size()), f, std::max(1.0f, width(r)),
                                       std::max(1.0f, height(r)), layout.put())))
    return;
  layout->SetTextAlignment(h == HAlign::Left     ? DWRITE_TEXT_ALIGNMENT_LEADING
                           : h == HAlign::Center ? DWRITE_TEXT_ALIGNMENT_CENTER
                                                 : DWRITE_TEXT_ALIGNMENT_TRAILING);
  layout->SetParagraphAlignment(v == VAlign::Top      ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR
                                : v == VAlign::Center ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER
                                                      : DWRITE_PARAGRAPH_ALIGNMENT_FAR);
  layout->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
  Com<IDWriteInlineObject>& ellipsis = ellipses_[f];
  if (!ellipsis) dwrite_->CreateEllipsisTrimmingSign(f, ellipsis.put());
  DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
  layout->SetTrimming(&trim, ellipsis.get());
  rt_->DrawTextLayout(D2D1::Point2F(r.left, r.top), layout.get(), brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

float Gfx::measure(const std::wstring& s, float size, Weight wt, float maxWidth, float* outHeight) {
  IDWriteTextFormat* f = format(textFamily_.c_str(), size, wt);
  if (!f || s.empty()) {
    if (outHeight) *outHeight = size * 1.33f;
    return 0;
  }
  Com<IDWriteTextLayout> layout;
  if (FAILED(dwrite_->CreateTextLayout(s.c_str(), UINT32(s.size()), f, maxWidth, 10000.0f, layout.put()))) return 0;
  DWRITE_TEXT_METRICS m{};
  layout->GetMetrics(&m);
  if (outHeight) *outHeight = m.height;
  return m.widthIncludingTrailingWhitespace;
}

void Gfx::icon(wchar_t glyph, const RectF& r, float size, Color c) {
  if (iconFamily_.empty()) return;
  IDWriteTextFormat* f = format(iconFamily_.c_str(), size, Weight::Regular);
  if (!f) return;
  Com<IDWriteTextLayout> layout;
  const wchar_t s[2] = {glyph, 0};
  if (FAILED(dwrite_->CreateTextLayout(s, 1, f, std::max(1.0f, width(r)), std::max(1.0f, height(r)), layout.put())))
    return;
  layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
  layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
  rt_->DrawTextLayout(D2D1::Point2F(r.left, r.top), layout.get(), brush(c));
}

bool savePng(const wchar_t* path, IUnknown* bitmap) {
  Com<IWICBitmapSource> src;
  if (FAILED(bitmap->QueryInterface(__uuidof(IWICBitmapSource), reinterpret_cast<void**>(src.put())))) return false;
  Com<IWICImagingFactory> wic;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put()))))
    return false;
  Com<IWICStream> stream;
  wic->CreateStream(stream.put());
  if (!stream || FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE))) return false;
  Com<IWICBitmapEncoder> enc;
  wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.put());
  enc->Initialize(stream.get(), WICBitmapEncoderNoCache);
  Com<IWICBitmapFrameEncode> frame;
  enc->CreateNewFrame(frame.put(), nullptr);
  frame->Initialize(nullptr);
  UINT w = 0, h = 0;
  src->GetSize(&w, &h);
  frame->SetSize(w, h);
  WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
  frame->SetPixelFormat(&fmt);
  Com<IWICFormatConverter> conv;
  wic->CreateFormatConverter(conv.put());
  conv->Initialize(src.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                   WICBitmapPaletteTypeCustom);
  frame->WriteSource(conv.get(), nullptr);
  frame->Commit();
  return SUCCEEDED(enc->Commit());
}

}  // namespace p2t
