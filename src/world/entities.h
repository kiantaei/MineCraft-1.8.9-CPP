// MineCraft-CPP: client-side entity system (players, mobs, items, orbs)
#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mcpp {

enum class EntityType : int16_t {
    Unknown = -1,
    Player = 1000,
    Living = 1001,
    Object = 1002,
    Orb = 1003,
};

// One tracked entity on the client. Positions are feet-center, absolute.
struct Entity {
    int32_t id = 0;
    EntityType type = EntityType::Unknown;
    int8_t objType = 0;      // object packet type (arrow, item, ...)
    int8_t livingType = 0;   // living packet type (zombie, cow, ...)
    std::string name;        // players (from player list); others from server
    bool showName = false;
    double x = 0, y = 0, z = 0;
    float yaw = 0, pitch = 0, headYaw = 0;
    float health = -1;       // from metadata when present
    double vx = 0, vy = 0, vz = 0;
    int16_t currentItemId = 0;
    bool invisible = false;
    bool dead = false;
    int destroyStage = -1;   // crack overlay stage on the block below (mining)

    // simple linear extrapolation for smooth rendering
    double lastX = 0, lastY = 0, lastZ = 0;
    double renderX = 0, renderY = 0, renderZ = 0;
};

class EntityManager {
public:
    // thread-safe: called from the network thread
    void spawnPlayer(int32_t id, const std::string& uuid, double x, double y, double z,
                    float yaw, float pitch, int16_t heldItem);
    void spawnLiving(int32_t id, int8_t type, double x, double y, double z, float yaw,
                     float pitch, float headYaw);
    void spawnObject(int32_t id, int8_t type, double x, double y, double z);
    void spawnOrb(int32_t id, double x, double y, double z, int16_t count);
    void moveRel(int32_t id, double dx, double dy, double dz);
    void look(int32_t id, float yaw, float pitch);
    void moveLook(int32_t id, double dx, double dy, double dz, float yaw, float pitch);
    void teleport(int32_t id, double x, double y, double z, float yaw, float pitch);
    void headRotation(int32_t id, float headYaw);
    void velocity(int32_t id, double vx, double vy, double vz);
    void status(int32_t id, int8_t entityStatus); // 2 = death of a living entity
    void collectInto(int32_t collectedId, int32_t collectorId);
    void destroy(const std::vector<int32_t>& ids);
    void setEquipment(int32_t id, int16_t slot, int16_t itemId);
    void setMetadata(int32_t id, const std::map<int, int32_t>& intMeta,
                     const std::map<int, std::string>& stringMeta);
    void applyNameFromPlayerList(const std::string& uuid, const std::string& name);
    void clear();

    // main thread: advance interpolation and expose a snapshot copy
    void tick(double dt);
    std::vector<Entity> snapshot() const;
    size_t count() const;

    // attach name to any entity by id (server metadata name tag)
    void setName(int32_t id, const std::string& name, bool show);

private:
    Entity* find(int32_t id);
    const Entity* find(int32_t id) const;

    mutable std::mutex mtx;
    std::unordered_map<int32_t, Entity> entities;
    std::unordered_map<std::string, std::string> uuidToName; // player uuid -> display name
    double interpTime = 0; // seconds since last tick
};

} // namespace mcpp
