#include "entities.h"
#include "../core/log.h"

#include <algorithm>
#include <cmath>

namespace mcpp {

namespace {
constexpr double INTERP_SECONDS = 0.15; // vanilla-ish smooth movement window
}

Entity* EntityManager::find(int32_t id) {
    auto it = entities.find(id);
    return it == entities.end() ? nullptr : &it->second;
}
const Entity* EntityManager::find(int32_t id) const {
    auto it = entities.find(id);
    return it == entities.end() ? nullptr : &it->second;
}

void EntityManager::spawnPlayer(int32_t id, const std::string& uuid, double rawX, double rawY,
                                double rawZ, float yaw, float pitch, int16_t heldItem) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity& e = entities[id];
    e.id = id;
    e.type = EntityType::Player;
    // spawn coordinates arrive in 1/32 units (fixed-point)
    e.x = e.lastX = e.renderX = rawX / 32.0;
    e.y = e.lastY = e.renderY = rawY / 32.0;
    e.z = e.lastZ = e.renderZ = rawZ / 32.0;
    e.yaw = yaw * (360.0f / 256.0f);
    e.pitch = pitch * (360.0f / 256.0f);
    e.currentItemId = heldItem;
    auto it = uuidToName.find(uuid);
    if (it != uuidToName.end()) {
        e.name = it->second;
        e.showName = true;
    }
}

void EntityManager::spawnLiving(int32_t id, int8_t type, double x, double y, double z,
                                float yaw, float pitch, float headYaw) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity& e = entities[id];
    e.id = id;
    e.type = EntityType::Living;
    e.livingType = type;
    e.x = e.lastX = e.renderX = x / 32.0;
    e.y = e.lastY = e.renderY = y / 32.0;
    e.z = e.lastZ = e.renderZ = z / 32.0;
    e.yaw = yaw * (360.0f / 256.0f);
    e.pitch = pitch * (360.0f / 256.0f);
    e.headYaw = headYaw * (360.0f / 256.0f);
}

void EntityManager::spawnObject(int32_t id, int8_t type, double x, double y, double z) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity& e = entities[id];
    e.id = id;
    e.type = EntityType::Object;
    e.objType = type;
    e.x = e.lastX = e.renderX = x / 32.0;
    e.y = e.lastY = e.renderY = y / 32.0;
    e.z = e.lastZ = e.renderZ = z / 32.0;
    // item entities (type 1) get a name from icon rendering, not text
    e.showName = false;
}

void EntityManager::spawnOrb(int32_t id, double x, double y, double z, int16_t count) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity& e = entities[id];
    e.id = id;
    e.type = EntityType::Orb;
    e.x = e.lastX = e.renderX = x / 32.0;
    e.y = e.lastY = e.renderY = y / 32.0;
    e.z = e.lastZ = e.renderZ = z / 32.0;
    (void)count;
}

void EntityManager::moveRel(int32_t id, double dx, double dy, double dz) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    e->x += dx / 32.0;
    e->y += dy / 32.0;
    e->z += dz / 32.0;
}

void EntityManager::look(int32_t id, float yaw, float pitch) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    e->yaw = yaw * (360.0f / 256.0f);
    e->pitch = pitch * (360.0f / 256.0f);
}

void EntityManager::moveLook(int32_t id, double dx, double dy, double dz, float yaw,
                            float pitch) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    e->x += dx / 32.0;
    e->y += dy / 32.0;
    e->z += dz / 32.0;
    e->yaw = yaw * (360.0f / 256.0f);
    e->pitch = pitch * (360.0f / 256.0f);
}

void EntityManager::teleport(int32_t id, double x, double y, double z, float yaw,
                             float pitch) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    e->x = x / 32.0;
    e->y = y / 32.0;
    e->z = z / 32.0;
    e->yaw = yaw * (360.0f / 256.0f);
    e->pitch = pitch * (360.0f / 256.0f);
}

void EntityManager::headRotation(int32_t id, float headYaw) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    e->headYaw = headYaw * (360.0f / 256.0f);
}

void EntityManager::velocity(int32_t id, double vx, double vy, double vz) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    e->vx = vx / 8000.0;
    e->vy = vy / 8000.0;
    e->vz = vz / 8000.0;
}

