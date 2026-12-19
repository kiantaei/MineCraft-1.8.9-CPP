#include "blocks.h"
#include <cstring>
#include <vector>

namespace mcpp {

namespace {

constexpr uint32_t NO_TINT = 0;
constexpr uint32_t GRASS_TINT = 0x79C05A;
constexpr uint32_t LEAVES_TINT = 0x48B518;
constexpr uint32_t FOLIAGE_TINT = 0x77AB2F;

const BlockDef MISSING_DEF = {200, "unknown", BlockRender::Opaque, true, NO_TINT};

// Meta variant texture tables -------------------------------------------------
const char* planksTex(uint8_t meta) {
    static const char* t[6] = {"planks_oak", "planks_spruce", "planks_birch",
                               "planks_jungle", "planks_acacia", "planks_big_oak"};
    uint8_t m = meta & 7;
    return t[m < 6 ? m : 0];
}
const char* logSideTex(uint8_t id, uint8_t meta) {
    if (id == 17) {
        static const char* t[4] = {"log_oak", "log_spruce", "log_birch", "log_jungle"};
        return t[meta & 3];
    }
    return (meta & 1) ? "log_big_oak" : "log_acacia"; // log2
}
const char* logTopTex(uint8_t id, uint8_t meta) {
    if (id == 17) {
        static const char* t[4] = {"log_oak_top", "log_spruce_top", "log_birch_top",
                                   "log_jungle_top"};
        return t[meta & 3];
    }
    return (meta & 1) ? "log_big_oak_top" : "log_acacia_top";
}
const char* leavesTex(uint8_t id, uint8_t meta, uint32_t& tint) {
    if (id == 18) {
        static const char* t[4] = {"leaves_oak", "leaves_spruce", "leaves_birch",
                                   "leaves_jungle"};
        int v = meta & 3;
        tint = (v == 1) ? FOLIAGE_TINT : (v == 2 ? NO_TINT : LEAVES_TINT);
        return t[v];
    }
    tint = LEAVES_TINT;
    return (meta & 1) ? "leaves_big_oak" : "leaves_acacia";
}
const char* woolTex(uint8_t meta) {
    static const char* t[16] = {
        "wool_colored_white", "wool_colored_orange", "wool_colored_magenta",
        "wool_colored_light_blue", "wool_colored_yellow", "wool_colored_lime",
        "wool_colored_pink", "wool_colored_gray", "wool_colored_silver",
        "wool_colored_cyan", "wool_colored_purple", "wool_colored_blue",
        "wool_colored_brown", "wool_colored_green", "wool_colored_red",
        "wool_colored_black"};
    return t[meta & 15];
}
const char* stainedClayTex(uint8_t meta) {
    static const char* t[16] = {
        "hardened_clay_stained_white", "hardened_clay_stained_orange",
        "hardened_clay_stained_magenta", "hardened_clay_stained_light_blue",
        "hardened_clay_stained_yellow", "hardened_clay_stained_lime",
        "hardened_clay_stained_pink", "hardened_clay_stained_gray",
        "hardened_clay_stained_silver", "hardened_clay_stained_cyan",
        "hardened_clay_stained_purple", "hardened_clay_stained_blue",
        "hardened_clay_stained_brown", "hardened_clay_stained_green",
        "hardened_clay_stained_red", "hardened_clay_stained_black"};
    return t[meta & 15];
}
const char* sandstoneSide(uint8_t meta) {
    switch (meta & 3) {
        case 1: return "sandstone_carved";
        case 2: return "sandstone_smooth";
        default: return "sandstone_normal";
    }
}
const char* stonebrickTex(uint8_t meta) {
    static const char* t[4] = {"stonebrick", "stonebrick_mossy", "stonebrick_cracked",
                               "stonebrick_carved"};
    return t[meta & 3];
}
const char* prismarineTex(uint8_t meta) {
    static const char* t[3] = {"prismarine_rough", "prismarine_bricks", "prismarine_dark"};
    return t[meta % 3];
}
const char* quartzTex(uint8_t meta, int face) {
    if ((meta & 3) == 1) return "quartz_block_chiseled";
    if ((meta & 3) == 2) return (face == 1 || face == 0) ? "quartz_column_top" : "quartz_column_side";
    return (face == 1 || face == 0) ? "quartz_top" : "quartz_side";
}

// name -> texture mapping for blocks without meta variants --------------------
struct NamedTex {
    const char* name;
    const char* top;
    const char* side;
    const char* bottom;
};
const NamedTex NAMED[] = {
    {"stone", "stone", "stone", "stone"},
    {"grass", "grass_top", "grass_side", "dirt"},
    {"dirt", "dirt", "dirt", "dirt"},
    {"cobblestone", "cobblestone", "cobblestone", "cobblestone"},
    {"bedrock", "bedrock", "bedrock", "bedrock"},
    {"sand", "sand", "sand", "sand"},
    {"gravel", "gravel", "gravel", "gravel"},
    {"gold_ore", "gold_ore", "gold_ore", "gold_ore"},
    {"iron_ore", "iron_ore", "iron_ore", "iron_ore"},
    {"coal_ore", "coal_ore", "coal_ore", "coal_ore"},
    {"diamond_ore", "diamond_ore", "diamond_ore", "diamond_ore"},
    {"lapis_ore", "lapis_ore", "lapis_ore", "lapis_ore"},
    {"redstone_ore", "redstone_ore", "redstone_ore", "redstone_ore"},
    {"emerald_ore", "emerald_ore", "emerald_ore", "emerald_ore"},
    {"quartz_ore", "quartz_ore", "quartz_ore", "quartz_ore"},
    {"gold_block", "gold_block", "gold_block", "gold_block"},
    {"iron_block", "iron_block", "iron_block", "iron_block"},
    {"diamond_block", "diamond_block", "diamond_block", "diamond_block"},
    {"lapis_block", "lapis_block", "lapis_block", "lapis_block"},
    {"emerald_block", "emerald_block", "emerald_block", "emerald_block"},
    {"coal_block", "coal_block", "coal_block", "coal_block"},
    {"redstone_block", "redstone_block", "redstone_block", "redstone_block"},
    {"obsidian", "obsidian", "obsidian", "obsidian"},
    {"glass", "glass", "glass", "glass"},
    {"stained_glass", "glass", "glass", "glass"},
    {"glass_pane", "glass", "glass", "glass"},
    {"sponge", "sponge", "sponge", "sponge"},
    {"lava", "lava_still", "lava_still", "lava_still"},
    {"flowing_lava", "lava_still", "lava_still", "lava_still"},
    {"water", "water_still", "water_still", "water_still"},
    {"flowing_water", "water_still", "water_still", "water_still"},
    {"brick_block", "brick", "brick", "brick"},
    {"bookshelf", "planks_oak", "bookshelf", "planks_oak"},
    {"mossy_cobblestone", "cobblestone_mossy", "cobblestone_mossy", "cobblestone_mossy"},
    {"mob_spawner", "mob_spawner", "mob_spawner", "mob_spawner"},
    {"tnt", "tnt_top", "tnt_side", "tnt_bottom"},
    {"crafting_table", "crafting_table_top", "crafting_table_front", "planks_oak"},
    {"furnace", "furnace_top", "furnace_front_off", "furnace_top"},
    {"lit_furnace", "furnace_top", "furnace_front_on", "furnace_top"},
    {"dispenser", "furnace_top", "dispenser_front", "furnace_top"},
    {"dropper", "dropper_top", "dropper_front", "furnace_side"},
    {"noteblock", "noteblock", "noteblock", "noteblock"},
    {"sandstone", "sandstone_top", "sandstone_normal", "sandstone_bottom"},
    {"chest", "chest_top", "chest_side", "chest_top"},
    {"trapped_chest", "chest_top", "chest_side", "chest_top"},
    {"enderchest", "enderchest_top", "enderchest", "enderchest_top"},
    {"farmland", "farmland_dry", "dirt", "dirt"},
    {"double_stone_slab", "stone_slab_top", "stone_slab_side", "stone_slab_top"},
    {"stone_slab", "stone_slab_top", "stone_slab_side", "stone_slab_top"},
    {"double_wooden_slab", "planks_oak", "planks_oak", "planks_oak"},
    {"wooden_slab", "planks_oak", "planks_oak", "planks_oak"},
    {"ice", "ice", "ice", "ice"},
    {"packed_ice", "ice_packed", "ice_packed", "ice_packed"},
    {"snow", "snow", "snow", "snow"},
    {"cactus", "cactus_top", "cactus_side", "cactus_bottom"},
    {"clay", "clay", "clay", "clay"},
    {"jukebox", "jukebox_top", "jukebox_side", "jukebox_top"},
    {"pumpkin", "pumpkin_top", "pumpkin_side", "pumpkin_top"},
    {"lit_pumpkin", "pumpkin_top", "pumpkin_face_on", "pumpkin_top"},
    {"netherrack", "netherrack", "netherrack", "netherrack"},
    {"soul_sand", "soul_sand", "soul_sand", "soul_sand"},
    {"glowstone", "glowstone", "glowstone", "glowstone"},
    {"stonebrick", "stonebrick", "stonebrick", "stonebrick"},
    {"brown_mushroom_block", "mushroom_block_skin_brown", "mushroom_block_skin_brown", "mushroom_block_skin_brown"},
    {"red_mushroom_block", "mushroom_block_skin_red", "mushroom_block_skin_red", "mushroom_block_skin_red"},
    {"iron_bars", "iron_bars", "iron_bars", "iron_bars"},
    {"melon_block", "melon_top", "melon_side", "melon_top"},
    {"mycelium", "mycelium_top", "mycelium_side", "dirt"},
    {"nether_brick", "nether_brick", "nether_brick", "nether_brick"},
    {"enchanting_table", "enchanting_table_top", "enchanting_table_side", "enchanting_table_bottom"},
    {"cauldron", "cauldron_top", "cauldron_side", "cauldron_bottom"},
    {"end_portal_frame", "end_portal_frame_top", "end_portal_frame_side", "end_stone"},
    {"end_stone", "end_stone", "end_stone", "end_stone"},
    {"redstone_lamp", "redstone_lamp_off", "redstone_lamp_off", "redstone_lamp_off"},
    {"lit_redstone_lamp", "redstone_lamp_on", "redstone_lamp_on", "redstone_lamp_on"},
    {"command_block", "command_block", "command_block", "command_block"},
    {"beacon", "beacon", "beacon", "beacon"},
    {"anvil", "anvil_top", "anvil", "anvil"},
    {"hardened_clay", "hardened_clay", "hardened_clay", "hardened_clay"},
    {"stained_hardened_clay", "hardened_clay_stained_white", "hardened_clay_stained_white", "hardened_clay_stained_white"},
    {"prismarine", "prismarine_rough", "prismarine_rough", "prismarine_rough"},
    {"hay_block", "hay_top", "hay_side", "hay_top"},
    {"quartz_block", "quartz_top", "quartz_side", "quartz_top"},
    {"quartz_stairs", "quartz_side", "quartz_side", "quartz_side"},
    {"slime", "slime", "slime", "slime"},
    {"sea_lantern", "sea_lantern", "sea_lantern", "sea_lantern"},
    {"oak_stairs", "planks_oak", "planks_oak", "planks_oak"},
    {"spruce_stairs", "planks_spruce", "planks_spruce", "planks_spruce"},
    {"birch_stairs", "planks_birch", "planks_birch", "planks_birch"},
    {"jungle_stairs", "planks_jungle", "planks_jungle", "planks_jungle"},
    {"acacia_stairs", "planks_acacia", "planks_acacia", "planks_acacia"},
    {"dark_oak_stairs", "planks_big_oak", "planks_big_oak", "planks_big_oak"},
    {"stone_stairs", "cobblestone", "cobblestone", "cobblestone"},
    {"brick_stairs", "brick", "brick", "brick"},
    {"stone_brick_stairs", "stonebrick", "stonebrick", "stonebrick"},
    {"nether_brick_stairs", "nether_brick", "nether_brick", "nether_brick"},
    {"sandstone_stairs", "sandstone_normal", "sandstone_normal", "sandstone_normal"},
    {"red_sandstone_stairs", "red_sandstone", "red_sandstone", "red_sandstone"},
    {"fence", "planks_oak", "planks_oak", "planks_oak"},
    {"fence_gate", "planks_oak", "planks_oak", "planks_oak"},
    {"nether_brick_fence", "nether_brick", "nether_brick", "nether_brick"},
    {"cobblestone_wall", "cobblestone", "cobblestone", "cobblestone"},
    {"monster_egg", "stone", "stone", "stone"},
    {"planks", "planks_oak", "planks_oak", "planks_oak"},
    {"log", "log_oak_top", "log_oak", "log_oak_top"},
    {"log2", "log_acacia_top", "log_acacia", "log_acacia_top"},
    {"leaves", "leaves_oak", "leaves_oak", "leaves_oak"},
    {"leaves2", "leaves_acacia", "leaves_acacia", "leaves_acacia"},
    {"wool", "wool_colored_white", "wool_colored_white", "wool_colored_white"},
};

const NamedTex* findNamed(const char* name) {
    if (!name) return nullptr;
    for (const NamedTex& nt : NAMED)
        if (std::strcmp(nt.name, name) == 0) return &nt;
    return nullptr;
}

// Cross-plant textures (rendered as an X shape)
const char* crossTex(const char* name) {
    struct CP { const char* name; const char* tex; };
    static const CP cps[] = {
        {"tallgrass", "tallgrass"}, {"tall_grass", "tallgrass"},
        {"deadbush", "deadbush"}, {"yellow_flower", "flower_yellow"},
        {"red_flower", "flower_rose"}, {"brown_mushroom", "mushroom_brown"},
        {"red_mushroom", "mushroom_red"}, {"torch", "torch_on"},
        {"unlit_redstone_torch", "redstone_torch_off"},
        {"lit_redstone_torch", "redstone_torch_on"},
        {"redstone_torch", "redstone_torch_on"},
        {"web", "web"}, {"reeds", "reeds"}, {"wheat", "wheat_stage_7"},
        {"carrots", "carrots_stage_3"}, {"potatoes", "potatoes_stage_3"},
        {"nether_wart", "nether_wart_stage_2"}, {"vine", "vine"},
        {"rail", "rail_flat"}, {"golden_rail", "rail_golden"},
        {"detector_rail", "rail_detector"}, {"activator_rail", "rail_activator"},
        {"double_plant", "double_plant_grass_bottom"}, {"sapling", "sapling_oak"},
        {"lever", "cobblestone"},
    };
    for (const CP& cp : cps)
        if (std::strcmp(cp.name, name) == 0) return cp.tex;
    return nullptr;
}

} // namespace

const BlockDef& blockDef(uint8_t id) {
    static const std::vector<BlockDef> defs = [] {
        std::vector<BlockDef> v;
        for (const GenDef& g : kGenDefs) {
            BlockDef d;
            d.id = static_cast<uint8_t>(g.id);
            d.name = g.name;
            d.render = static_cast<BlockRender>(g.render);
            d.solid = g.solid;
            d.tint = g.tint;
            v.push_back(d);
        }
        return v;
    }();
    for (const BlockDef& d : defs)
        if (d.id == id) return d;
    return MISSING_DEF;
}

const char* blockName(uint8_t id) { return blockDef(id).name; }
bool isSolid(uint8_t id) { return blockDef(id).solid; }
bool isOpaqueCube(uint8_t id) { return blockDef(id).render == BlockRender::Opaque; }
BlockRender renderType(uint8_t id) { return blockDef(id).render; }

BlockFace faceTexture(uint8_t id, uint8_t meta, int face) {
    const BlockDef& d = blockDef(id);
    BlockFace f{nullptr, d.tint};
    const char* name = d.name;
    if (!name) return f;

    switch (d.render) {
        case BlockRender::Cross: {
            f.texture = crossTex(name);
            if (id == 31 || id == 175) f.tint = GRASS_TINT;
            if (id == 83) f.tint = FOLIAGE_TINT;
            return f;
        }
        case BlockRender::Invisible:
            return f;
        default:
            break;
    }

    // meta variants first
    switch (id) {
        case 5: f.texture = planksTex(meta); return f;
        case 17: case 162:
            f.texture = (face == 0 || face == 1) ? logTopTex(id, meta) : logSideTex(id, meta);
            return f;
        case 18: case 161: f.texture = leavesTex(id, meta, f.tint); return f;
        case 35: f.texture = woolTex(meta); return f;
        case 159: f.texture = stainedClayTex(meta); return f;
        case 24:
            f.texture = (face == 0) ? "sandstone_bottom"
                        : (face == 1) ? "sandstone_top"
                                      : sandstoneSide(meta);
            return f;
        case 98: f.texture = stonebrickTex(meta); return f;
        case 168: f.texture = prismarineTex(meta); return f;
        case 155: f.texture = quartzTex(meta, face); return f;
        default: break;
    }

    const NamedTex* nt = findNamed(name);
    if (!nt) {
        f.texture = "missingno"; // unknown -> checker tile
        return f;
    }
    switch (face) {
        case 0: f.texture = nt->bottom; break;
        case 1: f.texture = nt->top; break;
        default: f.texture = nt->side; break;
    }
    if (id == 2 && face == 1) f.tint = GRASS_TINT;
    return f;
}

const char* iconTextureFor(uint8_t id, uint8_t meta) {
    BlockFace f = faceTexture(id, meta, 2);
    if (!f.texture) f = faceTexture(id, meta, 1);
    return f.texture ? f.texture : "stone";
}

} // namespace mcpp
