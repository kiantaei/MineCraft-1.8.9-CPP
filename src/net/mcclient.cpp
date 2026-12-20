#include "mcclient.h"
#include "../core/json.h"
#include "../core/log.h"
#include "../world/blocks.h"
#include "socket.h"
#include "zlib.h"

#include <chrono>
#include <cstring>
#include <functional>
#include <map>

namespace mcpp {

namespace {

constexpr int32_t MAX_FRAME = 2 * 1024 * 1024;      // compressed frame cap
constexpr int32_t MAX_CHUNK_BLOB = 4 * 1024 * 1024; // inflated chunk cap

// One 1.8 section = ids(4096) + meta(2048) + blockLight(2048) + skyLight(2048)
constexpr size_t SECTION_BYTES = 4096 + 2048 + 2048 + 2048;

} // namespace

McClient::McClient(McClientOptions opts) : opts_(std::move(opts)) {}

McClient::~McClient() { shutdown(); }

void McClient::start() {
    if (running_.load()) return;
    shutdownFlag_.store(false);
    running_.store(true);
    thread_ = std::thread([this] { threadMain(); });
}

void McClient::shutdown() {
    shutdownFlag_.store(true);
    if (thread_.joinable()) thread_.join();
    running_.store(false);
    connected_.store(false);
}

bool McClient::popEvent(McEvent& out) {
    std::lock_guard<std::mutex> lock(evMtx_);
    if (events_.empty()) return false;
    out = std::move(events_.front());
    events_.pop_front();
    return true;
}

void McClient::queueEvent(McEvent ev) {
    std::lock_guard<std::mutex> lock(evMtx_);
    if (events_.size() > 4096) events_.pop_front(); // safety cap
    events_.push_back(std::move(ev));
}

// ---------------------------------------------------------------- sends

void McClient::sendPacket(int32_t id, const ByteBuffer& payload) {
    if (!socket_) return;
    ByteBuffer frame;
    size_t inner = size_t(payload.size()) + ByteBuffer::varintSize(id);
    frame.writeVarint(int32_t(inner)); // length prefix
    frame.writeVarint(id);
    frame.data.insert(frame.data.end(), payload.data.begin(), payload.data.end());
    (void)inner;

    if (compressionThreshold_ >= 0) {
        // Compression enabled: [length][uncompressedSize][body].
        // Body stays uncompressed only while below the threshold; the client
        // never sends anything larger, so the 0 prefix is always legal.
        if (inner >= size_t(compressionThreshold_)) {
            LOG_WARN("packet %d (%zu bytes) exceeds compression threshold; server may reject", id, inner);
        }
        ByteBuffer cframe;
        ByteBuffer prefix;
        prefix.writeVarint(0); // uncompressed
        cframe.writeVarint(int32_t(prefix.size() + inner));
        cframe.writeVarint(0);
        cframe.writeVarint(id);
        cframe.data.insert(cframe.data.end(), payload.data.begin(), payload.data.end());
        std::lock_guard<std::mutex> lock(sendMtx_);
        if (socket_) socket_->sendAll(cframe.data.data(), cframe.data.size());
        return;
    }
    std::lock_guard<std::mutex> lock(sendMtx_);
    if (socket_) socket_->sendAll(frame.data.data(), frame.data.size());
}

void McClient::sendChatMessage(const std::string& text) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeString(text.substr(0, 256));
    sendPacket(0x01, p);
}

void McClient::sendPositionLook(double x, double y, double z, float yaw, float pitch,
                                bool onGround) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeF64(x);
    p.writeF64(y);
    p.writeF64(z);
    p.writeF32(yaw);
    p.writeF32(pitch);
    p.writeU8(onGround ? 1 : 0);
    sendPacket(0x06, p);
}

void McClient::sendDigging(int status, int32_t x, int32_t y, int32_t z, int8_t face) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeVarint(status);
    p.writePosition(x, y, z);
    p.writeI8(face);
    sendPacket(0x07, p);
}

void McClient::sendBlockPlace(int32_t x, int32_t y, int32_t z, int8_t face) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writePosition(x, y, z);
    p.writeI8(face);
    p.writeI16(-1); // held item: server-side held item
    p.writeI8(8);   // cursor 8/16
    p.writeI8(8);
    p.writeI8(8);
    sendPacket(0x08, p);
    // vanilla also swings the arm after placing
    sendPacket(0x0A, ByteBuffer{});
}

void McClient::sendHeldSlot(int16_t slot) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeI16(slot);
    sendPacket(0x09, p);
}

void McClient::sendSettings(uint8_t viewDistance) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeString("en_US");
    p.writeI8(int8_t(viewDistance < 2 ? 2 : viewDistance > 32 ? 32 : viewDistance));
    p.writeI8(0); // chat: enabled
    p.writeU8(1); // colors: on
    p.writeU8(127);
    sendPacket(0x15, p);
}

void McClient::sendRespawn() {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeVarint(0); // perform_respawn
    sendPacket(0x16, p);
}

void McClient::sendArmSwing() {
    if (!connected_.load()) return;
    sendPacket(0x0A, ByteBuffer{});
}

void McClient::sendEntityAction(int32_t entityId, int32_t actionId, int32_t jumpBoost) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.writeVarint(entityId);
    p.writeVarint(actionId);
    p.writeVarint(jumpBoost);
    sendPacket(0x0B, p);
}

void McClient::sendAbilities(uint8_t flags, float flyingSpeed, float walkingSpeed) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.data.push_back(flags);
    p.writeF32(flyingSpeed);
    p.writeF32(walkingSpeed);
    sendPacket(0x13, p);
}

void McClient::confirmTransaction(uint8_t windowId, int16_t action, bool accepted) {
    if (!connected_.load()) return;
    ByteBuffer p;
    p.data.push_back(uint8_t(int8_t(windowId)));
    p.writeI16(action);
    p.data.push_back(accepted ? 1 : 0);
    sendPacket(0x0F, p);
}

