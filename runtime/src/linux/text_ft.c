/* Text for the Esc menu, the messages in the corner and the start window on Linux: FreeType with
 * the fonts that come with the program: latin.ttf (DejaVu Sans), and ui.ttf (Droid Sans Fallback)
 * for what it doesn't have: Chinese and Japanese. */
#include "sr_linux.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

static FT_Library s_lib; static FT_Face s_faces[2], s_face; static int s_px;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static int ready(int px) {
    static const char *const k[2] = { "latin.ttf", "ui.ttf" };
    static int tried;
    if (!tried) {
        tried = 1;
        if (FT_Init_FreeType(&s_lib)) return 0;
        for (int i = 0; i < 2; i++) {
            char p[MAX_PATH + 16]; snprintf(p, sizeof(p), "%s/%s", sr_share_dir(), k[i]);
            if (FT_New_Face(s_lib, p, 0, &s_faces[i])) { s_faces[i] = NULL; fprintf(stderr, "text: cannot read %s\n", p); }
        }
    }
    if (!s_faces[0] && !s_faces[1]) return 0;
    if (px != s_px) {
        if (s_faces[0]) FT_Set_Pixel_Sizes(s_faces[0], 0, (FT_UInt)(px * 9 + 5) / 10);   /* DejaVu is drawn large */
        if (s_faces[1]) FT_Set_Pixel_Sizes(s_faces[1], 0, (FT_UInt)px);
        s_px = px;
    }
    return 1;
}
static int load(wchar_t c, int px, int bold) {
    s_face = s_faces[0] && (FT_Get_Char_Index(s_faces[0], (FT_ULong)c) || !s_faces[1]) ? s_faces[0] : s_faces[1] ? s_faces[1] : s_faces[0];
    if (FT_Load_Char(s_face, (FT_ULong)c, FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_LIGHT)) return 0;
    /* menus use semibold, titles bold */
    if (s_face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) FT_Outline_Embolden(&s_face->glyph->outline, px * (bold ? 4 : 2));
    return (int)((s_face->glyph->advance.x + (bold ? px * 2 : 0) + 32) >> 6);
}
int sr_text_height(int px) { return px * 4 / 3; }
int sr_text_width(const wchar_t *t, int n, int px, int bold) {
    int x = 0;
    pthread_mutex_lock(&s_lock);
    if (ready(px)) for (int i = 0; i < n; i++) x += load(t[i], px, bold);
    pthread_mutex_unlock(&s_lock);
    return x;
}
int sr_text_draw(uint32_t *p, int w, int h, int x, int y, const wchar_t *t, int n, int px, int bold, uint32_t rgb) {
    pthread_mutex_lock(&s_lock);
    if (ready(px)) for (int i = 0; i < n; i++) {
        const int adv = load(t[i], px, bold);
        if (!FT_Render_Glyph(s_face->glyph, FT_RENDER_MODE_NORMAL)) {
            const FT_Bitmap *b = &s_face->glyph->bitmap;
            const int gx = x + s_face->glyph->bitmap_left, gy = y + px * 21 / 20 - s_face->glyph->bitmap_top;
            for (int r = 0; r < (int)b->rows; r++) for (int c = 0; c < (int)b->width; c++) {
                const int dx = gx + c, dy = gy + r; const uint32_t a = b->buffer[r * b->pitch + c];
                if (!a || dx < 0 || dy < 0 || dx >= w || dy >= h) continue;
                uint32_t *d = &p[dy * w + dx], o = 0;
                for (int k = 0; k < 24; k += 8) o |= (((rgb >> k & 255) * a + (*d >> k & 255) * (255 - a) + 127) / 255) << k;
                *d = o;
            }
        }
        x += adv;
    }
    pthread_mutex_unlock(&s_lock);
    return x;
}
