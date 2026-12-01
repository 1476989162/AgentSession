"""
把 AgentSession TUI 的 --snapshot-ansi 输出渲染成 PNG 截图。

要点：
1. 终端里中文占 2 格，ASCII 占 1 格。为还原真实排版，用双字体混排：
   Consolas 负责 ASCII（每格 11px），微软雅黑负责 CJK（每格 22px = 2 格）。
2. 解析 ANSI 256 色 SGR 序列（38;5;N / 48;5;N / 1 粗体 / 0 复位）。
3. 背景铺满整行，模拟终端整行着色。

用法：
    python tools/render_tui_png.py <input.txt> <output.png> [--title "标题"]
"""
import sys
import re
from PIL import Image, ImageDraw, ImageFont

# ---- 字体配置（比例精确 2:1，见 tools/README 说明）----
ASCII_FONT_PATH = r"C:\Windows\Fonts\consola.ttf"
ASCII_FONT_SIZE = 20          # advance = 11px
CJK_FONT_PATH = r"C:\Windows\Fonts\msyh.ttc"
CJK_FONT_SIZE = 22            # advance = 22px
BOLD_ASCII_FONT_PATH = r"C:\Windows\Fonts\consolab.ttf"

CELL_W = 11                   # 一个 ASCII 格宽（Consolas 20pt 的 advance）
CELL_H = 24                   # 行高
PAD_X = 18
PAD_Y = 14
TITLE_H = 36                  # 顶部标题栏高度

