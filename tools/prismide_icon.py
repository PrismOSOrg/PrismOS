"""Generate the 16x16 BMP bundled with PrismIDE."""

import struct
import sys
from pathlib import Path

art = (
    "................",
    ".##############.",
    ".##############.",
    ".##############.",
    ".#ooo######ooo#.",
    ".#oo###oo###oo#.",
    ".#o###oo#####o#.",
    ".#####oo#######.",
    ".####oo########.",
    ".#o##oo######o#.",
    ".#oo########oo#.",
    ".#ooo######ooo#.",
    ".##############.",
    ".##############.",
    ".##############.",
    "................",
)
colors = {".": b"\x82\x53\x28", "#": b"\x49\x2d\x16", "o": b"\xef\xd0\x85"}
pixels = b"".join(colors[c] for row in reversed(art) for c in row)
header = struct.pack("<2sIHHI", b"BM", 54 + len(pixels), 0, 0, 54)
info = struct.pack("<IiiHHIIiiII", 40, 16, 16, 1, 24, 0, len(pixels), 0, 0, 0, 0)
Path(sys.argv[1]).write_bytes(header + info + pixels)
