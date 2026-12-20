// MineCraft-CPP: player physics — movement, AABB collision, block raycast
// Constants mirror vanilla Minecraft 1.8 per-tick (50 ms) behaviour.
#pragma once
#include "../core/math.h"
#include "../world/world.h"

namespace mcpp {

struct PlayerInput {
    bool forward = false, back = false, left = false, right = false;
    bool jump = false, sneak = false, sprint = false;
    float yaw = 0;   // degrees; 0 = +Z (south), increases clockwise
    float pitch = 0; // degrees; +90 = looking straight down
};

struct PlayerState {
    Vec3d pos;            // feet center
    Vec3d vel;            // per-tick velocity
    float yaw = 0, pitch = 0;
    bool onGround = true;
    bool inWater = false;
    bool flying = false;  // creative flight (double-space toggle)
    bool sprinting = false;
    bool mayFly = false;  // from server abilities (creative)
};

class PlayerController {
public:
    static constexpr double HALF_WIDTH = 0.3;
    static constexpr double HEIGHT = 1.8;
    static constexpr double EYE_HEIGHT = 1.62;
    static constexpr double REACH = 5.0;

    PlayerState state;

    void teleport(double x, double y, double z, float yaw, float pitch);
    Vec3d eyePos() const {
        return Vec3d{state.pos.x, state.pos.y + EYE_HEIGHT, state.pos.z};
    }
    Vec3d lookDir() const;

    // One physics tick (1/20 s) against the world.
    void tick(const PlayerInput& in, const World& world);
    // double-space toggle like vanilla creative
    void toggleFlight();

    // Voxel DDA raycast from the eye along look direction.
    // Returns hit block coords + face normal (of the block face being looked at).
    bool raycast(const World& world, int32_t* bx, int32_t* by, int32_t* bz, int* face) const;

    // direction name for F3 (north/south/east/west)
    const char* facingName() const;

private:
    void moveWithCollision(const World& world, double dx, double dy, double dz);
    bool collides(const World& world, double x, double y, double z) const;
    void updateInWater(const World& world);
};

} // namespace mcpp
