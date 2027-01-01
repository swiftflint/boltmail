#pragma once
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include "window.h"

void bm_install_canvas(NSWindow *window, NSVisualEffectView *background);
void bm_release_canvas(void);
NSRect bm_measure_controls(void);
NSRect bm_insertion_rect(void);
