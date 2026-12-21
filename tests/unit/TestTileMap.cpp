#include "GE_Test.h"

#include "components/Collider2D.h"
#include "components/RigidBody2DComponent.h"
#include "components/TileMapComponent.h"
#include "physics/Physics2D.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "tilemap/TileMapProject.h"
#include "tilemap/TileMapRuntime.h"

#include "nlohmann/json.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ge;

namespace {

std::filesystem::path TestDir() {
    static std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "gengine_tilemap_test";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::string WriteTempFile(const std::string& name, const std::string& content) {
    const std::filesystem::path p = TestDir() / name;
    std::ofstream out(p, std::ios::binary);
    out << content;
    out.close();
    return p.string();
}

TileMapData MakeDemoMap() {
    TileMapData m;
    m.width = 8;
    m.height = 6;
    m.tileWidth = 16;
    m.tileHeight = 16;
    TileSetDef ts;
    ts.name = "atlas";
    ts.image = "assets/textures/tileset_demo.png";
    ts.tileWidth = 16;
    ts.tileHeight = 16;
    ts.columns = 4;
    ts.rows = 4;
    ts.firstGid = 1;
    ts.imageWidth = 64;
    ts.imageHeight = 64;
    ts.solidGids = {1, 2, 3, 4};
    m.tilesets.push_back(std::move(ts));
    m.AddLayer("Ground");
    m.AddLayer("Decor");
    m.SetTile(0, 0, 0, 1);
    m.SetTile(0, 1, 0, 2);
    m.SetTile(1, 0, 0, 9);
    m.SetCollision(0, 2, 0, 1); // force solid on an empty cell
    m.objects.push_back(TileObject{"spawn", 16.0f, 32.0f, 0});
    return m;
}

} // namespace

// ---------------------------------------------------------------------------
// .getilemap JSON round trip + bad file rejection
// ---------------------------------------------------------------------------
GE_TEST(tilemap, project_json_roundtrip) {
    TileMapData m = MakeDemoMap();
    const nlohmann::json j = m.ToJson();
    GE_CHECK_EQ(j["format"].get<std::string>(), std::string("GEngine.TileMap"));
    GE_CHECK_EQ(j["format_version"].get<int>(), 1);

    TileMapData loaded;
    std::string error;
    GE_CHECK(loaded.FromJson(j, &error));
    GE_CHECK_EQ(loaded.width, 8);
    GE_CHECK_EQ(loaded.height, 6);
    GE_CHECK_EQ(loaded.tileWidth, 16);
    GE_CHECK_EQ(loaded.LayerCount(), 2);
    GE_CHECK_EQ(loaded.tilesets.size(), 1u);
    GE_CHECK_EQ(loaded.tilesets[0].image, std::string("assets/textures/tileset_demo.png"));
    GE_CHECK_EQ(loaded.tilesets[0].solidGids.size(), 4u);
    GE_CHECK_EQ(loaded.GetTile(0, 0, 0), 1);
    GE_CHECK_EQ(loaded.GetTile(0, 1, 0), 2);
    GE_CHECK_EQ(loaded.GetTile(1, 0, 0), 9);
    GE_CHECK_EQ(loaded.GetCollisionOverride(0, 2, 0), 1);
    GE_CHECK_EQ(loaded.objects.size(), 1u);
    GE_CHECK_EQ(loaded.objects[0].name, std::string("spawn"));

    const std::string path = (TestDir() / "roundtrip.getilemap").string();
    GE_CHECK(m.SaveToFile(path));
    TileMapData fromFile;
    GE_CHECK(fromFile.LoadFromFile(path));
    GE_CHECK_EQ(fromFile.width, 8);
    GE_CHECK_EQ(fromFile.GetTile(0, 1, 0), 2);
    GE_CHECK_EQ(fromFile.CountSolidCells(), m.CountSolidCells());
}

GE_TEST(tilemap, bad_files_rejected) {
    TileMapData m;
    std::string error;
    GE_CHECK_FALSE(m.LoadFromFile((TestDir() / "does_not_exist.getilemap").string(), &error));
    GE_CHECK_FALSE(error.empty());

    const std::string bad = WriteTempFile("bad.getilemap", "{ this is not json");
    GE_CHECK_FALSE(m.LoadFromFile(bad, &error));

    TileMapData wrongFormat;
    const std::string wrong = WriteTempFile("wrong.getilemap",
                                            R"({"format":"Other","width":1,"height":1})");
    GE_CHECK_FALSE(wrongFormat.LoadFromFile(wrong, &error));
}

// ---------------------------------------------------------------------------
// Layer / grid editing operations
// ---------------------------------------------------------------------------
GE_TEST(tilemap, layer_and_grid_editing) {
    TileMapData m;
    m.width = 4;
    m.height = 4;
    m.tileWidth = 16;
    m.tileHeight = 16;
    const int l0 = m.AddLayer("L0");
    GE_CHECK_EQ(l0, 0);
    const int l1 = m.AddLayer("L1");
    GE_CHECK_EQ(l1, 1);
    GE_CHECK(m.RenameLayer(1, "Top"));
    GE_CHECK_EQ(m.layers[1].name, std::string("Top"));
    m.SetLayerVisible(1, false);
    GE_CHECK_FALSE(m.layers[1].visible);
    m.SetLayerOpacity(1, 0.5f);
    GE_CHECK_NEAR(m.layers[1].opacity, 0.5f, 0.001f);

    GE_CHECK(m.SetTile(0, 1, 2, 7));
    GE_CHECK_EQ(m.GetTile(0, 1, 2), 7);
    GE_CHECK_FALSE(m.SetTile(0, 99, 0, 1)); // out of bounds

    // Resize keeps the overlapping region.
    m.Resize(6, 5);
    GE_CHECK_EQ(m.width, 6);
    GE_CHECK_EQ(m.height, 5);
    GE_CHECK_EQ(m.GetTile(0, 1, 2), 7);
    GE_CHECK_EQ(m.GetTile(0, 5, 0), 0);

    // Flood fill.
    m.Resize(3, 3);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) m.SetTile(0, c, r, 1);
    GE_CHECK_EQ(m.FloodFill(0, 0, 0, 2), 9);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) GE_CHECK_EQ(m.GetTile(0, c, r), 2);

    // Fill rect normalizes reversed corners (2x2 region from (1,1) to (2,2)).
    GE_CHECK_EQ(m.FillRect(0, 2, 2, 1, 1, 5), 4);
    GE_CHECK_EQ(m.GetTile(0, 1, 1), 5);
    GE_CHECK_EQ(m.GetTile(0, 2, 2), 5);
    GE_CHECK_EQ(m.GetTile(0, 2, 0), 2);

    // Remove layer.
    GE_CHECK(m.RemoveLayer(1));
    GE_CHECK_EQ(m.LayerCount(), 1);
    GE_CHECK_FALSE(m.RemoveLayer(99));
}