// ---------------------------------------------------------------- flow

void McClient::threadMain() {
    LOG_INFO("connecting to %s:%u as \"%s\" (protocol 47, offline mode)", opts_.host.c_str(),
             unsigned(opts_.port), opts_.username.c_str());

    auto sock = std::make_unique<TcpSocket>();
    socket_ = sock.get();
    if (!socket_->connect(opts_.host, opts_.port, 10)) {
        queueEvent(EvDisconnected{"connection failed: " + opts_.host});
        LOG_ERROR("connection failed");
        socket_ = nullptr;
        running_.store(false);
        return;
    }
    compressionThreshold_ = -1;
    settingsSent_ = false;
    recvBuf_.clear();

    if (!handshake()) { socket_ = nullptr; running_.store(false); return; }
    if (!login()) { socket_ = nullptr; running_.store(false); return; }

    LOG_INFO("login success — entered play state");
    playLoop();

    socket_ = nullptr;
    running_.store(false);
}

bool McClient::handshake() {
    ByteBuffer p;
    p.writeVarint(MC_PROTOCOL_VERSION);
    p.writeString(opts_.host);
    p.writeU16(opts_.port);
    p.writeVarint(2); // next state: login
    sendPacket(0x00, p);
    return true;
}

bool McClient::login() {
    ByteBuffer p;
    p.writeString(opts_.username.substr(0, 16));
    sendPacket(0x00, p);

    while (!shutdownFlag_.load()) {
        ByteBuffer frame;
        if (!readNextFrame(frame, "login")) return false;
        int32_t id;
        try {
            id = frame.readVarint();
        } catch (const ProtocolError& e) {
            LOG_WARN("bad login packet id: %s", e.what());
            continue;
        }
        handleLoginPacket(id, frame);
        if (connected_.load()) {
            recvBuf_.clear();
            return true;
        }
    }
    return false;
}

void McClient::handleLoginPacket(int32_t id, ByteBuffer& buf) {
    switch (id) {
        case 0x00: { // disconnect
            std::string reason = buf.readString();
            std::string plain = chatComponentToPlain(jsonParse(reason));
            LOG_ERROR("login refused: %s", plain.c_str());
            queueEvent(EvDisconnected{"login refused: " + (plain.empty() ? reason : plain)});
            break;
        }
        case 0x01: { // encryption request -> we cannot authenticate (offline-mode client)
            LOG_ERROR("server requires online-mode encryption; this build supports "
                      "offline-mode servers only");
            queueEvent(EvDisconnected{"server is online-mode; offline client cannot join"});
            shutdownFlag_.store(true);
            break;
        }
        case 0x02: { // login success
            uuid_ = buf.readString();
            std::string name = buf.readString();
            connected_.store(true);
            queueEvent(EvConnected{uuid_, name});
            break;
        }
        case 0x03: // set compression
            compressionThreshold_ = buf.readVarint();
            LOG_INFO("compression enabled, threshold=%d", compressionThreshold_);
            break;
        default:
            break;
    }
}

void McClient::skipEntityMetadata(ByteBuffer& buf) {
    std::map<int, int32_t> ints;
    std::map<int, std::string> strs;
    parseEntityMetadata(buf, ints, strs);
}

void McClient::parseEntityMetadata(ByteBuffer& buf, std::map<int, int32_t>& intMeta,
                                   std::map<int, std::string>& stringMeta) {
    // 1.8 entityMetadata loop: entries of [byte type|key][value...] until 0x7F
    while (buf.remaining() > 0) {
        uint8_t head = buf.readU8();
        if (head == 0x7F) break;
        int type = (head >> 5) & 0x7;
        int key = head & 0x1F;
        switch (type) {
            case 0: intMeta[key] = buf.readI8(); break;   // byte
            case 1: intMeta[key] = buf.readI16(); break;  // short
            case 2: intMeta[key] = buf.readI32(); break;  // int
            case 3: intMeta[key] = buf.readF32(); break;  // float (store bits)
            case 4: stringMeta[key] = buf.readString(); break; // string
            case 5: { // slot: id short + (count byte + data short + nbt) when != -1
                skipSlotRest(buf);
                break;
            }
            case 6: { // position: int x, int y, int z
                buf.readI32(); buf.readI32(); buf.readI32();
                break;
            }
            default: {
                // unknown type: cannot know its size; bail out to stay in sync
                LOG_WARN("entity metadata unknown type %d key %d", type, key);
                return;
            }
        }
    }
}

std::string McClient::readUuid(ByteBuffer& buf) {
    uint8_t raw[16];
    buf.readRaw(raw, 16);
    char out[40];
    std::snprintf(out, sizeof(out),
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7], raw[8],
                  raw[9], raw[10], raw[11], raw[12], raw[13], raw[14], raw[15]);
    return out;
}

void McClient::skipSlotRest(ByteBuffer& buf) {
    // after the item id short: [count byte][data short][nbt rest...]
    buf.readU8();  // count
    buf.readI16(); // data/damage
    // optional NBT — 1.8 ends with TAG_End (0) or a full compound; treat the
    // remaining bytes as nbt and stop consuming there
    if (buf.remaining() > 0 && buf.peekU8() != 0) {
        // skip a full (non-empty) compound by scanning for a simple form:
        // count of remaining is our only safe hint — stop here and ignore rest
    }
}

