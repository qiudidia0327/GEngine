#!/usr/bin/env python3
"""Generates assets/scenes/main.gescene for NEON BREAKER.

The playfield is an XZ plane at y = 1 (camera looks down from +Z/+Y):
    x: -12.75 (left wall) .. +12.75 (right wall)
    z: -15.95 (back wall, bricks live around z = -13..-7) .. +12 (danger line)
All layout constants here must stay in sync with assets/scripts/neon_breaker.gelua.

Usage:  python tools/gen_scene.py
"""
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCENE_PATH = os.path.join(ROOT, "assets", "scenes", "main.gescene")
PROJECT_PATH = os.path.join(ROOT, "project.geproj")

# ---- layout shared with the Lua controller --------------------------------------------
BRICK_ROWS = 4
BRICK_COLS = 9
ROW_Z = [-13.0, -11.0, -9.0, -7.0]
COL_X = [-10.4 + 2.6 * c for c in range(BRICK_COLS)]
ROW_COLORS = [
    (0.15, 0.85, 1.0),   # far row: cyan
    (1.0, 0.25, 0.7),    # magenta
    (1.0, 0.62, 0.15),   # amber
    (0.42, 1.0, 0.36),   # near row: lime
]
TRAIL_COUNT = 12
DEBRIS_COUNT = 18

_uid = 0


def next_uid():
    global _uid
    _uid += 1
    return "c1000000-0000-4000-8000-%012d" % _uid


def mesh(mesh_path, color=(1.0, 1.0, 1.0, 1.0), visible=True):
    return {"type": "MeshComponent", "mesh": mesh_path, "color": list(color), "visible": visible}


def material(albedo="", tint=(1.0, 1.0, 1.0, 1.0), tiling=(1.0, 1.0), uv_offset=(0.0, 0.0),
             metallic=0.0, roughness=0.5, emissive=0.0):
    return {
        "type": "MaterialComponent",
        "material": "",
        "shader": "",
        "albedoTexture": albedo,
        "albedoTint": list(tint),
        "tiling": list(tiling),
        "uvOffset": list(uv_offset),
        "metallic": metallic,
        "roughness": roughness,
        "emissive": emissive,
    }


def light(light_type, color, intensity, radius=0.0):
    return {"type": "LightComponent", "lightType": light_type, "color": list(color),
            "intensity": intensity, "radius": radius}


def node(name, pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), active=True,
         components=None, children=None, script=None):
    n = {
        "name": name,
        "kind": "Node",
        "uid": next_uid(),
        "active": active,
        "transform": {"position": [float(v) for v in pos], "rotation": [float(v) for v in rot],
                      "scale": [float(v) for v in scale]},
        "components": components or [],
        "children": children or [],
    }
    if script:
        n["script"] = script
    return n


