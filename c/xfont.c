/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Pure C11 freestanding XFP1 pack reader. Borrow immutable, potentially unaligned flash. */
#include "xfont.h"

static uint16_t read_u16(const uint8_t *b, size_t p) {
    return (uint16_t)((uint16_t)b[p] | ((uint16_t)b[p + 1u] << 8));
}

static int32_t read_i16(const uint8_t *b, size_t p) {
    uint32_t v = read_u16(b, p);
    return (int32_t)(v - ((v & 0x8000u) << 1));
}

static uint32_t read_u32(const uint8_t *b, size_t p) {
    return (uint32_t)read_u16(b, p) | ((uint32_t)read_u16(b, p + 2u) << 16);
}

static int32_t read_i32(const uint8_t *b, size_t p) {
    uint32_t v = read_u32(b, p);
    return v <= 0x7fffffffu ? (int32_t)v : -(int32_t)(~v) - 1;
}

static int32_t compare_bytes(const uint8_t *a, size_t alen, const uint8_t *b, size_t blen) {
    size_t end = alen < blen ? alen : blen;
    for (size_t i = 0; i < end; ++i) {
        int32_t d = (int32_t)a[i] - (int32_t)b[i];
        if (d != 0) return d;
    }
    if (alen < blen) return -1;
    return alen > blen ? 1 : 0;
}

/* Validate all offsets once. Tables and payload are contiguous and canonical,
 * so validation work is linear even for malformed input with repeated offsets. */
static bool valid_pack(const uint8_t *b, size_t len) {
    if (!b || len < 24u || read_u32(b, 0) != 0x31504658u || (size_t)read_u32(b, 4) != len ||
        read_u16(b, 8) == 0u || read_u16(b, 14) != 0u || read_u16(b, 22) != 0u)
        return false;
    size_t n = read_u16(b, 10);
    size_t m = read_u16(b, 12);
    size_t base = n * 16u + 24u;
    size_t next = base + m * 16u;
    if (n == 0u || m == 0u || next > len) return false;
    size_t previous = 0u;
    for (size_t i = 0; i < n; ++i) {
        size_t r = i * 16u + 24u;
        size_t klen = read_u16(b, r + 4u);
        size_t count = (size_t)(read_u16(b, r + 6u) & 32767u);
        if (klen == 0u || klen > len - next || next != (size_t)read_u32(b, r) || count == 0u)
            return false;
        if (i > 0u && compare_bytes(b + previous, read_u16(b, r - 12u), b + next, klen) >= 0)
            return false;
        previous = next;
        next += klen;
        if (next != (size_t)read_u32(b, r + 8u) || count * 10u > len - next)
            return false;
        int32_t width = 0;
        for (size_t j = 0; j < count; ++j) {
            if (read_u16(b, next) >= m || read_u16(b, next + 2u) >= klen)
                return false;
            width += read_i16(b, next + 4u);
            next += 10u;
        }
        if ((uint32_t)width != read_u32(b, r + 12u)) return false;
    }
    for (size_t i = 0; i < m; ++i) {
        size_t g = base + i * 16u;
        size_t size = (size_t)read_u16(b, g + 2u) * (size_t)read_u16(b, g + 4u);
        if (read_u16(b, g) == 0u || read_u16(b, g + 10u) != 0u ||
            (size_t)read_u32(b, g + 12u) != next || size > len - next)
            return false;
        next += size;
    }
    return next == len;
}

bool xf_open(XF_Font *font, const void *bytes, size_t length) {
    if (!font) return false;
    *font = (XF_Font){0};
    const uint8_t *b = (const uint8_t *)bytes;
    if (!valid_pack(b, length)) return false;
    font->data = b;
    font->length = length;
    font->size = (int32_t)read_u16(b, 8);
    font->ascent = read_i16(b, 16);
    font->descent = read_i16(b, 18);
    font->line_height = read_i16(b, 20);
    return true;
}

bool xf_lookup(const XF_Font *font, const char *text, size_t bytes, XF_Run *run) {
    if (!run) return false;
    *run = (XF_Run){0};
    if (!font || !font->data || font->length < 24u || !text || bytes == 0u || bytes > 65535u)
        return false;
    const uint8_t *b = font->data;
    const uint8_t *key = (const uint8_t *)text;
    size_t n = read_u16(b, 10);
    size_t lo = 0u, hi = n;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        size_t r = mid * 16u + 24u;
        int32_t order = compare_bytes(b + read_u32(b, r), read_u16(b, r + 4u), key, bytes);
        if (order < 0) lo = mid + 1u;
        else if (order > 0) hi = mid;
        else {
            uint16_t flags = read_u16(b, r + 6u);
            run->data = b;
            run->length = font->length;
            run->glyphs = 24u + n * 16u;
            run->first = (size_t)read_u32(b, r + 8u);
            run->count = (size_t)(flags & 32767u);
            run->advance = read_i32(b, r + 12u);
            run->rtl = flags >= 32768u;
            return true;
        }
    }
    return false;
}

bool xf_glyph(const XF_Run *run, size_t index, XF_Glyph *glyph) {
    if (!run || !run->data || !glyph || index >= run->count || index >= 32768u)
        return false;
    const uint8_t *b = run->data;
    size_t len = run->length;
    size_t p = run->first + index * 10u;
    if (p > len || len - p < 10u) return false;
    size_t g = run->glyphs + (size_t)read_u16(b, p) * 16u;
    if (g > len || len - g < 16u) return false;
    size_t w = read_u16(b, g + 2u);
    size_t h = read_u16(b, g + 4u);
    size_t start = (size_t)read_u32(b, g + 12u);
    if (start > len || w * h > len - start) return false;
    glyph->id = (uint32_t)read_u16(b, g);
    glyph->cluster = (uint32_t)read_u16(b, p + 2u);
    glyph->advance = read_i16(b, p + 4u);
    glyph->offset_x = read_i16(b, p + 6u);
    glyph->offset_y = read_i16(b, p + 8u);
    glyph->left = read_i16(b, g + 6u);
    glyph->top = read_i16(b, g + 8u);
    glyph->width = w;
    glyph->height = h;
    glyph->mask = b + start;
    return true;
}

bool xf_cells(const XF_Font *font, const char *text, size_t bytes,
              XF_Glyph *output, size_t capacity) {
    if (!font || !font->data || bytes > capacity || bytes > 65535u) return false;
    if (bytes > 0u && (!text || !output)) return false;
    XF_Run run;
    for (size_t i = 0; i < bytes; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32u || c > 126u) return false;
        if (!xf_lookup(font, text + i, 1u, &run) || run.count != 1u ||
            !xf_glyph(&run, 0u, &output[i]))
            return false;
        output[i].cluster = (uint32_t)i;
    }
    return true;
}