GE_TEST(tilemap, collision_overrides_and_solid_gids) {
    TileMapData m = MakeDemoMap();
    // gid 1 is solid by tileset default.
    GE_CHECK(m.IsSolidGid(1));
    GE_CHECK_FALSE(m.IsSolidGid(9));
    GE_CHECK(m.IsCellSolid(0, 0, 0)); // gid 1, solid by tileset default
    GE_CHECK(m.IsCellSolid(0, 1, 0)); // gid 2, also in solidGids {1,2,3,4}
    // Override force non-solid on a solid cell.
    GE_CHECK(m.SetCollision(0, 0, 0, 2));
    GE_CHECK_FALSE(m.IsCellSolid(0, 0, 0));
    // Override force solid on an empty cell.
    GE_CHECK(m.SetCollision(0, 3, 3, 1));
    GE_CHECK(m.IsCellSolid(0, 3, 3));
    // Union across layers.
    GE_CHECK(m.IsCellSolidUnion(3, 3));
    GE_CHECK_GT(m.CountSolidCells(), 0);
}

// ---------------------------------------------------------------------------
// Atlas gid -> source rect / UV with margin & spacing
// ---------------------------------------------------------------------------
GE_TEST(tilemap, atlas_uv_margin_spacing) {
    TileMapData m;
    m.width = 2;
    m.height = 2;
    m.tileWidth = 16;
    m.tileHeight = 16;
    TileSetDef ts;
    ts.tileWidth = 16;
    ts.tileHeight = 16;
    ts.columns = 4;
    ts.rows = 4;
    ts.margin = 2;
    ts.spacing = 1;
    ts.firstGid = 1;
    ts.imageWidth = 68; // 4*16 + 3*1 + 2*2 = 71? use explicit UV math via image size
    ts.imageHeight = 68;
    m.tilesets.push_back(ts);

    AtlasRect r1;
    GE_CHECK(m.GidToAtlas(1, r1));
    GE_CHECK_EQ(r1.x, 2);
    GE_CHECK_EQ(r1.y, 2);
    GE_CHECK_EQ(r1.w, 16);
    GE_CHECK_NEAR(r1.u0, 2.0f / 68.0f, 1e-5f);
    GE_CHECK_NEAR(r1.v0, 2.0f / 68.0f, 1e-5f);
    GE_CHECK_NEAR(r1.u1, 18.0f / 68.0f, 1e-5f);

    AtlasRect r2;
    GE_CHECK(m.GidToAtlas(2, r2)); // local id 1 -> column 1
    GE_CHECK_EQ(r2.x, 2 + 1 * (16 + 1));
    GE_CHECK_EQ(r2.y, 2);

    AtlasRect r6;
    GE_CHECK(m.GidToAtlas(6, r6)); // local id 5 -> col1,row1
    GE_CHECK_EQ(r6.x, 19);
    GE_CHECK_EQ(r6.y, 19);

    GE_CHECK_FALSE(m.GidToAtlas(0, r1));
    GE_CHECK_FALSE(m.GidToAtlas(999, r1));
}

