"""Slim drop-in dev tray for the LCDwiki 3.5" ESP32-S3 board. Units: mm. Needs: pip install cadquery
x right, y up, z out of the screen; PCB front face is z = 0 (same as the maker's STEP file)."""
import cadquery as cq
GAP   = 0.4     # play around the board: raise it if the fit is tight
WALL  = 1.8
LIP   = 2.0     # how far the walls rise above the PCB front
FLOOR = 1.6     # thickness of the back
DEPTH = 6.6     # PCB front to the inside of the back (tallest part: 6.3)
PILOT, PILOT_BOT = 1.7, -6.8  # M2 screws cut their own thread: hole size (1.8 if too tight, 1.6 if loose), bottom
BOLT = 2.4                  # clearance hole for M2 (used by the covers)
TAB_T, TAB_W = 1.0, 8.0                              # springy RESET / BOOT tabs
PX0, PX1, PY0, PY1 = -55.0, -0.5, -1.75, 99.75       # PCB outline
HOLES = [(x, y) for x in (-51.7, -3.8) for y in (1.75, 96.25)]
BTN = {"RESET": (-41.45, 1.5), "BOOT": (-14.02, 1.5)}
BTN_TOP = -4.1                                       # button faces, behind the PCB
SIDE = {"UART": (9.9, 22.1), "BAT": (34.9, 44.8), "I2C": (56.2, 68.4), "IO": (75.9, 88.1)}
zs = -1.6; zi = -DEPTH; zt = zi - FLOOR
ix0, ix1, iy0, iy1 = PX0-GAP, PX1+GAP, PY0-GAP, PY1+GAP
ox0, ox1, oy0, oy1 = ix0-WALL, ix1+WALL, iy0-WALL, iy1+WALL
def box(x0, x1, y0, y1, z0, z1):
    return cq.Workplane("XY").box(x1-x0, y1-y0, z1-z0, centered=False).translate((x0, y0, z0))
def cyl(x, y, r, z0, z1): return cq.Workplane("XY", origin=(x, y, z0)).circle(r).extrude(z1-z0)
def make():
    h = box(ox0, ox1, oy0, oy1, zt, LIP).edges("|Z").fillet(5.7).faces("<Z").edges().chamfer(0.8)
    cav = box(ix0, ix1, iy0, iy1, zi, LIP+1).edges("|Z").fillet(3.9)
    posts = None
    for x0, x1 in ((ix0-1, PX0+8), (PX1-8, ix1+1)):
        for y0, y1 in ((iy0-1, PY0+8.5), (PY1-8.5, iy1+1)):
            p = box(x0, x1, y0, y1, zi-1, zs); posts = p if posts is None else posts.union(p)
    h = h.cut(cav.cut(posts))
    cx, cy, w, d = (PX0+PX1)/2, (PY0+PY1)/2, ix1-ix0, iy1-iy0
    top = box(ix0, ix1, iy0, iy1, 0, 1).edges("|Z").fillet(3.9).faces(">Z").wires()
    h = h.cut(top.toPending().workplane(origin=(cx, cy, 0)).extrude(0.81, taper=-45, combine=False).translate((0, 0, LIP-1.8)))
    for x, y in HOLES:                                   # M2 x 8 screws thread straight into the corner posts
        h = h.cut(cyl(x, y, PILOT/2, PILOT_BOT, 1))
        h = h.cut(cq.Workplane("XY", origin=(x, y, zs-0.5)).circle(PILOT/2).workplane(offset=0.51).circle(1.2).loft())
    h = h.cut(box(-27.75-6.9, -27.75+6.9, oy0-1, iy0+.5, zi, LIP+1))   # USB-C
    for a, b in SIDE.values(): h = h.cut(box(ox0-1, ix0+.5, a, b, zi, LIP+1))
    h = h.cut(box(ix1-.5, ox1+1, 60.5, 76.5, zi, LIP+1))               # microSD
    h = h.cut(box(-8.5, ox1+1, 19.8, 31.0, zt-1, zs-.2))               # speaker plug and its wire
    for name, (x, y) in BTN.items():
        s, y0, y1 = 0.7, -0.9, 19.0
        slot = box(x-TAB_W/2-s, x+TAB_W/2+s, y0-s, y1, zt-1, zi+.5).cut(box(x-TAB_W/2, x+TAB_W/2, y0, y1, zt-2, zi+1))
        h = h.cut(slot).cut(box(x-TAB_W/2-s, x+TAB_W/2+s, y0-s, y1, zt+TAB_T, zi+.5))
        h = h.union(cyl(x, y, 2.0, zt+TAB_T-.1, BTN_TOP-0.5))
        pl = cq.Plane(origin=(min(x, -16.5), 23.5, zt), xDir=(-1, 0, 0), normal=(0, 0, -1))
        h = h.cut(cq.Workplane(pl).text(name, 4.5, -0.5, kind="bold"))
    return h
if __name__ == "__main__":
    h = make()
    cq.exporters.export(h, "dev-tray.step")
    cq.exporters.export(h.translate((0, 0, -zt)), "dev-tray.stl", tolerance=.03, angularTolerance=.15)
