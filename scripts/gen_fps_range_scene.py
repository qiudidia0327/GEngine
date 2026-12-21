#!/usr/bin/env python3
"""Generates the rebuilt "Neon Range" 3D FPS range scene + target prefab.

Outputs (UTF-8 JSON, 2-space indent):
  templates/fps_target/assets/scenes/main.gescene
  templates/fps_target/assets/prefabs/target.geprefab

Scene layout (right-handed, Y up, player looks toward -Z):
  * enclosed neon arena with walls, arch gates, floor light strips and crates
  * 4 point lights + 1 shadow-casting directional light (renderer supports 4 point lights)
  * 5 scored targets (Target1..Target5, prefab instances) with distinct anchor spots
  * Player -> Camera3D -> WeaponRig (blocky viewmodel + MuzzleFlash node)
  * skyline towers with emissive caps behind the back wall
"""

import json
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_SCENE = os.path.join(REPO, "templates", "fps_target", "assets", "scenes", "main.gescene")
OUT_PREFAB = os.path.join(REPO, "templates", "fps_target", "assets", "prefabs", "target.geprefab")

_uid_counter = 0x10


def uid():
    global _uid_counter
    _uid_counter += 1
    return "b1000000-0000-4000-8000-%012x" % _uid_counter


def mesh_comp(mesh, color=(1.0, 1.0, 1.0, 1.0), visible=True):
    c = list(color)
    if len(c) == 3:
        c.append(1.0)
    return {"type": "MeshComponent", "mesh": mesh, "color": c, "visible": visible}


def mat_comp(tint=(1.0, 1.0, 1.0, 1.0), metallic=0.0, roughness=0.5, emissive=0.0,
             tiling=(1.0, 1.0), uv_offset=(0.0, 0.0), texture=""):
    return {
        "type": "MaterialComponent",
        "material": "",
        "shader": "",
        "albedoTint": list(tint),
        "tiling": list(tiling),
        "uvOffset": list(uv_offset),
        "metallic": metallic,
        "roughness": roughness,
        "emissive": emissive,
        "albedoTexture": texture,
    }


def light_comp(light_type, color, intensity, radius):
    return {
        "type": "LightComponent",
        "lightType": light_type,
        "color": list(color),
        "intensity": intensity,
        "radius": radius,
    }


def circle_collider(radius=0.5):
    return {
        "type": "CircleCollider2D",
        "radius": radius,
        "offset": [0.0, 0.0],
        "trigger": True,
        "density": 1.0,
        "friction": 0.3,
        "restitution": 0.0,
    }


def camera_comp():
    return {
        "type": "CameraComponent",
        "orthographic": False,
        "orthoSize": 6.0,
        "fovY": 75.0,
        "near": 0.1,
        "far": 200.0,
        "clearColor": "0.030 0.045 0.075 1.0",
        "primary": True,
    }


def node(name, pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0), comps=None,
         children=None, script=None, prefab=None, active=True, uid_value=None):
    d = {
        "name": name,
        "kind": "Node",
        "uid": uid_value or uid(),
        "active": active,
        "transform": {"position": list(pos), "rotation": list(rot), "scale": list(scale)},
    }
    if script:
        d["script"] = script
    if prefab:
        d["prefab"] = prefab
    d["components"] = comps or []
    d["children"] = children or []
    return d


CUBE = "assets/models/cube.obj"
PLANE = "assets/models/plane.obj"
SPHERE = "assets/models/sphere.obj"

CYAN = (0.12, 0.82, 1.0, 1.0)
MAGENTA = (1.0, 0.28, 0.72, 1.0)
AMBER = (1.0, 0.72, 0.30, 1.0)
DARK = (0.075, 0.095, 0.15, 1.0)


def block(name, pos, scale, color, metallic=0.4, roughness=0.4, emissive=0.0, rot=(0, 0, 0),
          tint=(1.0, 1.0, 1.0, 1.0), active=True, prefab=None, children=None, comps=None):
    if comps is None:
        comps = [
            mesh_comp(CUBE, color),
            mat_comp(tint=tint, metallic=metallic, roughness=roughness, emissive=emissive),
        ]
    return node(name, pos=pos, rot=rot, scale=scale, comps=comps, active=active, prefab=prefab,
                children=children)


def neon(name, pos, scale, color, emissive=2.2, rot=(0, 0, 0)):
    return block(name, pos, scale, color, metallic=0.0, roughness=0.4, emissive=emissive, rot=rot)