// ---------------------------------------------------------------------------
// Tiled import: TMX CSV + external TSX + Tiled JSON
// ---------------------------------------------------------------------------
GE_TEST(tilemap, import_tmx_csv_and_tsx) {
    const std::string tmx = R"(<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" tiledversion="1.10.0" orientation="orthogonal" width="4" height="3" tilewidth="16" tileheight="16">
  <tileset firstgid="1" name="embedded" tilewidth="16" tileheight="16" spacing="0" margin="0" columns="2">
    <image source="tiles.png" width="32" height="16"/>
  </tileset>
  <layer name="L0" width="4" height="3">
    <data encoding="csv">1,2,0,1,2,1,0,0,1,1,2,0</data>
  </layer>
  <objectgroup name="Objects">
    <object name="spawn" x="16" y="32" gid="0"/>
  </objectgroup>
</map>)";
    const std::string tmxPath = WriteTempFile("map.tmx", tmx);
    TileMapData m;
    std::string error;
    GE_CHECK(TileMapData::ImportTiled(tmxPath, m, &error));
    GE_CHECK_EQ(m.width, 4);
    GE_CHECK_EQ(m.height, 3);
    GE_CHECK_EQ(m.tileWidth, 16);
    GE_CHECK_EQ(m.LayerCount(), 1);
    GE_CHECK_EQ(m.GetTile(0, 0, 0), 1);
    GE_CHECK_EQ(m.GetTile(0, 1, 0), 2);
    GE_CHECK_EQ(m.GetTile(0, 3, 2), 0);
    GE_CHECK_EQ(m.tilesets.size(), 1u);
    GE_CHECK(m.tilesets[0].image.find("tiles.png") != std::string::npos);
    GE_CHECK_EQ(m.objects.size(), 1u);
    GE_CHECK_EQ(m.objects[0].name, std::string("spawn"));

    // External .tsx.
    const std::string tsx = R"(<?xml version="1.0" encoding="UTF-8"?>
<tileset version="1.10" tiledversion="1.10.0" name="ext" tilewidth="16" tileheight="16" columns="2">
  <image source="ext.png" width="32" height="16"/>
</tileset>)";
    WriteTempFile("ext.tsx", tsx);
    const std::string tmxExt = R"(<map version="1.10" orientation="orthogonal" width="2" height="2" tilewidth="16" tileheight="16">
  <tileset firstgid="1" source="ext.tsx"/>
  <layer name="L"><data encoding="csv">1,2,2,1</data></layer>
</map>)";
    const std::string tmxExtPath = WriteTempFile("map_ext.tmx", tmxExt);
    TileMapData m2;
    GE_CHECK(TileMapData::ImportTiled(tmxExtPath, m2, &error));
    GE_CHECK_EQ(m2.tilesets.size(), 1u);
    GE_CHECK(m2.tilesets[0].image.find("ext.png") != std::string::npos);
    GE_CHECK_EQ(m2.tilesets[0].firstGid, 1);
    GE_CHECK_EQ(m2.GetTile(0, 0, 1), 2);
    GE_CHECK_EQ(m2.GetTile(0, 1, 1), 1);
}

GE_TEST(tilemap, import_tiled_json) {
    const std::string tmj = R"({
      "tiledversion":"1.10.0", "orientation":"orthogonal",
      "width":3, "height":2, "tilewidth":16, "tileheight":16,
      "tilesets":[{"firstgid":1,"name":"t","tilewidth":16,"tileheight":16,
                   "columns":2,"rows":1,"image":"t.png","imagewidth":32,"imageheight":16}],
      "layers":[{"name":"L","type":"tilelayer","visible":true,"opacity":1.0,
                 "data":[1,2,3,0,1,2]}],
      "objects":[]
    })";
    const std::string path = WriteTempFile("map.tmj", tmj);
    TileMapData m;
    std::string error;
    GE_CHECK(TileMapData::ImportTiled(path, m, &error));
    GE_CHECK_EQ(m.width, 3);
    GE_CHECK_EQ(m.height, 2);
    GE_CHECK_EQ(m.tilesets.size(), 1u);
    GE_CHECK_EQ(m.tilesets[0].image, std::string("t.png"));
    GE_CHECK_EQ(m.GetTile(0, 0, 0), 1);
    GE_CHECK_EQ(m.GetTile(0, 2, 0), 3);
    GE_CHECK_EQ(m.GetTile(0, 0, 1), 0);
}

