import os
from PIL import Image, ImageDraw, ImageFont

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT_PATH = r"C:\Windows\Fonts\HarmonyOS_Sans_SC_Bold.ttf"
OUT_H = os.path.join(BASE_DIR, "lib", "CustomFonts", "CustomFonts.h")
OUT_C = os.path.join(BASE_DIR, "lib", "CustomFonts", "CustomFonts.c")

ASCII_CHARS = "".join(chr(c) for c in range(0x20, 0x7F))
SYMBOLS = "°℃·"
CN_CHARS = (
    "正在连接配网模式手机热点浏览器访问升级固件完成即将重启"
    "软路由失败请检查配置或网络保存成功日夜自动亮度上下行"
    "内存温度端口地址密码账号秒分时周天一二三四五六已断线"
    "免支持无中未等待超错误恢复"
    "时钟网速详情极亮适微息屏开启关闭轮播单击双击长按触控"
    "代理直连总可用信号峰值测试页常锁定手动当前在线离线"
    "间监控目标状态占用核心使本综合大专注系统面立刷"
)

BIG_CLOCK_CHARS = " 0123456789:.-%MKGbpBs/°C"

def make_charset(include_cn=False):
    chars = set(ASCII_CHARS + SYMBOLS + (CN_CHARS if include_cn else ""))
    return sorted(ord(c) for c in chars)

