#!/usr/bin/env python3
"""Optional asset regeneration only. See art/README.md for sources and licenses."""
import base64
import io
import math
from pathlib import Path
import re
import struct
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
ART = HERE / 'art'
AA = Image.Resampling.LANCZOS


def rgb565(name, image):
    with (ART / name).open('wb') as out:
        for r, g, b in image.convert('RGB').get_flattened_data():
            out.write(struct.pack('<H', (r >> 3) << 11 | (g >> 2) << 5 | b >> 3))


def reef():
    html = (HERE.parents[1] / 'docs/frutiger.html').read_text()
    photo = re.search(r"reef:'data:image/webp;base64,([^']+)'", html)[1]
    image = Image.open(io.BytesIO(base64.b64decode(photo)))
    rgb565('reef.rgb565', image.resize((480, 272), AA))


def gradient(stops, fraction):
    t = min(1., max(0., fraction)) * (len(stops) - 1)
    i = min(len(stops) - 2, int(t))
    return tuple(round(a + (b - a) * (t - i)) for a, b in zip(stops[i], stops[i+1]))


def dial():
    # Compact, landscape, portrait. Odd diameters put the hands, markers and
    # metallic rim on a common centre pixel. No sampling between minute marks.
    radii = (48, 75, 89)
    strip = Image.new('RGB', (sum((2*r+1)**2 for r in radii), 1))
    pixels = []
    for c in radii:
        glass = Image.new('RGB', (2*c+1, 2*c+1))
        edge = round(.87*c)
        mid = (edge+c)//2
        for y in range(2*c+1):
            f = y/(2*c)
            chrome = gradient([(255,255,255), (73,119,145), (252,255,255),
                               (68,92,115), (222,245,255), (255,255,255)], f)
            inner = gradient([(0,38,72), (162,219,248), (255,255,255), (58,92,121)], f)
            for x in range(2*c+1):
                u, v = (x-c)/c, (y-c)/c
                r = round(math.hypot(x-c, y-c))
                if r >= c or r in (edge, mid):
                    color = (235, 255, 255)
                elif r > mid:
                    color = chrome
                elif r > edge:
                    color = inner
                else:
                    color = gradient([(2,211,247), (0,116,194), (0,46,105), (0,22,57)],
                                     math.hypot(u, v-.68)/1.54)
                    if (u/.81)**2 + ((v+.6)/.64)**2 < 1:
                        color = gradient([color, (255,255,255)], .08 - v*.3)
                glass.putpixel((x, y), color)
        draw = ImageDraw.Draw(glass)
        for n in range(60):
            a = n*math.pi/30
            depth = max(2, round(c*(.037 if n%5 else .084)))
            points = [(c+round(math.sin(a)*r), c-round(math.cos(a)*r))
                      for r in (edge-3, edge-3-depth)]
            draw.line(points, (179,235,255) if n%5 else 'white', 1 if n%5 else 2)
        pixels.extend(glass.get_flattened_data())
    strip.putdata(pixels)
    rgb565('dial.rgb565', strip)


# Original grid lettering. Each pair is an eight-pixel scanline, MSB first.
# Twelve ink rows sit inside a 14px line. Two-pixel stems, open counters.
LABELS = {
    'A':'183c3c666666c3c3ffffc3c3', 'B':'fcfec3c3c6fcfec3c3c3fefc',
    'C':'3c7ec3c3c0c0c0c0c3c37e3c', 'D':'f8fcc6c3c3c3c3c3c3c6fcf8',
    'E':'ffffc0c0c0fcfcc0c0c0ffff', 'F':'ffffc0c0c0fcfcc0c0c0c0c0',
    'G':'3c7ec3c3c0c0cfcfc3c37f3d', 'H':'c3c3c3c3c3ffffc3c3c3c3c3',
    'I':'7e7e18181818181818187e7e', 'J':'3f3f030303030303c3c37e3c',
    'K':'c3c6ccd8f0e0f0d8ccc6c3c3', 'L':'c0c0c0c0c0c0c0c0c0c0ffff',
    'M':'c3c3e7e7ffffdbc3c3c3c3c3', 'N':'c3e3e3f3f3dbdbcf cfc7c7c3',
    'O':'3c7ec3c3c3c3c3c3c3c37e3c', 'P':'fcfec3c3c3c3fefcc0c0c0c0',
    'Q':'3c7ec3c3c3c3c3c3dbc67f3b', 'R':'fcfec3c3c3fefcd8ccc6c3c3',
    'S':'3c7ec3c3c07c3e03c3c37e3c', 'T':'ffff18181818181818181818',
    'U':'c3c3c3c3c3c3c3c3c3c37e3c', 'V':'c3c3c3c3666666663c3c1818',
    'W':'c3c3c3c3c3dbdbffffe7e7c3', 'X':'c3c366663c18183c6666c3c3',
    'Y':'c3c366663c3c181818181818', 'Z':'ffff03060c183060c0c0ffff',
    '0':'3c7ec3c3c7cb d3e3c3c37e3c', '1':'183878581818181818187e7e',
    '2':'3c7ec3c303060c183060ffff', '3':'7efe0303061c1e030303fe7c',
    '4':'060e1e3666c6c6ffff060606', '5':'ffffc0c0fcfe0303c3c37e3c',
    '6':'3c7ec3c0dcfec3c3c3c37e3c', '7':'ffff030306060c0c18183030',
    '8':'3c7ec3c3663c7ec3c3c37e3c', '9':'3c7ec3c3c3c37f3b03c37e3c',
    ':':'000000181800000018180000', '.':'000000000000000000001818',
    ',':'000000000000000018181830', '-':'00000000007e7e0000000000',
    '+':'00001818187e7e1818180000', '/':'030306060c0c1830306060c0',
    '%':'61f396fc6818163f69cf8600', ' ':'00'*12,
    '!':'181818181818181800001818', '?':'3c7ec3c303060c1818001818',
    '(':'0c183030606060603030180c', ')':'30180c0c060606060c0c1830',
    '[':'3c3c30303030303030303c3c', ']':'3c3c0c0c0c0c0c0c0c0c3c3c',
    '<':'0000060c18306030180c0600', '>':'00006030180c060c18306000',
    '=':'0000007e7e00007e7e000000', '_':'00000000000000000000ffff',
    '*':'0000185a3c7e3c5a18000000', "'":'181818300000000000000000',
    '"':'666666000000000000000000', ';':'000000181800000018181830',
    '#':'363636ffff3636ffff363636', '$':'183c7ed8d87c3e1b1b7e3c18',
    '&':'386c6c6c383870dbcecc7e3b', '@':'3c7ec3819db5b59f80c37e3c',
    '\\':'c0c060603030180c0c060603', '^':'183c66c30000000000000000',
}


