#include "app/app.h"

#import <AppKit/AppKit.h>
#include <SDL3/SDL_video.h>

void app_title_bar(SDL_Window *window, spfx_color color, bool dark) {
  NSWindow *native = (__bridge NSWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                                 SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
  if (!native) return;
  // A transparent title bar shows the window's background, which nothing else can be seen of.
  native.titlebarAppearsTransparent = YES;
  native.backgroundColor = [NSColor colorWithSRGBRed:(CGFloat)color.r
                                               green:(CGFloat)color.g
                                                blue:(CGFloat)color.b
                                               alpha:1];
  native.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
}
