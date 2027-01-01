#pragma once
#include "window.h"

extern HWND bm_hwnd;
extern int bm_dpi;
extern bool bm_contrast;
extern bool bm_mica;
static inline int px(int64_t v) { return MulDiv((int)v, bm_dpi, 96); }
static inline int logical(int v) { return MulDiv(v, 96, bm_dpi); }

void bm_backdrop(bool dark, bool solid);
void bm_blit(HDC dc);
void bm_free_drawing(void);