def pack_4bpp(img_l):
    """Pack a grayscale (0..255) PIL Image into LVGL 4-bpp continuous nibble stream."""
    pixels = list(img_l.getdata())
    nibbles = [(p * 15 + 127) // 255 for p in pixels]
    if len(nibbles) % 2 == 1:
        nibbles.append(0)
    out = bytearray()
    for i in range(0, len(nibbles), 2):
        out.append((nibbles[i] << 4) | nibbles[i + 1])
    return bytes(out)

def build_ttf_font(var_name, px_size, codepoints):
    font = ImageFont.truetype(FONT_PATH, px_size)
    ascent, descent = font.getmetrics()
    if descent < 0:
        descent = -descent
    line_height = ascent + descent
    base_line = descent

    bitmap_pool = bytearray()
    glyph_entries = []
    valid_cps = []

    canvas_w = px_size * 3 + 16
    canvas_h = line_height * 2 + 16
    origin_x = 8
    origin_y = 8  # top of line is origin_y; baseline is origin_y + ascent

    for cp in codepoints:
        ch = chr(cp)
        adv_float = font.getlength(ch)
        adv_w = max(1, int(round(adv_float)))

        img = Image.new("L", (canvas_w, canvas_h), 0)
        draw = ImageDraw.Draw(img)
        draw.text((origin_x, origin_y), ch, fill=255, font=font)
        bbox = img.getbbox()

        if bbox is None:
            # Whitespace
            glyph_entries.append({
                "cp": cp,
                "bitmap_index": len(bitmap_pool),
                "adv_w": adv_w,
                "box_w": 0,
                "box_h": 0,
                "ofs_x": 0,
                "ofs_y": 0,
            })
            valid_cps.append(cp)
            continue

        x0, y0, x1, y1 = bbox
        cropped = img.crop((x0, y0, x1, y1))
        box_w = x1 - x0
        box_h = y1 - y0
        ofs_x = x0 - origin_x
        top_rel = y0 - origin_y
        bot_rel = top_rel + box_h
        ofs_y = ascent - bot_rel

        packed = pack_4bpp(cropped)
        bmp_idx = len(bitmap_pool)
        bitmap_pool.extend(packed)

        glyph_entries.append({
            "cp": cp,
            "bitmap_index": bmp_idx,
            "adv_w": adv_w,
            "box_w": box_w,
            "box_h": box_h,
            "ofs_x": ofs_x,
            "ofs_y": ofs_y,
        })
        valid_cps.append(cp)

    return {
        "name": var_name,
        "line_height": line_height,
        "base_line": base_line,
        "bitmap": bytes(bitmap_pool),
        "glyphs": glyph_entries,
        "codepoints": valid_cps,
    }

def draw_supersampled_icon(kind, size=16, scale=4):
    S = size * scale
    img = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(img)

    if kind == "upload":
        # Sleek upward arrow + bottom tray
        # Arrow head triangle
        d.polygon([(S*0.50, S*0.08), (S*0.16, S*0.44), (S*0.84, S*0.44)], fill=255)
        # Arrow shaft
        d.rectangle([S*0.39, S*0.38, S*0.61, S*0.72], fill=255)
        # Bottom tray
        d.rectangle([S*0.14, S*0.82, S*0.86, S*0.93], fill=255)
        d.rectangle([S*0.14, S*0.66, S*0.25, S*0.93], fill=255)
        d.rectangle([S*0.75, S*0.66, S*0.86, S*0.93], fill=255)
    elif kind == "download":
        # Sleek downward arrow + bottom tray
        d.rectangle([S*0.39, S*0.08, S*0.61, S*0.46], fill=255)
        d.polygon([(S*0.50, S*0.74), (S*0.16, S*0.38), (S*0.84, S*0.38)], fill=255)
        # Bottom tray
        d.rectangle([S*0.14, S*0.82, S*0.86, S*0.93], fill=255)
        d.rectangle([S*0.14, S*0.66, S*0.25, S*0.93], fill=255)
        d.rectangle([S*0.75, S*0.66, S*0.86, S*0.93], fill=255)
    elif kind == "moon":
        # Crescent moon
        d.ellipse([S*0.14, S*0.12, S*0.86, S*0.88], fill=255)
        d.ellipse([S*0.34, S*0.06, S*0.98, S*0.74], fill=0)
    elif kind == "sun":
        # Sun circle + rays
        d.ellipse([S*0.27, S*0.27, S*0.73, S*0.73], fill=255)
        import math
        for deg in range(0, 360, 45):
            rad = math.radians(deg)
            x1 = S*0.5 + math.cos(rad)*S*0.32
            y1 = S*0.5 + math.sin(rad)*S*0.32
            x2 = S*0.5 + math.cos(rad)*S*0.46
            y2 = S*0.5 + math.sin(rad)*S*0.46
            d.line([(x1, y1), (x2, y2)], fill=255, width=max(2, int(S*0.09)))
    elif kind == "wifi":
        # Wi-Fi arcs + dot
        d.pieslice([S*0.04, S*0.16, S*0.96, S*1.08], 225, 315, fill=255)
        d.pieslice([S*0.16, S*0.28, S*0.84, S*0.96], 220, 320, fill=0)
        d.pieslice([S*0.24, S*0.38, S*0.76, S*0.90], 225, 315, fill=255)
        d.pieslice([S*0.35, S*0.49, S*0.65, S*0.79], 220, 320, fill=0)
        d.ellipse([S*0.42, S*0.68, S*0.58, S*0.84], fill=255)

    small = img.resize((size, size), Image.Resampling.LANCZOS)
    return small

def build_icon_font(var_name="rm_icon_16"):
    icons = [
        (0xE001, "upload"),
        (0xE002, "download"),
        (0xE003, "moon"),
        (0xE004, "sun"),
        (0xE005, "wifi"),
    ]
    bitmap_pool = bytearray()
    glyph_entries = []
    valid_cps = []
    size = 16
    ascent = 14
    descent = 2

    for cp, kind in icons:
        im = draw_supersampled_icon(kind, size=size, scale=4)
        bbox = im.getbbox() or (0, 0, size, size)
        x0, y0, x1, y1 = bbox
        cropped = im.crop((x0, y0, x1, y1))
        box_w = x1 - x0
        box_h = y1 - y0
        packed = pack_4bpp(cropped)
        bmp_idx = len(bitmap_pool)
        bitmap_pool.extend(packed)
        glyph_entries.append({
            "cp": cp,
            "bitmap_index": bmp_idx,
            "adv_w": size,
            "box_w": box_w,
            "box_h": box_h,
            "ofs_x": x0,
            "ofs_y": ascent - y1,
        })
        valid_cps.append(cp)

    return {
        "name": var_name,
        "line_height": ascent + descent,
        "base_line": descent,
        "bitmap": bytes(bitmap_pool),
        "glyphs": glyph_entries,
        "codepoints": valid_cps,
    }

def format_byte_array(data, per_line=16):
    lines = []
    for i in range(0, len(data), per_line):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i:i+per_line])
        lines.append("    " + chunk)
    return ",\n".join(lines)

