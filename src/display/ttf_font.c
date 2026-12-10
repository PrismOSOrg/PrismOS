#include "display/ttf_font.h"

#include "display/console.h"

#define TTF_MAX_POINTS 512U
#define TTF_MAX_CONTOURS 128U
#define TTF_MAX_EDGES (TTF_MAX_POINTS * 8U)
#define TTF_COORD_LIMIT (128 * 64)
#define TTF_CACHE_DIMENSION 32U

typedef struct {
    int32_t x, y;
    uint8_t on_curve;
} TtfPoint;

typedef struct {
    int32_t x0, y0, x1, y1;
} TtfEdge;

static TtfPoint points[TTF_MAX_POINTS];
static TtfEdge edges[TTF_MAX_EDGES];
static uint16_t endpoints[TTF_MAX_CONTOURS];
static uint32_t edge_count;

typedef struct {
    int32_t x, y, advance;
    uint32_t codepoint;
    uint8_t width, height, valid;
    uint8_t coverage[TTF_CACHE_DIMENSION * TTF_CACHE_DIMENSION];
} CachedGlyph;

static CachedGlyph glyph_cache[3][128];
static CachedGlyph unicode_cache[64];
static const uint8_t* cached_font_data;
static uint32_t cached_font_size;

static void clear_glyph_cache(void) {
    for (uint32_t size = 0U; size < 3U; size++)
        for (uint32_t c = 0U; c < 128U; c++) glyph_cache[size][c].valid = 0U;
    for (uint32_t i = 0U; i < 64U; i++) unicode_cache[i].valid = 0U;
    cached_font_data = 0;
    cached_font_size = 0U;
}

static uint16_t be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static int16_t bes16(const uint8_t* p) {
    return (int16_t)be16(p);
}

static uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
        | ((uint32_t)p[2] << 8) | p[3];
}

static int fits(uint32_t offset, uint32_t length, uint32_t size) {
    return offset <= size && length <= size - offset;
}

static int find_table(const uint8_t* data, uint32_t size, uint32_t tag, TtfTable* out) {
    uint32_t count;
    if (!fits(0U, 12U, size)) return -1;
    count = be16(data + 4U);
    if (!fits(12U, count * 16U, size)) return -1;
    for (uint32_t i = 0U; i < count; i++) {
        const uint8_t* record = data + 12U + i * 16U;
        if (be32(record) == tag) {
            out->offset = be32(record + 8U);
            out->length = be32(record + 12U);
            return fits(out->offset, out->length, size) ? 0 : -1;
        }
    }
    return -1;
}

int ttf_font_init(TtfFont* font, const uint8_t* data, uint32_t size) {
    TtfTable head, hhea, maxp, cmap;
    uint32_t count;
    clear_glyph_cache();
    if (font == 0) return -1;
    font->data = 0;
    if (data == 0 || !fits(0U, 12U, size) || be32(data) != 0x00010000U
        || find_table(data, size, 0x68656164U, &head) != 0
        || find_table(data, size, 0x68686561U, &hhea) != 0
        || find_table(data, size, 0x6D617870U, &maxp) != 0
        || find_table(data, size, 0x636D6170U, &cmap) != 0
        || find_table(data, size, 0x676C7966U, &font->glyf) != 0
        || find_table(data, size, 0x6C6F6361U, &font->loca) != 0
        || find_table(data, size, 0x686D7478U, &font->hmtx) != 0
        || head.length < 54U || hhea.length < 36U || maxp.length < 6U || cmap.length < 4U) {
        return -1;
    }
    font->units_per_em = be16(data + head.offset + 18U);
    font->loca_format = bes16(data + head.offset + 50U);
    font->ascender = bes16(data + hhea.offset + 4U);
    font->horizontal_metrics = be16(data + hhea.offset + 34U);
    font->glyph_count = be16(data + maxp.offset + 4U);
    if (font->units_per_em < 16U || font->units_per_em > 16384U
        || (font->loca_format != 0 && font->loca_format != 1)
        || font->glyph_count == 0U || font->horizontal_metrics == 0U
        || font->horizontal_metrics > font->glyph_count
        || font->loca.length < ((uint32_t)font->glyph_count + 1U) * (font->loca_format ? 4U : 2U)
        || font->hmtx.length < (uint32_t)font->horizontal_metrics * 4U
            + ((uint32_t)font->glyph_count - font->horizontal_metrics) * 2U) {
        return -1;
    }

    count = be16(data + cmap.offset + 2U);
    if (!fits(4U, count * 8U, cmap.length)) return -1;
    for (uint32_t i = 0U; i < count; i++) {
        const uint8_t* record = data + cmap.offset + 4U + i * 8U;
        uint16_t platform = be16(record);
        uint16_t encoding = be16(record + 2U);
        uint32_t offset = be32(record + 4U);
        if ((platform != 0U && !(platform == 3U && encoding == 1U))
            || !fits(offset, 4U, cmap.length) || be16(data + cmap.offset + offset) != 4U) {
            continue;
        }
        uint32_t length = be16(data + cmap.offset + offset + 2U);
        if (length < 16U || !fits(offset, length, cmap.length)) continue;
        font->cmap.offset = cmap.offset + offset;
        font->cmap.length = length;
        font->data = data;
        font->size = size;
        return 0;
    }
    return -1;
}

