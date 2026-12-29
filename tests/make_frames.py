"""Makes the bytes SCDP would return: 800x480 16-bit .bmp plus a line feed (768067 bytes). Usage: make_frames.py screen.png outdir"""
import sys, math, struct
from PIL import Image, ImageDraw
im = Image.open(sys.argv[1]).convert('RGB').resize((800, 480), Image.LANCZOS)
for n in range(24):
    f = im.copy(); d = ImageDraw.Draw(f)
    x0, x1 = 10, 712
    d.rectangle([x0, 214, x1, 226], fill=(0, 0, 0))
    d.line([(x, 219 - 90 * math.sin((x + n * 13) / 40)) for x in range(x0, x1)], fill=(255, 255, 0), width=3)
    rows = bytearray()
    px = f.load()
    for y in range(479, -1, -1):
        for x in range(800):
            r, g, b = px[x, y]; rows += struct.pack('<H', (r >> 3) << 11 | (g >> 2) << 5 | b >> 3)
    head = b'BM' + struct.pack('<IHHI', 66 + len(rows), 0, 0, 66) + struct.pack('<IiiHHIIiiII', 40, 800, 480, 1, 16, 3, len(rows), 0, 0, 0, 0) + struct.pack('<III', 0xF800, 0x7E0, 0x1F)
    open(f'{sys.argv[2]}/f{n}.raw', 'wb').write(head + rows + b'\n')
