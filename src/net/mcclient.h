// MineCraft-CPP: async Minecraft 1.8.9 (protocol 47) client — offline mode
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "../core/buffer.h"
#include "../world/chunk.h"
#include "../world/entities.h"

namespace mcpp {

constexpr int MC_PROTOCOL_VERSION = 47; // 1.8 / 1.8.8 / 1.8.9

// entity manager owned by the client (filled from its network thread;
// snapshots read from the main/render thread)
EntityManager& entities();

// ---------------- events pushed to the game thread ----------------
struct EvConnected {
    std::string uuid;      // with dashes
    std::string username;
};
struct EvJoin {
    int32_t entityId = 0;
    uint8_t gameMode = 0;
    int8_t dimension = 0;
    std::string levelType;
};
struct EvChat {
    std::string plain;    // readable text (may contain § codes)
    std::string rawJson;
    uint8_t position = 0; // 0 chat, 1 system, 2 actionbar
};
struct EvChunkData {
    std::shared_ptr<Chunk> chunk;
};
struct EvChunkUnload {
    int32_t cx, cz;
};
struct EvBlockChange {
    int32_t x, y, z;
    uint32_t packed; // id | meta<<12
};
struct EvMultiBlockChange {
    int32_t cx, cz;
    struct Rec { uint8_t lx, y, lz; uint32_t packed; };
    std::vector<Rec> records;
};
struct EvTeleport { // S->C 0x08 player position & look
    double x = 0, y = 0, z = 0;
    float yaw = 0, pitch = 0;
    int8_t flags = 0; // bit0 x, bit1 y, bit2 z, bit3 yaw, bit4 pitch (relative)
};
struct EvHealth {
    float health = 20;
    int32_t food = 20;
};
struct EvSpawnPos {
    int32_t x, y, z;
};
struct EvTimeUpdate {
    int64_t age = 0, timeOfDay = 0;
};
struct EvHeldSlot {
    int8_t slot = 0;
};
struct EvRespawn {
    int32_t dimension = 0;
    uint8_t gameMode = 0;
    std::string levelType;
};
struct EvPlayerList {
    bool joined = false;
    std::string name;
    std::string uuid;
};
struct EvExperience {
    float bar = 0;
    int32_t level = 0;
    int32_t total = 0;
};
struct EvAbilities {
    uint8_t flags = 0; // bit0 damage,1 build,2 fly,3 instabuild,4 invuln
    float flySpeed = 0.05f, walkSpeed = 0.1f;
};
struct EvWindowItems {
    uint8_t windowId = 0;
    std::vector<int16_t> itemIds; // -1 empty; window 0 = hotbar+inventory
};
struct EvSetSlot {
    uint8_t windowId = 0;
    int16_t slot = 0;
    int16_t itemId = -1;
    int8_t count = 0;
    int16_t damage = 0;
};
struct EvTitle {
    uint8_t action = 0; // 0 title, 1 subtitle, 2 times, 3 clear, 4 reset
    std::string text;
    int32_t fadeIn = 0, stay = 0, fadeOut = 0;
};
struct EvDifficulty {
    uint8_t difficulty = 0;
};
struct EvSound {
    std::string name;
    double x = 0, y = 0, z = 0;
    float volume = 1, pitch = 1;
};
struct EvBrand {
    std::string brand;
};
struct EvDisconnected {
    std::string reason; // human readable
};

using McEvent = std::variant<EvConnected, EvJoin, EvChat, EvChunkData, EvChunkUnload,
                             EvBlockChange, EvMultiBlockChange, EvTeleport, EvHealth,
                             EvSpawnPos, EvTimeUpdate, EvHeldSlot, EvRespawn,
                             EvPlayerList, EvExperience, EvAbilities, EvWindowItems,
                             EvSetSlot, EvTitle, EvDifficulty, EvSound, EvBrand,
                             EvDisconnected>;

struct McClientOptions {
    std::string host;
    uint16_t port = 25565;
    std::string username = "Player";
    uint8_t viewDistance = 8; // chunks (client settings)
};

class McClient {
public:
    explicit McClient(McClientOptions opts);
    ~McClient();