static int glyph_index(const TtfFont* font, uint16_t character, uint16_t* glyph) {
    const uint8_t* cmap = font->data + font->cmap.offset;
    uint32_t segments = be16(cmap + 6U) / 2U;
    if (segments == 0U || (be16(cmap + 6U) & 1U) != 0U
        || !fits(16U, segments * 8U, font->cmap.length)) return -1;
    for (uint32_t i = 0U; i < segments; i++) {
        uint16_t end = be16(cmap + 14U + i * 2U);
        uint16_t start = be16(cmap + 16U + segments * 2U + i * 2U);
        uint16_t delta = be16(cmap + 16U + segments * 4U + i * 2U);
        uint32_t range_pos = 16U + segments * 6U + i * 2U;
        uint16_t range = be16(cmap + range_pos);
        if (character < start || character > end) continue;
        if (range == 0U) {
            *glyph = (uint16_t)(character + delta);
        } else {
            uint32_t pos = range_pos + range + (character - start) * 2U;
            if (!fits(pos, 2U, font->cmap.length)) return -1;
            *glyph = be16(cmap + pos);
            if (*glyph != 0U) *glyph = (uint16_t)(*glyph + delta);
        }
        return *glyph != 0U && *glyph < font->glyph_count ? 0 : -1;
    }
    return -1;
}

static uint32_t glyph_offset(const TtfFont* font, uint32_t index) {
    const uint8_t* loca = font->data + font->loca.offset;
    return font->loca_format ? be32(loca + index * 4U) : (uint32_t)be16(loca + index * 2U) * 2U;
}

static int add_edge(TtfPoint a, TtfPoint b) {
    if (edge_count >= TTF_MAX_EDGES) return -1;
    edges[edge_count++] = (TtfEdge){a.x, a.y, b.x, b.y};
    return 0;
}

static TtfPoint midpoint(TtfPoint a, TtfPoint b) {
    return (TtfPoint){(a.x + b.x) / 2, (a.y + b.y) / 2, 1U};
}

static int add_curve(TtfPoint a, TtfPoint control, TtfPoint b) {
    TtfPoint previous = a;
    for (int32_t t = 1; t <= 8; t++) {
        int32_t u = 8 - t;
        TtfPoint next = {
            (u * u * a.x + 2 * u * t * control.x + t * t * b.x) / 64,
            (u * u * a.y + 2 * u * t * control.y + t * t * b.y) / 64,
            1U
        };
        if (add_edge(previous, next) != 0) return -1;
        previous = next;
    }
    return 0;
}

static int build_contour(uint32_t first, uint32_t last) {
    TtfPoint start;
    uint32_t index;
    uint32_t remaining;
    if (points[first].on_curve) {
        start = points[first];
        index = first + 1U;
        remaining = last - first;
    } else if (points[last].on_curve) {
        start = points[last];
        index = first;
        remaining = last - first;
    } else {
        start = midpoint(points[last], points[first]);
        index = first;
        remaining = last - first + 1U;
    }
    TtfPoint current = start;
    while (remaining > 0U) {
        TtfPoint point = points[index++];
        remaining--;
        if (point.on_curve) {
            if (add_edge(current, point) != 0) return -1;
            current = point;
        } else {
            TtfPoint end = start;
            if (remaining > 0U) {
                if (points[index].on_curve) {
                    end = points[index++];
                    remaining--;
                } else {
                    end = midpoint(point, points[index]);
                }
            }
            if (add_curve(current, point, end) != 0) return -1;
            current = end;
        }
    }
    return add_edge(current, start);
}