# ---- 256 色转 RGB ----
def build_palette():
    pal = []
    # 0-15 系统色（xterm 默认近似）
    base = [
        (0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0),
        (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
        (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0),
        (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255),
    ]
    pal.extend(base)
    # 16-231 6x6x6 色立方
    steps = [0, 95, 135, 175, 215, 255]
    for r in steps:
        for g in steps:
            for b in steps:
                pal.append((r, g, b))
    # 232-255 灰阶
    for i in range(24):
        v = 8 + i * 10
        pal.append((v, v, v))
    return pal


PALETTE = build_palette()


def color256(idx):
    if 0 <= idx < len(PALETTE):
        return PALETTE[idx]
    return (255, 255, 255)


# ---- ANSI 解析 ----
SGR_RE = re.compile(r'\x1b\[([0-9;]*)m')


def parse_ansi_line(line):
    """把一行拆成 [(text, fg, bg, bold, underline)]"""
    segs = []
    fg, bg, bold, underline = None, None, False, False
    pos = 0
    for m in SGR_RE.finditer(line):
        if m.start() > pos:
            segs.append((line[pos:m.start()], fg, bg, bold, underline))
        params = m.group(1)
        codes = [int(x) for x in params.split(';') if x != ''] if params else [0]
        i = 0
        while i < len(codes):
            c = codes[i]
            if c == 0:
                fg, bg, bold, underline = None, None, False, False
            elif c == 1:
                bold = True
            elif c == 22:
                bold = False
            elif c == 4:
                underline = True
            elif c == 24:
                underline = False
            elif c == 39:
                fg = None
            elif c == 49:
                bg = None
            elif c == 38 and i + 2 < len(codes) and codes[i + 1] == 5:
                fg = color256(codes[i + 2])
                i += 2
            elif c == 48 and i + 2 < len(codes) and codes[i + 1] == 5:
                bg = color256(codes[i + 2])
                i += 2
            i += 1
        pos = m.end()
    if pos < len(line):
        segs.append((line[pos:], fg, bg, bold, underline))
    return segs


def is_wide(ch):
    """是否宽字符（占 2 格）"""
    o = ord(ch)
    if o < 0x1100:
        return False
    if (0x1100 <= o <= 0x115F or 0x2E80 <= o <= 0x303E or
        0x3041 <= o <= 0x33FF or 0x3400 <= o <= 0x4DBF or
        0x4E00 <= o <= 0x9FFF or 0xA000 <= o <= 0xA4CF or
        0xAC00 <= o <= 0xD7A3 or 0xF900 <= o <= 0xFAFF or
        0xFE30 <= o <= 0xFE6F or 0xFF00 <= o <= 0xFF60 or
        0xFFE0 <= o <= 0xFFE6 or 0x1F300 <= o <= 0x1F64F or
        0x1F900 <= o <= 0x1F9FF or 0x20000 <= o <= 0x3FFFD):
        return True
    return False


def ink_count(font, ch):
    """返回掩码里的墨迹像素数"""
    try:
        m = font.getmask(ch)
        if m.size[0] == 0 or m.size[1] == 0:
            return 0
        return sum(1 for b in bytes(m) if b != 0)
    except Exception:
        return 0


_INK = {}

# Consolas 20pt 对缺失字符会画一个「替代方框」，其墨迹量恒为 91。
# 粗体（consolab）同尺寸下的方框墨迹量不同，需要分别识别。
CONSOLA_MISSING_INK = {91}


def _probe_missing_ink():
    """探测各字体对缺失字符的"方框墨迹量"，动态加入特征集合"""
    # 用一个几乎肯定不在字体里的码点（埃塞俄比亚文）来探测
    probes = [0x1200, 0x1300, 0x1680]
    for fp, size in [(ASCII_FONT_PATH, ASCII_FONT_SIZE),
                     (BOLD_ASCII_FONT_PATH, ASCII_FONT_SIZE)]:
        try:
            f = ImageFont.truetype(fp, size)
        except Exception:
            continue
        for cp in probes:
            v = ink_count(f, chr(cp))
            if v > 0:
                CONSOLA_MISSING_INK.add(v)


def has_real_glyph(font, ch, reference_font):
    """判断 font 是否真的能画出 ch。

    等宽字体对缺失字符会画替代方框（墨迹量固定），与真实字形难以靠
    "墨迹多少"区分，因此：
      1) 墨迹为 0                 → 缺字形
      2) 墨迹命中方框特征值       → 缺字形
      3) 与参考字体墨迹量对比偏少 → 缺字形
    """
    key = (id(font), ch)
    if key in _INK:
        return _INK[key]

    mine = ink_count(font, ch)
    if mine == 0:
        _INK[key] = False
        return False
    if mine in CONSOLA_MISSING_INK:
        _INK[key] = False
        return False

    ref = ink_count(reference_font, ch)
    if ref == 0:
        _INK[key] = True
        return True

    ok = mine >= ref * 0.55
    _INK[key] = ok
    return ok


def render(lines, out_path, title=None):
    _probe_missing_ink()

    # 计算画布尺寸
    max_cells = 0
    for ln in lines:
        cells = sum(2 if is_wide(ch) else 1 for ch in strip_ansi(ln))
        max_cells = max(max_cells, cells)
    if max_cells == 0:
        max_cells = 80

    W = PAD_X * 2 + max_cells * CELL_W
    H = PAD_Y * 2 + len(lines) * CELL_H + (TITLE_H if title else 0)

    img = Image.new("RGB", (W, H), (24, 26, 30))
    draw = ImageDraw.Draw(img)

    f_ascii = ImageFont.truetype(ASCII_FONT_PATH, ASCII_FONT_SIZE)
    f_ascii_b = ImageFont.truetype(BOLD_ASCII_FONT_PATH, ASCII_FONT_SIZE)
    f_cjk = ImageFont.truetype(CJK_FONT_PATH, CJK_FONT_SIZE)
    # 符号回退字体：Segoe UI Symbol 覆盖几何图形/箭头/省略号最全
    try:
        f_sym = ImageFont.truetype(r"C:\Windows\Fonts\seguisym.ttf", 20)
    except Exception:
        f_sym = f_cjk

    _cache = {}

    def pick(ch, bold):
        key = (ch, bold)
        if key in _cache:
            return _cache[key]
        cand = f_ascii_b if bold else f_ascii
        if is_wide(ch):
            res = f_cjk
        elif has_real_glyph(cand, ch, f_cjk):
            res = cand
        elif has_real_glyph(f_sym, ch, f_cjk):
            res = f_sym
        else:
            res = f_cjk
        _cache[key] = res
        return res

    y0 = PAD_Y

    # 标题栏
    if title:
        draw.rectangle([0, 0, W, TITLE_H], fill=(38, 41, 47))
        for i, c in enumerate([(255, 95, 86), (255, 189, 46), (39, 201, 63)]):
            cx = 16 + i * 18
            draw.ellipse([cx, TITLE_H // 2 - 5, cx + 10, TITLE_H // 2 + 5], fill=c)
        tx = 74
        for ch in title:
            f = pick(ch, False)
            draw.text((tx, TITLE_H // 2), ch, font=f, fill=(200, 205, 212), anchor="lm")
            tx += CELL_W * (2 if is_wide(ch) else 1)
        y0 += TITLE_H

    for row, raw in enumerate(lines):
        y = y0 + row * CELL_H
        segs = parse_ansi_line(raw)

        total_cells = sum(2 if is_wide(ch) else 1 for ch in strip_ansi(raw))
        if total_cells < max_cells:
            total_cells = max_cells

        line_bg = None
        for _, _, bg, _, _ in segs:
            if bg:
                line_bg = bg
        if line_bg:
            draw.rectangle([PAD_X, y, PAD_X + total_cells * CELL_W, y + CELL_H], fill=line_bg)

        # 基线：让字形垂直居中于行高
        baseline = y + (CELL_H + ASCII_FONT_SIZE) // 2 - 2

        x = PAD_X
        for text, fg, bg, bold, underline in segs:
            if bg:
                seg_cells = sum(2 if is_wide(ch) else 1 for ch in text)
                draw.rectangle([x, y, x + seg_cells * CELL_W, y + CELL_H], fill=bg)

            color = fg if fg else (212, 216, 222)
            for ch in text:
                if ch == '\r':
                    continue
                cells = 2 if is_wide(ch) else 1
                f = pick(ch, bold)
                if f is f_ascii or f is f_ascii_b:
                    draw.text((x, baseline), ch, font=f, fill=color, anchor="ls")
                else:
                    draw.text((x + cells * CELL_W / 2, baseline), ch, font=f, fill=color,
                              anchor="ms")
                if underline:
                    uy = baseline + 2
                    draw.line([x, uy, x + cells * CELL_W - 1, uy], fill=color, width=1)
                x += cells * CELL_W

    img.save(out_path)
    return W, H


def strip_ansi(s):
    return SGR_RE.sub('', s)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    title = None
    if '--title' in sys.argv:
        title = sys.argv[sys.argv.index('--title') + 1]
        args = [a for a in args if a != title]

    if len(args) < 2:
        print(__doc__)
        return 1

    src, dst = args[0], args[1]
    with open(src, 'r', encoding='utf-8', errors='replace') as f:
        lines = f.read().replace('\r\n', '\n').split('\n')
    # 去掉末尾空行
    while lines and lines[-1].strip() == '':
        lines.pop()

    W, H = render(lines, dst, title)
    print("rendered %s -> %s (%dx%d, %d lines)" % (src, dst, W, H, len(lines)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
