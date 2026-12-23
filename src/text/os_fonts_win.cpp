// Installed fonts on Windows, through DirectWrite. It only names faces; FreeType and HarfBuzz read their
// files.
#include "base/base.h"
extern "C" {
#include "text/text.h"
}

#include <windows.h>

#include <dwrite_2.h>

#pragma comment(lib, "dwrite")
#pragma comment(lib, "user32")

namespace {

// Releases a COM object at the end of its scope.
template <typename T> struct com {
  T *ptr = nullptr;
  com() = default;
  com(const com &) = delete;
  com &operator=(const com &) = delete;
  ~com() {
    if (ptr) ptr->Release();
  }
  T *operator->() const { return ptr; }
  explicit operator bool() const { return ptr != nullptr; }
};

struct fonts {
  spfx_allocator allocator;
  IDWriteFactory2 *factory;
  IDWriteFontCollection *installed;
  IDWriteFontFallback *fallback;
};

// The text of one request, in the form the fallback lookup reads it. It lives on the stack, so counting
// references does nothing.
struct request_text final : IDWriteTextAnalysisSource {
  const wchar_t *text;
  UINT32 length;
  const wchar_t *language;

  request_text(const wchar_t *t, UINT32 n, const wchar_t *l) : text(t), length(n), language(l) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
    if (id == __uuidof(IUnknown) || id == __uuidof(IDWriteTextAnalysisSource)) {
      *out = this;
      return S_OK;
    }
    *out = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 at, const WCHAR **out, UINT32 *count) noexcept override {
    *out = at < length ? text + at : nullptr;
    *count = at < length ? length - at : 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 at, const WCHAR **out,
                                                  UINT32 *count) noexcept override {
    bool inside = at > 0 && at <= length;
    *out = inside ? text : nullptr;
    *count = inside ? at : 0;
    return S_OK;
  }
  DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() noexcept override {
    return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
  }
  HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 at, UINT32 *count, const WCHAR **out) noexcept override {
    *count = at < length ? length - at : 0;
    *out = language;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 at, UINT32 *count,
                                                  IDWriteNumberSubstitution **out) noexcept override {
    *count = at < length ? length - at : 0;
    *out = nullptr;
    return S_OK;
  }
};

// The file and number of a face. Only fonts that are plain files can be opened by path.
bool describe(IDWriteFont *font, txt_face_ref *out) {
  com<IDWriteFontFace> face;
  if (FAILED(font->CreateFontFace(&face.ptr))) return false;
  // One file is enough: only old Type 1 fonts have more.
  com<IDWriteFontFile> file;
  UINT32 count = 1;
  if (FAILED(face->GetFiles(&count, &file.ptr)) || !file) return false;
  const void *key;
  UINT32 key_size;
  com<IDWriteFontFileLoader> loader;
  com<IDWriteLocalFontFileLoader> local;
  if (FAILED(file->GetReferenceKey(&key, &key_size)) || FAILED(file->GetLoader(&loader.ptr))) return false;
  if (FAILED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                    reinterpret_cast<void **>(&local.ptr))))
    return false;
  wchar_t path[1024];
  if (FAILED(local->GetFilePathFromKey(key, key_size, path, 1024))) return false;
  if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, out->path, sizeof(out->path), nullptr,
                           nullptr))
    return false;
  out->index = static_cast<int32_t>(face->GetIndex());
  return true;
}

DWRITE_FONT_WEIGHT dwrite_weight(uint16_t weight) {
  return static_cast<DWRITE_FONT_WEIGHT>(weight < 1 ? 400 : weight > 999 ? 999 : weight);
}

bool find_in_family(IDWriteFontFamily *family, uint16_t weight, IDWriteFont **out) {
  return SUCCEEDED(family->GetFirstMatchingFont(dwrite_weight(weight), DWRITE_FONT_STRETCH_NORMAL,
                                                DWRITE_FONT_STYLE_NORMAL, out));
}

bool find_by_name(const fonts *f, const wchar_t *name, uint16_t weight, txt_face_ref *out) {
  UINT32 index = 0;
  BOOL exists = FALSE;
  if (FAILED(f->installed->FindFamilyName(name, &index, &exists)) || !exists) return false;
  com<IDWriteFontFamily> family;
  com<IDWriteFont> font;
  return SUCCEEDED(f->installed->GetFontFamily(index, &family.ptr)) &&
         find_in_family(family.ptr, weight, &font.ptr) && describe(font.ptr, out);
}