static int append_outline(const TtfFont* font, uint16_t glyph, uint32_t pixel_size, uint32_t depth) {
    uint32_t start = glyph_offset(font, glyph);
    uint32_t end = glyph_offset(font, (uint32_t)glyph + 1U);
    const uint8_t* data;
    uint32_t length, pos, point_count;
    int16_t contours;
    int32_t coordinate;
    if (depth > 8U || start > end || end > font->glyf.length) return -1;
    if (start == end) return 0;
    data = font->data + font->glyf.offset + start;
    length = end - start;
    if (length < 10U) return -1;
    contours = bes16(data);
    if (contours < 0) {
        uint16_t flags;
        pos = 10U;
        do {
            uint16_t component;
            int32_t dx, dy, a = 16384, b = 0, c = 0, d = 16384;
            uint32_t first_edge = edge_count;
            if (!fits(pos, 4U, length)) return -1;
            flags = be16(data + pos);
            component = be16(data + pos + 2U);
            pos += 4U;
            if (component >= font->glyph_count || !(flags & 0x02U)) return -1;
            if (flags & 0x01U) {
                if (!fits(pos, 4U, length)) return -1;
                dx = bes16(data + pos);
                dy = bes16(data + pos + 2U);
                pos += 4U;
            } else {
                if (!fits(pos, 2U, length)) return -1;
                dx = (int8_t)data[pos];
                dy = (int8_t)data[pos + 1U];
                pos += 2U;
            }
            if (flags & 0x08U) {
                if (!fits(pos, 2U, length)) return -1;
                a = d = bes16(data + pos);
                pos += 2U;
            } else if (flags & 0x40U) {
                if (!fits(pos, 4U, length)) return -1;
                a = bes16(data + pos);
                d = bes16(data + pos + 2U);
                pos += 4U;
            } else if (flags & 0x80U) {
                if (!fits(pos, 8U, length)) return -1;
                a = bes16(data + pos);
                b = bes16(data + pos + 2U);
                c = bes16(data + pos + 4U);
                d = bes16(data + pos + 6U);
                pos += 8U;
            }
            dx = dx * (int32_t)pixel_size * 64 / font->units_per_em;
            dy = dy * (int32_t)pixel_size * 64 / font->units_per_em;
            if (dx < -TTF_COORD_LIMIT || dx > TTF_COORD_LIMIT
                || dy < -TTF_COORD_LIMIT || dy > TTF_COORD_LIMIT) return -1;
            if (flags & 0x0800U) {
                int32_t scaled_x = (a * dx + c * dy) / 16384;
                dy = (b * dx + d * dy) / 16384;
                dx = scaled_x;
            }
            if (append_outline(font, component, pixel_size, depth + 1U) != 0) return -1;
            for (uint32_t i = first_edge; i < edge_count; i++) {
                TtfEdge* edge = &edges[i];
                int32_t x0 = (a * edge->x0 - c * edge->y0) / 16384 + dx;
                int32_t y0 = (-b * edge->x0 + d * edge->y0) / 16384 - dy;
                int32_t x1 = (a * edge->x1 - c * edge->y1) / 16384 + dx;
                int32_t y1 = (-b * edge->x1 + d * edge->y1) / 16384 - dy;
                if (x0 < -TTF_COORD_LIMIT || x0 > TTF_COORD_LIMIT
                    || y0 < -TTF_COORD_LIMIT || y0 > TTF_COORD_LIMIT
                    || x1 < -TTF_COORD_LIMIT || x1 > TTF_COORD_LIMIT
                    || y1 < -TTF_COORD_LIMIT || y1 > TTF_COORD_LIMIT) return -1;
                *edge = (TtfEdge){x0, y0, x1, y1};
            }
        } while (flags & 0x20U);
        if (flags & 0x0100U) {
            if (!fits(pos, 2U, length) || !fits(pos + 2U, be16(data + pos), length)) return -1;
        }
        return 0;
    }
    if ((uint32_t)contours > TTF_MAX_CONTOURS) return -1;
    if (contours == 0) return 0;
    if (!fits(10U, (uint32_t)contours * 2U + 2U, length)) return -1;
    for (uint32_t i = 0U; i < (uint32_t)contours; i++) {
        endpoints[i] = be16(data + 10U + i * 2U);
        if (i > 0U && endpoints[i] <= endpoints[i - 1U]) return -1;
    }
    point_count = (uint32_t)endpoints[contours - 1] + 1U;
    if (point_count > TTF_MAX_POINTS) return -1;
    pos = 10U + (uint32_t)contours * 2U;
    uint32_t instructions = be16(data + pos);
    pos += 2U;
    if (!fits(pos, instructions, length)) return -1;
    pos += instructions;
    for (uint32_t i = 0U; i < point_count;) {
        uint8_t flag, repeat = 0U;
        if (!fits(pos, 1U, length)) return -1;
        flag = data[pos++];
        if (flag & 0x08U) {
            if (!fits(pos, 1U, length)) return -1;
            repeat = data[pos++];
        }
        if ((uint32_t)repeat + 1U > point_count - i) return -1;
        do {
            points[i++].on_curve = flag;
        } while (repeat-- != 0U);
    }
    for (uint32_t axis = 0U; axis < 2U; axis++) {
        coordinate = 0;
        for (uint32_t i = 0U; i < point_count; i++) {
            uint8_t flag = points[i].on_curve;
            uint8_t short_flag = axis == 0U ? 0x02U : 0x04U;
            uint8_t same_flag = axis == 0U ? 0x10U : 0x20U;
            int32_t delta = 0;
            if (flag & short_flag) {
                if (!fits(pos, 1U, length)) return -1;
                delta = data[pos++];
                if (!(flag & same_flag)) delta = -delta;
            } else if (!(flag & same_flag)) {
                if (!fits(pos, 2U, length)) return -1;
                delta = bes16(data + pos);
                pos += 2U;
            }
            coordinate += delta;
            if (coordinate < -32768 || coordinate > 32767) return -1;
            int32_t scaled = coordinate * (int32_t)pixel_size * 64 / font->units_per_em;
            if (scaled < -TTF_COORD_LIMIT || scaled > TTF_COORD_LIMIT) return -1;
            if (axis == 0U) points[i].x = scaled;
            else points[i].y = -scaled;
        }
    }
    for (uint32_t i = 0U; i < point_count; i++) points[i].on_curve &= 1U;
    for (uint32_t i = 0U, first = 0U; i < (uint32_t)contours; i++) {
        if (build_contour(first, endpoints[i]) != 0) return -1;
        first = (uint32_t)endpoints[i] + 1U;
    }
    return 0;
}

