"""List the Amiga game's message strings (pointer at 0x24218 in the flat VX2 image, base 0x10000).
usage: amiga_msgs.py [vx2.bin] [first] [count]"""
import sys, struct
img = open(sys.argv[1] if len(sys.argv) > 1 else 'orig/amiga/vx2.bin', 'rb').read()
BASE = 0x10000
first = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0
count = int(sys.argv[3], 0) if len(sys.argv) > 3 else 120
p = struct.unpack('>I', img[0x24218 - BASE:0x24218 - BASE + 4])[0] - BASE
for i in range(first + count):
    e = img.index(b'\0', p)
    if i >= first:
        print('%3d 0x%02X  %s' % (i, i, img[p:e].decode('latin1')))
    p = e + 1