def build_scene():
    global _uid_counter
    _uid_counter = 0x10
    children = []

    # ---- lights (1 directional + 4 point, the renderer's point light budget) ----
    children.append(node("SunLight", pos=(0.0, 10.0, 0.0), rot=(-50.0, -25.0, 0.0),
                         comps=[light_comp(0, (1.0, 0.95, 0.88), 1.05, 0.0)]))
    children.append(node("WarmLamp", pos=(0.0, 4.6, -10.5),
                         comps=[light_comp(1, (1.0, 0.68, 0.40), 1.55, 20.0)]))
    children.append(node("CoolLamp", pos=(-7.4, 4.4, -2.5),
                         comps=[light_comp(1, (0.25, 0.75, 1.0), 1.40, 16.0)]))
    children.append(node("PinkLamp", pos=(7.4, 4.4, -2.5),
                         comps=[light_comp(1, (1.0, 0.30, 0.72), 1.30, 16.0)]))

    # ---- ground ----
    ground = node("Ground", pos=(0.0, 0.0, 0.0), scale=(46.0, 1.0, 46.0), comps=[
        mesh_comp(PLANE, (1.0, 1.0, 1.0, 1.0)),
        mat_comp(tint=(0.72, 0.82, 1.0, 1.0), metallic=0.42, roughness=0.26, tiling=(12.0, 12.0),
                 texture="assets/textures/arena_tile.png"),
    ])
    children.append(ground)

    # ---- perimeter: back wall, side walls, glowing bands ----
    children.append(block("BackWall", (0.0, 3.2, -18.5), (28.0, 6.4, 0.6), (0.24, 0.27, 0.40),
                          metallic=0.0, roughness=0.92))
    children.append(neon("BackBandUpper", (0.0, 5.35, -18.12), (24.0, 0.10, 0.12), CYAN, 2.3))
    children.append(neon("BackBandMid", (0.0, 3.15, -18.12), (24.0, 0.06, 0.10), MAGENTA, 1.9))
    children.append(neon("BackBandLower", (0.0, 0.85, -18.12), (24.0, 0.07, 0.10), CYAN, 1.7))
    children.append(block("SideWallL", (-11.6, 1.7, -5.0), (0.5, 3.4, 25.0), (0.22, 0.25, 0.38),
                          metallic=0.0, roughness=0.92))
    children.append(block("SideWallR", (11.6, 1.7, -5.0), (0.5, 3.4, 25.0), (0.22, 0.25, 0.38),
                          metallic=0.0, roughness=0.92))
    children.append(neon("SideGlowL", (-11.28, 3.42, -5.0), (0.10, 0.07, 23.5), CYAN, 1.9))
    children.append(neon("SideGlowR", (11.28, 3.42, -5.0), (0.10, 0.07, 23.5), MAGENTA, 1.9))

    # vertical fins on the side walls (depth rhythm)
    fin_specs = [(-11.30, "L", CYAN), (11.30, "R", MAGENTA)]
    for x, side, color in fin_specs:
        for idx, z in enumerate((-11.5, -6.0, -0.5, 5.0)):
            c = color if idx % 2 == 0 else (MAGENTA if side == "L" else CYAN)
            children.append(neon("Fin%s%d" % (side, idx + 1), (x, 1.75, z), (0.08, 2.6, 0.42), c,
                                 1.7))

    # ---- arch gates spanning the arena ----
    for idx, (z, color) in enumerate(((-9.5, CYAN), (-1.5, MAGENTA))):
        children.append(block("Arch%dBeam" % (idx + 1), (0.0, 5.45, z), (22.6, 0.26, 0.32),
                              (0.20, 0.23, 0.34), metallic=0.0, roughness=0.92))
        children.append(neon("Arch%dStrip" % (idx + 1), (0.0, 5.29, z), (21.8, 0.05, 0.12), color,
                             1.8))
        children.append(block("Arch%dPostL" % (idx + 1), (-10.85, 2.7, z), (0.42, 5.4, 0.42),
                              (0.20, 0.23, 0.34), metallic=0.0, roughness=0.92))
        children.append(block("Arch%dPostR" % (idx + 1), (10.85, 2.7, z), (0.42, 5.4, 0.42),
                              (0.20, 0.23, 0.34), metallic=0.0, roughness=0.92))

    # ---- pillars ----
    children.append(block("PillarLeft", (-5.8, 1.7, -7.2), (1.15, 3.4, 1.15), (0.24, 0.27, 0.42),
                          metallic=0.0, roughness=0.92))
    children.append(block("PillarRight", (5.8, 1.7, -7.2), (1.15, 3.4, 1.15), (0.24, 0.27, 0.42),
                          metallic=0.0, roughness=0.92))
    children.append(neon("PillarLeftGlow", (-5.16, 1.7, -7.2), (0.09, 2.9, 0.45), CYAN, 2.1))
    children.append(neon("PillarRightGlow", (5.16, 1.7, -7.2), (0.09, 2.9, 0.45), MAGENTA, 2.1))
    children.append(block("PillarFar", (0.0, 2.3, -15.2), (1.6, 4.6, 1.4), (0.22, 0.25, 0.39),
                          metallic=0.0, roughness=0.92))
    children.append(neon("PillarFarGlow", (0.0, 2.3, -14.44), (0.36, 4.0, 0.08), CYAN, 2.0))

    # ---- neon pylons ----
    children.append(neon("NeonPylon", (-9.4, 2.5, -13.8), (0.72, 5.0, 0.72), CYAN, 1.15))
    children.append(neon("NeonPylon2", (9.4, 2.5, -13.8), (0.72, 5.0, 0.72), MAGENTA, 1.15))

    # ---- floor light strips ----
    children.append(neon("FloorStripL", (-5.2, 0.03, -2.5), (0.10, 0.03, 24.0), CYAN, 2.3))
    children.append(neon("FloorStripR", (5.2, 0.03, -2.5), (0.10, 0.03, 24.0), MAGENTA, 2.3))
    children.append(neon("OuterStripL", (-9.3, 0.03, -2.5), (0.12, 0.03, 24.5), CYAN, 1.6))
    children.append(neon("OuterStripR", (9.3, 0.03, -2.5), (0.12, 0.03, 24.5), MAGENTA, 1.6))
    children.append(neon("FrontStrip", (0.0, 0.03, 8.6), (18.4, 0.03, 0.10), CYAN, 1.8))
    children.append(neon("BackStrip", (0.0, 0.03, -13.4), (18.4, 0.03, 0.10), MAGENTA, 1.8))

    # ---- crates (also act as raycast cover) ----
    crates = [
        ("Crate1", (-3.6, 0.55, -4.8), 1.1, 12, (0.38, 0.25, 0.14, 1.0), 0.7),
        ("Crate2", (3.4, 0.45, -3.2), 0.9, 24, (0.10, 0.28, 0.32, 1.0), 0.55),
        ("Crate3", (4.1, 0.5, -5.6), 1.0, 46, (0.38, 0.25, 0.14, 1.0), 0.7),
        ("Crate4", (-7.6, 0.75, -8.2), 1.5, 9, (0.12, 0.15, 0.24, 1.0), 0.5),
        ("Crate5", (8.2, 0.6, -8.4), 1.2, 32, (0.38, 0.25, 0.14, 1.0), 0.7),
        ("Crate6", (-2.2, 0.35, -10.2), 0.7, 55, (0.10, 0.28, 0.32, 1.0), 0.55),
        ("Crate7", (1.9, 0.45, -13.2), 0.9, 18, (0.12, 0.15, 0.24, 1.0), 0.5),
        ("Crate8", (-9.6, 0.5, -2.6), 1.0, 41, (0.38, 0.25, 0.14, 1.0), 0.7),
        ("Crate9", (10.2, 0.6, -2.2), 1.2, 4, (0.10, 0.28, 0.32, 1.0), 0.55),
    ]
    for name, pos, s, rot, color, rough in crates:
        children.append(block(name, pos, (s, s, s), color, metallic=0.12, roughness=rough,
                              rot=(0.0, rot, 0.0)))

    # ---- scored targets (prefab instances; anchors consumed by fps_controller.gelua) ----
    target_specs = [
        ("Target1", (0.0, 1.8, -12.0), 1.20),
        ("Target2", (4.8, 2.3, -10.5), 1.10),
        ("Target3", (-4.8, 2.9, -10.5), 1.15),
        ("Target4", (7.2, 2.1, -6.0), 1.05),
        ("Target5", (-7.2, 2.6, -6.0), 1.10),
    ]
    for name, pos, s in target_specs:
        comps = [
            mesh_comp(SPHERE, (1.0, 0.30, 0.34, 1.0)),
            mat_comp(metallic=0.35, roughness=0.22, emissive=0.9),
            circle_collider(0.5),
        ]
        children.append(node(name, pos=pos, scale=(s, s, s), comps=comps,
                             prefab="assets/prefabs/target.geprefab"))

    # ---- player rig: Player -> Camera3D -> WeaponRig (viewmodel) ----
    gun_dark = (0.10, 0.12, 0.17, 1.0)
    gun_darker = (0.065, 0.08, 0.115, 1.0)
    weapon_children = [
        block("GunBody", (0.0, 0.0, 0.0), (0.10, 0.115, 0.44), gun_dark, metallic=0.85,
              roughness=0.30),
        block("GunBarrel", (0.0, 0.035, -0.40), (0.04, 0.04, 0.46), gun_darker, metallic=0.90,
              roughness=0.22),
        block("GunRail", (0.0, 0.082, -0.04), (0.055, 0.02, 0.30), CYAN, metallic=0.2,
              roughness=0.3, emissive=2.0),
        block("GunAccent", (0.0, -0.015, 0.075), (0.104, 0.03, 0.10), MAGENTA, metallic=0.2,
              roughness=0.35, emissive=1.6),
        block("GunGrip", (0.0, -0.13, 0.14), (0.075, 0.17, 0.10), gun_darker, metallic=0.5,
              roughness=0.5, rot=(16.0, 0.0, 0.0)),
        block("MuzzleFlash", (0.0, 0.035, -0.66), (0.16, 0.16, 0.05), (1.0, 0.86, 0.48, 1.0),
              metallic=0.0, roughness=1.0, emissive=3.5, active=False),
    ]
    weapon_rig = node("WeaponRig", pos=(0.32, -0.26, -0.66), scale=(0.58, 0.58, 0.58),
                      children=weapon_children)
    camera = node("Camera3D", pos=(0.0, 1.6, 0.0), comps=[camera_comp()],
                  children=[weapon_rig], uid_value="b1000000-0000-4000-8000-000000000003")
    player = node("Player", pos=(0.0, 0.0, 4.5), script="assets/scripts/fps_controller.gelua",
                  children=[camera], uid_value="b1000000-0000-4000-8000-000000000002")
    children.append(player)

    # ---- skyline towers behind the back wall ----
    towers = [
        ("Skyline1", -24.0, 4.2, 13.0, -38.0, CYAN),
        ("Skyline2", -17.0, 3.4, 19.0, -42.0, MAGENTA),
        ("Skyline3", -10.0, 4.6, 24.0, -44.0, CYAN),
        ("Skyline4", -3.0, 3.8, 16.0, -36.0, MAGENTA),
        ("Skyline5", 3.5, 5.0, 28.0, -46.0, CYAN),
        ("Skyline6", 10.0, 3.6, 18.0, -38.0, MAGENTA),
        ("Skyline7", 16.5, 4.4, 22.0, -43.0, CYAN),
        ("Skyline8", 23.0, 3.4, 12.0, -36.0, MAGENTA),
        ("Skyline9", -30.0, 3.0, 9.0, -33.0, MAGENTA),
        ("Skyline10", 29.0, 4.0, 15.0, -40.0, CYAN),
    ]
    for name, x, w, h, z, cap_color in towers:
        children.append(block(name, (x, h * 0.5, z), (w, h, w), (0.18, 0.21, 0.34),
                              metallic=0.0, roughness=0.92))
        children.append(neon(name + "Cap", (x, h + 0.16, z), (w * 0.92, 0.28, w * 0.92),
                             cap_color, 2.4))
    # vertical neon seams on the three nearest giants
    for name, x, w, h, z in (("Skyline3", -10.0, 4.6, 24.0, -44.0),
                             ("Skyline4", -3.0, 3.8, 16.0, -36.0),
                             ("Skyline5", 3.5, 5.0, 28.0, -46.0),
                             ("Skyline6", 10.0, 3.6, 18.0, -38.0)):
        children.append(neon(name + "Seam", (x - w * 0.36, h * 0.48, z + w * 0.5 + 0.06),
                             (0.14, h * 0.58, 0.08), CYAN if h > 17 else MAGENTA, 1.7))

    root = node("Main", uid_value="b1000000-0000-4000-8000-000000000001", children=children)
    return {"format_version": 1, "name": "Main", "root": root}


def build_prefab():
    root = {
        "name": "Target",
        "kind": "Node",
        "uid": "b2000000-0000-4000-8000-000000000001",
        "active": True,
        "transform": {"position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0],
                      "scale": [1.0, 1.0, 1.0]},
        "components": [
            mesh_comp(SPHERE, (1.0, 0.30, 0.34, 1.0)),
            mat_comp(metallic=0.35, roughness=0.22, emissive=0.9),
            circle_collider(0.5),
        ],
        "children": [],
    }
    return {"format_version": 1, "name": "Target", "root": root}


def write_json(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write("\n")


def main():
    scene = build_scene()
    write_json(OUT_SCENE, scene)
    write_json(OUT_PREFAB, build_prefab())
    print("[gen_fps_range_scene] wrote %s (%d nodes)" % (OUT_SCENE, len(scene["root"]["children"])))
    print("[gen_fps_range_scene] wrote %s" % OUT_PREFAB)


if __name__ == "__main__":
    main()