// The family the system draws its own messages in: Segoe UI, or another for some languages.
void ui_family(wchar_t (&name)[LF_FACESIZE]) {
  NONCLIENTMETRICSW metrics = {};
  metrics.cbSize = sizeof(metrics);
  bool known = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0) &&
               metrics.lfMessageFont.lfFaceName[0];
  lstrcpynW(name, known ? metrics.lfMessageFont.lfFaceName : L"Segoe UI", LF_FACESIZE);
}

bool win_ui_face(void *user, bool monospace, uint16_t weight, txt_face_ref *out) {
  const fonts *f = static_cast<const fonts *>(user);
  if (monospace)
    return find_by_name(f, L"Cascadia Mono", weight, out) || find_by_name(f, L"Consolas", weight, out) ||
           find_by_name(f, L"Courier New", weight, out);
  wchar_t name[LF_FACESIZE];
  ui_family(name);
  return find_by_name(f, name, weight, out) || find_by_name(f, L"Segoe UI", weight, out);
}

// The nth different face of the installed families that have the character, not counting the system's own
// choice, which can't be used.
bool from_installed(const fonts *f, const txt_face_request *request, int n, const txt_face_ref *choice,
                    txt_face_ref *out) {
  UINT32 families = f->installed->GetFontFamilyCount();
  txt_face_picker picker = {};
  picker.skip = n;
  if (choice) txt_face_pass(&picker, choice);
  for (UINT32 i = 0; i < families; i++) {
    com<IDWriteFontFamily> family;
    com<IDWriteFont> font;
    BOOL has = FALSE;
    if (FAILED(f->installed->GetFontFamily(i, &family.ptr)) ||
        !find_in_family(family.ptr, request->weight, &font.ptr) ||
        FAILED(font->HasCharacter(request->code_points[0], &has)) || !has)
      continue;
    if (describe(font.ptr, out) && txt_face_pick(&picker, out)) return true;
  }
  return false;
}

bool win_fallback_face(void *user, const txt_face_request *request, txt_face_ref *out) {
  const fonts *f = static_cast<const fonts *>(user);
  if (request->count <= 0) return false;

  wchar_t text[128];
  UINT32 length = 0;
  for (int i = 0; i < request->count && length + 2 <= 128; i++) {
    uint32_t c = request->code_points[i];
    if (c >= 0x10000) {
      text[length++] = static_cast<wchar_t>(0xd800 + ((c - 0x10000) >> 10));
      text[length++] = static_cast<wchar_t>(0xdc00 + ((c - 0x10000) & 0x3ff));
    } else {
      text[length++] = static_cast<wchar_t>(c);
    }
  }
  wchar_t language[64];
  if (!MultiByteToWideChar(CP_UTF8, 0, request->language, -1, language, 64)) lstrcpynW(language, L"en", 64);
  wchar_t family[LF_FACESIZE];
  ui_family(family);
  request_text source(text, length, language);
  com<IDWriteFont> font;
  UINT32 mapped = 0;
  FLOAT scale = 1;
  HRESULT result =
      f->fallback->MapCharacters(&source, 0, length, f->installed, request->monospace ? L"Consolas" : family,
                                 dwrite_weight(request->weight), DWRITE_FONT_STYLE_NORMAL,
                                 DWRITE_FONT_STRETCH_NORMAL, &mapped, &font.ptr, &scale);
  // No answer for the whole cluster is still worth trying the installed families for.
  if (FAILED(result) || !font || !describe(font.ptr, out))
    return from_installed(f, request, request->attempt, nullptr, out);
  if (request->attempt == 0) return true;
  txt_face_ref choice = *out;
  return from_installed(f, request, request->attempt - 1, &choice, out);
}

void win_destroy(void *user) {
  fonts *f = static_cast<fonts *>(user);
  if (f->fallback) f->fallback->Release();
  if (f->installed) f->installed->Release();
  if (f->factory) f->factory->Release();
  spfx_allocator allocator = f->allocator;
  bas_free(allocator, f, sizeof(*f));
}

} // namespace

extern "C" txt_os_fonts txt_os_fonts_create(spfx_allocator allocator) {
  allocator = bas_allocator_or_default(allocator);
  fonts *f = static_cast<fonts *>(bas_alloc_zero(allocator, sizeof(fonts)));
  f->allocator = allocator;
  txt_os_fonts out = {};
  if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory2),
                                 reinterpret_cast<IUnknown **>(&f->factory))) ||
      FAILED(f->factory->GetSystemFontCollection(&f->installed, FALSE)) ||
      FAILED(f->factory->GetSystemFontFallback(&f->fallback))) {
    win_destroy(f);
    return out;
  }
  out.user = f;
  out.ui_face = win_ui_face;
  out.fallback_face = win_fallback_face;
  out.destroy = win_destroy;
  return out;
}
