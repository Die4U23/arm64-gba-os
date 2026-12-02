"""Compare the guest's visible 2x bitmap font with a captured 480x320 RGB scanout."""
from functools import cache
from pathlib import Path
import re


@cache
def font():
    source = (Path(__file__).resolve().parents[1] / "app/input/hotkey.c").read_text()
    alphabet = re.search(r'\balphabet\[\]\s*=\s*"([^"]+)"', source)
    glyphs = re.search(r'\bglyph\[\]\[5\]\s*=\s*\{(.*?)\};', source, re.S)
    if not alphabet or not glyphs:
        raise ValueError("cannot read the guest HUD font in app/input/hotkey.c")
    rows = [tuple(int(bits) for bits in glyph.split(","))
            for glyph in re.findall(r"\{([^{}]+)\}", glyphs[1])]
    if any(len(glyph) != 5 or any(bits < 0 or bits > 7 for bits in glyph) for glyph in rows):
        raise ValueError("expected five 3-bit rows per guest HUD character")
    return dict(zip(alphabet[1], rows, strict=True))


def check_notice(pixels, label, text):
    """Check every lit and unlit subpixel, the letter spacing, and the bar margins."""
    glyphs = font()
    letters = text.upper()
    if any(letter not in glyphs for letter in letters):
        raise ValueError(f"{label}: unknown glyph in expected HUD text {text!r}")
    background, foreground = bytes((16, 24, 32)), bytes((255, 255, 255))
    width = 8 + 8 * len(letters)
    for y in range(18):
        for x in range(width):
            index, column = divmod(x - 4, 8)
            color = background
            if 0 <= index < len(letters) and 4 <= y < 14 and column < 6:
                bits = glyphs[letters[index]][(y - 4) // 2]
                if bits & (4 >> (column // 2)):
                    color = foreground
            offset = 3 * (480 * y + x)
            if pixels[offset:offset + 3] != color:
                raise ValueError(f"{label}: HUD {text!r} differs at pixel ({x},{y})")
    # A shorter expected prefix can match the glyphs and margins above. The
    # solid top and bottom borders continue eight more pixels per extra letter.
    if width + 8 <= 480 and all(
        pixels[3*(480*y+width):3*(480*y+width+8)] == background * 8
        for y in (0, 1, 2, 3, 14, 15, 16, 17)
    ):
        raise ValueError(f"{label}: HUD bar extends past expected text {text!r}")
