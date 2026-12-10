#ifndef PRISMOS_TTF_FONT_H
#define PRISMOS_TTF_FONT_H

#include <stdint.h>

typedef struct {
    uint32_t offset;
    uint32_t length;
} TtfTable;

typedef struct {
    const uint8_t* data;
    uint32_t size;
    TtfTable cmap, glyf, loca, hmtx;
    uint16_t units_per_em, glyph_count, horizontal_metrics;
    int16_t ascender;
    int16_t loca_format;
} TtfFont;

/* Supports format-4 character maps and bounded TrueType outlines. */
int ttf_font_init(TtfFont* font, const uint8_t* data, uint32_t size);

/* Draw UTF-8 text or one Unicode codepoint, using the font's format-4 BMP map.
 * Returns -1 for malformed input, unsupported glyphs, or unsupported sizes. */
int ttf_font_draw_text(const TtfFont* font, const char* text, int x, int top,
    uint32_t pixel_size, uint32_t color);
int ttf_font_draw_codepoint(const TtfFont* font, uint32_t codepoint, int x, int top,
    uint32_t pixel_size, uint32_t color);

#endif
