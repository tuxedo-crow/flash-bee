# /// script
# requires-python = ">=3.12,<3.15"
# dependencies = ["manifold3d>=4.0,<5", "numpy>=2", "trimesh>=4.7"]
# ///
"""Run with uv run verify.py. Check the delivered meshes, including the registered XL volumes."""
from math import cos, radians, tan
from pathlib import Path
from xml.etree import ElementTree as xml
from zipfile import ZipFile

import manifold3d as md
import numpy as np
import trimesh


EXPORTS = Path(__file__).resolve().parent / "exports"
BASE = "flash-bee-twin-bolt"
LAYER = 0.20
EPS_MM = 1e-5


def solid(mesh):
    assert mesh.is_volume and mesh.is_watertight
    assert mesh.nondegenerate_faces().all() and mesh.unique_faces().all()
    shape = md.Manifold(md.Mesh64(np.asarray(mesh.vertices), np.asarray(mesh.faces, dtype=np.uint64)))
    assert shape.status() == md.Error.NoError
    return shape


def plate(part, pieces=1):
    mesh = trimesh.load_mesh(EXPORTS / f"{BASE}_{part}.core1.stl")
    assert abs(mesh.bounds[0, 2]) < 1e-6
    assert np.all(mesh.extents < [250, 220, 270])
    shape = solid(mesh)
    assert len(shape.decompose()) == pieces
    above_bed = mesh.triangles_center[:, 2] > 0.001
    assert mesh.face_normals[above_bed, 2].min() >= -np.sqrt(0.5) - 1e-5

    # Compare actual filled polygons, including holes. The lightning cutout
    # puts the bounding-box centre of the base in empty space.
    below = None
    levels = np.arange(LAYER / 2, mesh.bounds[1, 2], LAYER)
    for z in levels:
        section = shape.slice(z)
        assert section.area() > 0, (part, z, "empty layer")
        if below is not None:
            for region in section.decompose():
                assert (region ^ below).area() > 1e-6, (part, z, "island")
            reach = below.offset(LAYER + 0.002, quality=64)
            assert (section - reach).area() < 1e-5, (part, z, "overhang")
        below = section
    print(f"{part} — {len(levels)} supported layers, {pieces} solid(s)")
    return shape


def xl_project(plain):
    with ZipFile(EXPORTS / f"{BASE}-xl.3mf") as project:
        assert project.testzip() is None
        model = xml.fromstring(project.read("3D/3dmodel.model"))
        settings = xml.fromstring(project.read("Metadata/Slic3r_PE_model.config"))
        config = dict(line[2:].split(" = ", 1) for line in
                      project.read("Metadata/Slic3r_PE.config").decode().splitlines()
                      if line.startswith("; ") and " = " in line)
    assert config["printer_model"] == "XL5IS" and config["support_material"] == "0"
    assert config["filament_colour"].split(";")[:2] == ["#222B39", "#FFCE00"]
    assert len(config["wiping_volumes_matrix"].split(",")) == 25
    item, = model.findall(".//{*}item")
    assert item.get("printable") == "1"
    xyz = np.array([[float(p.get(k)) for k in "xyz"] for p in model.findall(".//{*}vertex")])
    pose = np.fromstring(item.get("transform"), sep=" ").reshape(4, 3)
    placed = xyz @ pose[:3] + pose[3]
    assert np.all(placed >= -1e-6) and np.all(placed <= 360) and abs(placed[:, 2].min()) < 1e-6
    tris = [[int(p.get(k)) for k in ("v1", "v2", "v3")] for p in model.findall(".//{*}triangle")]
    volumes = settings.findall(".//volume")
    assert len(volumes) == 3
    parts = []
    start = 0
    for vol, tool in zip(volumes, ["1", "2", "2"]):
        assert vol.find("metadata[@key='extruder']").get("value") == tool
        assert int(vol.get("firstid")) == start
        end = int(vol.get("lastid")) + 1
        parts.append(solid(trimesh.Trimesh(xyz, tris[start:end])))
        start = end
    assert start == len(tris)
    dark, left, right = parts
    assert all(len(part.decompose()) == 1 for part in parts), "Disconnected XL volume"
    assert left.bounding_box()[3] < 0 < right.bounding_box()[0]
    yellow = left + right
    assert (yellow ^ dark).volume() < 1e-5
    assembly = dark + yellow
    assert (assembly - plain).volume() + (plain - assembly).volume() < 1e-4
    print("XL — dark T1 and two T2 bolts reproduce the full cradle")
    return dark


def lateral_stops(dock, place, *, gauge=False):
    # Sample both full-width bands of the STEP case, not the recessed waist.
    # The short gauge touches the lower band near the back of the case.
    depth = 4.9 if gauge else 17.1
    bands = (15.6,) if gauge else (17, 50)
    sample = md.Manifold.cube([1, 1.4, 1], center=True)
    for side in (-1, 1):
        for height in bands:
            x = (25.7384 - 0.5) * side
            patch = sample.translate([x, -depth, height])
            gap = dock.min_gap(place(patch), 3)
            assert 0.45 <= gap <= 0.47, (side, height, "side clearance", gap)
            displaced = patch.translate([0.55 * side, 0, 0])
            assert (dock ^ place(displaced)).volume() > 0.1, (side, height, "no stop")
            if not gauge:
                # Roll about the midpoint between patches. A 2° roll must
                # catch the high side and the opposite low side together.
                direction = side * np.sign(height - 33.5)
                pivoted = patch.translate([0, 0, -33.5])
                rolled = pivoted.rotate([0, 2 * direction, 0]).translate([0, 0, 33.5])
                assert (dock ^ place(rolled)).volume() > 0.1, (side, height, "roll")


