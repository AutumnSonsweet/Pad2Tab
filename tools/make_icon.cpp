// make_icon: renders the Pad2Tab logo (src/app/logo.cpp) at every icon size and writes a
// PNG-compressed .ico, plus an optional preview PNG of all sizes on light and dark backgrounds.
//   make_icon <out.ico> [preview.png]
#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>

#include "app/com.h"
#include "app/logo.h"

using namespace p2t;

namespace {

const UINT kSizes[] = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};

Com<ID2D1Factory> g_d2d;
Com<IWICImagingFactory> g_wic;

Com<IWICBitmap> render(UINT w, UINT h, const std::vector<std::pair<D2D1_RECT_F, float>>& logos, D2D1_COLOR_F clear,
                       const std::vector<std::pair<D2D1_RECT_F, D2D1_COLOR_F>>& panels = {}) {
  Com<IWICBitmap> bmp;
  g_wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, bmp.put());
  Com<ID2D1RenderTarget> rt;
  const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96,
      96);
  HRESULT hr = g_d2d->CreateWicBitmapRenderTarget(bmp.get(), props, rt.put());
  if (FAILED(hr) || !rt) {
    std::printf("CreateWicBitmapRenderTarget failed: 0x%08lX\n", (unsigned long)hr);
    std::exit(1);
  }
  rt->BeginDraw();
  rt->Clear(clear);
  for (const auto& [r, c] : panels) {
    Com<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(c, b.put());
    rt->FillRectangle(r, b.get());
  }
  for (const auto& [box, px] : logos) drawLogo(rt.get(), g_d2d.get(), box, px);
  rt->EndDraw();
  return bmp;
}

std::vector<uint8_t> encodePng(IWICBitmap* bmp) {
  Com<IStream> stream;
  CreateStreamOnHGlobal(nullptr, TRUE, stream.put());
  Com<IWICBitmapEncoder> enc;
  g_wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.put());
  enc->Initialize(stream.get(), WICBitmapEncoderNoCache);
  Com<IWICBitmapFrameEncode> frame;
  enc->CreateNewFrame(frame.put(), nullptr);
  frame->Initialize(nullptr);
  UINT w, h;
  bmp->GetSize(&w, &h);
  frame->SetSize(w, h);
  // Icons want straight alpha.
  WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
  frame->SetPixelFormat(&fmt);
  Com<IWICFormatConverter> conv;
  g_wic->CreateFormatConverter(conv.put());
  conv->Initialize(bmp, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
  frame->WriteSource(conv.get(), nullptr);
  frame->Commit();
  enc->Commit();
  STATSTG st{};
  stream->Stat(&st, STATFLAG_NONAME);
  std::vector<uint8_t> out(size_t(st.cbSize.QuadPart));
  LARGE_INTEGER zero{};
  stream->Seek(zero, STREAM_SEEK_SET, nullptr);
  ULONG got = 0;
  stream->Read(out.data(), ULONG(out.size()), &got);
  return out;
}

bool writeFile(const wchar_t* path, const std::vector<uint8_t>& data) {
  FILE* f = _wfopen(path, L"wb");
  if (!f) return false;
  fwrite(data.data(), 1, data.size(), f);
  fclose(f);
  return true;
}

void put16(std::vector<uint8_t>& v, uint16_t x) {
  v.push_back(uint8_t(x));
  v.push_back(uint8_t(x >> 8));
}
void put32(std::vector<uint8_t>& v, uint32_t x) {
  put16(v, uint16_t(x));
  put16(v, uint16_t(x >> 16));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) {
    std::printf("make_icon <out.ico> [preview.png]\n");
    return 1;
  }
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, g_d2d.put());
  CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(g_wic.put()));
  if (!g_d2d || !g_wic) {
    std::printf("Direct2D / WIC unavailable\n");
    return 1;
  }

  std::vector<std::vector<uint8_t>> pngs;
  for (UINT s : kSizes) {
    auto bmp = render(s, s, {{D2D1::RectF(0, 0, float(s), float(s)), float(s)}}, D2D1::ColorF(0, 0, 0, 0));
    pngs.push_back(encodePng(bmp.get()));
  }
  std::vector<uint8_t> ico;
  put16(ico, 0);
  put16(ico, 1);
  put16(ico, uint16_t(std::size(kSizes)));
  uint32_t offset = 6 + 16 * uint32_t(std::size(kSizes));
  for (size_t i = 0; i < std::size(kSizes); ++i) {
    const UINT s = kSizes[i];
    ico.push_back(uint8_t(s >= 256 ? 0 : s));
    ico.push_back(uint8_t(s >= 256 ? 0 : s));
    ico.push_back(0);
    ico.push_back(0);
    put16(ico, 1);
    put16(ico, 32);
    put32(ico, uint32_t(pngs[i].size()));
    put32(ico, offset);
    offset += uint32_t(pngs[i].size());
  }
  for (const auto& p : pngs) ico.insert(ico.end(), p.begin(), p.end());
  if (!writeFile(argv[1], ico)) {
    std::printf("cannot write %ls\n", argv[1]);
    return 1;
  }
  std::printf("wrote %ls (%zu bytes, %zu sizes)\n", argv[1], ico.size(), std::size(kSizes));

  if (argc >= 3) {
    // Preview: every size left to right, on a light and a dark band.
    float x = 16;
    std::vector<std::pair<D2D1_RECT_F, float>> logos;
    for (UINT s : kSizes) {
      logos.push_back({D2D1::RectF(x, 16, x + s, 16.0f + s), float(s)});
      logos.push_back({D2D1::RectF(x, 304, x + s, 304.0f + s), float(s)});
      x += s + 16;
    }
    const UINT w = UINT(x), h = 576;
    auto bmp = render(w, h, logos, D2D1::ColorF(0.953f, 0.953f, 0.953f, 1),
                      {{D2D1::RectF(0, 288, float(w), float(h)), D2D1::ColorF(0.125f, 0.125f, 0.125f, 1)}});
    writeFile(argv[2], encodePng(bmp.get()));
    std::printf("wrote preview %ls\n", argv[2]);
  }
  g_wic.reset();  // release before COM shuts down
  g_d2d.reset();
  CoUninitialize();
  return 0;
}
