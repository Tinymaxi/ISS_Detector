#!/usr/bin/env python3
"""Generate the Senba SB-F-02 Fresnel lens as an exact STEP solid.

No public 3D model exists: LCSC hold it as C89924 with no CAD data, and Senba's
product page routes every download to a contact form. This builds it from the
dimensioned drawing in ../datasheets/lens-SB-F-02.pdf.

Unlike the other generators here it needs a real CAD kernel — CadQuery — so the
result is a B-rep of true spheres, cones and cylinders rather than triangles.
That matters in Fusion: joints snap to the pin axes and the bore.

    python3 -m venv .venv && .venv/bin/pip install cadquery
    .venv/bin/python make-lens.py

Coordinates: z = 0 is the flange's top face — the plane that sits against the
inside of the front panel, and the dome's centre. +z points out through the
panel. Pin 1 is on +X.

Dimensioned on the drawing, used as-is:
    dome            R11.5, standing 11.5 above the flange top
    flange          Ø25.75
    dome base       Ø22.95 (a hemisphere R11.5 gives Ø23.00, inside ±0.15)
    pins            Ø1.5, standing 2.2 proud of the flange underside
    bore            Ø8.10
    overall height  16.9

Scaled off the drawing. The embedded JPEG is 7.57 px/mm in both axes once the
PDF's uneven stretch (155 x 144 ppi) is undone, so these are good to about
±0.15 mm — the drawing's own tolerance:
    flange          2.58 thick
    pins            3 at 120°, on a Ø22.2 pitch circle, round-ended. The two
                    views place them at ±9.64 (front) and +11.03 / −5.55 (side),
                    which only three pins at 120° produce.
    underside cone  Ø18.8 at the flange, narrowing to Ø14.0 at z −3.72
    collar          Ø13.2 at the top, drafted to Ø11.8 at the bottom face
    PIR seat        collar top face at z −3.76 — where the drawing shows the
                    TO-5 can's rim resting, with the can's window at z = 0,
                    the focal plane
    dome wall       0.3 — the drawing draws the dome's inner and outer walls
                    as hidden lines 2 px apart

And one inconsistency in the drawing itself: 11.5 above the flange plus 5.6
below comes to 17.1, but the overall is given as 16.9. The pixels side with
16.9 — bottom face 5.42 below the flange top — so the model takes 16.9.

Not modelled: the Fresnel facets inside the dome (the optics, mechanically
irrelevant), the snap slots in the collar (visible as lines, count and width
not resolvable), and two construction lines across the flange rim at z −0.33
and −1.39 that are probably the thin-wall moulding's inner faces.
"""

import math

import cadquery as cq

# --- dimensioned -------------------------------------------------------------
R_DOME = 11.5
R_FLANGE = 25.75 / 2
D_PIN = 1.5
PIN_PROUD = 2.2
R_BORE = 8.10 / 2
OVERALL = 16.9

# --- scaled off the drawing -------------------------------------------------
T_FLANGE = 2.58
R_PIN_PITCH = 22.2 / 2
R_CONE_TOP = 18.8 / 2        # where the underside cone leaves the flange
R_CONE_BOTTOM = 14.0 / 2
Z_CONE_BOTTOM = -3.72
R_COLLAR_TOP = 13.2 / 2
R_COLLAR_BOTTOM = 11.8 / 2
Z_SEAT = -3.76               # PIR rim rests here
R_SEAT = 9.4 / 2             # clears the TO-5 / BS612 rim (Ø9.10)
T_DOME = 0.3

Z_BOTTOM = R_DOME - OVERALL  # −5.4


def body():
    """Half-section in the XZ plane, revolved about Z."""
    r_in = R_DOME - T_DOME
    arc = lambda r: (r * math.sin(math.pi / 4), r * math.cos(math.pi / 4))
    profile = (
        cq.Workplane("XZ")
        .moveTo(0, R_DOME)
        .threePointArc(arc(R_DOME), (R_DOME, 0))          # dome, outside
        .lineTo(R_FLANGE, 0)                              # flange top
        .lineTo(R_FLANGE, -T_FLANGE)                      # rim
        .lineTo(R_CONE_TOP, -T_FLANGE)                    # flange underside
        .lineTo(R_CONE_BOTTOM, Z_CONE_BOTTOM)             # underside cone
        .lineTo(R_COLLAR_TOP, Z_CONE_BOTTOM)              # ledge
        .lineTo(R_COLLAR_BOTTOM, Z_BOTTOM)                # drafted collar
        .lineTo(R_BORE, Z_BOTTOM)                         # bottom face
        .lineTo(R_BORE, Z_SEAT)                           # bore
        .lineTo(R_SEAT, Z_SEAT)                           # PIR seat
        .lineTo(R_SEAT, 0)                                # pocket for the can
        .lineTo(r_in, 0)                                  # cavity floor
        .threePointArc(arc(r_in), (0, r_in))              # dome, inside
        .close()
    )
    return profile.revolve(360, (0, 0, 0), (0, 1, 0))


def pins():
    """Round-ended: a Ø1.5 shank finished with a hemisphere, 2.2 in all."""
    r = D_PIN / 2
    shank = PIN_PROUD - r
    solid = None
    for i in range(3):
        a = math.radians(120 * i)
        x, y = R_PIN_PITCH * math.cos(a), R_PIN_PITCH * math.sin(a)
        pin = (cq.Workplane("XY", origin=(x, y, -T_FLANGE))
               .circle(r).extrude(-shank)
               .union(cq.Workplane("XY").sphere(r)
                      .translate((x, y, -T_FLANGE - shank))))
        solid = pin if solid is None else solid.union(pin)
    return solid


if __name__ == "__main__":
    lens = body().union(pins())
    shape = lens.val()

    solids = lens.solids().size()
    faces = lens.faces().size()
    bb = shape.BoundingBox()
    print(f"valid {shape.isValid()}  solids {solids}  faces {faces}  "
          f"volume {shape.Volume():.1f} mm^3")
    if not shape.isValid() or solids != 1:
        raise SystemExit("!! not a single valid solid")

    assy = cq.Assembly(lens, name="SB-F-02")
    assy.export("lens-sb-f-02.step")
    print(f"wrote lens-sb-f-02.step")
    print(f"  Ø{bb.xlen:.2f}  z {bb.zmin:.2f}..{bb.zmax:.2f}  "
          f"overall {bb.zlen:.2f} mm")