// ---------------------------------------------------------------------------
// TileMapComponent JSON: new fields + legacy v1 compatibility
// ---------------------------------------------------------------------------
GE_TEST(tilemap, component_json_new_and_legacy) {
    TileMapComponent comp;
    comp.columns = 3;
    comp.rows = 2;
    comp.cellSize = Vec2{2.0f, 3.0f};
    comp.color = Vec4{1.0f, 0.5f, 0.2f, 0.8f};
    comp.visible = false;
    comp.tiles = {"a.png", "", "b.png", "c.png", "d.png", ""};
    comp.mapPath = "maps/demo.getilemap";
    comp.collisionEnabled = true;

    nlohmann::json j;
    WriteTileMapComponentFields(comp, j);
    GE_CHECK_EQ(j["mapPath"].get<std::string>(), std::string("maps/demo.getilemap"));
    GE_CHECK_EQ(j["collisionEnabled"].get<bool>(), true);
    GE_CHECK_EQ(j["columns"].get<int>(), 3);
    GE_CHECK_EQ(j["tiles"].size(), 6u);

    TileMapComponent restored;
    ReadTileMapComponentFields(restored, j);
    GE_CHECK_EQ(restored.columns, 3);
    GE_CHECK_EQ(restored.rows, 2);
    GE_CHECK_EQ(restored.tiles.size(), 6u);
    GE_CHECK_EQ(restored.tiles[0], std::string("a.png"));
    GE_CHECK_EQ(restored.tiles[2], std::string("b.png"));
    GE_CHECK_EQ(restored.mapPath, std::string("maps/demo.getilemap"));
    GE_CHECK_EQ(restored.collisionEnabled, true);
    GE_CHECK_NEAR(restored.cellSize.x, 2.0f, 1e-5f);
    GE_CHECK_NEAR(restored.color.w, 0.8f, 1e-5f);
    GE_CHECK_FALSE(restored.visible);

    // Old v1 scene JSON (no mapPath/collisionEnabled) must still load.
    const nlohmann::json oldJson = R"({
      "columns":2,"rows":2,"cellSize":[1,1],"color":[1,1,1,1],"visible":true,
      "tiles":["x.png","","y.png","z.png"]
    })"_json;
    TileMapComponent old;
    ReadTileMapComponentFields(old, oldJson);
    GE_CHECK_EQ(old.columns, 2);
    GE_CHECK_EQ(old.rows, 2);
    GE_CHECK_EQ(old.tiles.size(), 4u);
    GE_CHECK_EQ(old.tiles[2], std::string("y.png"));
    GE_CHECK_FALSE(old.collisionEnabled);
    GE_CHECK(old.mapPath.empty());
}

// ---------------------------------------------------------------------------
// CollectQuads: count / UV / layer order / world transform
// ---------------------------------------------------------------------------
GE_TEST(tilemap, collect_quads_count_uv_order) {
    Scene scene("TileMapTest");
    Node* node = scene.CreateNode("Map");
    node->SetPosition({10.0f, 0.0f, 0.0f});
    auto* tm = node->AddComponent(std::make_unique<TileMapComponent>());
    TileMapData m;
    m.width = 2;
    m.height = 2;
    m.tileWidth = 16;
    m.tileHeight = 16;
    TileSetDef ts;
    ts.tileWidth = 16;
    ts.tileHeight = 16;
    ts.columns = 4;
    ts.rows = 4;
    ts.firstGid = 1;
    ts.imageWidth = 64;
    ts.imageHeight = 64;
    m.tilesets.push_back(ts);
    m.AddLayer("Bottom");
    m.AddLayer("Top");
    m.SetTile(0, 0, 0, 1);
    m.SetTile(0, 1, 0, 2);
    m.SetTile(1, 0, 0, 6);
    tm->map = std::move(m);

    std::vector<TileQuad> quads;
    TileMapRuntime::CollectQuads(scene, quads);
    GE_CHECK_EQ(quads.size(), 3u);

    // Bottom layer quads come before the top layer quad.
    GE_CHECK_EQ(quads[0].gid, 1);
    GE_CHECK_EQ(quads[1].gid, 2);
    GE_CHECK_EQ(quads[2].gid, 6);
    GE_CHECK_LT(quads[0].layerOrder, quads[2].layerOrder);

    // UVs for gid 1 (top-left atlas tile).
    GE_CHECK_NEAR(quads[0].u0, 0.0f, 1e-5f);
    GE_CHECK_NEAR(quads[0].v0, 0.0f, 1e-5f);
    GE_CHECK_NEAR(quads[0].u1, 0.25f, 1e-5f);
    GE_CHECK_NEAR(quads[0].v1, 0.25f, 1e-5f);

    // World transform: node at x=10, tile (0,0) local center (8,-8).
    GE_CHECK_NEAR(quads[0].center.x, 18.0f, 1e-4f);
    GE_CHECK_NEAR(quads[0].center.y, -8.0f, 1e-4f);
    GE_CHECK_NEAR(quads[0].size.x, 16.0f, 1e-4f);
}

