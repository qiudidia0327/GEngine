#include "GE_Test.h"

#include "render/WorldDrawList.h"
#include "scripting/LuaVM.h"

#include <cstring>
#include <initializer_list>
#include <string>

using namespace ge;

namespace {

void AppendFloats(std::string& out, std::initializer_list<float> vals) {
    for (float v : vals) {
        char buf[4];
        std::memcpy(buf, &v, 4);
        out.append(buf, 4);
    }
}

} // namespace

// WorldDrawList::DrawSheetBatch: bulk world-sprite enqueue used by horde scenes
// (ge.draw_sheet_batch). Verifies the 48-byte record layout, atlas UV math, frame wrapping,
// invalid-record skipping and invalid-input handling.
GE_TEST(horde, draw_sheet_batch_packs_records_and_uvs) {
    WorldDrawList& world = WorldDrawList::Get();
    world.ClearTextureCache();
    world.Clear();

    std::string packed;
    // Record 0: x=1, y=2, w=3, h=4, frame=9 (8x4 sheet), rot=0.5, rgba, flipX=1
    AppendFloats(packed, {1.0f, 2.0f, 3.0f, 4.0f, 9.0f, 0.5f, 1.0f, 0.5f, 0.25f, 0.75f, 1.0f, 0.0f});
    // Record 1: negative frame wraps: -1 -> frame 31 (col 7, row 3), flipY=1
    AppendFloats(packed, {0.0f, 0.0f, 1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f});
    // Record 2: zero width -> skipped (same rule as DrawSheet)
    AppendFloats(packed, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f});
    // Trailing partial record (3 bytes) must be ignored, not read out of bounds.
    packed.append("\x01\x02\x03", 3);

    const int pushed = world.DrawSheetBatch(-1, 8, 4, packed.data(), packed.size());
    GE_CHECK_EQ(pushed, 2);
    GE_CHECK_EQ(static_cast<int>(world.CommandCount()), 2);

    const WorldSpriteCmd& a = world.Sprites()[0];
    GE_CHECK_NEAR(a.x, 1.0f, 1e-6f);
    GE_CHECK_NEAR(a.y, 2.0f, 1e-6f);
    GE_CHECK_NEAR(a.w, 3.0f, 1e-6f);
    GE_CHECK_NEAR(a.h, 4.0f, 1e-6f);
    GE_CHECK_NEAR(a.rotation, 0.5f, 1e-6f);
    GE_CHECK_NEAR(a.color.x, 1.0f, 1e-6f);
    GE_CHECK_NEAR(a.color.y, 0.5f, 1e-6f);
    GE_CHECK_NEAR(a.color.z, 0.25f, 1e-6f);
    GE_CHECK_NEAR(a.color.w, 0.75f, 1e-6f);
    GE_CHECK(a.flipX);
    GE_CHECK(!a.flipY);
    GE_CHECK_EQ(a.texHandle, -1);

    // Frame 9 of 8 columns -> col 1, row 1. UVs must match the single-sprite DrawSheet path.
    world.DrawSheet(-1, 1.0f, 2.0f, 3.0f, 4.0f, 8, 4, 9, 0.5f, Vec4{1.0f, 0.5f, 0.25f, 0.75f}, true, false);
    GE_CHECK_EQ(static_cast<int>(world.CommandCount()), 3);
    const WorldSpriteCmd& ref = world.Sprites()[2];
    GE_CHECK_NEAR(a.u0, ref.u0, 1e-6f);
    GE_CHECK_NEAR(a.v0, ref.v0, 1e-6f);
    GE_CHECK_NEAR(a.u1, ref.u1, 1e-6f);
    GE_CHECK_NEAR(a.v1, ref.v1, 1e-6f);
    GE_CHECK_NEAR(a.u0, 1.0f / 8.0f + 0.0005f, 1e-6f);
    GE_CHECK_NEAR(a.v0, 1.0f / 4.0f + 0.0005f, 1e-6f);

    const WorldSpriteCmd& b = world.Sprites()[1];
    GE_CHECK(!b.flipX);
    GE_CHECK(b.flipY);
    GE_CHECK_NEAR(b.u0, 7.0f / 8.0f + 0.0005f, 1e-6f);
    GE_CHECK_NEAR(b.v0, 3.0f / 4.0f + 0.0005f, 1e-6f);

    // Invalid arguments: ignored without enqueueing anything.
    world.Clear();
    GE_CHECK_EQ(world.DrawSheetBatch(-1, 0, 4, packed.data(), packed.size()), 0);
    GE_CHECK_EQ(world.DrawSheetBatch(-1, 8, -1, packed.data(), packed.size()), 0);
    GE_CHECK_EQ(world.DrawSheetBatch(-1, 8, 4, nullptr, 0), 0);
    GE_CHECK_EQ(static_cast<int>(world.CommandCount()), 0);
    world.ClearTextureCache();
}

GE_TEST(horde, lua_draw_sheet_batch_and_clock_ms) {
    WorldDrawList::Get().ClearTextureCache();
    WorldDrawList::Get().Clear();
    LuaVM vm;
    GE_CHECK(vm.Initialize());

    const char* script = R"(
local rec = '<' .. string.rep('f', 12)
local packed = string.pack(rec .. rec .. rec,
  3, 4, 5, 6, 2, 0, 1, 1, 1, 1, 0, 0,
  7, 8, 1, 1, 0, 0, 1, 1, 1, 1, 1, 0,
  0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0)
assert(ge.draw_sheet_batch(-1, 8, 4, packed) == 2)
assert(ge.sprite_command_count() == 2)
-- Invalid cols must be rejected with a warning (returns 0, adds nothing).
assert(ge.draw_sheet_batch(-1, 0, 4, packed) == 0)
assert(ge.sprite_command_count() == 2)
-- A trailing partial record is ignored; the complete record still lands.
local partial = string.pack('<ffff', 1, 2, 3, 4) .. 'abc'
assert(ge.draw_sheet_batch(-1, 8, 4, partial) == 0)
-- Monotonic millisecond clock for Lua-side profiling.
local t1 = ge.clock_ms()
local t2 = ge.clock_ms()
assert(type(t1) == 'number' and t1 > 0 and t2 >= t1)
)";
    GE_CHECK(vm.RunString(script, "=horde_batch"));

    const auto& cmds = WorldDrawList::Get().Sprites();
    GE_CHECK_EQ(static_cast<int>(cmds.size()), 2);
    GE_CHECK_NEAR(cmds[0].x, 3.0f, 1e-6f);
    GE_CHECK_NEAR(cmds[1].y, 8.0f, 1e-6f);
    GE_CHECK(cmds[1].flipX);
    WorldDrawList::Get().Clear();
    WorldDrawList::Get().ClearTextureCache();
}