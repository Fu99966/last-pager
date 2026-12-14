"""Synthetic speech previews only. No microphone, network or serial device."""
from pathlib import Path

import pytest

Image = pytest.importorskip("PIL.Image")
from pager_text import FONT, _layout, _pack, render


def test_page_order_and_polarity():
    image = Image.new("1", (128, 64))
    for pos in [(0, 0), (0, 7), (1, 8), (127, 63)]:
        image.putpixel(pos, 1)
    expected = bytearray(1024)
    expected[0], expected[129], expected[-1] = 0x81, 1, 0x80
    assert _pack(image) == bytes(expected)
    assert render(" \n\t ") == bytes(1024)


def test_wrap_and_limit():
    for n in range(1, 42):
        text = ("春夏秋冬" * 11)[:n]
        size, lines = _layout(text)
        assert 1 <= len(lines) <= 4
        assert all(0 < len(line) * size <= 128 for line in lines)
        assert "".join(lines) == (text if n <= 32 else text[:31] + "…")
    assert _layout("我到家了，早点睡")[1] == ["我到家了，", "早点睡"]
    assert _layout("想你")[0] > _layout("今晚一起吃饭吧")[0] > _layout("早" * 32)[0]


@pytest.mark.skipif(not Path(FONT).exists(), reason="macOS Heiti SC font required")
def test_chinese_preview():
    text = "今天想和你一起去公园看花，阳光很好，记得带上你喜欢的那把小花伞吧。"
    frame = render(text)
    assert isinstance(frame, bytes) and len(frame) == 1024
    assert frame == render(text[:31] + "…")
    assert frame != render(text[:32])
    for offset in range(0, 1024, 256):
        assert any(frame[offset:offset+256])
    assert render("我到家了") != render("我到站了")
    short = render("  想你\n")
    assert short == render("想你")
    lit = [(x, y) for x in range(128) for y in range(64)
           if short[(y >> 3) * 128 + x] & (1 << (y % 8))]
    xs, ys = zip(*lit)
    assert max(ys) - min(ys) > 36
    assert abs(min(xs) + max(xs) - 127) <= 2
    assert abs(min(ys) + max(ys) - 63) <= 2