// ---------------------------------------------------------------------------
// Physics: dynamic ball lands on merged tile fixtures; raycast hits; non-solid passes
// ---------------------------------------------------------------------------
GE_TEST(tilemap, physics_ball_lands_on_tile_and_raycast) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("TilePhysics");
    Node* tileNode = scene.CreateNode("TileMap");
    tileNode->SetPosition({-5.0f, 0.0f, 0.0f});
    auto* tm = tileNode->AddComponent(std::make_unique<TileMapComponent>());
    TileMapData m;
    m.width = 10;
    m.height = 10;
    m.tileWidth = 1.0f;
    m.tileHeight = 1.0f;
    TileSetDef ts;
    ts.tileWidth = 1;
    ts.tileHeight = 1;
    ts.columns = 1;
    ts.rows = 1;
    ts.firstGid = 1;
    ts.solidGids = {1};
    m.tilesets.push_back(ts);
    m.AddLayer("Ground");
    for (int c = 0; c < 10; ++c) m.SetTile(0, c, 3, 1); // row 3 top surface at y=-3.0
    tm->map = std::move(m);
    tm->collisionEnabled = true;

    Node* ball = scene.CreateNode("Ball");
    ball->SetPosition({0.0f, 5.0f, 0.0f});
    auto* rb = ball->AddComponent(std::make_unique<RigidBody2DComponent>());
    rb->bodyType = BodyType2D::Dynamic;
    rb->fixedRotation = true;
    auto* ballCol = ball->AddComponent(std::make_unique<BoxCollider2D>());
    ballCol->size = {1.0f, 1.0f};

    scene.Start();
    GE_CHECK_EQ(physics.BodyCount(), 2);

    for (int i = 0; i < 300; ++i) physics.Step(1.0f / 50.0f);
    // Ball half-height 0.5 resting on tile top y=-3.0 => center ~ -2.5.
    GE_CHECK_NEAR(ball->Position().y, -2.5f, 0.2f);
    GE_CHECK_NEAR(rb->LinearVelocity().y, 0.0f, 0.25f);

    // Raycast from above hits the tile node (ignore the resting ball itself).
    Node* hit = physics.Raycast({0.0f, 6.0f}, {0.0f, -6.0f}, ball);
    GE_CHECK(hit != nullptr);
    GE_CHECK_EQ(hit, tileNode);

    scene.Clear();
    physics.Shutdown();
}

GE_TEST(tilemap, physics_non_solid_tiles_do_not_block) {
    Physics2D& physics = Physics2D::Get();
    physics.Initialize({0.0f, -9.81f});

    Scene scene("TilePhysicsNonSolid");
    Node* tileNode = scene.CreateNode("TileMap");
    auto* tm = tileNode->AddComponent(std::make_unique<TileMapComponent>());
    TileMapData m;
    m.width = 4;
    m.height = 4;
    m.tileWidth = 1.0f;
    m.tileHeight = 1.0f;
    TileSetDef ts;
    ts.tileWidth = 1;
    ts.tileHeight = 1;
    ts.columns = 1;
    ts.rows = 1;
    ts.firstGid = 1;
    ts.solidGids = {1};
    m.tilesets.push_back(ts);
    m.AddLayer("L");
    m.SetTile(0, 0, 0, 1);
    tm->map = std::move(m);
    tm->collisionEnabled = false; // collision disabled => no fixtures

    scene.Start();
    GE_CHECK_EQ(physics.BodyCount(), 0);
    Node* hit = physics.Raycast({0.0f, 5.0f}, {0.0f, -5.0f});
    GE_CHECK(hit == nullptr);

    scene.Clear();
    physics.Shutdown();
}