def build_root():
    children = []

    # ---- controller node (the only Lua script in the scene) ---------------------------
    children.append(node("Game", script="assets/scripts/neon_breaker.gelua"))

    # ---- camera ------------------------------------------------------------------------
    children.append(node("MainCamera", pos=(0.0, 18.5, 22.5), rot=(-37.0, 0.0, 0.0), components=[{
        "type": "CameraComponent", "orthographic": False, "orthoSize": 6.0, "fovY": 50.0,
        "near": 0.1, "far": 200.0, "clearColor": [0.016, 0.026, 0.06, 1.0], "primary": True}]))

    # ---- lights (max 4 point lights; + 1 directional with shadow map) -----------------
    children.append(node("SunLight", pos=(0.0, 10.0, 0.0), rot=(-55.0, -25.0, 0.0), components=[
        light(0, (0.55, 0.66, 1.0), 0.85)]))
    children.append(node("LampLeft", pos=(-10.5, 4.2, -1.5), components=[
        light(1, (1.0, 0.25, 0.7), 2.0, 13.0)]))
    children.append(node("LampRight", pos=(10.5, 4.2, -1.5), components=[
        light(1, (0.2, 0.8, 1.0), 2.0, 13.0)]))

    # ---- arena floor -------------------------------------------------------------------
    children.append(node("Floor", pos=(0.0, 0.0, -4.0), scale=(34.0, 1.0, 34.0), components=[
        mesh("assets/models/plane.obj", (1.0, 1.0, 1.0, 1.0)),
        material(albedo="assets/textures/floor_grid.png", tint=(0.8, 0.92, 1.0, 1.0),
                 tiling=(10.0, 10.0), metallic=0.1, roughness=0.34, emissive=0.55),
    ]))

    # ---- neon rails (arena boundary + brick-wall base) ---------------------------------
    rail_specs = [
        ("RailLeft", (-13.3, 0.4, -2.0), (0.45, 0.8, 28.0), (0.25, 0.9, 1.0)),
        ("RailRight", (13.3, 0.4, -2.0), (0.45, 0.8, 28.0), (1.0, 0.3, 0.78)),
        ("RailBack", (0.0, 0.4, -16.3), (27.0, 0.8, 0.45), (0.55, 0.42, 1.0)),
        ("RailFront", (0.0, 0.16, 12.1), (27.0, 0.32, 0.35), (0.2, 0.38, 0.85)),
    ]
    for name, pos, scale, color in rail_specs:
        children.append(node(name, pos=pos, scale=scale, components=[
            mesh("assets/models/cube.obj", color + (1.0,)),
            material(roughness=0.3, metallic=0.05, emissive=1.25),
        ]))

    # ---- backdrop: dark monoliths + two neon spires ------------------------------------
    pillars = [(-15.0, 9.0), (-9.0, 7.5), (-3.0, 9.5), (3.0, 8.0), (9.0, 10.0), (15.0, 7.2)]
    for i, (px, ph) in enumerate(pillars):
        children.append(node("Monolith%d" % (i + 1), pos=(px, ph * 0.5, -20.5), scale=(2.4, ph, 2.4),
                             components=[
                                 mesh("assets/models/cube.obj", (0.08, 0.11, 0.22, 1.0)),
                                 material(roughness=0.55, metallic=0.2, emissive=0.22),
                             ]))
    children.append(node("NeonSpireLeft", pos=(-15.5, 4.5, -19.2), scale=(0.45, 9.0, 0.45), components=[
        mesh("assets/models/cube.obj", (0.55, 0.4, 1.0, 1.0)),
        material(roughness=0.3, emissive=1.5)]))
    children.append(node("NeonSpireRight", pos=(15.5, 4.5, -19.2), scale=(0.45, 9.0, 0.45), components=[
        mesh("assets/models/cube.obj", (0.2, 0.9, 1.0, 1.0)),
        material(roughness=0.3, emissive=1.5)]))

    # ---- floating sky cubes (slowly rotated by Lua for parallax) -----------------------
    sky_specs = [
        ((-16.5, 8.0, -9.0), 1.2, (0.5, 0.36, 0.95)),
        ((15.8, 9.0, -12.0), 1.0, (0.18, 0.78, 0.95)),
        ((-11.5, 12.5, -22.0), 0.9, (0.95, 0.62, 0.25)),
        ((10.5, 11.8, -22.0), 1.0, (0.95, 0.28, 0.68)),
        ((17.5, 6.2, -2.0), 0.75, (0.4, 0.9, 0.35)),
        ((-18.0, 6.6, -2.5), 0.8, (0.55, 0.72, 0.95)),
    ]
    for i, (pos, size, color) in enumerate(sky_specs):
        children.append(node("SkyCube%d" % (i + 1), pos=pos, rot=(20.0 * i, 35.0 * i, 12.0 * i),
                             scale=(size, size, size), components=[
                                 mesh("assets/models/cube.obj", color + (1.0,)),
                                 material(roughness=0.3, metallic=0.15, emissive=0.85),
                             ]))

    # ---- bricks: 4 rows x 9 columns ----------------------------------------------------
    for r in range(BRICK_ROWS):
        for c in range(BRICK_COLS):
            color = ROW_COLORS[r]
            children.append(node("Brick_%d_%d" % (r, c), pos=(COL_X[c], 1.05, ROW_Z[r]),
                                 scale=(2.15, 0.75, 1.25), components=[
                                     mesh("assets/models/cube.obj", color + (1.0,)),
                                     material(albedo="assets/textures/brick_glow.png",
                                              tint=(1.0, 1.0, 1.0, 1.0), roughness=0.3,
                                              metallic=0.1, emissive=0.9),
                                 ]))

    # ---- ball (+ child point light so the glow follows it) ------------------------------
    children.append(node("Ball", pos=(0.0, 1.1, 6.8), scale=(0.68, 0.68, 0.68), components=[
        mesh("assets/models/sphere.obj", (1.0, 0.84, 0.42, 1.0)),
        material(roughness=0.15, metallic=0.0, emissive=1.7),
    ], children=[
        node("BallLight", pos=(0.0, 0.7, 0.0), components=[light(1, (1.0, 0.78, 0.42), 2.4, 10.0)]),
    ]))

    # ---- paddle (+ child cyan light) ---------------------------------------------------
    children.append(node("Paddle", pos=(0.0, 0.7, 9.0), scale=(4.4, 0.7, 1.0), components=[
        mesh("assets/models/cube.obj", (0.2, 0.9, 1.0, 1.0)),
        material(roughness=0.25, metallic=0.1, emissive=1.15),
    ], children=[
        node("PaddleLight", pos=(0.0, 0.8, 0.0), components=[light(1, (0.25, 0.8, 1.0), 1.8, 8.0)]),
    ]))

    # ---- glowing ball trail (pool of inactive spheres) ---------------------------------
    for i in range(TRAIL_COUNT):
        t = i / float(TRAIL_COUNT - 1)
        color = (1.0, 0.8 - 0.52 * t, 0.35 + 0.1 * t, 1.0)
        s = 0.5 - 0.34 * t
        children.append(node("Trail%d" % (i + 1), pos=(0.0, 1.1, 0.0), scale=(s, s, s), active=False,
                             components=[
                                 mesh("assets/models/sphere.obj", color),
                                 material(roughness=0.35, emissive=1.5),
                             ]))

    # ---- debris pool (inactive cubes flung out of smashed bricks) ----------------------
    for i in range(DEBRIS_COUNT):
        children.append(node("Debris%d" % (i + 1), pos=(0.0, 0.3, 0.0), active=False,
                             scale=(0.3, 0.3, 0.3), components=[
                                 mesh("assets/models/cube.obj", (1.0, 0.55, 0.22, 1.0)),
                                 material(roughness=0.4, metallic=0.1, emissive=1.6),
                             ]))

    return node("Main", children=children)


def main():
    scene = {"format_version": 1, "name": "Main", "root": build_root()}
    os.makedirs(os.path.dirname(SCENE_PATH), exist_ok=True)
    with open(SCENE_PATH, "w", encoding="utf-8") as f:
        json.dump(scene, f, indent=2)
        f.write("\n")
    project = {
        "format_version": 1,
        "name": "Neon Breaker",
        "engine_version": "4.1.0",
        "template": "neon_breaker",
        "description": "NEON BREAKER：3D 霓虹打砖块（固定斜视角 + 发射光球 + 连击/关卡/自动演示 + HUD）",
        "start_scene": "assets/scenes/main.gescene",
    }
    with open(PROJECT_PATH, "w", encoding="utf-8") as f:
        json.dump(project, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print("scene   ->", SCENE_PATH)
    print("project ->", PROJECT_PATH)


if __name__ == "__main__":
    main()