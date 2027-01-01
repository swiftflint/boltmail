#pragma once
#include <pthread.h>

// Resolve Fontconfig separately from Xft. A normal inbox with bundled fonts
// can skip both libraries. Discovery never touches the display or FreeType.
#define FAMILY_API(X) \
    X(FcPatternCreate) X(FcPatternDestroy) X(FcPatternGetString) \
    X(FcPatternGetInteger) X(FcPatternAddString) X(FcPatternAddInteger) \
    X(FcObjectSetBuild) X(FcObjectSetDestroy) X(FcFontList) X(FcFontSetDestroy) \
    X(FcConfigSubstitute) X(FcDefaultSubstitute) X(FcFontMatch) X(FcStrCmpIgnoreCase)
#define ENTRY(symbol) __typeof__(&symbol) symbol;
static struct { FAMILY_API(ENTRY) } fc;
#undef ENTRY
static pthread_once_t family_once = PTHREAD_ONCE_INIT;
static bool have_fc;
static char selected_family[BM_ROLES][1025];

static void open_fontconfig(void) {
    void *lib = dlopen("libfontconfig.so.1", RTLD_LOCAL | RTLD_NOW);
    if (!lib) return;
#define LOAD(symbol) if (!(fc.symbol = dlsym(lib, #symbol))) { dlclose(lib); return; }
    FAMILY_API(LOAD)
#undef LOAD
    have_fc = true;
}
#undef FAMILY_API

void bm_installed_families(BMFamilySink add) {
    pthread_once(&family_once, open_fontconfig);
    if (!have_fc) return;
    FcPattern *filter = fc.FcPatternCreate();
    FcObjectSet *fields = fc.FcObjectSetBuild(FC_FAMILY, (const char *)NULL);
    FcFontSet *all = filter && fields ? fc.FcFontList(NULL, filter, fields) : NULL;
    if (all) {
        for (int i = 0; i < all->nfont; ++i) {
            FcChar8 *family;
            if (fc.FcPatternGetString(all->fonts[i], FC_FAMILY, 0, &family) == FcResultMatch)
                add((const char *)family);
        }
        fc.FcFontSetDestroy(all);
    }
    if (fields) fc.FcObjectSetDestroy(fields);
    if (filter) fc.FcPatternDestroy(filter);
}

static FT_Face family_outline(const char *name, int variant) {
    static const int weights[] = {FC_WEIGHT_REGULAR, FC_WEIGHT_MEDIUM, FC_WEIGHT_DEMIBOLD};
    FcPattern *spec = fc.FcPatternCreate();
    if (!spec) return NULL;
    fc.FcPatternAddString(spec, FC_FAMILY, (const FcChar8 *)name);
    fc.FcPatternAddInteger(spec, FC_SLANT, FC_SLANT_ROMAN);
    fc.FcPatternAddInteger(spec, FC_WEIGHT, weights[variant]);
    fc.FcConfigSubstitute(NULL, spec, FcMatchPattern);
    fc.FcDefaultSubstitute(spec);
    FcResult result;
    FcPattern *match = fc.FcFontMatch(NULL, spec, &result);
    fc.FcPatternDestroy(spec);
    if (!match) return NULL;
    // FcFontMatch also returns a substitution for a removed font. Only
    // adopt an actual match, including aliases on a collection face.
    FT_Face face = NULL;
    FcChar8 *family, *file;
    for (int i = 0; fc.FcPatternGetString(match, FC_FAMILY, i, &family) == FcResultMatch; ++i) {
        if (fc.FcStrCmpIgnoreCase(family, (const FcChar8 *)name)) continue;
        int index = 0;
        fc.FcPatternGetInteger(match, FC_INDEX, 0, &index);
        if (fc.FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch &&
            !FT_New_Face(library, (const char *)file, index, &face) &&
            (face->num_glyphs < 1 || face->num_glyphs > 65536 || FT_Set_Pixel_Sizes(face, 0, 16))) {
            FT_Done_Face(face);
            face = NULL;
        }
        break;
    }
    fc.FcPatternDestroy(match);
    return face;
}

static void set_outline(Outline *source, FT_Face ft) {
    source->outline = ft;
    for (unsigned i = 0; i < 256; ++i) source->latin[i] = FT_Get_Char_Index(ft, i);
}

bool bm_set_family(int role, const char *name) {
    int first = bm_first_face(role);
    for (int slot = first; slot < first + BM_VARIANTS; ++slot) {
        for (int i = 0; i <= 48; ++i) {
            Face *f = &faces[i][slot];
            if (f->set && D) XRenderFreeGlyphSet(D, f->set);
            free(f->advances);
            *f = (Face){0};
        }
        if (outlines[slot].outline) FT_Done_Face(outlines[slot].outline);
        outlines[slot] = (Outline){0};
    }
    if (!name) return true;
    pthread_once(&family_once, open_fontconfig);
    if (!have_fc || (!library && FT_Init_FreeType(&library))) return false;
    FT_Face regular = family_outline(name, BM_REGULAR);
    if (!regular) return false;
    set_outline(&outlines[first], regular);
    strcpy(selected_family[role], name);
    return true;
}
