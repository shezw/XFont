#!/usr/bin/env python3
# XFont | Pure C11 Unicode 18.0.0 Property & NFC Tables Generator | 2026-12-30
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Generate compact static C11 Unicode tables from ICU ppucd.txt (Unicode 18.0)."""
from __future__ import annotations
from pathlib import Path
import sys

# Map ISO 15924 script short name (from ppucd sc=...) to primary OpenType 4-char script tag.
OT_SCRIPT_MAP = {
    "Zyyy": "Zyyy",
    "Zinh": "Zinh",
    "Qaai": "Zinh",
    "Zzzz": "DFLT",
    "Latn": "latn",
    "Arab": "arab",
    "Deva": "deva",
    "Beng": "beng",
    "Guru": "guru",
    "Gujr": "gujr",
    "Orya": "orya",
    "Taml": "taml",
    "Telu": "telu",
    "Knda": "knda",
    "Mlym": "mlym",
    "Sinh": "sinh",
    "Thai": "thai",
    "Laoo": "lao ",
    "Tibt": "tibt",
    "Mymr": "mymr",
    "Khmr": "khmr",
    "Hani": "hani",
    "Hang": "hang",
    "Hira": "kana",
    "Kana": "kana",
    "Bopo": "bopo",
    "Yiii": "yi  ",
    "Hebr": "hebr",
    "Cyrl": "cyrl",
    "Grek": "grek",
    "Armn": "armn",
    "Geor": "geor",
    "Ethi": "ethi",
    "Syrc": "syrc",
    "Thaa": "thaa",
    "Mong": "mong",
    "Cans": "cans",
    "Cher": "cher",
    "Ogam": "ogam",
    "Runr": "runr",
    "Tagb": "tagb",
    "Tglg": "tglg",
    "Hano": "hano",
    "Buhd": "buhd",
}

JT_ENUM = {"U": 0, "R": 1, "D": 2, "C": 3, "L": 4, "T": 5}

INSC_ENUM = {
    "Other": 0,
    "Consonant": 1,
    "Vowel_Independent": 2,
    "Vowel_Dependent": 3,
    "Virama": 4,
    "Pure_Killer": 4,
    "Nukta": 5,
    "Bindu": 6,
    "Visarga": 7,
    "Cantillation_Mark": 8,
    "Avagraha": 9,
    "Number": 10,
    "Consonant_Dead": 11,
    "Tone_Mark": 8,
    "Syllable_Modifier": 6,
}

INPC_ENUM = {
    "NA": 0,
    "Right": 1,
    "Left": 2,
    "Visual_Order_Left": 2,
    "Top": 3,
    "Bottom": 4,
    "Top_And_Bottom": 5,
    "Top_And_Right": 6,
    "Top_And_Left": 7,
    "Top_And_Left_And_Right": 8,
    "Bottom_And_Right": 9,
    "Top_And_Bottom_And_Right": 10,
    "Overstruck": 11,
}


def parse_range(tok: str) -> tuple[int, int]:
    if ".." in tok:
        a, b = tok.split("..", 1)
        return int(a, 16), int(b, 16)
    v = int(tok, 16)
    return v, v


def parse_props(fields: list[str], base: dict[str, str]) -> dict[str, str]:
    d = dict(base)
    for f in fields:
        if not f:
            continue
        if "=" in f:
            k, v = f.split("=", 1)
            d[k] = v
        elif f.startswith("-"):
            d[f[1:]] = "0"
        else:
            d[f] = "1"
    return d


def merge_ranges_bool(flags: bytearray, max_cp: int = 0x110000) -> list[tuple[int, int]]:
    out = []
    i = 0
    while i < max_cp:
        if flags[i]:
            j = i + 1
            while j < max_cp and flags[j]:
                j += 1
            out.append((i, j - 1))
            i = j
        else:
            i += 1
    return out


def merge_ranges_u8(arr: bytearray, ignore_zero: bool = True, max_cp: int = 0x110000) -> list[tuple[int, int, int]]:
    out = []
    i = 0
    while i < max_cp:
        v = arr[i]
        if ignore_zero and v == 0:
            i += 1
            continue
        j = i + 1
        while j < max_cp and arr[j] == v:
            j += 1
        out.append((i, j - 1, v))
        i = j
    return out


def tag_u32(s: str) -> int:
    s4 = (s + "    ")[:4]
    return (ord(s4[0]) << 24) | (ord(s4[1]) << 16) | (ord(s4[2]) << 8) | ord(s4[3])


def main() -> None:
    ppucd_path = Path(sys.argv[1])
    out_path = Path(sys.argv[2])

    MAX_CP = 0x110000
    is_cf = bytearray(MAX_CP)
    is_mark = bytearray(MAX_CP)
    is_so = bytearray(MAX_CP)
    ccc_arr = bytearray(MAX_CP)
    jt_arr = bytearray(MAX_CP)
    vo_upright = bytearray(MAX_CP)
    script_arr = bytearray(MAX_CP)

    script_tags: list[str] = ["DFLT", "Zyyy", "Zinh", "latn", "arab", "deva", "hani", "kana", "hang"]
    script_to_idx: dict[str, int] = {t: i for i, t in enumerate(script_tags)}

    def get_script_id(sc: str) -> int:
        ot = OT_SCRIPT_MAP.get(sc)
        if ot is None:
            ot = sc.lower()[:4].ljust(4)
        if ot not in script_to_idx:
            script_to_idx[ot] = len(script_tags)
            script_tags.append(ot)
        return script_to_idx[ot]

    mirrors: dict[int, int] = {}
    nfc_pairs: list[tuple[int, int, int]] = []
    deva_cat = [0] * 128

    defaults: dict[str, str] = {}
    block_props: dict[str, str] = {}
    block_range = (-1, -1)

    def apply_props(c0: int, c1: int, p: dict[str, str], is_single: bool) -> None:
        gc = p.get("gc", "Cn")
        sc = p.get("sc", "Zzzz")
        sid = get_script_id(sc)
        ccc = int(p.get("ccc", "0"))
        jt_s = p.get("jt")
        if jt_s is None:
            jt = 5 if gc in ("Mn", "Me", "Cf") else 0
        else:
            jt = JT_ENUM.get(jt_s, 0)
        vo = p.get("vo", "R")
        vo_u = 1 if vo in ("U", "Tu") else 0

        cf_v = 1 if gc == "Cf" else 0
        mk_v = 1 if gc in ("Mn", "Mc", "Me") else 0
        so_v = 1 if gc == "So" else 0

        span = c1 - c0 + 1
        if cf_v:
            is_cf[c0 : c1 + 1] = b"\x01" * span
        else:
            is_cf[c0 : c1 + 1] = b"\x00" * span
        if mk_v:
            is_mark[c0 : c1 + 1] = b"\x01" * span
        else:
            is_mark[c0 : c1 + 1] = b"\x00" * span
        if so_v:
            is_so[c0 : c1 + 1] = b"\x01" * span
        else:
            is_so[c0 : c1 + 1] = b"\x00" * span
        if ccc:
            ccc_arr[c0 : c1 + 1] = bytes([ccc]) * span
        else:
            ccc_arr[c0 : c1 + 1] = b"\x00" * span
        if jt:
            jt_arr[c0 : c1 + 1] = bytes([jt]) * span
        else:
            jt_arr[c0 : c1 + 1] = b"\x00" * span
        if vo_u:
            vo_upright[c0 : c1 + 1] = b"\x01" * span
        else:
            vo_upright[c0 : c1 + 1] = b"\x00" * span
        script_arr[c0 : c1 + 1] = bytes([sid]) * span

        if is_single:
            bmg = p.get("bmg")
            if bmg and bmg != "<code point>":
                mirrors[c0] = int(bmg, 16)
            dt = p.get("dt", "None")
            comp_ex = p.get("Comp_Ex", "0") == "1"
            dm = p.get("dm", "<code point>")
            if dt == "Can" and not comp_ex and dm != "<code point>":
                parts = dm.split()
                if len(parts) == 2:
                    nfc_pairs.append((int(parts[0], 16), int(parts[1], 16), c0))
            if 0x0900 <= c0 <= 0x097F:
                insc = INSC_ENUM.get(p.get("InSC", "Other"), 0)
                inpc = INPC_ENUM.get(p.get("InPC", "NA"), 0)
                deva_cat[c0 - 0x0900] = (inpc << 4) | (insc & 0x0F)

    with ppucd_path.open("r", encoding="utf-8") as fp:
        for raw in fp:
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split(";")
            kind = parts[0]
            if kind == "defaults":
                c0, c1 = parse_range(parts[1])
                defaults = parse_props(parts[2:], {})
                apply_props(c0, c1, defaults, False)
            elif kind == "block":
                c0, c1 = parse_range(parts[1])
                block_range = (c0, c1)
                block_props = parse_props(parts[2:], defaults)
                apply_props(c0, c1, block_props, False)
            elif kind in ("cp", "unassigned"):
                c0, c1 = parse_range(parts[1])
                base = block_props if (block_range[0] <= c0 and c1 <= block_range[1]) else defaults
                p = parse_props(parts[2:], base)
                apply_props(c0, c1, p, c0 == c1 and kind == "cp")

    cf_ranges = merge_ranges_bool(is_cf)
    mark_ranges = merge_ranges_bool(is_mark)
    so_ranges = merge_ranges_bool(is_so)
    vo_ranges = merge_ranges_bool(vo_upright)
    ccc_ranges = merge_ranges_u8(ccc_arr, ignore_zero=True)
    jt_ranges = merge_ranges_u8(jt_arr, ignore_zero=True)
    sc_ranges = merge_ranges_u8(script_arr, ignore_zero=True)
    nfc_pairs.sort(key=lambda t: (t[0], t[1]))
    mirror_items = sorted(mirrors.items())

    assert len(script_tags) <= 255, f"too many scripts: {len(script_tags)}"

    lines = [
        "/* Auto-generated by tools/gen_unicode_data.py from Unicode 18.0.0 ppucd.txt. */",
        "/* Pure C11 read-only tables; zero heap allocations. */",
        "",
        "typedef struct { uint32_t first, last; } XF_UcdRange;",
        "typedef struct { uint32_t first, last; uint8_t val; } XF_UcdRangeVal;",
        "typedef struct { uint32_t from, to; } XF_UcdPair;",
        "typedef struct { uint32_t a, b, composed; } XF_UcdNfc;",
        "",
    ]

    def emit_ranges(name: str, items: list[tuple[int, int]]) -> None:
        lines.append(f"static const XF_UcdRange {name}[{len(items)}] = {{")
        for i in range(0, len(items), 4):
            chunk = ", ".join(f"{{0x{a:04X}u,0x{b:04X}u}}" for a, b in items[i : i + 4])
            lines.append(f"    {chunk},")
        lines.append("};\n")

    def emit_range_vals(name: str, items: list[tuple[int, int, int]]) -> None:
        lines.append(f"static const XF_UcdRangeVal {name}[{len(items)}] = {{")
        for i in range(0, len(items), 4):
            chunk = ", ".join(f"{{0x{a:04X}u,0x{b:04X}u,{v}u}}" for a, b, v in items[i : i + 4])
            lines.append(f"    {chunk},")
        lines.append("};\n")

    emit_ranges("xf_ucd_cf_ranges", cf_ranges)
    emit_ranges("xf_ucd_mark_ranges", mark_ranges)
    emit_ranges("xf_ucd_so_ranges", so_ranges)
    emit_ranges("xf_ucd_vo_upright_ranges", vo_ranges)
    emit_range_vals("xf_ucd_ccc_ranges", ccc_ranges)
    emit_range_vals("xf_ucd_jt_ranges", jt_ranges)
    emit_range_vals("xf_ucd_script_ranges", sc_ranges)

    lines.append(f"static const uint32_t xf_ucd_script_tags[{len(script_tags)}] = {{")
    for i in range(0, len(script_tags), 6):
        chunk = ", ".join(f"0x{tag_u32(t):08X}u /* {t} */" for t in script_tags[i : i + 6])
        lines.append(f"    {chunk},")
    lines.append("};\n")

    lines.append(f"static const XF_UcdPair xf_ucd_mirrors[{len(mirror_items)}] = {{")
    for i in range(0, len(mirror_items), 4):
        chunk = ", ".join(f"{{0x{a:04X}u,0x{b:04X}u}}" for a, b in mirror_items[i : i + 4])
        lines.append(f"    {chunk},")
    lines.append("};\n")

    lines.append(f"static const XF_UcdNfc xf_ucd_nfc[{len(nfc_pairs)}] = {{")
    for i in range(0, len(nfc_pairs), 3):
        chunk = ", ".join(f"{{0x{a:04X}u,0x{b:04X}u,0x{c:04X}u}}" for a, b, c in nfc_pairs[i : i + 3])
        lines.append(f"    {chunk},")
    lines.append("};\n")

    lines.append("static const uint8_t xf_ucd_deva_cat[128] = {")
    for i in range(0, 128, 16):
        chunk = ", ".join(f"0x{v:02X}u" for v in deva_cat[i : i + 16])
        lines.append(f"    {chunk},")
    lines.append("};\n")

    out_path.write_text("\n".join(lines), encoding="utf-8")
    print(
        f"Generated {out_path}: cf={len(cf_ranges)} mark={len(mark_ranges)} so={len(so_ranges)} "
        f"ccc={len(ccc_ranges)} jt={len(jt_ranges)} scripts={len(script_tags)}/{len(sc_ranges)} "
        f"mirrors={len(mirror_items)} nfc={len(nfc_pairs)} bytes={out_path.stat().st_size}"
    )


if __name__ == "__main__":
    main()
