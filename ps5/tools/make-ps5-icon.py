"""The PS5 home screen tile (ps5/sce_sys/icon0.png, 512 x 512): the project's own icon (tools/make_icon.py, the
original devs' drawing) filled edge to edge, since the PS5 draws its own tile corners.
Run: python3 ps5/tools/make-ps5-icon.py"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import make_icon as m

m.SQUARE_MARGIN, m.SQUARE_RADIUS = 0, 0
m.U = m.SIZE / 16
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sce_sys', 'icon0.png')
open(out, 'wb').write(m.png(512, m.render(512)))
print('wrote', os.path.normpath(out))