    // Spawns the network thread and begins handshake + offline login.
    void start();
    // Stops the thread and closes the socket (safe from any thread).
    void shutdown();
    bool isRunning() const { return running_.load(); }
    // login success received (play state active)
    bool isConnected() const { return connected_.load(); }

    // Pump one queued event; returns false when queue empty. Call from main thread.
    bool popEvent(McEvent& out);

    // ---- outbound (thread-safe) ----
    void sendChatMessage(const std::string& text);
    // position look (C->S 0x06) — sent every physics tick
    void sendPositionLook(double x, double y, double z, float yaw, float pitch, bool onGround);
    // digging (C->S 0x07): status 0=start, 1=cancel, 2=finish; face 0..5 (0=bottom)
    void sendDigging(int status, int32_t x, int32_t y, int32_t z, int8_t face);
    // block placement (C->S 0x08) — held item is sent as -1 (server-side held item)
    void sendBlockPlace(int32_t x, int32_t y, int32_t z, int8_t face);
    void sendHeldSlot(int16_t slot);
    void sendSettings(uint8_t viewDistance);
    void sendRespawn();
    void sendArmSwing();
    // entity action (C->S 0x0B): 0 start sneak, 1 stop sneak, 2 stop sleeping,
    // 3 start sprint, 4 stop sprint, 5 start riding jump, 6 open inventory
    void sendEntityAction(int32_t entityId, int32_t actionId, int32_t jumpBoost = 0);
    // player abilities (C->S 0x13): flags bit0 damage,1 build,2 fly,3 instabuild
    void sendAbilities(uint8_t flags, float flyingSpeed, float walkingSpeed);
    // confirm transaction (C->S 0x0F) — vanilla always accepts
    void confirmTransaction(uint8_t windowId, int16_t action, bool accepted);

    // ---- status ping (blocking; separate from the client connection) ----
    static bool pingServer(const std::string& host, uint16_t port, std::string& jsonOut,
                           long long& latencyMs, std::string& err);

    const McClientOptions& options() const { return opts_; }
    // entities seen on this connection (thread-safe snapshot API)
    EntityManager& entityManager() { return entities_; }

private:
    void threadMain();
    bool handshake();
    bool login();
    void playLoop();
    void handlePlayPacket(int32_t id, ByteBuffer& buf);
    void handleLoginPacket(int32_t id, ByteBuffer& buf);
    bool parseChunkData(ByteBuffer& buf, EvChunkData& out);
    // Parses the trailing entityMetadata loop of 1.8 (ends with 0x7F).
    void skipEntityMetadata(ByteBuffer& buf);
    // Full parse: collect int/float-as-int and string entries by key.
    void parseEntityMetadata(ByteBuffer& buf, std::map<int, int32_t>& intMeta,
                             std::map<int, std::string>& stringMeta);
    // Reads one full UUID (16 raw bytes) into "xxxxxxxx-xxxx-..." form.
    std::string readUuid(ByteBuffer& buf);
    // Consumes count+data (+optional nbt hint) after a slot's item id.
    void skipSlotRest(ByteBuffer& buf);
    // Skips a full (named) NBT compound (tile entities, item nbt, entity nbt).
    void skipNbt(ByteBuffer& buf);
    // Reads one (decompressed) packet frame from the socket; false on error/close.
    bool readNextFrame(ByteBuffer& frame, const char* phase);

    void sendPacket(int32_t id, const ByteBuffer& payload);
    void queueEvent(McEvent ev);

    McClientOptions opts_;
    class TcpSocket* socket_ = nullptr; // owned; hidden to keep winsock out of this header
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> connected_{false};
    std::atomic<bool> shutdownFlag_{false};

    // compression (enabled after Set Compression)
    int32_t compressionThreshold_ = -1;

    // receive accumulation
    ByteBuffer recvBuf_;

    std::mutex sendMtx_;
    std::mutex evMtx_;
    std::deque<McEvent> events_;

    std::string uuid_, serverBrand_;
    bool settingsSent_ = false;
    int32_t unloadCx_ = 0, unloadCz_ = 0; // 1.8 chunk unload marker
    EntityManager entities_;
    // block-break crack stages by breaker entity id: {x,y,z,stage}
    std::map<int32_t, std::array<int32_t, 4>> breakStages_;
};

} // namespace mcpp