void McClient::skipNbt(ByteBuffer& buf) {
    // NBT binary format: tag type u8; TAG_End(0) terminates compounds.
    // Types: 0 End,1 Byte,2 Short,3 Int,4 Long,5 Float,6 Double,7 ByteArray,
    //        8 String,9 List,10 Compound,11 IntArray
    std::function<void(bool)> readTag = [&](bool named) {
        uint8_t type = buf.readU8();
        if (type == 0) return;
        if (named) buf.readString(); // tag name
        switch (type) {
            case 1: (void)buf.readU8(); break;
            case 2: (void)buf.readI16(); break;
            case 3: (void)buf.readI32(); break;
            case 4: (void)buf.readI64(); break;
            case 5: (void)buf.readF32(); break;
            case 6: (void)buf.readF64(); break;
            case 7: {
                int32_t n = buf.readI32();
                for (int i = 0; i < n && buf.remaining() > 0; i++) (void)buf.readU8();
                break;
            }
            case 8: buf.readString(); break;
            case 9: {
                uint8_t elemType = buf.readU8();
                int32_t n = buf.readI32();
                for (int i = 0; i < n && buf.remaining() > 0; i++) readTag(false);
                (void)elemType;
                break;
            }
            case 10: {
                while (buf.remaining() > 0) {
                    uint8_t t = buf.peekU8();
                    if (t == 0) {
                        (void)buf.readU8();
                        break;
                    }
                    readTag(true);
                }
                break;
            }
            case 11: {
                int32_t n = buf.readI32();
                for (int i = 0; i < n && buf.remaining() > 0; i++) (void)buf.readI32();
                break;
            }
            default: return; // unknown: bail to stay aligned with frame end
        }
    };
    readTag(true);
}

bool McClient::readNextFrame(ByteBuffer& frame, const char* phase) {
    while (!shutdownFlag_.load()) {
        if (recvBuf_.remaining() < 1) {
            uint8_t tmp[16384];
            int n = socket_->recvSome(tmp, sizeof(tmp), 100);
            if (n < 0) {
                queueEvent(EvDisconnected{std::string("connection closed during ") + phase});
                return false;
            }
            if (n > 0) recvBuf_.data.insert(recvBuf_.data.end(), tmp, tmp + n);
            continue;
        }
        size_t save = recvBuf_.readPos;
        int32_t frameLen;
        try {
            frameLen = recvBuf_.readVarint();
        } catch (const ProtocolError&) {
            recvBuf_.readPos = save;
            continue;
        }
        if (frameLen < 1 || frameLen > MAX_FRAME) {
            queueEvent(EvDisconnected{std::string("bad frame length in ") + phase});
            return false;
        }
        if (recvBuf_.remaining() < size_t(frameLen)) {
            recvBuf_.readPos = save;
            uint8_t tmp[16384];
            int n = socket_->recvSome(tmp, sizeof(tmp), 100);
            if (n < 0) {
                queueEvent(EvDisconnected{std::string("connection closed during ") + phase});
                return false;
            }
            if (n > 0) recvBuf_.data.insert(recvBuf_.data.end(), tmp, tmp + n);
            continue;
        }

        frame.data.assign(recvBuf_.data.begin() + recvBuf_.readPos,
                          recvBuf_.data.begin() + recvBuf_.readPos + size_t(frameLen));
        recvBuf_.data.erase(recvBuf_.data.begin(),
                            recvBuf_.data.begin() + recvBuf_.readPos + size_t(frameLen));
        recvBuf_.readPos = 0;

        if (compressionThreshold_ >= 0) {
            int32_t declared = 0;
            try {
                declared = frame.readVarint();
            } catch (const ProtocolError& e) {
                queueEvent(EvDisconnected{std::string("malformed frame: ") + e.what()});
                return false;
            }
            if (declared != 0) {
                if (declared < 0 || declared > MAX_CHUNK_BLOB) {
                    queueEvent(EvDisconnected{"bad uncompressed size"});
                    return false;
                }
                std::vector<uint8_t> out;
                if (!zlibInflate(frame.peekRaw(frame.remaining()), frame.remaining(), out)) {
                    queueEvent(EvDisconnected{"inflate failed"});
                    return false;
                }
                if (out.size() != size_t(declared)) {
                    LOG_WARN("frame inflated to %zu, server declared %d", out.size(), declared);
                    if (out.size() < size_t(declared)) {
                        queueEvent(EvDisconnected{"inflate size mismatch"});
                        return false;
                    }
                    out.resize(size_t(declared));
                }
                frame = ByteBuffer(std::move(out));
            }
        }
        return true;
    }
    queueEvent(EvDisconnected{"client shutting down"});
    return false;
}

void McClient::playLoop() {
    sendSettings(opts_.viewDistance);
    ByteBuffer brand;
    brand.writeString("MC|Brand");
    brand.writeString("MineCraft-CPP");
    sendPacket(0x17, brand);

    while (!shutdownFlag_.load()) {
        ByteBuffer frame;
        if (!readNextFrame(frame, "play")) break;

        int32_t id;
        try {
            id = frame.readVarint();
        } catch (const ProtocolError& e) {
            LOG_WARN("bad packet id: %s", e.what());
            continue;
        }
        try {
            handlePlayPacket(id, frame);
        } catch (const ProtocolError& e) {
            LOG_WARN("packet 0x%02X parse error: %s", id, e.what());
        }
    }
}

