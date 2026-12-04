#include "platform/shell_settings.h"

#include <objbase.h>
#include <servprov.h>

namespace p2t {

namespace {
// {c2f03a33-21f5-47fa-b4bb-156362a2f239}
constexpr GUID kClsidImmersiveShell = {0xc2f03a33, 0x21f5, 0x47fa, {0xb4, 0xbb, 0x15, 0x63, 0x62, 0xa2, 0xf2, 0x39}};
// {53660488-8855-460b-a9ab-5cfc6b5012ca}
constexpr GUID kSidImmersiveSettingsCache = {0x53660488, 0x8855, 0x460b, {0xa9, 0xab, 0x5c, 0xfc, 0x6b, 0x50, 0x12, 0xca}};
// {4214f6fa-eb36-4e2f-9ca2-23fdc1832df7}
constexpr GUID kIidImmersiveSettingsCache = {0x4214f6fa, 0xeb36, 0x4e2f, {0x9c, 0xa2, 0x23, 0xfd, 0xc1, 0x83, 0x2d, 0xf7}};
}  // namespace

struct ShellSettingsCache::Iface : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE OnSettingChanged(int id) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetBOOL(int id, BOOL* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDWORD(int id, DWORD* value) = 0;
  virtual HRESULT STDMETHODCALLTYPE RegisterForSettingChange(IUnknown* sink, DWORD* cookie) = 0;
  virtual HRESULT STDMETHODCALLTYPE UnregisterForSettingChange(DWORD cookie) = 0;
};

HRESULT ShellSettingsCache::open() {
  if (cache_) return S_OK;
  IServiceProvider* sp = nullptr;
  HRESULT hr = CoCreateInstance(kClsidImmersiveShell, nullptr, CLSCTX_LOCAL_SERVER, IID_IServiceProvider,
                                reinterpret_cast<void**>(&sp));
  if (FAILED(hr)) return hr;
  void* p = nullptr;
  hr = sp->QueryService(kSidImmersiveSettingsCache, kIidImmersiveSettingsCache, &p);
  sp->Release();
  if (SUCCEEDED(hr)) cache_ = static_cast<Iface*>(p);
  return hr;
}

void ShellSettingsCache::close() {
  if (cache_) cache_->Release();
  cache_ = nullptr;
}

HRESULT ShellSettingsCache::get(int id, DWORD& value) {
  value = 0;
  return cache_ ? cache_->GetDWORD(id, &value) : E_POINTER;
}

HRESULT ShellSettingsCache::changed(int id) {
  return cache_ ? cache_->OnSettingChanged(id) : E_POINTER;
}

}  // namespace p2t
