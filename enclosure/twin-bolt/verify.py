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
    assert left.bounding_box()[3] < 0 < right.bounding_box()[0]
    yellow = left + right
    assert (yellow ^ dark).volume() < 1e-5
    assembly = dark + yellow
    assert (assembly - plain).volume() + (plain - assembly).volume() < 1e-4
    print("XL — dark T1 and two T2 bolts reproduce the full cradle")


def contacts(plain, dark, faces, gauge):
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
    def bee(travel):
        def h(x):
            return 2.98895 + (x - 14.61155) * 0.6549305384 / 0.7556890828
        outline = [[-26, h(26)], [-9, h(9)], [9, h(9)], [26, h(26)], [26, 97 + travel], [-26, 97 + travel]]
        return md.CrossSection([outline]).extrude(20.7).rotate([90, 0, 0])

    def seated(obj):
        return obj.rotate([-22, 0, 0]).translate([0, -3, 14])

    def upright(obj):
        return obj.translate([0, 11, 1.2])

    # Centre the proxy so the rear wall cannot mask a gap at either seat.
    # With 0.05 mm of additional travel both flanks must enter their supports.
    route = bee(100).translate([0, -0.65, 1])
    centred = bee(0).translate([0, -0.65, 0])
    switch = md.Manifold.cube([17.2, 9, 12]).translate([-8.6, -18, -4])
    fitted = dark + mounted
    for dock, place in ((plain, seated), (fitted, seated), (gauge, upright)):
        assert dock.min_gap(place(route), 2) >= 0.64 - EPS_MM
        assert dock.min_gap(place(switch), 6) >= 4.9 - EPS_MM
        for x in (-33, 13):
            edge = centred ^ md.Manifold.cube([20, 30, 100]).translate([x, -25, -3])
            assert (dock ^ place(edge)).volume() < 1e-5
            assert (dock ^ place(edge.translate([0, 0, -0.05]))).volume() > 5

    # A 17 mm fingertip sweeps 3 mm either way under the switch.
    finger = md.Manifold.cylinder(56, 8.5, quality=64).rotate([90, 0, 0]).translate([0, -15.8, 10.8])
    swipe = (finger.translate([-3, 0, 0]) + finger.translate([3, 0, 0])).hull()
    cord = md.Manifold.cylinder(80, 3, quality=64).rotate([0, 90, 0]).translate([-40, 43.2, 9.35])
    screen = md.Manifold.cylinder(50, 18, quality=64).rotate([90, 0, 0]).translate([0.083, -20, 58.905])
    plug = md.Manifold.cube([52, 12.15, 117]).translate([24.9, -10.15, 51.4])
    for dock in (plain, fitted):
        assert dock.min_gap(seated(bee(0)), 1) < 1e-5
        assert (dock ^ seated(bee(0))).volume() < 1e-5
        assert dock.min_gap(seated(plug), 10) > 5.5
        assert dock.min_gap(swipe, 5) >= 2 - EPS_MM
        assert dock.min_gap(cord, 2) >= 0.35 - EPS_MM
        assert dock.min_gap(seated(screen), 25) > 18
    print("Fit — both seats engage, drop-in path, switch, screen, USB and cable are clear")


if __name__ == "__main__":
    plain = plate("stand")
    xl_project(plain)
    contacts(plain, plate("dark"), plate("faces", 2), plate("fit_test"))