void McClient::handlePlayPacket(int32_t id, ByteBuffer& buf) {
    switch (id) {
        case 0x00: { // keep alive -> echo immediately
            int32_t token = buf.readVarint();
            ByteBuffer p;
            p.writeVarint(token);
            sendPacket(0x00, p);
            break;
        }
        case 0x01: { // join game
            EvJoin ev;
            ev.entityId = buf.readI32();
            ev.gameMode = buf.readU8();
            ev.dimension = buf.readI8();
            buf.readU8(); // difficulty
            buf.readU8(); // max players
            ev.levelType = buf.readString();
            queueEvent(ev);
            break;
        }
        case 0x02: { // chat message
            EvChat ev;
            ev.rawJson = buf.readString();
            ev.position = uint8_t(buf.readI8());
            JsonValue j = jsonParse(ev.rawJson);
            ev.plain = chatComponentToPlain(j);
            queueEvent(ev);
            break;
        }
        case 0x03: { // time update
            EvTimeUpdate ev;
            ev.age = buf.readI64();
            ev.timeOfDay = buf.readI64();
            queueEvent(ev);
            break;
        }
        case 0x05: { // spawn position
            auto p = buf.readPosition();
            queueEvent(EvSpawnPos{p.x, p.y, p.z});
            break;
        }
        case 0x06: { // update health
            EvHealth ev;
            ev.health = buf.readF32();
            ev.food = buf.readVarint();
            buf.readF32(); // saturation
            queueEvent(ev);
            break;
        }
        case 0x07: { // respawn
            EvRespawn ev;
            ev.dimension = buf.readI32();
            buf.readU8(); // difficulty
            ev.gameMode = buf.readU8();
            ev.levelType = buf.readString();
            queueEvent(ev);
            break;
        }
        case 0x08: { // player position & look
            EvTeleport ev;
            ev.x = buf.readF64();
            ev.y = buf.readF64();
            ev.z = buf.readF64();
            ev.yaw = buf.readF32();
            ev.pitch = buf.readF32();
            ev.flags = buf.readI8();
            queueEvent(ev);
            break;
        }
        case 0x09: { // held item change (server-initiated)
            EvHeldSlot ev;
            ev.slot = buf.readI8();
            queueEvent(ev);
            break;
        }
        case 0x21: { // chunk data
            EvChunkData ev;
            if (parseChunkData(buf, ev)) {
                if (ev.chunk)
                    queueEvent(std::move(ev));
                else
                    queueEvent(EvChunkUnload{unloadCx_, unloadCz_});
            } else {
                LOG_WARN("failed to decode chunk packet");
            }
            break;
        }
        case 0x22: { // multi block change
            EvMultiBlockChange ev;
            ev.cx = buf.readI32();
            ev.cz = buf.readI32();
            int32_t count = buf.readVarint();
            for (int32_t i = 0; i < count && buf.remaining() >= 10; i++) {
                uint8_t hpos = buf.readU8();
                uint8_t y = buf.readU8();
                uint32_t packed = uint32_t(buf.readVarint());
                ev.records.push_back({uint8_t(hpos >> 4), y, uint8_t(hpos & 0xF), packed});
            }
            queueEvent(std::move(ev));
            break;
        }
        case 0x23: { // block change
            auto p = buf.readPosition();
            uint32_t packed = uint32_t(buf.readVarint());
            queueEvent(EvBlockChange{p.x, p.y, p.z, packed});
            break;
        }
        case 0x26: { // map chunk bulk
            bool skyLight = buf.readU8() != 0;
            int32_t count = buf.readVarint();
            struct Meta { int32_t x, z; uint16_t mask; };
            std::vector<Meta> metas;
            metas.reserve(size_t(count));
            for (int32_t i = 0; i < count; i++) {
                Meta m;
                m.x = buf.readI32();
                m.z = buf.readI32();
                m.mask = buf.readU16();
                metas.push_back(m);
            }
            std::vector<uint8_t> blob(buf.remaining());
            if (!blob.empty()) std::memcpy(blob.data(), buf.peekRaw(blob.size()), blob.size());

            size_t offset = 0;
            for (const Meta& m : metas) {
                auto chunk = std::make_shared<Chunk>(m.x, m.z);
                for (int sy = 0; sy < 16; sy++) {
                    if (!(m.mask & (1 << sy))) continue;
                    if (offset + SECTION_BYTES > blob.size()) {
                        LOG_WARN("bulk chunk data truncated");
                        break;
                    }
                    auto sec = std::make_unique<Chunk::Section>();
                    std::memcpy(sec->ids, blob.data() + offset, 4096);
                    offset += 4096;
                    std::memcpy(sec->meta, blob.data() + offset, 2048);
                    offset += 2048;
                    std::memcpy(sec->light, blob.data() + offset, 2048);
                    offset += 2048;
                    // merge block+sky light into one nibble array
                    const uint8_t* sky = blob.data() + offset;
                    offset += 2048;
                    for (size_t i = 0; i < 2048; i++) {
                        uint8_t bl = sec->light[i], sl = sky[i];
                        sec->light[i] = uint8_t(((bl >> 4) > (sl >> 4) ? (bl >> 4) : (sl >> 4)) << 4 |
                                                ((bl & 0xF) > (sl & 0xF) ? (bl & 0xF) : (sl & 0xF)));
                    }
                    (void)skyLight;
                    chunk->sections[sy] = std::move(sec);
                }
                EvChunkData ev;
                ev.chunk = std::move(chunk);
                queueEvent(std::move(ev));
            }
            break;
        }
        case 0x38: { // player list item (add / gamemode / latency / displayname / remove)
            int32_t action = buf.readVarint();
            int32_t count = buf.readVarint();
            for (int32_t i = 0; i < count && buf.remaining() > 0; i++) {
                // uuid arrives as a 16-byte binary, not a string
                std::string uuid = readUuid(buf);
                if (action == 0) { // add player
                    std::string name = buf.readString();
                    int32_t props = buf.readVarint();
                    for (int32_t p = 0; p < props; p++) {
                        buf.readString();
                        buf.readString();
                        if (buf.remaining() >= 1 && buf.peekU8()) {
                            buf.readU8();
                            buf.readString();
                        }
                    }
                    // gamemode varint + ping varint + hasDisplay bool (+ displayname)
                    buf.readVarint();
                    buf.readVarint();
                    if (buf.remaining() >= 1 && buf.peekU8()) {
                        buf.readU8();
                        buf.readString();
                    } else if (buf.remaining() >= 1) {
                        buf.readU8();
                    }
                    entities_.applyNameFromPlayerList(uuid, name);
                    queueEvent(EvPlayerList{true, name, uuid});
                } else if (action == 1) { // update gamemode
                    buf.readVarint();
                } else if (action == 2) { // update latency
                    buf.readVarint();
                } else if (action == 3) { // update display name
                    if (buf.remaining() >= 1 && buf.peekU8()) {
                        buf.readU8();
                        buf.readString();
                    } else if (buf.remaining() >= 1) {
                        buf.readU8();
                    }
                } else if (action == 4) { // remove
                    queueEvent(EvPlayerList{false, "", uuid});
                }
            }
            break;
        }
        case 0x3F: { // plugin message
            std::string channel = buf.readString();
            std::string data(reinterpret_cast<const char*>(buf.peekRaw(buf.remaining())), buf.remaining());
            if (channel == "MC|Brand" && !data.empty()) {
                try {
                    ByteBuffer b(std::vector<uint8_t>(data.begin() + 1, data.end()));
                    serverBrand_ = b.readString();
                    queueEvent(EvBrand{serverBrand_});
                } catch (const ProtocolError&) {
                }
            }
            break;
        }
        case 0x40: { // kick disconnect
            std::string reason = buf.readString();
            std::string plain = chatComponentToPlain(jsonParse(reason));
            LOG_INFO("kicked: %s", plain.c_str());
            queueEvent(EvDisconnected{"kicked: " + (plain.empty() ? reason : plain)});
            shutdownFlag_.store(true);
            break;
        }
        case 0x46: { // set compression in play state (1.8 quirk)
            compressionThreshold_ = buf.readVarint();
            LOG_INFO("compression updated in play state, threshold=%d", compressionThreshold_);
            break;
        }
        case 0x0C: { // spawn player
            int32_t id = buf.readVarint();
            std::string uuid = readUuid(buf);
            double x = buf.readI32(), y = buf.readI32(), z = buf.readI32();
            int8_t yaw = buf.readI8(), pitch = buf.readI8();
            int16_t held = buf.readI16();
            skipEntityMetadata(buf);
            entities_.spawnPlayer(id, uuid, x, y, z, float(uint8_t(yaw)),
                                 float(uint8_t(pitch)), held);
            break;
        }
        case 0x0E: { // spawn object
            int32_t id = buf.readVarint();
            int8_t type = buf.readI8();
            double x = buf.readI32(), y = buf.readI32(), z = buf.readI32();
            buf.readI8(); buf.readI8();                  // pitch, yaw
            int32_t objectData = buf.readI32();
            if (objectData != 0) { // velocity follows when objectData != 0
                buf.readI16();
                buf.readI16();
                buf.readI16();
            }
            entities_.spawnObject(id, type, x, y, z);
            break;
        }
        case 0x0F: { // spawn living entity
            int32_t id = buf.readVarint();
            int8_t type = int8_t(buf.readU8());
            double x = buf.readI32(), y = buf.readI32(), z = buf.readI32();
            int8_t yaw = buf.readI8(), pitch = buf.readI8(), headPitch = buf.readI8();
            buf.readI16(); buf.readI16(); buf.readI16(); // velocity
            skipEntityMetadata(buf);
            entities_.spawnLiving(id, type, x, y, z, float(uint8_t(yaw)),
                                  float(uint8_t(pitch)), float(uint8_t(headPitch)));
            break;
        }
        case 0x11: { // spawn xp orb
            int32_t id = buf.readVarint();
            double x = buf.readI32(), y = buf.readI32(), z = buf.readI32();
            int16_t count = buf.readI16();
            entities_.spawnOrb(id, x, y, z, count);
            break;
        }
        case 0x15: { // relative entity move
            int32_t id = buf.readVarint();
            entities_.moveRel(id, buf.readI8(), buf.readI8(), buf.readI8());
            break;
        }
        case 0x16: { // entity look
            int32_t id = buf.readVarint();
            int8_t yaw = buf.readI8(), pitch = buf.readI8();
            entities_.look(id, float(uint8_t(yaw)), float(uint8_t(pitch)));
            break;
        }
        case 0x17: { // move + look
            int32_t id = buf.readVarint();
            double dx = buf.readI8(), dy = buf.readI8(), dz = buf.readI8();
            int8_t yaw = buf.readI8(), pitch = buf.readI8();
            entities_.moveLook(id, dx, dy, dz, float(uint8_t(yaw)), float(uint8_t(pitch)));
            break;
        }
        case 0x18: { // entity teleport
            int32_t id = buf.readVarint();
            double x = buf.readI32(), y = buf.readI32(), z = buf.readI32();
            int8_t yaw = buf.readI8(), pitch = buf.readI8();
            entities_.teleport(id, x, y, z, float(uint8_t(yaw)), float(uint8_t(pitch)));
            break;
        }
        case 0x19: { // head rotation
            int32_t id = buf.readVarint();
            entities_.headRotation(id, float(uint8_t(buf.readI8())));
            break;
        }
        case 0x13: { // destroy entities
            int32_t count = buf.readVarint();
            std::vector<int32_t> ids;
            for (int32_t i = 0; i < count; i++) ids.push_back(buf.readVarint());
            entities_.destroy(ids);
            break;
        }
        case 0x1C: { // entity metadata (name tags, health, flags)
            int32_t id = buf.readVarint();
            std::map<int, int32_t> intMeta;
            std::map<int, std::string> stringMeta;
            parseEntityMetadata(buf, intMeta, stringMeta);
            entities_.setMetadata(id, intMeta, stringMeta);
            break;
        }
        case 0x1A: { // entity status (2 = hurt, 3 = dead)
            int32_t id = buf.readI32();
            int8_t st = buf.readI8();
            entities_.status(id, st);
            break;
        }
        case 0x12: { // entity velocity
            int32_t id = buf.readVarint();
            double vx = buf.readI16(), vy = buf.readI16(), vz = buf.readI16();
            entities_.velocity(id, vx, vy, vz);
            break;
        }
        case 0x04: { // entity equipment
            int32_t id = buf.readVarint();
            int16_t slot = buf.readI16();
            int16_t itemId = buf.readI16();
            if (itemId != -1) skipSlotRest(buf);
            entities_.setEquipment(id, slot, itemId);
            break;
        }
        case 0x0D: { // collect item
            int32_t collected = buf.readVarint();
            int32_t collector = buf.readVarint();
            entities_.collectInto(collected, collector);
            break;
        }
        case 0x1F: { // experience
            EvExperience ev;
            ev.bar = buf.readF32();
            ev.level = buf.readVarint();
            ev.total = buf.readVarint();
            queueEvent(ev);
            break;
        }
        case 0x39: { // abilities
            EvAbilities ev;
            ev.flags = buf.readU8();
            ev.flySpeed = buf.readF32();
            ev.walkSpeed = buf.readF32();
            queueEvent(ev);
            break;
        }
        case 0x30: { // window items (hotbar + inventory)
            EvWindowItems ev;
            ev.windowId = buf.readU8();
            int16_t count = buf.readI16();
            if (count < 0 || count > 200) break;
            ev.itemIds.reserve(size_t(count));
            for (int i = 0; i < count; i++) {
                int16_t id = buf.readI16();
                ev.itemIds.push_back(id);
                if (id != -1) skipSlotRest(buf);
            }
            queueEvent(std::move(ev));
            break;
        }
        case 0x2F: { // set slot
            EvSetSlot ev;
            ev.windowId = uint8_t(int8_t(buf.readI8()));
            ev.slot = buf.readI16();
            int16_t id = buf.readI16();
            ev.itemId = id;
            if (id != -1) {
                ev.count = int8_t(buf.readU8());
                ev.damage = buf.readI16();
                skipNbt(buf);
            }
            queueEvent(ev);
            break;
        }
        case 0x45: { // title
            EvTitle ev;
            ev.action = uint8_t(buf.readVarint());
            if (ev.action <= 1) ev.text = buf.readString();
            if (ev.action == 2) {
                ev.fadeIn = buf.readI32();
                ev.stay = buf.readI32();
                ev.fadeOut = buf.readI32();
            }
            queueEvent(std::move(ev));
            break;
        }
        case 0x41: { // difficulty
            EvDifficulty ev;
            ev.difficulty = buf.readU8();
            queueEvent(ev);
            break;
        }
        case 0x29: { // named sound effect
            EvSound ev;
            ev.name = buf.readString();
            ev.x = buf.readI32() / 8.0;
            ev.y = buf.readI32() / 8.0;
            ev.z = buf.readI32() / 8.0;
            ev.volume = buf.readF32();
            ev.pitch = float(buf.readU8()) / 63.5f; // 0..255 -> 0..4
            queueEvent(std::move(ev));
            break;
        }
        case 0x2B: { // game state change (e.g. change game mode)
            uint8_t reason = buf.readU8();
            float value = buf.readF32();
            if (reason == 3) { // change game mode
                queueEvent(EvRespawn{0, uint8_t(int(value)), ""});
            }
            break;
        }
        case 0x10: { // spawn painting
            int32_t id = buf.readVarint();
            std::string title = buf.readString();
            auto pos = buf.readPosition();
            uint8_t dir = buf.readU8();
            entities_.spawnObject(id, 9 /*painting-ish object stand-in*/, pos.x, pos.y, pos.z);
            (void)title;
            (void)dir;
            break;
        }
        case 0x14: { // entity (keep-alive for idle entities; no payload effect)
            (void)buf.readVarint();
            break;
        }
        case 0x0A: { // bed
            (void)buf.readVarint();
            (void)buf.readPosition();
            break;
        }
        case 0x0B: { // animation (swing etc.)
            (void)buf.readVarint();
            (void)buf.readU8();
            break;
        }
        case 0x1B: { // attach entity (leash / riding)
            (void)buf.readI32();
            (void)buf.readI32();
            (void)buf.readU8();
            break;
        }
        case 0x1D: { // entity effect
            (void)buf.readVarint();
            (void)buf.readI8();
            (void)buf.readI8();
            (void)buf.readVarint();
            (void)buf.readU8();
            break;
        }
        case 0x1E: { // remove entity effect
            (void)buf.readVarint();
            (void)buf.readI8();
            break;
        }
        case 0x20: { // update attributes
            (void)buf.readVarint();
            int32_t props = buf.readI32();
            for (int i = 0; i < props && buf.remaining() > 0; i++) {
                buf.readString();
                (void)buf.readF64(); // value
                int32_t mods = buf.readVarint();
                for (int m = 0; m < mods && buf.remaining() > 0; m++) {
                    for (int b = 0; b < 16; b++) (void)buf.readU8(); // modifier UUID
                    (void)buf.readF64(); // amount
                    (void)buf.readU8();  // operation
                }
            }
            break;
        }
        case 0x24: { // block action (note blocks, pistons, chests opening)
            (void)buf.readPosition();
            (void)buf.readU8();
            (void)buf.readU8();
            (void)buf.readVarint();
            break;
        }
        case 0x25: { // block break animation (crack stage 0..9, -1 clear)
            int32_t breakerId = buf.readVarint();
            auto pos = buf.readPosition();
            int8_t stage = int8_t(buf.readU8());
            // track crack stage for renderer overlay
            if (breakerId >= 0 && stage >= 0 && stage <= 9) breakStages_[breakerId] = {pos.x, pos.y, pos.z, stage};
            else if (breakerId >= 0) breakStages_.erase(breakerId);
            break;
        }
        case 0x27: { // explosion
            (void)buf.readF32();
            (void)buf.readF32();
            (void)buf.readF32();
            (void)buf.readF32();
            int32_t affected = buf.readI32();
            for (int i = 0; i < affected; i++) {
                (void)buf.readI8();
                (void)buf.readI8();
                (void)buf.readI8();
            }
            (void)buf.readF32();
            (void)buf.readF32();
            (void)buf.readF32();
            break;
        }
        case 0x28: { // world event (sound: block break, door, portal...)
            int32_t effectId = buf.readI32();
            auto pos = buf.readPosition();
            int32_t data = buf.readI32();
            uint8_t global = buf.readU8();
            (void)effectId;
            (void)data;
            (void)global;
            break;
        }
        case 0x2A: { // world particles
            int32_t particleId = buf.readI32();
            uint8_t longDistance = buf.readU8();
            (void)longDistance;
            for (int i = 0; i < 10; i++) (void)buf.readF32(); // pos + offsets + data + count
            if (particleId == 36) { // iconcrack: extra item id + damage
                (void)buf.readVarint();
                (void)buf.readVarint();
            }
            break;
        }
        case 0x2C: { // spawn weather entity (lightning bolt)
            int32_t id = buf.readVarint();
            int8_t type = int8_t(buf.readU8());
            double x = buf.readI32(), y = buf.readI32(), z = buf.readI32();
            entities_.spawnObject(id, type, x, y, z);
            break;
        }
        case 0x2D: { // open window
            (void)buf.readU8();
            buf.readString(); // inventory type
            buf.readString(); // window title (json)
            (void)buf.readU8(); // slot count
            break;
        }
        case 0x2E: { // close window
            (void)buf.readU8();
            break;
        }
        case 0x31: { // craft progress bar
            (void)buf.readU8();
            (void)buf.readI16();
            (void)buf.readI16();
            break;
        }
        case 0x32: { // transaction
            (void)int8_t(buf.readU8());
            (void)buf.readI16();
            (void)buf.readU8();
            break;
        }
        case 0x33: { // update sign
            (void)buf.readPosition();
            for (int i = 0; i < 4; i++) buf.readString();
            break;
        }
        case 0x36: { // open sign entity
            (void)buf.readPosition();
            break;
        }
        case 0x37: { // statistics
            int32_t count = buf.readVarint();
            for (int i = 0; i < count && buf.remaining() > 0; i++) {
                buf.readString();
                (void)buf.readVarint();
            }
            break;
        }
        case 0x3A: { // tab complete
            int32_t count = buf.readVarint();
            for (int i = 0; i < count && buf.remaining() > 0; i++) buf.readString();
            break;
        }
        case 0x3B: { // scoreboard objective
            buf.readString();
            int8_t action = int8_t(buf.readU8());
            if (action == 0 || action == 2) {
                buf.readString();
                buf.readString();
            }
            break;
        }
        case 0x3C: { // scoreboard score
            buf.readString();
            int32_t action = buf.readVarint();
            buf.readString();
            if (action != 1) (void)buf.readVarint();
            break;
        }
        case 0x3D: { // scoreboard display objective
            (void)int8_t(buf.readU8());
            buf.readString();
            break;
        }
        case 0x3E: { // scoreboard team
            buf.readString();
            int8_t mode = int8_t(buf.readU8());
            if (mode == 0 || mode == 2) {
                buf.readString();
                buf.readString();
                buf.readString();
                (void)int8_t(buf.readU8());
                buf.readString(); // name tag visibility
                buf.readString(); // color
            } else if (mode == 3 || mode == 4) {
                int32_t players = buf.readVarint();
                for (int i = 0; i < players && buf.remaining() > 0; i++) buf.readString();
            }
            break;
        }
        case 0x43: { // camera
            (void)buf.readVarint();
            break;
        }
        case 0x44: { // world border
            int32_t action = buf.readVarint();
            if (action == 0) {
                (void)buf.readF64(); (void)buf.readF64();
            } else if (action == 1) {
                (void)buf.readF64();
            } else if (action == 2) {
                (void)buf.readF64(); (void)buf.readF64();
            } else if (action == 3) {
                (void)buf.readF64(); (void)buf.readF64();
                (void)buf.readF64(); (void)buf.readF64();
                (void)buf.readVarint();
                (void)buf.readF64(); (void)buf.readF64();
            }
            break;
        }
        case 0x47: { // player list header/footer
            buf.readString();
            buf.readString();
            break;
        }
        case 0x48: { // resource pack send (ignored; we keep procedural textures)
            buf.readString();
            buf.readString();
            break;
        }
        case 0x49: { // update entity nbt
            (void)buf.readVarint();
            skipNbt(buf);
            break;
        }
        case 0x34: { // map
            (void)buf.readVarint();
            (void)int8_t(buf.readU8());
            int32_t icons = buf.readVarint();
            for (int i = 0; i < icons; i++) {
                (void)int8_t(buf.readU8());
                (void)int8_t(buf.readU8());
                (void)int8_t(buf.readU8());
            }
            int8_t columns = int8_t(buf.readU8());
            if (columns > 0) {
                (void)int8_t(buf.readU8()); // rows
                (void)int8_t(buf.readU8()); // x
                (void)int8_t(buf.readU8()); // z
                int32_t len = buf.readVarint();
                for (int i = 0; i < len && buf.remaining() > 0; i++) (void)buf.readU8();
            }
            break;
        }
        case 0x35: { // tile entity data
            (void)buf.readPosition();
            (void)buf.readU8();
            skipNbt(buf);
            break;
        }
        case 0x42: { // combat event
            int32_t event = buf.readVarint();
            if (event == 1) (void)buf.readVarint();
            if (event == 1 || event == 2) (void)buf.readI32();
            if (event == 2) (void)buf.readVarint();
            if (event == 2) buf.readString();
            break;
        }
        default:
            break; // unknown packet: payload fully consumed by frame handling
    }
}