def main():
    fonts = [
        build_ttf_font("rm_font_12", 12, make_charset(include_cn=True)),
        build_ttf_font("rm_font_16", 16, make_charset(include_cn=True)),
        build_ttf_font("rm_font_22", 22, make_charset(include_cn=False)),
        build_ttf_font("rm_font_24", 24, make_charset(include_cn=False)),
        build_ttf_font("rm_font_48", 46, sorted(ord(c) for c in set(BIG_CLOCK_CHARS))),
        build_icon_font("rm_icon_16"),
    ]

    h_code = """#ifndef __CUSTOM_FONTS_H__
#define __CUSTOM_FONTS_H__

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern lv_font_t rm_font_12;
extern lv_font_t rm_font_16;
extern lv_font_t rm_font_22;
extern lv_font_t rm_font_24;
extern lv_font_t rm_font_48;
extern lv_font_t rm_icon_16;

/* UTF-8 encodings for U+E001 .. U+E005 */
#define RM_SYMBOL_UPLOAD    "\\xEE\\x80\\x81"
#define RM_SYMBOL_DOWNLOAD  "\\xEE\\x80\\x82"
#define RM_SYMBOL_MOON      "\\xEE\\x80\\x83"
#define RM_SYMBOL_SUN       "\\xEE\\x80\\x84"
#define RM_SYMBOL_WIFI      "\\xEE\\x80\\x85"

#ifdef __cplusplus
}
#endif

#endif /* __CUSTOM_FONTS_H__ */
"""

    c_parts = ["""/* Auto-generated PROGMEM 4-bpp Anti-Aliased Fonts for ESP8266 LVGL v7 */
#include "CustomFonts.h"
#include <Arduino.h>
#include <pgmspace.h>
#include <string.h>

typedef struct {
    uint32_t bitmap_index;
    uint8_t adv_w;
    uint8_t box_w;
    uint8_t box_h;
    int8_t ofs_x;
    int8_t ofs_y;
} rm_glyph_dsc_t;

typedef struct {
    const uint8_t *bitmap_progmem;
    const rm_glyph_dsc_t *glyphs_progmem;
    const uint16_t *codepoints_progmem;
    uint16_t glyph_count;
} rm_progmem_font_dsc_t;

static uint8_t s_glyph_ram_buf[768];

static int32_t rm_find_glyph_index(const rm_progmem_font_dsc_t *fdsc, uint32_t unicode_letter) {
    if (unicode_letter == '\\t') unicode_letter = ' ';
    if (unicode_letter > 0xFFFF) return -1;
    uint16_t target = (uint16_t)unicode_letter;
    int32_t low = 0;
    int32_t high = (int32_t)fdsc->glyph_count - 1;
    while (low <= high) {
        int32_t mid = (low + high) >> 1;
        uint16_t cp = pgm_read_word(&fdsc->codepoints_progmem[mid]);
        if (cp == target) return mid;
        if (cp < target) low = mid + 1;
        else high = mid - 1;
    }
    return -1;
}

static bool rm_font_get_glyph_dsc_cb(const lv_font_t *font, lv_font_glyph_dsc_t *dsc_out,
                                     uint32_t unicode_letter, uint32_t unicode_letter_next) {
    (void)unicode_letter_next;
    const rm_progmem_font_dsc_t *fdsc = (const rm_progmem_font_dsc_t *)font->dsc;
    int32_t idx = rm_find_glyph_index(fdsc, unicode_letter);
    if (idx < 0) return false;

    rm_glyph_dsc_t g;
    memcpy_P(&g, &fdsc->glyphs_progmem[idx], sizeof(rm_glyph_dsc_t));

    dsc_out->adv_w = g.adv_w;
    dsc_out->box_w = g.box_w;
    dsc_out->box_h = g.box_h;
    dsc_out->ofs_x = g.ofs_x;
    dsc_out->ofs_y = g.ofs_y;
    dsc_out->bpp = 4;
    return true;
}

static const uint8_t *rm_font_get_bitmap_cb(const lv_font_t *font, uint32_t unicode_letter) {
    const rm_progmem_font_dsc_t *fdsc = (const rm_progmem_font_dsc_t *)font->dsc;
    int32_t idx = rm_find_glyph_index(fdsc, unicode_letter);
    if (idx < 0) return NULL;

    rm_glyph_dsc_t g;
    memcpy_P(&g, &fdsc->glyphs_progmem[idx], sizeof(rm_glyph_dsc_t));

    uint32_t byte_len = ((uint32_t)g.box_w * (uint32_t)g.box_h + 1U) >> 1;
    if (byte_len == 0) {
        s_glyph_ram_buf[0] = 0;
        return s_glyph_ram_buf;
    }
    if (byte_len > sizeof(s_glyph_ram_buf)) {
        byte_len = sizeof(s_glyph_ram_buf);
    }
    memcpy_P(s_glyph_ram_buf, fdsc->bitmap_progmem + g.bitmap_index, byte_len);
    return s_glyph_ram_buf;
}
"""]

    total_flash = 0
    for f in fonts:
        name = f["name"]
        bmp = f["bitmap"]
        if len(bmp) == 0:
            bmp = b"\x00"
        cps = ", ".join(f"0x{cp:04X}" for cp in f["codepoints"])
        g_lines = []
        max_glyph_bytes = 0
        for g in f["glyphs"]:
            g_bytes = (g["box_w"] * g["box_h"] + 1) // 2
            if g_bytes > max_glyph_bytes:
                max_glyph_bytes = g_bytes
            g_lines.append(
                f"    {{ {g['bitmap_index']}U, {g['adv_w']}, {g['box_w']}, {g['box_h']}, {g['ofs_x']}, {g['ofs_y']} }}"
            )
        flash_bytes = len(bmp) + len(f["glyphs"]) * 12 + len(f["codepoints"]) * 2
        total_flash += flash_bytes
        print(f"{name}: {len(f['glyphs'])} glyphs, bitmap={len(bmp)} B, max_glyph={max_glyph_bytes} B, total_flash={flash_bytes} B")

        c_parts.append(f"""
/* ==================== {name} ==================== */
static const uint8_t {name}_bitmap[] PROGMEM = {{
{format_byte_array(bmp)}
}};

static const uint16_t {name}_codepoints[] PROGMEM = {{
    {cps}
}};

static const rm_glyph_dsc_t {name}_glyphs[] PROGMEM = {{
{",\\n".join(g_lines)}
}};

static rm_progmem_font_dsc_t {name}_dsc = {{
    .bitmap_progmem = {name}_bitmap,
    .glyphs_progmem = {name}_glyphs,
    .codepoints_progmem = {name}_codepoints,
    .glyph_count = {len(f['glyphs'])}
}};

lv_font_t {name} = {{
    .get_glyph_dsc = rm_font_get_glyph_dsc_cb,
    .get_glyph_bitmap = rm_font_get_bitmap_cb,
    .line_height = {f['line_height']},
    .base_line = {f['base_line']},
    .subpx = LV_FONT_SUBPX_NONE,
    .dsc = &{name}_dsc
}};
""")

    print(f"Total PROGMEM Flash across all custom fonts: {total_flash} bytes (~{total_flash/1024:.1f} KB), Static RAM: 512 bytes!")

    with open(OUT_H, "w", encoding="utf-8") as fh:
        fh.write(h_code)
    with open(OUT_C, "w", encoding="utf-8") as fc:
        fc.write("\n".join(c_parts).replace(",\\n", ",\n"))

if __name__ == "__main__":
    main()
