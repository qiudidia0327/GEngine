#!/usr/bin/env python3
"""Generates simple built-in OBJ models (cube, plane, sphere) for 3D scenes.

Usage: python scripts/gen_models.py <output_dir> [<output_dir> ...]
The generated meshes are unit-sized and centered (plane sits on y=0, 1x1 in XZ).
"""
import math
import os
import sys


def write_obj(path, name, vertices, indices):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    lines = ["# GEngine built-in model: " + name, "o " + name]
    for pos, normal, uv in vertices:
        lines.append("v %.6f %.6f %.6f" % pos)
    for _, normal, _ in vertices:
        lines.append("vn %.6f %.6f %.6f" % normal)
    for _, _, uv in vertices:
        lines.append("vt %.6f %.6f" % uv)
    for i in range(0, len(indices), 3):
        a, b, c = indices[i], indices[i + 1], indices[i + 2]
        lines.append("f %d/%d/%d %d/%d/%d %d/%d/%d" % (
            a + 1, a + 1, a + 1, b + 1, b + 1, b + 1, c + 1, c + 1, c + 1))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def add_quad(verts, indices, corners, normal):
    # corners: 4 positions in CCW order seen from outside.
    n = normal
    c = cross(sub(corners[1], corners[0]), sub(corners[2], corners[0]))
    if dot(c, n) < 0:
        corners = [corners[0], corners[3], corners[2], corners[1]]
    base = len(verts)
    uvs = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]
    for p, uv in zip(corners, uvs):
        verts.append((p, n, uv))
    indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])


def make_cube():
    h = 0.5
    verts = []
    indices = []
    faces = [
        ((0, 0, 1), [(-h, -h, h), (h, -h, h), (h, h, h), (-h, h, h)]),
        ((0, 0, -1), [(h, -h, -h), (-h, -h, -h), (-h, h, -h), (h, h, -h)]),
        ((1, 0, 0), [(h, -h, h), (h, -h, -h), (h, h, -h), (h, h, h)]),
        ((-1, 0, 0), [(-h, -h, -h), (-h, -h, h), (-h, h, h), (-h, h, -h)]),
        ((0, 1, 0), [(-h, h, h), (h, h, h), (h, h, -h), (-h, h, -h)]),
        ((0, -1, 0), [(-h, -h, -h), (h, -h, -h), (h, -h, h), (-h, -h, h)]),
    ]
    for normal, corners in faces:
        add_quad(verts, indices, corners, normal)
    return verts, indices


def make_plane():
    h = 0.5
    verts = []
    indices = []
    corners = [(-h, 0.0, -h), (h, 0.0, -h), (h, 0.0, h), (-h, 0.0, h)]
    add_quad(verts, indices, corners, (0.0, 1.0, 0.0))
    return verts, indices


def make_sphere(radius=0.5, segments=24, rings=16):
    verts = []
    indices = []
    grid = []
    for ring in range(rings + 1):
        v = ring / rings
        phi = math.pi * v  # 0 at top (+Y)
        y = math.cos(phi)
        r = math.sin(phi)
        row = []
        for seg in range(segments + 1):
            u = seg / segments
            theta = 2.0 * math.pi * u
            x = r * math.sin(theta)
            z = r * math.cos(theta)
            p = (x * radius, y * radius, z * radius)
            n = (x, y, z)
            row.append((p, n, (u, v)))
        grid.append(row)
    for ring in range(rings):
        for seg in range(segments):
            a = grid[ring][seg]
            b = grid[ring + 1][seg]
            c = grid[ring + 1][seg + 1]
            d = grid[ring][seg + 1]
            base = len(verts)
            verts.extend([a, b, c, d])
            # Outward facing winding (cross product aligned with outward normal).
            tri1 = (base, base + 1, base + 2)
            tri2 = (base, base + 2, base + 3)
            for tri in (tri1, tri2):
                p0, p1, p2 = verts[tri[0]][0], verts[tri[1]][0], verts[tri[2]][0]
                cn = cross(sub(p1, p0), sub(p2, p0))
                center = ((p0[0] + p1[0] + p2[0]) / 3.0, (p0[1] + p1[1] + p2[1]) / 3.0,
                          (p0[2] + p1[2] + p2[2]) / 3.0)
                if dot(cn, center) >= 0:
                    indices.extend(tri)
                else:
                    indices.extend((tri[0], tri[2], tri[1]))
    return verts, indices


def main():
    targets = sys.argv[1:] or ["assets/models"]
    models = {"cube": make_cube(), "plane": make_plane(), "sphere": make_sphere()}
    for target in targets:
        for name, (verts, indices) in models.items():
            path = os.path.join(target, name + ".obj")
            write_obj(path, name, verts, indices)
            print("wrote", path, len(verts), "verts", len(indices) // 3, "tris")


if __name__ == "__main__":
    main()