void EntityManager::status(int32_t id, int8_t entityStatus) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    if (entityStatus == 3) {
        // death animation finished -> remove (vanilla removes on 3 for living)
        e->dead = true;
    }
}

void EntityManager::collectInto(int32_t collectedId, int32_t collectorId) {
    std::lock_guard<std::mutex> lock(mtx);
    (void)collectorId;
    auto it = entities.find(collectedId);
    if (it != entities.end()) it->second.dead = true;
}

void EntityManager::destroy(const std::vector<int32_t>& ids) {
    std::lock_guard<std::mutex> lock(mtx);
    for (int32_t id : ids) entities.erase(id);
}

void EntityManager::setEquipment(int32_t id, int16_t slot, int16_t itemId) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    if (slot == 0) e->currentItemId = itemId; // held item
}

void EntityManager::setMetadata(int32_t id, const std::map<int, int32_t>& intMeta,
                                const std::map<int, std::string>& stringMeta) {
    std::lock_guard<std::mutex> lock(mtx);
    Entity* e = find(id);
    if (!e) return;
    // key 0 = health (living), key 2 = name tag custom, key 3 = custom name visible,
    // key 4 = flags (bit 5 = invisible)
    auto healthIt = intMeta.find(0);
    if (healthIt != intMeta.end()) {
        float hp = reinterpret_cast<const float&>(healthIt->second);
        e->health = hp;
    }
    auto flagsIt = intMeta.find(4);
    if (flagsIt != intMeta.end()) e->invisible = (flagsIt->second & 0x20) != 0;
    auto nameIt = stringMeta.find(2);
    if (nameIt != stringMeta.end()) {
        e->name = nameIt->second;
        auto visIt = intMeta.find(3);
        e->showName = visIt == intMeta.end() || visIt->second != 0;
    }
}

void EntityManager::applyNameFromPlayerList(const std::string& uuid, const std::string& name) {
    std::lock_guard<std::mutex> lock(mtx);
    if (name.empty()) uuidToName.erase(uuid);
    else uuidToName[uuid] = name;
    // players store the uuid only at spawn; re-lookup by uuid needs a map from
    // id->uuid which the protocol does not give us later. The spawn path uses
    // uuidToName at spawn time, so a name arriving after spawn applies to future
    // spawns; acceptable for the MVP entity layer.
}

void EntityManager::tick(double dt) {
    std::lock_guard<std::mutex> lock(mtx);
    interpTime += dt;
    double t = std::clamp(interpTime / INTERP_SECONDS, 0.0, 1.0);
    for (auto& kv : entities) {
        Entity& e = kv.second;
        if (e.dead) continue;
        // integrate velocity into the target position first
        e.x += e.vx;
        e.y += e.vy;
        e.z += e.vz;
        e.vy -= 0.04; // vanilla gravity-ish for objects/orbs
        if (e.vy < -0.15) e.vy = -0.15;
        // then linear interpolation from last to current for smooth rendering
        e.renderX = e.lastX + (e.x - e.lastX) * t;
        e.renderY = e.lastY + (e.y - e.lastY) * t;
        e.renderZ = e.lastZ + (e.z - e.lastZ) * t;
    }
    // after the interpolation window, snap last to current for the next segment
    if (interpTime >= INTERP_SECONDS) {
        for (auto& kv : entities) {
            Entity& e = kv.second;
            e.lastX = e.x;
            e.lastY = e.y;
            e.lastZ = e.z;
        }
        interpTime = 0;
    }
}

std::vector<Entity> EntityManager::snapshot() const {
    std::lock_guard<std::mutex> lock(mtx);
    std::vector<Entity> out;
    out.reserve(entities.size());
    for (const auto& kv : entities) {
        if (!kv.second.dead) out.push_back(kv.second);
    }
    return out;
}

size_t EntityManager::count() const {
    std::lock_guard<std::mutex> lock(mtx);
    size_t n = 0;
    for (const auto& kv : entities)
        if (!kv.second.dead) n++;
    return n;
}

void EntityManager::clear() {
    std::lock_guard<std::mutex> lock(mtx);
    entities.clear();
    uuidToName.clear();
    interpTime = 0;
}

} // namespace mcpp
