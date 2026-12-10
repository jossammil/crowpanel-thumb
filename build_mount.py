"""Generate the keyboard-edge CrowPanel mount with FreeCAD 1.1 and Python.

Run with FreeCAD's Python. Supply the optional Elecrow STEP file as argv[1]
to check the mount against the vendor assembly and export preview geometry.
"""
from math import radians, sin, tan, cos
from pathlib import Path
import sys

import FreeCAD as App
import MeshPart
import Part

HERE = Path(__file__).resolve().parent
OUTPUT = HERE / "print"
V = App.Vector
TOP = 8.2
FOOT_DEPTH = 1.2
TRAY_INNER = (81.6, 83.6)  # V25 USB-A Always On pack, 80 × 82 × 24 mm
TRAY_HALF = (TRAY_INNER[0] / 2 + 3, TRAY_INNER[1] / 2 + 3)
TRAY_CENTER = V(36 + 5 + TRAY_HALF[0], -14, 0)
# Previous M2 carrier coordinates, rotated so the native USB port faces right.
M2 = [(-20.734, 15.54941), (13.122, -14.23059), (20.393, 16.08841)]
FEET = [(-24, -25), (-24, 25), (24, -25), (24, 25)]
DOCK_Y = 18
WEDGE_SCREWS = [(-29, 17), (29, -17)]


def poly(points):
    return Part.Face(Part.makePolygon(points + points[:1]))


def octagon(x, y, chamfer, z=0):
    return [V(px, py, z) for px, py in [(-x, -y+chamfer), (-x+chamfer, -y),
            (x-chamfer, -y), (x, -y+chamfer), (x, y-chamfer), (x-chamfer, y),
            (-x+chamfer, y), (-x, y-chamfer)]]


def bevel_plate(half_x, half_y, chamfer, height, bevel=0):
    pts = octagon(half_x, half_y, chamfer)
    walls = poly(pts).extrude(V(0, 0, height - bevel))
    if not bevel:
        return walls
    points = octagon(half_x, half_y, chamfer, height - bevel)
    lower = Part.makePolygon(points + points[:1])
    points = octagon(half_x - bevel, half_y - bevel, chamfer, height)
    upper = Part.makePolygon(points + points[:1])
    return walls.fuse(Part.makeLoft([lower, upper], True)).removeSplitter()


def box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1-x0, y1-y0, z1-z0, V(x0, y0, z0))


def hex_socket(x, y, z, across_flats, height):
    radius = across_flats / (2 * cos(radians(30)))
    pts = [V(x + radius*cos(radians(60*k)), y + radius*sin(radians(60*k)), z) for k in range(6)]
    return poly(pts).extrude(V(0, 0, height))


def foot_cut(x, y):
    return Part.makeCylinder(5.25, FOOT_DEPTH + .1, V(x, y, -.1))


def moved(shape, shift, rotation=App.Rotation()):
    copy = shape.copy()
    copy.Placement = App.Placement(shift, rotation).multiply(copy.Placement)
    return copy


def link_outline(start, end, y, end_width, throat, inner, z):
    return [V(x, y + dy, z) for x, dy in [(start, -end_width), (start+inner, -throat),
            (end-inner, -throat), (end, -end_width), (end, end_width),
            (end-inner, throat), (start+inner, throat), (start, end_width)]]


def key_profile(clearance, z):
    return poly(link_outline(29 - clearance, 48 + clearance, DOCK_Y,
                             6 + clearance, 4 + clearance, 5, z))


