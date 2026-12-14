"""Render a local Mandarin preview in the same page order as pager::Canvas."""
from functools import lru_cache

from PIL import Image, ImageDraw, ImageFont

WIDTH, HEIGHT = 128, 64
FONT = "/System/Library/Fonts/STHeiti Medium.ttc"
# Rows, columns and font size. Keep the line gap even on a full four-line page.
SIZES = ((1, 2, 48), (1, 3, 40), (1, 4, 30), (2, 4, 28), (2, 5, 24),
         (2, 6, 20), (3, 6, 19), (3, 7, 17), (3, 8, 16), (4, 8, 15))
STOPS = '。！？…，、；：,.!?:;”’）》】'


@lru_cache(maxsize=10)
def _font(size):
    # Index 1 is Heiti SC. The default face uses traditional Chinese glyphs.
    return ImageFont.truetype(FONT, size, index=1)


def _layout(text):
    if len(text) > 32:
        text = text[:31].rstrip() + '…'
    for rows, cols, size in SIZES:
        if rows * cols < len(text):
            continue
        lines, rest = [], text
        for n in range(rows, 1, -1):
            if len(rest) < 2:
                break
            # Balance the remaining lines and favour a pause over a mid-word break.
            lo = max(1, len(rest) - cols * (n - 1))
            hi = min(cols, len(rest) - 1)
            def score(i):
                awkward = rest[i] in STOPS or rest[i-1] in '“‘（《【'
                pause = rest[i-1] in STOPS or rest[i].isspace()
                return (awkward, abs(i - len(rest) / n) - 1.1 * pause, -i)
            cut = min(range(lo, hi + 1), key=score)
            if score(cut)[0] and size > 15:
                break
            lines.append(rest[:cut].strip())
            rest = rest[cut:].lstrip()
        if len(rest) <= cols:
            return size, lines + ([rest] if rest else [])


def _pack(image):
    pixels = image.load()
    frame = bytearray(WIDTH * HEIGHT // 8)
    for y in range(HEIGHT):
        base = (y // 8) * WIDTH
        mask = 1 << (y % 8)
        for x in range(WIDTH):
            if pixels[x, y]:
                frame[base + x] |= mask
    return bytes(frame)


def render(text: str) -> bytes:
    """Return exactly 1024 bytes, bit 0 on the top row of each eight-row page."""
    text = ' '.join(text.split())
    if not text:
        return bytes(1024)
    size, lines = _layout(text)
    canvas = Image.new('L', (WIDTH, HEIGHT))
    for row, line in enumerate(lines):
        slot = (row + 1) * HEIGHT // len(lines) - row * HEIGHT // len(lines)
        font = _font(size)
        left, top, right, bottom = font.getbbox(line)
        gray = Image.new('L', (right - left, bottom - top))
        ImageDraw.Draw(gray).text((-left, -top), line, font=font, fill=255)
        if not gray.getbbox():
            continue
        glyphs = gray.crop(gray.getbbox())
        glyphs.thumbnail((WIDTH, slot - 1), Image.Resampling.LANCZOS)
        x = (WIDTH - glyphs.width) // 2
        y = row * HEIGHT // len(lines) + (slot - glyphs.height) // 2
        canvas.paste(glyphs, (x, y))
    # Threshold without dithering. Dither patterns obscure strokes on a 1-bit panel.
    return _pack(canvas.point(lambda value: 255 if value >= 108 else 0))