bool McClient::parseChunkData(ByteBuffer& buf, EvChunkData& out) {
    int32_t cx = buf.readI32();
    int32_t cz = buf.readI32();
    bool groundUp = buf.readU8() != 0;
    uint16_t mask = buf.readU16();
    // 1.8 unload marker: groundUp=true with empty mask
    if (groundUp && mask == 0) {
        unloadCx_ = cx;
        unloadCz_ = cz;
        out.chunk = nullptr;
        return true;
    }
    int32_t blobLen = buf.readVarint();
    if (blobLen < 0 || blobLen > MAX_CHUNK_BLOB || buf.remaining() < size_t(blobLen)) {
        LOG_WARN("chunk blob length invalid (%d, have %zu)", blobLen, buf.remaining());
        return false;
    }
    const uint8_t* blob = buf.peekRaw(size_t(blobLen));

    // 1.8: chunk data array is individually zlib-compressed
    std::vector<uint8_t> data;
    if (!zlibInflate(blob, size_t(blobLen), data)) {
        LOG_WARN("chunk inflate failed");
        return false;
    }

    auto chunk = std::make_shared<Chunk>(cx, cz);
    size_t offset = 0;
    for (int sy = 0; sy < 16; sy++) {
        if (!(mask & (1 << sy))) continue;
        if (offset + SECTION_BYTES > data.size()) {
            LOG_WARN("chunk section data truncated (sy=%d)", sy);
            return false;
        }
        auto sec = std::make_unique<Chunk::Section>();
        std::memcpy(sec->ids, data.data() + offset, 4096);
        offset += 4096;
        std::memcpy(sec->meta, data.data() + offset, 2048);
        offset += 2048;
        std::memcpy(sec->light, data.data() + offset, 2048);
        offset += 2048;
        const uint8_t* sky = data.data() + offset;
        offset += 2048;
        for (size_t i = 0; i < 2048; i++) {
            uint8_t bl = sec->light[i], sl = sky[i];
            sec->light[i] = uint8_t(((bl >> 4) > (sl >> 4) ? (bl >> 4) : (sl >> 4)) << 4 |
                                    ((bl & 0xF) > (sl & 0xF) ? (bl & 0xF) : (sl & 0xF)));
        }
        chunk->sections[sy] = std::move(sec);
    }
    if (groundUp) {
        if (offset + 256 <= data.size()) {
            std::memcpy(chunk->biomes, data.data() + offset, 256);
            chunk->hasBiomes = true;
            offset += 256;
        }
    }
    (void)offset;
    out.chunk = std::move(chunk);
    return true;
}

