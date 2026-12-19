#include "mesher.h"
#include "../world/blocks.h"
#include "../world/world.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace mcpp {

namespace {

struct FaceDef {
    int8_t n[3];        // normal
    uint8_t corners[4][3];
    uint8_t uvs[4][2];
    float shade;
    int8_t t1[3];       // direction of +u
    int8_t t2[3];       // direction of +v
};

const FaceDef FACES[6] = {
    // +Y top
    {{0, 1, 0}, {{0,1,0},{0,1,1},{1,1,1},{1,1,0}}, {{0,0},{0,1},{1,1},{1,0}}, 1.0f, {1,0,0}, {0,0,1}},
    // -Y bottom
    {{0, -1, 0}, {{0,0,0},{1,0,0},{1,0,1},{0,0,1}}, {{0,0},{1,0},{1,1},{0,1}}, 0.5f, {1,0,0}, {0,0,1}},
    // +X east
    {{1, 0, 0}, {{1,0,1},{1,0,0},{1,1,0},{1,1,1}}, {{0,1},{1,1},{1,0},{0,0}}, 0.6f, {0,0,-1}, {0,1,0}},
    // -X west
    {{-1, 0, 0}, {{0,0,0},{0,0,1},{0,1,1},{0,1,0}}, {{0,1},{1,1},{1,0},{0,0}}, 0.6f, {0,0,1}, {0,1,0}},
    // +Z south
    {{0, 0, 1}, {{0,0,1},{1,0,1},{1,1,1},{0,1,1}}, {{0,1},{1,1},{1,0},{0,0}}, 0.8f, {1,0,0}, {0,1,0}},
    // -Z north
    {{0, 0, -1}, {{1,0,0},{0,0,0},{0,1,0},{1,1,0}}, {{0,1},{1,1},{1,0},{0,0}}, 0.8f, {-1,0,0}, {0,1,0}},
};

float lightBrightness(uint8_t level) {
    // vanilla-like curve: 0.8^(15 - level)
    float v = 1.0f;
    for (int i = level; i < 15; i++) v *= 0.8f;
    return 0.031f + 0.969f * v;
}

const float AO_LEVELS[4] = {0.45f, 0.65f, 0.82f, 1.0f};

// FACES[] order -> 1.8 face numbers (0=bottom,1=top,2=-Z,3=+Z,4=-X,5=+X)
const int FACE_ID[6] = {1, 0, 5, 4, 3, 2};

// copies a nibble array cell
inline uint8_t nib(const uint8_t* arr, int idx) {
    uint8_t pair = arr[idx >> 1];
    return (idx & 1) ? uint8_t(pair >> 4) : uint8_t(pair & 0x0F);
}

struct LocalSection {
    const uint8_t* ids = nullptr;
    const uint8_t* meta = nullptr;
    const uint8_t* light = nullptr;
    bool present = false;
};

// 3x3 neighborhood of sections around the one being meshed
struct Neighborhood {
    LocalSection sec[3][3]; // [dz][dx] with center at [1][1]
    int sy = 0;
    int32_t cx = 0, cz = 0;

    uint8_t idAt(int lx, int ly, int lz) const {
        if (ly < 0 || ly > 15) return 0;
        int dx = 0, dz = 0;
        if (lx < 0) { dx = -1; lx += 16; } else if (lx > 15) { dx = 1; lx -= 16; }
        if (lz < 0) { dz = -1; lz += 16; } else if (lz > 15) { dz = 1; lz -= 16; }
        const LocalSection& s = sec[dz + 1][dx + 1];
        if (!s.present) return 0;
        int idx = ly * 256 + lz * 16 + lx;
        return s.ids[idx];
    }
    uint8_t metaAt(int lx, int ly, int lz) const {
        if (ly < 0 || ly > 15) return 0;
        int dx = 0, dz = 0;
        if (lx < 0) { dx = -1; lx += 16; } else if (lx > 15) { dx = 1; lx -= 16; }
        if (lz < 0) { dz = -1; lz += 16; } else if (lz > 15) { dz = 1; lz -= 16; }
        const LocalSection& s = sec[dz + 1][dx + 1];
        if (!s.present) return 0;
        int idx = ly * 256 + lz * 16 + lx;
        return nib(s.meta, idx);
    }
    uint8_t lightAt(int lx, int ly, int lz) const {
        if (ly < 0 || ly > 15) return 15;
        int dx = 0, dz = 0;
        if (lx < 0) { dx = -1; lx += 16; } else if (lx > 15) { dx = 1; lx -= 16; }
        if (lz < 0) { dz = -1; lz += 16; } else if (lz > 15) { dz = 1; lz -= 16; }
        const LocalSection& s = sec[dz + 1][dx + 1];
        if (!s.present) return 15;
        int idx = ly * 256 + lz * 16 + lx;
        return nib(s.light, idx);
    }
    bool opaqueAt(int lx, int ly, int lz) const {
        if (ly < 0 || ly > 15) return false;
        return isOpaqueCube(idAt(lx, ly, lz));
    }
};

bool faceHidden(uint8_t id, uint8_t neighborId) {
    if (isOpaqueCube(neighborId)) return true;
    if (neighborId == id) {
        // merge identical transparent cubes (glass-glass, water-water)
        BlockRender r = renderType(id);
        if (r == BlockRender::Translucent) return true;
        if (id == 20 || id == 95 || id == 161) return true; // glass family
    }
    return false;
}

void emitQuad(std::vector<ChunkVertex>& out, const ChunkVertex v[4]) {
    out.push_back(v[0]);
    out.push_back(v[1]);
    out.push_back(v[2]);
    out.push_back(v[0]);
    out.push_back(v[2]);
    out.push_back(v[3]);
}

} // namespace

