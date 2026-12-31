"""Makes every icon and the website's sharing image from the drawings in packaging/icons.

Usage: python tools/make_icons.py
Needs Pillow, and Edge, Chrome or Chromium to draw the SVG files.
"""
import io
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ICONS = ROOT / "packaging" / "icons"
SMALL_UP_TO = 32  # sizes that use small.svg

BROWSERS = [
    "msedge", "google-chrome", "chromium", "chrome",
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
]


def find_browser():
    for name in BROWSERS:
        path = shutil.which(name)
        if path:
            return path
    sys.exit("Edge, Chrome or Chromium is needed to draw the icons.")


def draw(browser, svg, width, height, changes=()):
    """The drawing as an image with a see-through background."""
    drawing = (ICONS / svg).read_text(encoding="utf-8")
    for old, new in changes:
        if old not in drawing:
            sys.exit(f"{svg} no longer contains {old}")
        drawing = drawing.replace(old, new)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        copy, page, shot = Path(tmp) / "drawing.svg", Path(tmp) / "page.html", Path(tmp) / "shot.png"
        copy.write_text(drawing, encoding="utf-8")
        page.write_text(f'<body style="margin:0"><img src="drawing.svg" '
                        f'style="display:block;width:{width}px;height:{height}px">', encoding="utf-8")
        subprocess.run([browser, "--headless=new", "--disable-gpu", "--hide-scrollbars",
                        f"--user-data-dir={Path(tmp) / 'profile'}", "--default-background-color=00000000",
                        f"--window-size={width},{height}", f"--screenshot={shot}", page.as_uri()],
                       check=True, capture_output=True)
        return Image.open(shot).convert("RGBA").copy()


def png(image):
    data = io.BytesIO()
    image.save(data, "PNG", optimize=True)
    return data.getvalue()


def dib(image):
    """An icon image as the uncompressed bitmap older Windows code expects."""
    w, h = image.size
    pixels = image.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA")
    mask = bytes((w + 31) // 32 * 4 * h)
    return struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(pixels), 0, 0, 0, 0) + pixels + mask


def write_ico(path, images):
    entries, data = b"", b""
    start = 6 + 16 * len(images)
    for image in images:
        size = image.width
        blob = png(image) if size >= 256 else dib(image)
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(blob), start + len(data))
        data += blob
    path.write_bytes(struct.pack("<HHH", 0, 1, len(images)) + entries + data)


def write_icns(path, icon):
    kinds = [(b"icp4", 16), (b"icp5", 32), (b"ic11", 32), (b"ic12", 64), (b"ic07", 128), (b"ic13", 256), (b"ic08", 256),
             (b"ic14", 512), (b"ic09", 512), (b"ic10", 1024)]
    data = b""
    for kind, size in kinds:
        blob = png(icon(size))
        data += kind + struct.pack(">I", len(blob) + 8) + blob
    path.write_bytes(b"icns" + struct.pack(">I", len(data) + 8) + data)


def main():
    browser = find_browser()
    large = draw(browser, "app.svg", 1024, 1024)
    small = draw(browser, "small.svg", 1024, 1024)

    def icon(size):
        source = small if size <= SMALL_UP_TO else large
        return source if size == source.width else source.resize((size, size), Image.Resampling.LANCZOS)

    app = ROOT / "dual-screensaver"
    write_ico(app / "dual-screensaver.ico", [icon(s) for s in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
    write_ico(app / "small.ico", [icon(s) for s in (16, 20, 24, 32)])
    write_icns(ROOT / "packaging" / "macos" / "DualSaver.icns", icon)
    for size in (48, 128, 256, 512):
        (ICONS / f"dualsaver-{size}.png").write_bytes(png(icon(size)))

    web = ROOT / "web"
    shutil.copyfile(ICONS / "small.svg", web / "favicon.svg")
    for size in (192, 512):
        (web / f"icon-{size}.png").write_bytes(png(icon(size)))
    # iOS rounds the corners itself, so this one fills the whole square
    square = draw(browser, "app.svg", 1024, 1024, [
        ('<rect x="16" y="16" width="480" height="480" rx="108"', '<rect width="512" height="512"'),
        ('stroke-opacity="0.14"', 'stroke-opacity="0"'),
    ])
    touch = square.crop((32, 32, 992, 992)).resize((180, 180), Image.Resampling.LANCZOS)
    (web / "apple-touch-icon.png").write_bytes(png(touch.convert("RGB")))
    social = draw(browser, "social.svg", 1200, 630)
    social.alpha_composite(large.resize((480, 480), Image.Resampling.LANCZOS), (70, 75))
    (web / "social.png").write_bytes(png(social.convert("RGB")))


if __name__ == "__main__":
    main()
