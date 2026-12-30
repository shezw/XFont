/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_sfnt.h"
#include "sfnt_unicode_data.inc"

static bool range_contains(const XF_UcdRange *ranges, size_t count, uint32_t cp) {
    if (!count || cp < ranges[0].first) return false;
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cp < ranges[mid].first) hi = mid;
        else if (cp > ranges[mid].last) lo = mid + 1u;
        else return true;
    }
    return false;
}

static uint8_t range_val_lookup(const XF_UcdRangeVal *ranges, size_t count, uint32_t cp, uint8_t def) {
    if (!count || cp < ranges[0].first) return def;
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cp < ranges[mid].first) hi = mid;
        else if (cp > ranges[mid].last) lo = mid + 1u;
        else return ranges[mid].val;
    }
    return def;
}

bool xf_unicode_is_format_cf(uint32_t cp) {
    return range_contains(xf_ucd_cf_ranges,
                          sizeof(xf_ucd_cf_ranges) / sizeof(xf_ucd_cf_ranges[0]), cp);
}

bool xf_unicode_is_mark(uint32_t cp) {
    return range_contains(xf_ucd_mark_ranges,
                          sizeof(xf_ucd_mark_ranges) / sizeof(xf_ucd_mark_ranges[0]), cp);
}

bool xf_unicode_is_symbol_other(uint32_t cp) {
    return range_contains(xf_ucd_so_ranges,
                          sizeof(xf_ucd_so_ranges) / sizeof(xf_ucd_so_ranges[0]), cp);
}

bool xf_unicode_is_upright(uint32_t cp) {
    return range_contains(xf_ucd_vo_upright_ranges,
                          sizeof(xf_ucd_vo_upright_ranges) / sizeof(xf_ucd_vo_upright_ranges[0]), cp);
}

uint8_t xf_unicode_ccc(uint32_t cp) {
    return range_val_lookup(xf_ucd_ccc_ranges,
                            sizeof(xf_ucd_ccc_ranges) / sizeof(xf_ucd_ccc_ranges[0]), cp, 0u);
}

uint8_t xf_unicode_joining_type(uint32_t cp) {
    /* 0=U, 1=R, 2=D, 3=C, 4=L, 5=T */
    uint8_t jt = range_val_lookup(xf_ucd_jt_ranges,
                                  sizeof(xf_ucd_jt_ranges) / sizeof(xf_ucd_jt_ranges[0]), cp, 0u);
    if (jt == XF_JT_U && (xf_unicode_is_mark(cp) || xf_unicode_is_format_cf(cp)) &&
        cp != 0x200Cu && cp != 0x200Du) {
        return XF_JT_T;
    }
    return jt;
}

uint32_t xf_unicode_script_tag(uint32_t cp) {
    /* Index 0 in xf_ucd_script_tags is 'DFLT' (omitted from xf_ucd_script_ranges via ignore_zero). */
    uint8_t idx = range_val_lookup(xf_ucd_script_ranges,
                                   sizeof(xf_ucd_script_ranges) / sizeof(xf_ucd_script_ranges[0]), cp, 0u);
    if (idx < sizeof(xf_ucd_script_tags) / sizeof(xf_ucd_script_tags[0])) {
        return xf_ucd_script_tags[idx];
    }
    return XF_TAG('D', 'F', 'L', 'T');
}

uint32_t xf_unicode_mirror(uint32_t cp) {
    size_t count = sizeof(xf_ucd_mirrors) / sizeof(xf_ucd_mirrors[0]);
    if (!count || cp < xf_ucd_mirrors[0].from) return cp;
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (cp < xf_ucd_mirrors[mid].from) hi = mid;
        else if (cp > xf_ucd_mirrors[mid].from) lo = mid + 1u;
        else return xf_ucd_mirrors[mid].to;
    }
    return cp;
}

bool xf_unicode_compose(uint32_t a, uint32_t b, uint32_t *out) {
    /* Algorithmic Hangul L + V and LV + T composition (Unicode §3.12). */
    enum {
        S_BASE = 0xAC00u, L_BASE = 0x1100u, V_BASE = 0x1161u, T_BASE = 0x11A7u,
        L_COUNT = 19u, V_COUNT = 21u, T_COUNT = 28u, S_COUNT = 11172u
    };
    if (a >= L_BASE && a < L_BASE + L_COUNT && b >= V_BASE && b < V_BASE + V_COUNT) {
        if (out) *out = S_BASE + ((a - L_BASE) * V_COUNT + (b - V_BASE)) * T_COUNT;
        return true;
    }
    if (a >= S_BASE && a < S_BASE + S_COUNT && ((a - S_BASE) % T_COUNT) == 0u &&
        b > T_BASE && b < T_BASE + T_COUNT) {
        if (out) *out = a + (b - T_BASE);
        return true;
    }
    size_t count = sizeof(xf_ucd_nfc) / sizeof(xf_ucd_nfc[0]);
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        uint32_t ma = xf_ucd_nfc[mid].a;
        uint32_t mb = xf_ucd_nfc[mid].b;
        if (a < ma || (a == ma && b < mb)) hi = mid;
        else if (a > ma || (a == ma && b > mb)) lo = mid + 1u;
        else {
            if (out) *out = xf_ucd_nfc[mid].composed;
            return true;
        }
    }
    return false;
}

uint8_t xf_unicode_deva_cat(uint32_t cp) {
    if (cp >= 0x0900u && cp <= 0x097Fu) {
        return xf_ucd_deva_cat[cp - 0x0900u];
    }
    return 0u;
}
