#include "app/app.h"

#import <AppKit/AppKit.h>

void app_system_read(app_prefs *prefs) {
  @autoreleasepool {
    NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
    prefs->high_contrast = workspace.accessibilityDisplayShouldIncreaseContrast;
    prefs->reduced_motion = workspace.accessibilityDisplayShouldReduceMotion;
    // A catalogue colour has no components until it's converted.
    NSColor *accent = [NSColor.controlAccentColor colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (accent)
      prefs->accent = (spfx_color){(float)accent.redComponent, (float)accent.greenComponent,
                                   (float)accent.blueComponent, 1};
  }
}

void *app_system_watch(_Atomic bool *changed) {
  @autoreleasepool {
    // Only a note is made here: which thread this comes on is the system's choice.
    void (^note)(NSNotification *) = ^(NSNotification *notification) {
      (void)notification;
      atomic_store(changed, true);
    };
    id display = [NSWorkspace.sharedWorkspace.notificationCenter
        addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                    object:nil
                     queue:nil
                usingBlock:note];
    id colors = [NSNotificationCenter.defaultCenter addObserverForName:NSSystemColorsDidChangeNotification
                                                                object:nil
                                                                 queue:nil
                                                            usingBlock:note];
    return (void *)(uintptr_t)CFBridgingRetain(@[ display, colors ]);
  }
}

void app_system_unwatch(void *watch) {
  @autoreleasepool {
    NSArray *observers = CFBridgingRelease(watch);
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:observers[0]];
    [NSNotificationCenter.defaultCenter removeObserver:observers[1]];
  }
}
