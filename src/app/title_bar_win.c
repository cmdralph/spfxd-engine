#include "app/app.h"

#include <SDL3/SDL_loadso.h>
#include <SDL3/SDL_video.h>
#include <windows.h>

// From dwmapi.h of Windows 11, which older SDKs don't have. Older systems refuse them, and nothing changes.
enum { USE_DARK_MODE = 20, CAPTION_COLOR = 35, TEXT_COLOR = 36 };

typedef HRESULT(WINAPI *set_attribute_fn)(HWND window, DWORD attribute, LPCVOID value, DWORD size);

static COLORREF to_colorref(spfx_color c) {
  const float channels[3] = {c.r, c.g, c.b};
  DWORD out = 0;
  for (int i = 0; i < 3; i++) {
    float v = channels[i] > 0 ? BAS_MIN(channels[i], 1.0f) : 0;
    out |= (DWORD)(v * 255.0f + 0.5f) << (8 * i);
  }
  return out;
}

void app_title_bar(SDL_Window *window, spfx_color color, bool dark) {
  HWND native =
      SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
  SDL_SharedObject *dwm = native ? SDL_LoadObject("dwmapi.dll") : NULL;
  if (!dwm) return;
  set_attribute_fn set = (set_attribute_fn)SDL_LoadFunction(dwm, "DwmSetWindowAttribute");
  if (set) {
    BOOL dark_mode = dark;
    COLORREF caption = to_colorref(color), text = dark ? RGB(255, 255, 255) : RGB(0, 0, 0);
    set(native, USE_DARK_MODE, &dark_mode, sizeof(dark_mode));
    set(native, CAPTION_COLOR, &caption, sizeof(caption));
    set(native, TEXT_COLOR, &text, sizeof(text));
  }
  SDL_UnloadObject(dwm);
}