bool meshSection(const World& world, int32_t cx, int32_t sy, int32_t cz, Atlas& atlas,
                 SectionMesh& out) {
    World::SectionData data[9];
    world.fetchSectionGroup(cx, cz, int(sy), data);

    Neighborhood nb;
    nb.sy = sy;
    nb.cx = cx;
    nb.cz = cz;
    static const int offs[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                   {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    for (int i = 0; i < 9; i++) {
        int dx = offs[i][0] + 1, dz = offs[i][1] + 1;
        nb.sec[dz][dx].ids = data[i].ids.get();
        nb.sec[dz][dx].meta = data[i].meta.get();
        nb.sec[dz][dx].light = data[i].light.get();
        nb.sec[dz][dx].present = data[i].present;
    }
    if (!nb.sec[1][1].present) return false;

    int baseY = sy * 16;
    for (int ly = 0; ly < 16; ly++) {
        for (int lz = 0; lz < 16; lz++) {
            for (int lx = 0; lx < 16; lx++) {
                int idx = ly * 256 + lz * 16 + lx;
                uint8_t id = nb.sec[1][1].ids[idx];
                if (id == 0) continue;
                uint8_t meta = nib(nb.sec[1][1].meta, idx);
                BlockRender render = renderType(id);

                if (render == BlockRender::Cross) {
                    // two crossed quads, both windings
                    BlockFace f = faceTexture(id, meta, 2);
                    if (!f.texture) continue;
                    AtlasTile t = atlas.tile(f.texture);
                    float u0 = float(t.u0), v0 = float(t.v0);
                    float u1 = float(t.u1), v1 = float(t.v1);
                    float light = lightBrightness(nb.lightAt(lx, ly, lz));
                    float tint[3] = {((f.tint >> 16) & 0xFF) / 255.0f,
                                     ((f.tint >> 8) & 0xFF) / 255.0f,
                                     (f.tint & 0xFF) / 255.0f};
                    float L = light;
                    if (f.tint) L *= (tint[0] + tint[1] + tint[2]) / 3.0f * 1.4f;
                    const float a = 0.1465f, b = 0.8535f;
                    ChunkVertex quadA[4] = {
                        {float(lx + a), float(baseY + ly), float(lz + a), u0, v1, L},
                        {float(lx + b), float(baseY + ly), float(lz + b), u1, v1, L},
                        {float(lx + b), float(baseY + ly + 1), float(lz + b), u1, v0, L},
                        {float(lx + a), float(baseY + ly + 1), float(lz + a), u0, v0, L}};
                    ChunkVertex quadB[4] = {
                        {float(lx + a), float(baseY + ly), float(lz + b), u0, v1, L},
                        {float(lx + b), float(baseY + ly), float(lz + a), u1, v1, L},
                        {float(lx + b), float(baseY + ly + 1), float(lz + a), u1, v0, L},
                        {float(lx + a), float(baseY + ly + 1), float(lz + b), u0, v0, L}};
                    emitQuad(out.solid, quadA);
                    ChunkVertex revA[4] = {quadA[3], quadA[2], quadA[1], quadA[0]};
                    emitQuad(out.solid, revA);
                    emitQuad(out.solid, quadB);
                    ChunkVertex revB[4] = {quadB[3], quadB[2], quadB[1], quadB[0]};
                    emitQuad(out.solid, revB);
                    continue;
                }

                if (render == BlockRender::Invisible) continue;

                bool translucent = render == BlockRender::Translucent;
                std::vector<ChunkVertex>& target = translucent ? out.translucent : out.solid;

                for (int fi = 0; fi < 6; fi++) {
                    const FaceDef& face = FACES[fi];
                    int nlx = lx + face.n[0], nly = ly + face.n[1], nlz = lz + face.n[2];
                    // vertical neighbors outside this section come from the same
                    // neighborhood (sections above/below are not fetched) — use world
                    // semantics: y beyond 0..15 in this fetch returns 0 (air), which is
                    // the correct "visible" answer for top/bottom faces.
                    if (nly < 0 || nly > 15) {
                        // treat out-of-band vertical neighbor via world lookup
                        int32_t wx = cx * 16 + nlx, wz = cz * 16 + nlz;
                        int32_t wy = baseY + nly;
                        uint16_t nbw = world.getBlock(wx, wy, wz);
                        if (faceHidden(id, uint8_t(nbw >> 4))) continue;
                    } else if (faceHidden(id, nb.idAt(nlx, nly, nlz))) {
                        continue;
                    }

                    BlockFace f = faceTexture(id, meta, FACE_ID[fi]);
                    if (!f.texture) continue;
                    AtlasTile tile = atlas.tile(f.texture);
                    float tileW = float(tile.u1 - tile.u0);
                    float tileH = float(tile.v1 - tile.v0);
                    const float inset = 0.02f; // avoid atlas bleeding
                    float u0 = float(tile.u0) + inset;
                    float v0 = float(tile.v0) + inset;
                    float u1 = float(tile.u1) - inset;
                    float v1 = float(tile.v1) - inset;

                    float lightBase = lightBrightness(
                        nb.lightAt(nlx, std::clamp(nly, 0, 15), nlz));
                    float L = face.shade * lightBase;
                    if (f.tint) {
                        float avg = (((f.tint >> 16) & 0xFF) + ((f.tint >> 8) & 0xFF) +
                                     (f.tint & 0xFF)) /
                                    (3.0f * 255.0f);
                        L *= avg * 1.4f;
                    }

                    ChunkVertex quad[4];
                    float ao[4];
                    for (int ci = 0; ci < 4; ci++) {
                        const auto& c = face.corners[ci];
                        quad[ci].x = float(lx + c[0]);
                        quad[ci].y = float(baseY + ly + c[1]);
                        quad[ci].z = float(lz + c[2]);
                        float uf = float(face.uvs[ci][0]);
                        float vf = float(face.uvs[ci][1]);
                        quad[ci].u = u0 + uf * (u1 - u0);
                        quad[ci].v = v0 + vf * (v1 - v0);

                        // ambient occlusion from the 3 cells around this corner
                        int s1 = (uf * 2 - 1) >= 0 ? 1 : -1;
                        int s2 = (vf * 2 - 1) >= 0 ? 1 : -1;
                        int ax1[3] = {nlx + s1 * face.t1[0], std::clamp(nly + s1 * face.t1[1], 0, 15),
                                      nlz + s1 * face.t1[2]};
                        int ax2[3] = {nlx + s2 * face.t2[0], std::clamp(nly + s2 * face.t2[1], 0, 15),
                                      nlz + s2 * face.t2[2]};
                        int corner[3] = {nlx + s1 * face.t1[0] + s2 * face.t2[0],
                                         std::clamp(nly + s1 * face.t1[1] + s2 * face.t2[1], 0, 15),
                                         nlz + s1 * face.t1[2] + s2 * face.t2[2]};
                        bool o1 = nb.opaqueAt(ax1[0], ax1[1], ax1[2]);
                        bool o2 = nb.opaqueAt(ax2[0], ax2[1], ax2[2]);
                        bool oc = nb.opaqueAt(corner[0], corner[1], corner[2]);
                        int level = (o1 && o2) ? 0 : 3 - int(o1) - int(o2) - int(oc);
                        ao[ci] = AO_LEVELS[level];
                        quad[ci].light = L * ao[ci];
                    }
                    // flip quad diagonal for uniform AO interpolation
                    if (ao[0] + ao[2] > ao[1] + ao[3]) {
                        ChunkVertex q[4] = {quad[1], quad[2], quad[3], quad[0]};
                        emitQuad(target, q);
                    } else {
                        emitQuad(target, quad);
                    }
                }
            }
        }
    }
    return true;
}

} // namespace mcpp