// ---------------------------------------------------------------- status ping

bool McClient::pingServer(const std::string& host, uint16_t port, std::string& jsonOut,
                          long long& latencyMs, std::string& err) {
    TcpSocket sock;
    if (!sock.connect(host, port, 5)) {
        err = "connect failed";
        return false;
    }
    auto sendFrame = [&](ByteBuffer& frame) { return sock.sendAll(frame.data.data(), frame.data.size()); };

    // handshake, next state 1 — exact frame length
    ByteBuffer payload;
    payload.writeVarint(0x00); // handshake packet id
    payload.writeVarint(MC_PROTOCOL_VERSION);
    payload.writeString(host);
    payload.writeU16(port);
    payload.writeVarint(1);
    ByteBuffer hs;
    hs.writeVarint(int32_t(payload.size()));
    hs.data.insert(hs.data.end(), payload.data.begin(), payload.data.end());
    if (!sendFrame(hs)) { err = "handshake send failed"; return false; }

    ByteBuffer req;
    req.writeVarint(1);
    req.writeVarint(0x00);
    if (!sendFrame(req)) { err = "request send failed"; return false; }

    // read response frame
    ByteBuffer acc;
    auto recvMore = [&](int timeoutMs) -> bool {
        uint8_t tmp[4096];
        int n = sock.recvSome(tmp, sizeof(tmp), timeoutMs);
        if (n <= 0) return false;
        acc.data.insert(acc.data.end(), tmp, tmp + n);
        return true;
    };
    int32_t len = 0;
    while (true) {
        try {
            acc.readPos = 0;
            len = acc.readVarint();
            break;
        } catch (const ProtocolError&) {
            acc.readPos = 0;
            if (!recvMore(5000)) { err = "no status response"; return false; }
        }
    }
    if (len < 1 || len > MAX_FRAME) { err = "bad status length"; return false; }
    while (acc.remaining() < size_t(len))
        if (!recvMore(5000)) { err = "truncated status"; return false; }
    acc.seekRead(size_t(acc.size()) - acc.remaining());
    int32_t id = acc.readVarint();
    if (id != 0x00) { err = "unexpected status packet"; return false; }
    jsonOut = acc.readString();

    // ping/pong for latency
    ByteBuffer ping;
    ping.writeVarint(9);
    ping.writeVarint(0x01);
    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    ping.writeI64(int64_t(now));
    if (!sendFrame(ping)) { err = "ping send failed"; return false; }

    // read pong (any frame with id 0x01)
    acc.clear();
    auto start = std::chrono::steady_clock::now();
    while (true) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5)) {
            err = "pong timeout";
            return false;
        }
        try {
            acc.readPos = 0;
            int32_t l2 = acc.readVarint();
            if (acc.remaining() < size_t(l2)) { acc.readPos = 0; }
            else {
                ByteBuffer f;
                f.data.assign(acc.data.begin() + acc.readPos,
                              acc.data.begin() + acc.readPos + size_t(l2));
                int32_t id2 = f.readVarint();
                if (id2 == 0x01) {
                    int64_t nonce = f.readI64();
                    latencyMs = static_cast<long long>((int64_t(now) - nonce) / 1000000);
                    latencyMs = latencyMs < 0 ? -latencyMs : latencyMs;
                    return true;
                }
                acc.clear();
            }
        } catch (const ProtocolError&) {
            acc.readPos = 0;
        }
        if (!recvMore(1000)) { /* keep waiting until deadline */ }
    }
}

} // namespace mcpp
