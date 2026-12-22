#include "app/app.h"

#include <SDL3/SDL_loadso.h>
#include <windows.h>

typedef HRESULT(WINAPI *get_color_fn)(DWORD *color, BOOL *opaque);

void app_system_read(app_prefs *prefs) {
  HIGHCONTRASTW contrast = {.cbSize = sizeof(contrast)};
  // Microsoft's pages say to give lpszDefaultScheme to LocalFree. That damaged the heap when the settings
  // were read again on Windows Server 2025, and neither Firefox nor .NET does it (docs/verified.md).
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0))
    prefs->high_contrast = contrast.dwFlags & HCF_HIGHCONTRASTON;
  BOOL animated = TRUE;
  if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animated, 0)) prefs->reduced_motion = !animated;

  SDL_SharedObject *dwm = SDL_LoadObject("dwmapi.dll");
  if (!dwm) return;
  get_color_fn get = (get_color_fn)SDL_LoadFunction(dwm, "DwmGetColorizationColor");
  DWORD color;
  BOOL opaque;
  // 0xAARRGGBB, where the alpha says how strongly the system mixes it into its window frames.
  if (get && SUCCEEDED(get(&color, &opaque)))
    prefs->accent = (spfx_color){(float)(color >> 16 & 255) / 255.0f, (float)(color >> 8 & 255) / 255.0f,
                                 (float)(color & 255) / 255.0f, 1};
  SDL_UnloadObject(dwm);
}

// The system tells windows, not programs, and SDL passes on the theme alone. The rest is read again when the
// window gets the focus back, as it does after a visit to the system's settings.
void *app_system_watch(_Atomic bool *changed) {
  (void)changed;
  return NULL;
}

void app_system_unwatch(void *watch) {
  (void)watch;
}
