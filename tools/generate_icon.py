"""Generate app.ico from popup_desktop_folder.png into ../src/app.ico.

Requires Pillow. Run:  python tools/generate_icon.py
The .ico embeds PNG images at 16/20/24/32/48/64/128/256 px.

The source artwork is cropped to its opaque (alpha >= 128) bounding box
-- this drops the faint stray artifacts around the edges of the PNG --
then padded to a square with a small transparent margin, so the artwork
fills the icon frame instead of floating in the source's side padding.
"""

import io
import struct
from pathlib import Path

from PIL import Image

SIZES = [16, 20, 24, 32, 48, 64, 128, 256]
SOURCE = Path(__file__).resolve().parent / "popup_desktop_folder.png"
MARGIN_FRACTION = 0.04


def master_from_source() -> Image.Image:
    """Load the source PNG as a 256x256 RGBA master image."""
    source = Image.open(SOURCE).convert("RGBA")

    # Alpha >= 128 bounding box: ignores low-alpha edge artifacts.
    alpha = source.getchannel("A")
    mask = alpha.point(lambda value: 255 if value >= 128 else 0)
    bbox = mask.getbbox()
    if bbox is None:
        raise ValueError(f"{SOURCE} has no opaque pixels")
    artwork = source.crop(bbox)

    # Pad to a square, then add a small transparent margin all around.
    side = max(artwork.size)
    square = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    square.paste(artwork, ((side - artwork.width) // 2,
                           (side - artwork.height) // 2))

    margin = round(side * MARGIN_FRACTION)
    padded = Image.new("RGBA", (side + 2 * margin, side + 2 * margin),
                       (0, 0, 0, 0))
    padded.paste(square, (margin, margin))

    return padded.resize((256, 256), Image.LANCZOS)


def main() -> None:
    master = master_from_source()
    images = []
    for size in SIZES:
        resized = master.resize((size, size), Image.LANCZOS)
        buffer = io.BytesIO()
        resized.save(buffer, format="PNG")
        images.append((size, buffer.getvalue()))

    out = Path(__file__).resolve().parent.parent / "src" / "app.ico"
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = len(header) + 16 * len(images)
    entries = b""
    payload = b""
    for size, png in images:
        width_byte = 0 if size >= 256 else size
        entries += struct.pack(
            "<BBBBHHII",
            width_byte, width_byte, 0, 0, 1, 32, len(png), offset,
        )
        payload += png
        offset += len(png)

    out.write_bytes(header + entries + payload)
    print(f"Wrote {out} ({out.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