def digit(n, w, h, stem):
    """Draw tabular numerals directly at their intended size, including hinting.

    Straight strokes use integral edges. Only the curves need subpixel samples.
    The optional AA path and one-bit render use the same baselines and metrics.
    """
    s = 8
    im = Image.new('L', (s*w, s*h))
    d = ImageDraw.Draw(im)
    t, b = stem, max(2, round(.87*stem))
    m = h//2

    def oval(l, u, r, v, color=255):
        d.ellipse((l*s, u*s, r*s-1, v*s-1), color)

    def rect(l, u, r, v, color=255):
        d.rectangle((l*s, u*s, r*s-1, v*s-1), color)

    def path(*segments, color=255):
        # Closed line / cubic Bezier outline. Coordinates in panel pixels.
        pts = []
        for seg in segments:
            if len(seg) == 2:
                pts.append(seg)
                continue
            x, y = pts[-1]
            for i in range(1, 49):
                a = i/48
                q = 1-a
                pts.append(tuple(q**3*v + 3*a*q*q*p + 3*q*a*a*r + a**3*z
                                 for v, p, r, z in zip((x,y),seg[:2],seg[2:4],seg[4:])))
        d.polygon([(round(x*s), round(y*s)) for x,y in pts], color)

    if n == 0:
        for pad, top, color in [(0, 0, 255), (t, b, 0)]:
            d.rounded_rectangle((pad*s, top*s, (w-pad)*s-1, (h-top)*s-1),
                                (w-2*pad)*s//2, color)
    elif n == 1:
        x = (w-t)//2 + t//3
        path((x,0),(x+t,0),(x+t,h),(x,h),(x,b*1.35),(t*.35,b*2.35),
             (t*.35,b*1.2),(x,0))
        rect(t//2, h-b, w-t//2, h)
    elif n == 2:
        path((0,h*.32),(0,h*.12,w*.18,0,w*.5,0),
             (w*.82,0,w,h*.12,w,h*.29),(w,h*.49,w*.78,h*.58,t,h-b),
             (w,h-b),(w,h),(0,h),(0,h-b),(.42*w,.52*h,w-t,.46*h,w-t,.3*h),
             (w-t,b,w*.5,b,w*.49,b),(.3*w,b,t,.2*h,t,.32*h))
    elif n == 3:
        path((0,h*.29),(0,.1*h,w*.21,0,w*.5,0),(w*.8,0,w-1,h*.11,w-1,h*.27),
             (w-1,.38*h,w*.88,.45*h,.78*w,.48*h),(w*.95,.52*h,w,.6*h,w,.7*h),
             (w,.9*h,.78*w,h,.49*w,h),(.18*w,h,0,.88*h,0,.68*h),
             (t,.68*h),(t,.8*h,.33*w,h-b,.5*w,h-b),(.66*w,h-b,w-t,.8*h,w-t,.7*h),
             (w-t,.6*h,.65*w,m+b//2,.47*w,m+b//2),(.35*w,m+b//2),(.35*w,m-(b+1)//2),
             (.47*w,m-(b+1)//2),(.65*w,m-(b+1)//2,w-t,.36*h,w-t,.28*h),
             (w-t,.2*h,.65*w,b,.5*w,b),(.33*w,b,t,.2*h,t,.29*h))
    elif n == 4:
        x, y = w-t-max(1,t//2), round(h*.61)
        path((x,0),(x+t,0),(x+t,h),(x,h),(x,y+b),(0,y+b),(0,y))
        path((x,b*1.5),(x,y),(t,y),color=0)
        rect(x+t,y,w,y+b)
    elif n == 5:
        path((t//3,0),(w-1,0),(w-1,b),(t,b),(t,h*.37),
             (.55*w,.25*h,w,.36*h,w,.65*h),(w,.88*h,.8*w,h,.5*w,h),
             (.2*w,h,0,.89*h,0,.71*h),(t,.71*h),
             (.29*w,.91*h,w-t,.9*h,w-t,.65*h),(w-t,.46*h,.37*w,.44*h,t,.57*h),
             (0,.57*h))
    elif n in (6,9):
        path((0,.65*h),(0,.16*h,.21*w,0,.55*w,0),(.8*w,0,w-1,.11*h,w-1,.26*h),
             (w-t,.26*h),(.68*w,.11*h,t,.1*h,t,.52*h),(t,.65*h))
        oval(0,round(.34*h),w,h)
        oval(t,round(.34*h)+b,w-t,h-b,0)
        if n == 9:
            im = im.transpose(Image.Transpose.ROTATE_180)
    elif n == 7:
        path((0,0),(w,0),(w,b),(w*.54,h*.6,w*.51,h*.8,w*.5,h),
             (w*.5-t,h),(w*.5-t,.72*h,.34*w,.51*h,w-t,b),(0,b))
    elif n == 8:
        oval(1,0,w-1,m+b//2)
        oval(0,m-b//2,w,h)
        oval(t,b,w-t,m-(b+1)//2,0)
        oval(t,m+(b+1)//2,w-t,h-b,0)
    else:
        for y in (h//3,h-h//3):
            oval((w-t)//2,y-t//2,(w-t)//2+t,y-t//2+t)
    return im.resize((w,h), Image.Resampling.BOX)


# Width, height, stroke. Keep the table in sync with face_time in faces.inc.
SIZES = [(90,112,20), (52,79,12), (52,68,11), (20,29,4), (18,25,4), (10,16,2)]


def symbols():
    """Native 16 x 18 Settings symbols, in category_list order."""
    with (ART/'icons.mask').open('wb') as out:
        def icon():
            image = Image.new('1', (16,18))
            return image, ImageDraw.Draw(image)

        im,d = icon()  # Display
        d.ellipse((4,5,11,12), outline=1, width=2)
        for x,y in ((7,0),(7,15),(0,8),(13,8),(2,3),(12,3),(2,13),(12,13)):
            d.rectangle((x,y,x+(2 if y==8 else 1),y+(2 if x==7 else 1)), 1)
        out.write(im.tobytes())
        im,d = icon()  # Pages
        d.rectangle((4,1,11,2),1)
        d.rectangle((2,4,13,5),1)
        d.rectangle((0,7,15,16),outline=1,width=2)
        out.write(im.tobytes())
        im,d = icon()  # Touchpad
        d.rounded_rectangle((0,1,15,16),2,outline=1,width=2)
        d.rectangle((1,10,14,11),1)
        d.rectangle((7,12,8,15),1)
        out.write(im.tobytes())
        im,d = icon()  # Bluetooth
        d.rectangle((7,0,8,17),1)
        for y in range(9):
            x = 7+min(y,8-y)
            for k in (y,17-y):
                d.line((x,k,x+2,k),1)
            d.line((2+y,4+y,4+y,4+y),1)
            d.line((2+y,13-y,4+y,13-y),1)
        out.write(im.tobytes())
        im,d = icon()  # Power
        d.arc((0,2,15,17), -59, 239, fill=1, width=2)
        d.rectangle((7,0,8,8),1)
        out.write(im.tobytes())
        im,d = icon()  # Battery
        d.rectangle((0,4,13,13),outline=1,width=2)
        d.rectangle((14,7,15,10),1)
        d.rectangle((3,7,8,10),1)
        out.write(im.tobytes())
        im,d = icon()  # Status
        for x in range(0,16,6):
            d.rectangle((x,13-x,x+3,16),1)
        out.write(im.tobytes())
        im,d = icon()  # Timer
        d.ellipse((1,4,14,17),outline=1,width=2)
        d.rectangle((5,0,10,1),1)
        d.rectangle((7,2,8,3),1)
        d.rectangle((7,7,8,11),1)
        d.rectangle((9,10,11,11),1)
        out.write(im.tobytes())


def lettering():
    with (ART/'labels.mask').open('wb') as out:
        for n in range(32,96):
            rows = bytes.fromhex(LABELS[chr(n)])
            assert len(rows) == 12
            out.write(rows)
    with (ART/'digits.mask').open('wb') as out:
        for w,h,t in SIZES:
            for n in range(11):
                px = digit(n,w,h,t).tobytes()
                out.write(bytes((a & 240) | (b >> 4) for a,b in zip(px[::2],px[1::2])))


if __name__ == '__main__':
    lettering()
    symbols()
    dial()
    reef()
