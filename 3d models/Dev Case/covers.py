"""Two covers for the bare board strips above and below the screen, flush with the glass.
They press into the dev tray (dev_tray.py must sit beside this file)."""
from dev_tray import *
GLASS_TOP = 4.2          # PCB front to glass top (1.0 foam + 2.2 LCD + 1.0 glass); lower it if a cover sits proud
GLASS_Y   = (7.5, 90.5)  # glass edges
GLASS_GAP = 0.35
FIT  = 0.15              # play of the part that goes inside the tray walls
BUMP = 0.10              # squeeze of the small grip bumps: raise for a tighter hold, 0 for none
HEAD_D, HEAD_H = 4.3, 2.1  # recess for an M2 socket head (3.8 x 2.0)
MIC  = (-10.32, 95.3)
def cover(top):
    y0, y1 = (GLASS_Y[1]+GLASS_GAP, oy1+1) if top else (oy0-1, GLASS_Y[0]-GLASS_GAP)
    plate = box(ox0, ox1, oy0, oy1, LIP, GLASS_TOP).edges("|Z").fillet(5.7).faces(">Z").edges().chamfer(0.6)
    skirt = box(ix0+FIT, ix1-FIT, iy0+FIT, iy1-FIT, 0.15, LIP+.1).edges("|Z").fillet(3.9-FIT)
    c = plate.union(skirt).intersect(box(ox0-1, ox1+1, y0, y1, -1, 9))
    if BUMP:
        yb = 94.0 if top else 4.0
        for x in (ix0+FIT, ix1-FIT):
            s = 1 if x < -20 else -1
            c = c.union(cyl(x + s*(0.6-FIT-BUMP), yb, 0.6, 0.15, 1.1))
    for x, y in HOLES:
        if (y > 50) == top: c = c.cut(cyl(x, y, BOLT/2, -1, 9)).cut(cyl(x, y, HEAD_D/2, GLASS_TOP-HEAD_H, 9))
    if top:
        c = c.cut(cyl(*MIC, 0.9, -1, 9)).cut(box(-32.75, -22.75, oy1-1.0, oy1+1, LIP-.1, LIP+.8))   # mic hole, fingernail notch
    else:
        c = c.cut(box(-34.5, -21.0, oy0-1, 7.3, -1, 1.4))   # room for the USB solder pins
    return c
if __name__ == "__main__":
    for n, t in (("cover-top", True), ("cover-bottom", False)):
        c = cover(t); print(n, c.solids().size(), c.val().isValid())
        cq.exporters.export(c, n+".step")
        cq.exporters.export(c, n+"_inplace.stl", tolerance=.03, angularTolerance=.15)
        b = c.rotate((0,0,0), (1,0,0), 180); bb = b.val().BoundingBox()   # smooth face down for printing
        cq.exporters.export(b.translate((-bb.xmin, -bb.ymin, -bb.zmin)), n+".stl", tolerance=.03, angularTolerance=.15)
        print([round(v,1) for v in (bb.xlen, bb.ylen, bb.zlen)])
