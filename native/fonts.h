#pragma once
#include "bridge.h"

// The low 12 bits are CSS-style weights. Zero always selects Geist Mono,
// even in email. The high bits identify the face for both measure and draw.
enum { BM_REGULAR, BM_MEDIUM, BM_SEMIBOLD, BM_MONO, BM_FONT_COUNT };
static inline int bm_style(int weight) {
    return weight == 0 ? BM_MONO : weight >= 560 ? BM_SEMIBOLD : weight >= 480 ? BM_MEDIUM : BM_REGULAR;
}
enum { BM_UI, BM_BODY, BM_SAMPLE, BM_ROLES };
enum { BM_SANS, BM_GEIST, BM_INSTALLED, BM_SYSTEM };
enum { BM_DEFAULT = BM_SANS };
#define BM_DEFAULT_NAME "Boltmail Sans"
enum { BM_VARIANTS = 3, BM_FONT_SLOTS = BM_FONT_COUNT + BM_ROLES * BM_VARIANTS };
static inline int bm_first_face(int role) { return BM_FONT_COUNT + role * BM_VARIANTS; }
static inline int bm_face_slot(int weight, const uint8_t roles[BM_ROLES]) {
    int style = bm_style(weight & 4095), role = weight >> 12;
    if (style == BM_MONO || (unsigned)role >= BM_ROLES) return style;
    if (roles[role] == BM_GEIST) return BM_MONO;
    return roles[role] == BM_INSTALLED ? bm_first_face(role) + style : style;
}

typedef void (*BMFamilySink)(const char *name);
void bm_installed_families(BMFamilySink add);
bool bm_set_family(int role, const char *name);
int32_t bm_use_font(int32_t role, SLICE(family));
int64_t bm_font_families(BUFFER(out));
extern uint8_t bm_font_roles[BM_ROLES];

typedef struct { const uint8_t *bytes; size_t length; } BMFont;
extern const BMFont bm_fonts[BM_FONT_COUNT];
size_t bm_font_notices(BUFFER(out));