def mount(blank):
    shell = blank
    upper_relief = Part.makeCylinder(27.0, 1.7, V(0, 0, TOP-1.4))
    for x, y in M2:
        upper_relief = upper_relief.cut(Part.makeCylinder(3.75, 2, V(x, y, TOP-1.5)))
    cuts = [upper_relief, box(8.5, 37, -8.5, 9.1, -.2, TOP+.2),
            box(-37, -10.5, -8.5, 9.1, -.2, TOP+.2),
            box(29.2, 32.4, -13.4, -9.7, -.2, TOP+.2),
            box(29.2, 32.4, 10.3, 14.0, -.2, TOP+.2)]
    for x, y in M2:
        cuts.append(Part.makeCylinder(1.325, TOP+.2, V(x, y, -.1)))
        # Keep the same 3.2 mm screw stack as the previous carrier.
        cuts.append(Part.makeCylinder(2.65, TOP-3.2+.1, V(x, y, -.1)))
    for x, y in WEDGE_SCREWS:
        cuts.append(Part.makeCylinder(1.65, TOP+.2, V(x, y, -.1)))
        cuts.append(hex_socket(x, y, TOP-2.65, 5.8, 2.9))
    cuts.extend(foot_cut(x, y) for x, y in FEET)
    cuts.append(key_profile(.24, TOP-2.6).extrude(V(0, 0, 3)))
    for cutter in cuts:
        shell = shell.cut(cutter)
    return shell.removeSplitter()


def tilt_shoe(angle):
    pitch = radians(angle)
    rise = 9 if angle else 3.4
    # Compression from the palm goes through the two rails on either side of
    # an open center. Only the rails contact the underside of the mount.
    outline = octagon(36, 33, 8)
    z_ceiling = lambda y: rise + y*tan(pitch)
    roof = [V(p.x, p.y, z_ceiling(p.y)) for p in outline]
    wedge = Part.makeLoft([Part.Wire(Part.makePolygon(outline + outline[:1])),
                           Part.Wire(Part.makePolygon(roof + roof[:1]))], True)
    wedge = wedge.cut(box(-37, 37, -11.5, 11.5, -.1, 20))
    # Side ribs connect the rails and stay clear of the center USB branch.
    rib = box(-34, -29, -12, 12, 0, 2.0)
    wedge = wedge.fuse(rib)
    pose = App.Rotation(V(1, 0, 0), angle)
    for x, y in WEDGE_SCREWS:
        p = V(0, 0, rise) + pose.multVec(V(x, y, 0))
        axis = pose.multVec(V(0, 0, 1))
        wedge = wedge.cut(Part.makeCylinder(1.75, 30, p - axis*20, axis))
        # Vertical counterbore from the bed side for the angled screw head.
        depth = max(1.8, (p.z - 3.0) if angle else 1.65)
        wedge = wedge.cut(Part.makeCylinder(3.5, depth+.15, V(p.x, p.y, -.15)))
    for x, y in FEET:
        top_foot = V(0, 0, rise) + pose.multVec(V(x, y, -1.15))
        wedge = wedge.cut(Part.makeCylinder(5.45, 1.4, top_foot, pose.multVec(V(0, 0, 1))))
        wedge = wedge.cut(foot_cut(x, y))
    return wedge.removeSplitter(), rise, pose


def tray(blank):
    x, y = TRAY_HALF
    tray = blank
    tray = tray.cut(box(-TRAY_INNER[0]/2, TRAY_INNER[0]/2,
                       -TRAY_INNER[1]/2, TRAY_INNER[1]/2, 3.0, TOP+.1))
    # Leave the USB port, power button and LEDs accessible at both ends.
    for end in (-1, 1):
        tray = tray.cut(box(-34, 34, min(end*y, end*(y-4))-.1,
                           max(end*y, end*(y-4))+.1, 3, TOP+.1))
    tray = tray.cut(box(-x-.1, x+.1, -10.5, 10.5, -.1, 1.0))
    for fx in (-x+10, x-10):
        for fy in (-y+9, y-9):
            tray = tray.cut(foot_cut(fx, fy))
    tray = tray.cut(moved(key_profile(.24, TOP-2.6).extrude(V(0, 0, 3)), -TRAY_CENTER))
    return tray.removeSplitter()


def assert_clear(a, b, label):
    v = a.common(b).Volume
    assert v < .001, (label, round(v, 4))


def add_part(doc, name, label, shape):
    assert shape.isValid() and len(shape.Solids) == 1, (name, len(shape.Solids))
    item = doc.addObject("Part::Feature", name)
    item.Label = label
    item.Shape = shape
    return item


def triangulate(shape):
    return MeshPart.meshFromShape(Shape=shape, LinearDeflection=.07,
                                  AngularDeflection=.11, Relative=False)


