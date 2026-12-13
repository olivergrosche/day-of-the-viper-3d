"""Find tables of rectangles (4 big-endian words x0,y0,x1,y1 or x,y,w,h) in the flat Amiga image.
usage: amiga_rects.py [vx2.bin] [minrun]"""
import sys, struct
d = open(sys.argv[1] if len(sys.argv) > 1 else 'orig/amiga/vx2.bin', 'rb').read()
B = 0x10000
minrun = int(sys.argv[2]) if len(sys.argv) > 2 else 8
def ok_xyxy(w): return w[0] < w[2] <= 319 and w[1] < w[3] <= 199 and w[2] - w[0] < 140 and w[3] - w[1] < 110
def ok_xywh(w): return 0 < w[2] < 160 and 0 < w[3] < 120 and w[0] + w[2] <= 320 and w[1] + w[3] <= 200
for kind, ok in (('xyxy', ok_xyxy), ('xywh', ok_xywh)):
    for stride in (8, 10):
        a = 0x21C90 - B
        while a + stride <= len(d):
            n = 0
            while a + (n + 1) * stride <= len(d):
                w = struct.unpack('>4H', d[a + n * stride:a + n * stride + 8])
                if not ok(w): break
                n += 1
            if n >= minrun:
                first = [struct.unpack('>4H', d[a + k * stride:a + k * stride + 8]) for k in range(min(n, 4))]
                print('%s stride %d at 0x%05X: %d entries, first %s' % (kind, stride, a + B, n, first))
                a += n * stride
            else:
                a += 2
