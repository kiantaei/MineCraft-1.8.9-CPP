#include "player.h"
#include "../world/blocks.h"

#include <cmath>

namespace mcpp {

// Vanilla 1.8 per-tick movement constants
static constexpr double GRAVITY = 0.08;
static constexpr double AIR_DRAG_Y = 0.98;
static constexpr double GROUND_FRICTION = 0.91; // multiplied by slipperiness
static constexpr double SLIP_DEFAULT = 0.6;
static constexpr double GROUND_ACCEL = 0.1;
static constexpr double AIR_ACCEL = 0.02;
static constexpr double WATER_ACCEL = 0.02;
static constexpr double JUMP_VELOCITY = 0.42;
static constexpr double SNEAK_MULT = 0.3;
static constexpr double SPRINT_MULT = 1.3;
static constexpr double WATER_DRAG = 0.8;
static constexpr double WATER_GRAVITY = 0.02;
static constexpr double WATER_RISE = 0.04;
static constexpr double STEP_HEIGHT = 0.6;

void PlayerController::teleport(double x, double y, double z, float yaw, float pitch) {
    state.pos = Vec3d{x, y, z};
    state.vel = Vec3d{};
    if (!std::isnan(yaw)) state.yaw = yaw;
    if (!std::isnan(pitch)) state.pitch = pitch;
    state.onGround = true;
}

Vec3d PlayerController::lookDir() const {
    double yawR = state.yaw * DEG2RAD;
    double pitchR = state.pitch * DEG2RAD;
    // vanilla: yaw 0 -> +Z, pitch +90 -> down
    double x = -std::sin(yawR) * std::cos(pitchR);
    double y = -std::sin(pitchR);
    double z = std::cos(yawR) * std::cos(pitchR);
    return Vec3d{x, y, z};
}

const char* PlayerController::facingName() const {
    float y = state.yaw;
    while (y < 0) y += 360;
    while (y >= 360) y -= 360;
    if (y >= 315 || y < 45) return "south (+Z)";
    if (y < 135) return "west (-X)";
    if (y < 225) return "north (-Z)";
    return "east (+X)";
}

void PlayerController::updateInWater(const World& world) {
    // any water block overlapping the AABB counts
    double minX = state.pos.x - HALF_WIDTH, maxX = state.pos.x + HALF_WIDTH;
    double minY = state.pos.y, maxY = state.pos.y + HEIGHT;
    double minZ = state.pos.z - HALF_WIDTH, maxZ = state.pos.z + HALF_WIDTH;
    state.inWater = false;
    for (int32_t bx = int32_t(std::floor(minX)); bx <= int32_t(std::floor(maxX)); bx++)
        for (int32_t by = int32_t(std::floor(minY)); by <= int32_t(std::floor(maxY)); by++)
            for (int32_t bz = int32_t(std::floor(minZ)); bz <= int32_t(std::floor(maxZ)); bz++) {
                uint16_t b = world.getBlock(bx, by, bz);
                if (b >> 4 == 8 || b >> 4 == 9) state.inWater = true;
            }
}

bool PlayerController::collides(const World& world, double x, double y, double z) const {
    double minX = x - HALF_WIDTH, maxX = x + HALF_WIDTH;
    double minY = y, maxY = y + HEIGHT;
    double minZ = z - HALF_WIDTH, maxZ = z + HALF_WIDTH;
    for (int32_t bx = int32_t(std::floor(minX)); bx <= int32_t(std::floor(maxX)); bx++)
        for (int32_t by = int32_t(std::floor(minY)); by <= int32_t(std::floor(maxY)); by++)
            for (int32_t bz = int32_t(std::floor(minZ)); bz <= int32_t(std::floor(maxZ)); bz++) {
                uint16_t b = world.getBlock(bx, by, bz);
                if (isSolid(uint8_t(b >> 4))) {
                    // test actual AABB overlap (blocks are unit cubes)
                    if (maxX > bx && minX < bx + 1 && maxY > by && minY < by + 1 &&
                        maxZ > bz && minZ < bz + 1)
                        return true;
                }
            }
    return false;
}

void PlayerController::moveWithCollision(const World& world, double dx, double dy, double dz) {
    // Split large displacements into sub-steps (vanilla does the same) so fast
    // falls can't tunnel through blocks.
    double maxAxis = std::max(std::max(std::abs(dx), std::abs(dy)), std::abs(dz));
    int steps = int(maxAxis / 0.45) + 1;
    double sdx = dx / steps, sdy = dy / steps, sdz = dz / steps;
    for (int s = 0; s < steps; s++) {
        // X axis
        if (sdx != 0) {
            double nx = state.pos.x + sdx;
            if (!collides(world, nx, state.pos.y, state.pos.z)) {
                state.pos.x = nx;
            } else if (state.onGround && !collides(world, nx, state.pos.y + STEP_HEIGHT,
                                                   state.pos.z)) {
                // auto step-up (0.6 like vanilla)
                state.pos.x = nx;
                state.pos.y += STEP_HEIGHT;
            } else {
                state.vel.x = 0;
            }
        }
        // Y axis
        if (sdy != 0) {
            double ny = state.pos.y + sdy;
            if (!collides(world, state.pos.x, ny, state.pos.z)) {
                state.pos.y = ny;
                if (sdy < 0) state.onGround = false;
            } else {
                if (sdy < 0) {
                    // snap onto the top surface of the block we landed on
                    double snapped = std::floor(ny) + 1.0;
                    if (snapped > ny && snapped <= state.pos.y + 1e-9) state.pos.y = snapped;
                    state.onGround = true;
                }
                state.vel.y = 0;
            }
        }
        // Z axis
        if (sdz != 0) {
            double nz = state.pos.z + sdz;
            if (!collides(world, state.pos.x, state.pos.y, nz)) {
                state.pos.z = nz;
            } else if (state.onGround && !collides(world, state.pos.x, state.pos.y + STEP_HEIGHT,
                                                   nz)) {
                state.pos.z = nz;
                state.pos.y += STEP_HEIGHT;
            } else {
                state.vel.z = 0;
            }
        }
    }
}

void PlayerController::toggleFlight() {
    if (!state.mayFly) return;
    state.flying = !state.flying;
    if (state.flying) state.vel.y = 0.0; // cancel fall momentum on takeoff
}

void PlayerController::tick(const PlayerInput& in, const World& world) {
    state.yaw = in.yaw;
    state.pitch = in.pitch;
    updateInWater(world);

    double mult = 1.0;
    if (in.sneak) mult = SNEAK_MULT;
    else if (in.sprint) mult = SPRINT_MULT;

    // input direction in world space (rotated by yaw)
    double fwd = (in.forward ? 1.0 : 0.0) - (in.back ? 1.0 : 0.0);
    double strafe = (in.left ? 1.0 : 0.0) - (in.right ? 1.0 : 0.0);
    double yawR = state.yaw * DEG2RAD;
    double len = std::sqrt(fwd * fwd + strafe * strafe);
    double fwdN = len > 1e-6 ? fwd / std::max(len, 1.0) : 0.0;
    double strafeN = len > 1e-6 ? strafe / std::max(len, 1.0) : 0.0;
    double wishX = (-std::sin(yawR)) * fwdN + std::cos(yawR) * strafeN;
    double wishZ = std::cos(yawR) * fwdN + std::sin(yawR) * strafeN;

    if (state.flying) {
        // vanilla creative flight: no gravity, ~0.05 base accel, 0.9 drag,
        // vertical via jump/sneak keys, sprint multiplies speed
        double flyMult = 1.0;
        if (in.sprint) flyMult = 2.0;
        if (in.sneak) flyMult *= 0.5;
        state.vel.x += wishX * 0.05 * flyMult;
        state.vel.z += wishZ * 0.05 * flyMult;
        double vyTarget = 0.0;
        if (in.jump) vyTarget += 0.05 * flyMult * 2.0;
        if (in.sneak) vyTarget -= 0.05 * flyMult * 2.0;
        state.vel.y += vyTarget;
        moveWithCollision(world, state.vel.x, state.vel.y, state.vel.z);
        state.vel.x *= 0.91;
        state.vel.y *= 0.6; // vanilla vertical drag while flying
        state.vel.z *= 0.91;
        if (std::abs(state.vel.x) < 1e-6) state.vel.x = 0;
        if (std::abs(state.vel.y) < 1e-6) state.vel.y = 0;
        if (std::abs(state.vel.z) < 1e-6) state.vel.z = 0;
        state.sprinting = in.sprint;
        return;
    }

    if (state.inWater) {
        state.vel.x += wishX * WATER_ACCEL * mult;
        state.vel.z += wishZ * WATER_ACCEL * mult;
        if (in.jump) state.vel.y += WATER_RISE;
        // move, then drag
        moveWithCollision(world, state.vel.x, state.vel.y, state.vel.z);
        state.vel.x *= WATER_DRAG;
        state.vel.z *= WATER_DRAG;
        state.vel.y -= WATER_GRAVITY;
        state.vel.y *= WATER_DRAG;
        return;
    }

    // ground/air acceleration before the move
    if (state.onGround) {
        double accel = GROUND_ACCEL * mult * std::pow(SLIP_DEFAULT / SLIP_DEFAULT, 3.0);
        state.vel.x += wishX * accel;
        state.vel.z += wishZ * accel;
    } else {
        state.vel.x += wishX * AIR_ACCEL * mult;
        state.vel.z += wishZ * AIR_ACCEL * mult;
    }

    if (in.jump && state.onGround) {
        state.vel.y = JUMP_VELOCITY;
        if (in.sprint) {
            // vanilla sprint-jump boost in facing direction
            state.vel.x += -std::sin(yawR) * 0.2;
            state.vel.z += std::cos(yawR) * 0.2;
        }
        state.onGround = false;
    }

    moveWithCollision(world, state.vel.x, state.vel.y, state.vel.z);

    // post-move friction & gravity (vanilla order)
    if (state.onGround) {
        double fr = GROUND_FRICTION * SLIP_DEFAULT;
        state.vel.x *= fr;
        state.vel.z *= fr;
    } else {
        state.vel.x *= GROUND_FRICTION;
        state.vel.z *= GROUND_FRICTION;
    }
    state.vel.y = (state.vel.y - GRAVITY) * AIR_DRAG_Y;
    if (std::abs(state.vel.y) < 1e-7) state.vel.y = 0;
    if (std::abs(state.vel.x) < 1e-6) state.vel.x = 0;
    if (std::abs(state.vel.z) < 1e-6) state.vel.z = 0;
}

bool PlayerController::raycast(const World& world, int32_t* bx, int32_t* by, int32_t* bz,
                               int* face) const {
    Vec3d eye = eyePos();
    Vec3d dir = lookDir();
    if (std::abs(dir.x) + std::abs(dir.y) + std::abs(dir.z) < 1e-9) return false;

    double maxDist = REACH;
    int32_t x = int32_t(std::floor(eye.x)), y = int32_t(std::floor(eye.y)),
            z = int32_t(std::floor(eye.z));
    double tMaxX = dir.x > 0 ? (double(x) + 1 - eye.x) / dir.x
                             : (dir.x < 0 ? (double(x) - eye.x) / dir.x : 1e30);
    double tMaxY = dir.y > 0 ? (double(y) + 1 - eye.y) / dir.y
                             : (dir.y < 0 ? (double(y) - eye.y) / dir.y : 1e30);
    double tMaxZ = dir.z > 0 ? (double(z) + 1 - eye.z) / dir.z
                             : (dir.z < 0 ? (double(z) - eye.z) / dir.z : 1e30);
    double tDeltaX = dir.x != 0 ? std::abs(1.0 / dir.x) : 1e30;
    double tDeltaY = dir.y != 0 ? std::abs(1.0 / dir.y) : 1e30;
    double tDeltaZ = dir.z != 0 ? std::abs(1.0 / dir.z) : 1e30;
    int stepX = dir.x > 0 ? 1 : -1, stepY = dir.y > 0 ? 1 : -1, stepZ = dir.z > 0 ? 1 : -1;
    int f = -1;
    double t = 0;

    // check starting voxel
    uint16_t here = world.getBlock(x, y, z);
    if (renderType(uint8_t(here >> 4)) != BlockRender::Invisible) {
        *bx = x; *by = y; *bz = z;
        if (face) *face = -1;
        return true;
    }

    while (t <= maxDist) {
        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            x += stepX;
            t = tMaxX;
            tMaxX += tDeltaX;
            f = dir.x > 0 ? 4 : 5; // 4=-X face hit when entering from +X side... simplified
        } else if (tMaxY < tMaxZ) {
            y += stepY;
            t = tMaxY;
            tMaxY += tDeltaY;
            f = dir.y > 0 ? 0 : 1;
        } else {
            z += stepZ;
            t = tMaxZ;
            tMaxZ += tDeltaZ;
            f = dir.z > 0 ? 2 : 3;
        }
        if (t > maxDist) break;
        uint16_t b = world.getBlock(x, y, z);
        if (renderType(uint8_t(b >> 4)) != BlockRender::Invisible) {
            *bx = x;
            *by = y;
            *bz = z;
            if (face) *face = f;
            return true;
        }
    }
    return false;
}

} // namespace mcpp