def main():
    OUTPUT.mkdir(exist_ok=True)
    doc = App.newDocument("CrowPanelThumb")
    main_blank = bevel_plate(36, 32, 7.4, TOP, 1.05)
    tray_blank = bevel_plate(*TRAY_HALF, 5, TOP, .6)
    deck = mount(main_blank)
    angled, rise, tilt = tilt_shoe(7)
    spacer, _, _ = tilt_shoe(0)
    battery = tray(tray_blank)
    key_position = V(38.5, DOCK_Y, TOP-2.6)
    key = moved(key_profile(0, 0).extrude(V(0, 0, 2.45)), V(-38.5, -DOCK_Y, 0))
    battery_fit = moved(battery, TRAY_CENTER)
    assert_clear(deck, moved(key, key_position), 'dock key and base')
    assert_clear(battery_fit, moved(key, key_position), 'dock key and tray')
    assert_clear(battery_fit, box(-40, 40, -41, 41, 3, 27).translated(TRAY_CENTER), 'V25 maximum block')
    assert_clear(angled, moved(deck, V(0, 0, rise), tilt), '7 degree deck and shoe')
    assert_clear(spacer, moved(deck, V(0, 0, 3.4)), 'flat clearance shoe and deck')
    parts = [
        ('Base', 'M2 thumb mount', deck, 'thumb-base', V(0, 0, 0)),
        ('TiltShoe', '7° tilt shoe', angled, 'thumb-tilt-7deg', V(0, -87, 0)),
        ('FlatRiser', '3.4 mm flat clearance shoe', spacer, 'thumb-flat-riser', V(0, -166, 0)),
        ('BatteryTray', 'Removable V25 battery tray', battery, 'thumb-battery-tray', TRAY_CENTER),
        ('DockKey', 'Flat-mode battery tray key', key, 'thumb-battery-key', key_position),
    ]
    for name, label, shape, filename, placement in parts:
        obj = add_part(doc, name, label, shape)
        obj.Placement = App.Placement(placement, App.Rotation())
        mesh = triangulate(shape)
        assert mesh.isSolid(), (name, 'mesh is not closed')
        mesh.write(str(OUTPUT / (filename + '.stl')))
        print(f'{label}: {shape.BoundBox}, {len(shape.Solids)} solid, {mesh.CountFacets} triangles')
    doc.recompute()
    doc.saveAs(str(HERE / 'CrowPanel Thumb.FCStd'))

    if len(sys.argv) > 1:
        import Import
        step = Path(sys.argv[1])
        check_dir = step.parent
        ref = App.newDocument('Elecrow')
        Import.insert(str(step), ref.Name)
        root = ref.getObject('_1_46000_ASM_1_ASM').Shape
        cad_axes = App.Rotation(V(-1, 0, 0), V(0, 0, 1), V(0, 1, 0), 'ZXY')
        axes = App.Rotation(V(0, 0, 1), 90).multiply(cad_axes)
        rear = V(-.06759, -7.7, .01)
        device = moved(root, V(0, 0, TOP)-axes.multVec(rear), axes)
        # Old reference screws are replaced by the printed mount's M2 screws.
        solids = [s for s in device.Solids if not (abs(s.BoundBox.ZMin - (TOP-.698)) < .01
                                                   and 11.9 < s.Volume < 12.2)]
        assert len(device.Solids) - len(solids) == 3
        for i, solid in enumerate(solids):
            assert_clear(deck, solid, f'Vendor STEP solid {i}')
        assert_clear(deck, box(11.0, 22.5, -6.2, 6.8, .45, TOP+1.7), 'assumed plug envelope')
        assert_clear(deck, box(21, 36.2, -3.5, 4.2, .5, TOP), 'horizontal cable exit')
        pressed = moved(Part.makeCylinder(29.25, 15, V(0, 0, TOP+5.3)), V(0, 0, -1))
        assert_clear(deck, pressed, 'press and ring clearance')
        triangulate(Part.makeCompound(solids)).write(str(check_dir / 'device.stl'))
        print(f'Elecrow body and connector envelope clear. Highest point in flat mode: {device.BoundBox.ZMax + .8:.1f} mm')


if __name__ == '__main__':
    main()
