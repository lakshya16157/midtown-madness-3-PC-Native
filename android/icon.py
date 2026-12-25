"""The home-screen icon, made from the game's own pictures: the title image in default.xbe (what the Xbox
dashboard shows) under the game's logo. python3 icon.py default.xbe logo.png <res folder>. The pictures are
the game's, so they are made at build time and never kept in the repository."""
import io, struct, sys
from pathlib import Path
from PIL import Image, ImageFilter, ImageDraw


def title_image(path):
    d = Path(path).read_bytes()
    base, (count, at) = struct.unpack_from("<I", d, 0x104)[0], struct.unpack_from("<II", d, 0x11C)
    for i in range(count):
        q = struct.unpack_from("<6I", d, at - base + i * 56)
        if d[q[5] - base:q[5] - base + 9] == b"$$XTIMAGE":
            b = d[q[3]:q[3] + q[4]]
            start, fmt = struct.unpack_from("<I", b, 8)[0], struct.unpack_from("<I", b, 24)[0]
            w, h = 1 << (fmt >> 20 & 15), 1 << (fmt >> 24 & 15)
            head = (b"DDS " + struct.pack("<7I", 124, 0x1007, h, w, 0, 0, 1) + bytes(44) +
                    struct.pack("<II4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0))
            return Image.open(io.BytesIO(head + b[start:])).convert("RGB")
    raise SystemExit("no title image in the XBE")


def main():
    xbe, logo, res = sys.argv[1], Image.open(sys.argv[2]).convert("RGBA"), Path(sys.argv[3])
    n = 432                                     # 108 dp at xxxhdpi; launchers show the middle 288
    pic = title_image(xbe).crop((2, 2, 126, 126))
    inner = pic.resize((336, 336), Image.LANCZOS).filter(ImageFilter.UnsharpMask(2, 60, 2))
    back = pic.resize((n, n), Image.LANCZOS).filter(ImageFilter.GaussianBlur(14))
    fade = Image.new("L", (336, 336), 0)
    ImageDraw.Draw(fade).rectangle((16, 16, 319, 319), fill=255)
    back.paste(inner, (48, 62), fade.filter(ImageFilter.GaussianBlur(8)))
    logo = logo.crop(logo.getbbox())
    w = 250
    logo = logo.resize((w, round(logo.height * w / logo.width)), Image.LANCZOS)
    front = Image.new("RGBA", (n, n))
    shade = Image.new("RGBA", (n, n))
    at = ((n - w) // 2, 108)
    shade.paste((0, 0, 0, 170), at, logo.getchannel("A"))
    front = Image.alpha_composite(shade.filter(ImageFilter.GaussianBlur(6)), front)
    front.alpha_composite(logo, at)
    out = res / "drawable-nodpi"
    out.mkdir(parents=True, exist_ok=True)
    back.save(out / "icon_back.png")
    front.save(out / "icon_front.png")
    v = res / "drawable-anydpi-v26"
    v.mkdir(parents=True, exist_ok=True)
    (v / "icon.xml").write_text('<?xml version="1.0" encoding="utf-8"?>\n<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
                                '    <background android:drawable="@drawable/icon_back" />\n    <foreground android:drawable="@drawable/icon_front" />\n</adaptive-icon>\n')


if __name__ == "__main__":
    main()
