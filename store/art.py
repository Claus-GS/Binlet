"""Draws the app icon at every size the store package needs, and the icon."""
from PIL import Image, ImageDraw
import os
here = os.path.dirname(os.path.abspath(__file__))
def icon(n, pad=0.0):
    k = 8; N = n * k; i = Image.new('RGBA', (N, N)); d = ImageDraw.Draw(i)
    def r(x0, y0, x1, y1, rad, c):
        f = lambda v: (pad + v * (1 - 2 * pad)) * N
        d.rounded_rectangle((f(x0), f(y0), f(x1), f(y1)), rad * (1 - 2 * pad) * N, fill=c)
    r(.03, .11, .97, .89, .14, (46, 74, 114, 255))
    r(.19, .215, .81, .305, .03, (236, 240, 246, 255))
    r(.185, .39, .47, .665, .07, (93, 145, 218, 255))
    r(.53, .39, .815, .665, .07, (143, 211, 138, 255))
    return i.resize((n, n), Image.LANCZOS)
A = os.path.join(here, 'assets')
for name, n, pad in (('Square44x44Logo', 44, 0), ('Square150x150Logo', 150, .2), ('StoreLogo', 50, 0), ('StoreIcon300', 300, .08)): icon(n, pad).save(f'{A}/{name}.png')