static int load_outline(const TtfFont* font, uint16_t glyph, uint32_t pixel_size) {
    edge_count = 0U;
    return append_outline(font, glyph, pixel_size, 0U);
}

static int sample_inside(int32_t x, int32_t y) {
    int winding = 0;
    for (uint32_t i = 0U; i < edge_count; i++) {
        const TtfEdge* edge = &edges[i];
        int32_t cross = (edge->x1 - edge->x0) * (y - edge->y0)
            - (x - edge->x0) * (edge->y1 - edge->y0);
        if (edge->y0 <= y && edge->y1 > y && cross > 0) winding++;
        if (edge->y1 <= y && edge->y0 > y && cross < 0) winding--;
    }
    return winding != 0;
}

static int draw_codepoints(const TtfFont* font, const char* text, uint32_t codepoint,
    int x, int top, uint32_t pixel_size, uint32_t color) {
    int32_t baseline;
    if (font == 0 || font->data == 0 || pixel_size == 0U || pixel_size > 64U
        || x < 0 || top < 0 || x > 1000000 || top > 1000000) return -1;
    baseline = top + (font->ascender * (int32_t)pixel_size) / font->units_per_em;
    if (cached_font_data != font->data || cached_font_size != font->size) {
        clear_glyph_cache();
        cached_font_data = font->data;
        cached_font_size = font->size;
    }
    const unsigned char* p = (const unsigned char*)text;
    for (;;) {
        uint16_t glyph;
        uint32_t metric;
        CachedGlyph* cached = 0;
        if (p != 0) {
            uint32_t minimum, remaining;
            uint8_t first = *p++;
            if (first == 0U) break;
            if (first < 0x80U) {
                codepoint = first;
                remaining = 0U;
                minimum = 0U;
            } else if (first >= 0xC2U && first <= 0xDFU) {
                codepoint = first & 0x1FU; remaining = 1U; minimum = 0x80U;
            } else if (first >= 0xE0U && first <= 0xEFU) {
                codepoint = first & 0x0FU; remaining = 2U; minimum = 0x800U;
            } else if (first >= 0xF0U && first <= 0xF4U) {
                codepoint = first & 0x07U; remaining = 3U; minimum = 0x10000U;
            } else return -1;
            while (remaining-- != 0U) {
                uint8_t next = *p++;
                if ((next & 0xC0U) != 0x80U) return -1;
                codepoint = (codepoint << 6) | (next & 0x3FU);
            }
            if (codepoint < minimum) return -1;
        }
        if (codepoint > 0xFFFFU || (codepoint >= 0xD800U && codepoint <= 0xDFFFU)) return -1;
        if (codepoint < 128U && (pixel_size == 12U || pixel_size == 14U || pixel_size == 16U))
            cached = &glyph_cache[(pixel_size - 12U) / 2U][codepoint];
        else if (codepoint >= 128U && pixel_size == 14U) {
            cached = &unicode_cache[codepoint % 64U];
            if (cached->codepoint != codepoint) cached->valid = 0U;
            cached->codepoint = codepoint;
        }
        if (cached != 0 && cached->valid) {
            for (uint32_t row = 0U; row < cached->height; row++) {
                for (uint32_t col = 0U; col < cached->width; col++) {
                    uint32_t coverage = cached->coverage[row * TTF_CACHE_DIMENSION + col];
                    int32_t px = x + cached->x + (int32_t)col;
                    int32_t py = baseline + cached->y + (int32_t)row;
                    if (coverage != 0U && px >= 0 && py >= 0)
                        console_blend_rgb_pixel((uint32_t)px, (uint32_t)py, color,
                            (uint8_t)((coverage * 255U + 8U) / 16U));
                }
            }
            x += cached->advance;
            if (x > 1000000) return -1;
            if (p == 0) break;
            continue;
        }
        if (glyph_index(font, (uint16_t)codepoint, &glyph) != 0
            || load_outline(font, glyph, pixel_size) != 0) return -1;
        metric = glyph < font->horizontal_metrics ? glyph : font->horizontal_metrics - 1U;
        int32_t advance = ((int32_t)be16(font->data + font->hmtx.offset + metric * 4U)
            * (int32_t)pixel_size + font->units_per_em / 2) / font->units_per_em;
        if (cached != 0) {
            cached->width = 0U;
            cached->height = 0U;
            cached->advance = advance;
        }
        if (edge_count > 0U) {
            int32_t min_x = edges[0].x0, max_x = min_x;
            int32_t min_y = edges[0].y0, max_y = min_y;
            for (uint32_t i = 0U; i < edge_count; i++) {
                const TtfEdge* e = &edges[i];
                if (e->x0 < min_x) min_x = e->x0;
                if (e->x1 < min_x) min_x = e->x1;
                if (e->x0 > max_x) max_x = e->x0;
                if (e->x1 > max_x) max_x = e->x1;
                if (e->y0 < min_y) min_y = e->y0;
                if (e->y1 < min_y) min_y = e->y1;
                if (e->y0 > max_y) max_y = e->y0;
                if (e->y1 > max_y) max_y = e->y1;
            }
            int32_t left = min_x / 64 - 1, right = max_x / 64 + 1;
            int32_t top_edge = min_y / 64 - 1, bottom = max_y / 64 + 1;
            if (cached != 0 && (right - left + 1 > (int32_t)TTF_CACHE_DIMENSION
                || bottom - top_edge + 1 > (int32_t)TTF_CACHE_DIMENSION)) cached = 0;
            if (cached != 0) {
                cached->x = left;
                cached->y = top_edge;
                cached->width = (uint8_t)(right - left + 1);
                cached->height = (uint8_t)(bottom - top_edge + 1);
            }
            for (int32_t py = top_edge; py <= bottom; py++) {
                for (int32_t px = left; px <= right; px++) {
                    uint32_t coverage = 0U;
                    for (int32_t sy = 8; sy <= 56; sy += 16) {
                        for (int32_t sx = 8; sx <= 56; sx += 16) {
                            coverage += (uint32_t)sample_inside(px * 64 + sx, py * 64 + sy);
                        }
                    }
                    if (cached != 0)
                        cached->coverage[(uint32_t)(py - top_edge) * TTF_CACHE_DIMENSION
                            + (uint32_t)(px - left)] = (uint8_t)coverage;
                    if (coverage != 0U && x + px >= 0 && baseline + py >= 0) {
                        console_blend_rgb_pixel((uint32_t)(x + px), (uint32_t)(baseline + py),
                            color, (uint8_t)((coverage * 255U + 8U) / 16U));
                    }
                }
            }
        }
        if (cached != 0) cached->valid = 1U;
        x += advance;
        if (x > 1000000) return -1;
        if (p == 0) break;
    }
    return 0;
}

int ttf_font_draw_text(const TtfFont* font, const char* text, int x, int top,
    uint32_t pixel_size, uint32_t color) {
    if (text == 0) return -1;
    return draw_codepoints(font, text, 0U, x, top, pixel_size, color);
}

int ttf_font_draw_codepoint(const TtfFont* font, uint32_t codepoint, int x, int top,
    uint32_t pixel_size, uint32_t color) {
    return draw_codepoints(font, 0, codepoint, x, top, pixel_size, color);
}