def retrofit(pair, *frames):
    # Reverse the print orientation. The flat outside faces were on the bed.
    mounted = md.Manifold()
    for guide in pair.decompose():
        side = np.sign(guide.bounding_box()[0])
        placed = guide.translate([2.6 * side, -14, -29.8]).rotate([0, -90 * side, 0])
        bounds = placed.bounding_box()
        assert abs(bounds[2] - 5.6) < EPS_MM and abs(bounds[5] - 71.2) < EPS_MM
        assert abs(min(abs(bounds[0]), abs(bounds[3])) - 25.2) < EPS_MM
        # Each complete bolster must be part of the connected frame itself,
        # even before adding the yellow faces or the XL's second material.
        for frame in frames:
            assert (placed - frame).volume() < 1e-5, (side, "missing built-in bolster")
        mounted += placed
    print("Both bolsters are built into the plain, socketed and XL frames")
    return mounted


def contacts(plain, dark, faces, gauge, add_ons):
    # Flip the actual print pair over. The two plates trade sides.
    tilt = radians(22)
    origin_y = -3 - 14 * tan(tilt) - 28.3 / cos(tilt)
    mounted = md.Manifold()
    for part in faces.decompose():
        side = np.sign(part.bounding_box()[0])
        placed = part.translate([12 * side, 43, 0]).rotate([0, 180, 0]).translate([0, 0, 1.4])
        mounted += placed.rotate([68, 0, 0]).translate([0, origin_y, 0])
    assert abs(dark.min_gap(mounted.translate([0, -0.927184, 0.374607]), 2) - 0.45) < 0.001
    assert (dark ^ mounted).volume() < 1e-5 and dark.min_gap(mounted, 2) < 1e-5

    # Sweep a conservative 52 x 20.7 mm case with the original lower flats
    # through 100 mm, ending 1 mm above the seat, then settle against the back.
    def bee(travel, half_width=26):
        def h(x):
            return 2.98895 + (x - 14.61155) * 0.6549305384 / 0.7556890828
        w = half_width
        outline = [[-w, h(w)], [-9, h(9)], [9, h(9)], [w, h(w)], [w, 97 + travel], [-w, 97 + travel]]
        return md.CrossSection([outline]).extrude(20.7).rotate([90, 0, 0])

    def seated(obj):
        return obj.rotate([-22, 0, 0]).translate([0, -3, 14])

    def upright(obj):
        return obj.translate([0, 11, 0.6])

    fitted = dark + mounted
    for dock in (plain, fitted, add_ons):
        lateral_stops(dock, seated)
    lateral_stops(gauge, upright, gauge=True)
    print("Bolsters — both bands catch 2° of roll each way, gauge matches the lower band")

    # Test the original fore-aft clearance through the centre, then the
    # nominal 51.5 mm case and an oversize 52 mm case between the guides.
    centred = bee(0).translate([0, -0.65, 0])
    switch = md.Manifold.cube([17.2, 9, 12]).translate([-8.6, -18, -4])
    for dock, place in ((plain, seated), (fitted, seated), (gauge, upright)):
        for width, clearance in ((51, 0.64), (51.5, 0.45), (52, 0.20)):
            route = bee(100, width / 2).translate([0, -0.65, 1])
            assert dock.min_gap(place(route), 2) >= clearance - EPS_MM
        assert dock.min_gap(place(switch), 6) >= 4.9 - EPS_MM
        # With 0.05 mm of additional travel, both flanks should enter
        # their full contact area. The gauge samples a narrower strip.
        contact_width = 2.25 if dock is gauge else 11.7
        for x in (-33, 13):
            edge = centred ^ md.Manifold.cube([20, 30, 100]).translate([x, -25, -3])
            assert (dock ^ place(edge)).volume() < 1e-5
            contact = (dock ^ place(edge.translate([0, 0, -0.05]))).volume()
            assert contact > 0.99 * contact_width * 20.7 * 0.05

    # A 17 mm fingertip sweeps 3 mm either way under the switch.
    finger = md.Manifold.cylinder(56, 8.5, quality=64).rotate([90, 0, 0]).translate([0, -15.8, 10.8])
    swipe = (finger.translate([-3, 0, 0]) + finger.translate([3, 0, 0])).hull()
    cord = md.Manifold.cylinder(80, 3, quality=64).rotate([0, 90, 0]).translate([-40, 43.2, 9.35])
    screen = md.Manifold.cylinder(50, 18, quality=64).rotate([90, 0, 0]).translate([0.083, -20, 58.905])
    front = md.Manifold.cube([150, 50, 180]).translate([-75, -72.1, -10])
    plug = md.Manifold.cube([52, 12.15, 117]).translate([24.9, -10.15, 51.4])
    for dock in (plain, fitted):
        assert dock.min_gap(seated(bee(0)), 1) < 1e-5
        assert (dock ^ seated(bee(0))).volume() < 1e-5
        assert dock.min_gap(seated(plug), 10) > 5.5
        assert dock.min_gap(swipe, 5) >= 2 - EPS_MM
        assert dock.min_gap(cord, 2) >= 0.35 - EPS_MM
        # Check the new side tips and retain the wider opening past the front lips.
        assert dock.min_gap(seated(screen), 25) > 9
        assert (dock ^ seated(front)).min_gap(seated(screen), 25) > 18
    print("Fit — both seats engage, drop-in path, switch, screen, USB and cable are clear")


if __name__ == "__main__":
    plain = plate("stand")
    dark = plate("dark")
    xl_frame = xl_project(plain)
    add_ons = retrofit(plate("bolsters", 2), plain, dark, xl_frame)
    contacts(plain, dark, plate("faces", 2), plate("fit_test"), add_ons)
