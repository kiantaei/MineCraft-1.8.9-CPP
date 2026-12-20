#include "game.h"
#include "../core/log.h"
#include "../core/util.h"
#include "../input/input.h"
#include "../net/mcclient.h"
#include "../physics/player.h"
#include "../platform/window.h"
#include "../render/mesher.h"
#include "../render/renderer.h"
#include "../ui/hud.h"
#include "../world/world.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

namespace mcpp {

namespace {

double nowSeconds() {
    return std::chrono::duration<double>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool parseBlockTarget(const std::string& s, int32_t out[3]) {
    int v[3] = {0, 0, 0};
    int idx = 0;
    std::string cur;
    for (char c : s) {
        if (c == ',') {
            if (idx > 2) return false;
            v[idx++] = std::atoi(cur.c_str());
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (idx != 2) return false;
    v[idx] = std::atoi(cur.c_str());
    out[0] = v[0];
    out[1] = v[1];
    out[2] = v[2];
    return true;
}

} // namespace

// ---------------------------------------------------------------- headless

int runHeadless(const GameOptions& opts) {
    setLogLevel(LogLevel::Info);
    McClientOptions co;
    splitHostPort(opts.server, co.host, co.port);
    co.username = opts.name;
    co.viewDistance = uint8_t(opts.viewDistance);

    int chunksReceived = 0;
    int keepAliveSeen = 0;
    int positionSent = 0;
    bool sawJoin = false;
    bool sawChat = false;
    bool protocolError = false;
    std::string lastChat;

    McClient client(co);
    World world;
    PlayerController player;
    player.teleport(8.5, 64, 8.5, 0, 0);

    client.start();
    double start = nowSeconds();
    double lastChatSent = 0;
    double lastAction = 0;
    bool chatSent = false, digSent = false, placeSent = false;

    while (nowSeconds() - start < double(opts.headlessSeconds)) {
        McEvent ev;
        while (client.popEvent(ev)) {
            if (auto* e = std::get_if<EvConnected>(&ev)) {
                LOG_INFO("[headless] login success as %s (uuid %s)", e->username.c_str(),
                         e->uuid.c_str());
            } else if (auto* e = std::get_if<EvJoin>(&ev)) {
                sawJoin = true;
                LOG_INFO("[headless] join game: entity %d mode %u dim %d world %s",
                         e->entityId, e->gameMode, e->dimension, e->levelType.c_str());
            } else if (std::get_if<EvTeleport>(&ev)) {
                LOG_INFO("[headless] position sync received");
            } else if (auto* e = std::get_if<EvChunkData>(&ev)) {
                chunksReceived++;
                LOG_INFO("[headless] chunk %d,%d decoded (sections present: %d %d %d)",
                         e->chunk->cx, e->chunk->cz, e->chunk->hasSection(0) ? 1 : 0,
                         e->chunk->hasSection(1) ? 1 : 0, e->chunk->hasSection(2) ? 1 : 0);
                world.addChunk(e->chunk);
            } else if (auto* e = std::get_if<EvBlockChange>(&ev)) {
                world.setBlock(e->x, e->y, e->z, e->packed);
            } else if (auto* e = std::get_if<EvChat>(&ev)) {
                if (!e->plain.empty()) {
                    lastChat = e->plain;
                    sawChat = true;
                    LOG_INFO("[headless] chat: %s", e->plain.c_str());
                }
            } else if (auto* e = std::get_if<EvDisconnected>(&ev)) {
                LOG_INFO("[headless] disconnected: %s", e->reason.c_str());
                if (e->reason.find("kicked") == std::string::npos &&
                    nowSeconds() - start < double(opts.headlessSeconds) - 2.0)
                    protocolError = true;
            }
        }
        // physics + position updates keep the server happy and exercise the world data
        PlayerInput in;
        in.forward = true;
        in.yaw = 0;
        player.tick(in, world);
        if (client.isConnected() && (positionSent % 4 == 0)) {
            client.sendPositionLook(player.state.pos.x, player.state.pos.y, player.state.pos.z,
                                    player.state.yaw, player.state.pitch,
                                    player.state.onGround);
        }
        positionSent++;

        double t = nowSeconds() - start;
        if (client.isConnected() && !chatSent && !opts.autoChat.empty() && t > 3.0) {
            client.sendChatMessage(opts.autoChat);
            chatSent = true;
            lastChatSent = t;
            LOG_INFO("[headless] sent chat: %s", opts.autoChat.c_str());
        }
        if (client.isConnected() && !digSent && !opts.autoDig.empty() && t > 4.0) {
            int32_t p[3];
            if (parseBlockTarget(opts.autoDig, p)) {
                client.sendDigging(0, p[0], p[1], p[2], 1);
                client.sendDigging(2, p[0], p[1], p[2], 1);
                LOG_INFO("[headless] sent dig at %d,%d,%d", p[0], p[1], p[2]);
            }
            digSent = true;
        }
        if (client.isConnected() && !placeSent && !opts.autoPlace.empty() && t > 5.0) {
            int32_t p[3];
            if (parseBlockTarget(opts.autoPlace, p)) {
                client.sendBlockPlace(p[0], p[1], p[2], 1);
                LOG_INFO("[headless] sent place at %d,%d,%d", p[0], p[1], p[2]);
            }
            placeSent = true;
        }
        (void)lastChatSent;
        (void)lastAction;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    client.shutdown();

    LOG_INFO("[headless] summary: join=%d chunks=%d chatSeen=%d posSent=%d error=%d", sawJoin,
             chunksReceived, sawChat, positionSent, protocolError);
    bool ok = sawJoin && chunksReceived > 0 && positionSent > 20 && !protocolError;
    LOG_INFO("[headless] %s", ok ? "HEADLESS-TEST-OK" : "HEADLESS-TEST-FAIL");
    return ok ? 0 : 1;
}

// ---------------------------------------------------------------- windowed

int runGame(const GameOptions& opts) {
    setLogLevel(LogLevel::Info);

    InputState input;
    auto window = Window::create("MineCraft-CPP 1.8.9 (Vulkan)", opts.width, opts.height, input);
    if (!window) return 1;

    VkContext ctx;
    if (!ctx.init(window.get())) {
        LOG_ERROR("Vulkan init failed — install GPU drivers with Vulkan support");
        return 1;
    }

    Renderer renderer;
    if (!renderer.init(&ctx, opts.packPath)) {
        LOG_ERROR("renderer init failed");
        return 1;
    }
    LOG_INFO("renderer initialized; entering main loop");

    World world;
    PlayerController player;
    player.teleport(8.5, 80, 8.5, 0, 0);

    Hud hud;
    F3Info f3;

    McClientOptions co;
    splitHostPort(opts.server, co.host, co.port);
    co.username = opts.name;
    co.viewDistance = uint8_t(opts.viewDistance);
    McClient client(co);
    client.start();

    f3.serverAddr = co.host;
    f3.playerName = opts.name;
    f3.viewDistance = opts.viewDistance;

    double lastTime = nowSeconds();
    double tickAccum = 0;
    double fpsTime = lastTime;
    int frames = 0;
    bool respawnPending = false;
    bool digging = false;
    int32_t digTarget[3] = {0, 0, 0};
    int digFace = 1;
    float guiScale = 2.0f;
    float skyColor[3] = {0.62f, 0.80f, 0.98f}; // day sky; darkened at night
    bool jumpKeyDown = false;          // double-space flight toggle tracking
    double lastSpacePress = -1;
    bool serverSprint = false, serverSneak = false; // last state sent to server

    UiDrawList uiList;
    int fbW = opts.width, fbH = opts.height;

    while (true) {
        bool alive = window->pollEvents();
        if (!alive) break;
        if (ctx.swapchainOutOfDate()) {
            window->getFramebufferSize(&fbW, &fbH);
            if (!ctx.handleResize(window.get())) {
                LOG_ERROR("swapchain recreate failed");
                break;
            }
        }
        double now = nowSeconds();
        double dt = now - lastTime;
        lastTime = now;
        client.entityManager().tick(dt);

        // ---- day/night sky tint (vanilla: 24000 ticks per cycle, 0 = dawn) ----
        {
            // timeOfDay counts up during the day, may be negative for night
            double ticks = double(f3.timeOfDay);
            ticks = std::fmod(std::fmod(ticks, 24000.0) + 24000.0, 24000.0);
            // 0..12000 day, 12000..13800 dusk, 13800..22200 night, 22200..24000 dawn
            double dayness = 1.0;
            if (ticks >= 12000 && ticks < 13800) dayness = 1.0 - (ticks - 12000) / 1800.0;
            else if (ticks >= 13800 && ticks < 22200) dayness = 0.0;
            else if (ticks >= 22200) dayness = (ticks - 22200) / 1800.0;
            float minB = 0.08f; // night sky brightness floor
            // day reference sky and night reference sky
            const float daySky[3] = {0.62f, 0.80f, 0.98f};
            const float nightSky[3] = {0.02f, 0.03f, 0.07f};
            for (int i = 0; i < 3; i++) {
                float c = daySky[i] * float(dayness) + nightSky[i] * float(1.0 - dayness);
                skyColor[i] = std::max(c, minB * c * 10.0f);
            }
        }

        window->getFramebufferSize(&fbW, &fbH);
        guiScale = fbH >= 1600 ? 3.0f : fbH >= 900 ? 2.0f : 1.5f;

        // ---- events from the network thread ----
        McEvent ev;
        while (client.popEvent(ev)) {
            if (auto* e = std::get_if<EvConnected>(&ev)) {
                f3.uuid = e->uuid;
            } else if (auto* e = std::get_if<EvJoin>(&ev)) {
                f3.gameMode = e->gameMode;
                f3.dimension = e->dimension;
            } else if (auto* e = std::get_if<EvTeleport>(&ev)) {
                // relative flags: bit0 x, bit1 y, bit2 z, bit3 yaw, bit4 pitch
                double x = e->x, y = e->y, z = e->z;
                float yaw = e->yaw, pitch = e->pitch;
                if (e->flags & 0x01) x += player.state.pos.x;
                if (e->flags & 0x02) y += player.state.pos.y;
                if (e->flags & 0x04) z += player.state.pos.z;
                if (e->flags & 0x08) yaw += player.state.yaw;
                if (e->flags & 0x10) pitch += player.state.pitch;
                player.teleport(x, y, z, yaw, pitch);
            } else if (auto* e = std::get_if<EvChunkData>(&ev)) {
                world.addChunk(e->chunk);
            } else if (auto* e = std::get_if<EvChunkUnload>(&ev)) {
                world.removeChunk(e->cx, e->cz);
            } else if (auto* e = std::get_if<EvBlockChange>(&ev)) {
                world.setBlock(e->x, e->y, e->z, e->packed);
            } else if (auto* e = std::get_if<EvMultiBlockChange>(&ev)) {
                for (const auto& r : e->records) {
                    uint32_t packed = r.packed;
                    world.setBlock(e->cx * 16 + r.lx, r.y, e->cz * 16 + r.lz, packed);
                }
            } else if (auto* e = std::get_if<EvChat>(&ev)) {
                if (!e->plain.empty()) hud.addChat(e->plain, now);
            } else if (auto* e = std::get_if<EvHealth>(&ev)) {
                hud.setVitals(e->health, e->food);
                f3.health = e->health;
                f3.food = float(e->food);
                if (e->health <= 0 && !respawnPending) respawnPending = true;
            } else if (auto* e = std::get_if<EvSpawnPos>(&ev)) {
                (void)e;
            } else if (auto* e = std::get_if<EvTimeUpdate>(&ev)) {
                f3.timeOfDay = e->timeOfDay;
            } else if (auto* e = std::get_if<EvHeldSlot>(&ev)) {
                hud.selectSlot(e->slot);
            } else if (auto* e = std::get_if<EvRespawn>(&ev)) {
                f3.gameMode = e->gameMode;
            } else if (auto* e = std::get_if<EvPlayerList>(&ev)) {
                if (e->joined) hud.playerJoined(e->name, e->uuid);
                else hud.playerLeft(e->uuid);
            } else if (auto* e = std::get_if<EvExperience>(&ev)) {
                hud.setExperience(e->bar, e->level);
            } else if (auto* e = std::get_if<EvAbilities>(&ev)) {
                player.state.mayFly = (e->flags & 0x04) != 0; // server allows flight
                if (!(e->flags & 0x04)) player.state.flying = false;
            } else if (auto* e = std::get_if<EvWindowItems>(&ev)) {
                if (e->windowId == 0 && e->itemIds.size() >= 9) {
                    // slots 0..8 of the player window are the hotbar
                    hud.setHotbarItems(std::vector<int16_t>(e->itemIds.begin(),
                                                            e->itemIds.begin() + 9));
                }
            } else if (auto* e = std::get_if<EvSetSlot>(&ev)) {
                if (e->windowId == 0 && e->slot >= 0 && e->slot < 9)
                    hud.setHotbarSlot(e->slot, e->itemId, e->count);
            } else if (auto* e = std::get_if<EvTitle>(&ev)) {
                switch (e->action) {
                    case 0: hud.setTitle(e->text, now, false); break;
                    case 1: hud.setTitle(e->text, now, true); break;
                    case 2: hud.setTitleTimes(e->fadeIn, e->stay, e->fadeOut); break;
                    case 3: hud.clearTitle(); break;
                    default: hud.clearTitle(); break; // reset
                }
            } else if (auto* e = std::get_if<EvDifficulty>(&ev)) {
                (void)e;
            } else if (auto* e = std::get_if<EvSound>(&ev)) {
                (void)e; // audio not wired yet
            } else if (auto* e = std::get_if<EvBrand>(&ev)) {
                f3.serverBrand = e->brand;
            } else if (auto* e = std::get_if<EvDisconnected>(&ev)) {
                hud.addChat("§cDisconnected: " + e->reason, now);
            }
        }

        if (respawnPending) {
            client.sendRespawn();
            respawnPending = false;
            player.teleport(player.state.pos.x, player.state.pos.y + 1, player.state.pos.z,
                            player.state.yaw, player.state.pitch);
        }

        // ---- input ----
        if (input.down(Key::Esc)) {
            if (hud.chatOpen) {
                hud.chatOpen = false;
                hud.inputLine.clear();
                input.release(Key::Esc);
            } else if (input.pointerLocked) {
                window->setPointerLocked(false);
            }
        }
        int scroll = input.consumeScroll();
        if (scroll != 0) {
            hud.selectSlot((hud.selectedSlot() + scroll + 9) % 9);
            client.sendHeldSlot(int16_t(hud.selectedSlot()));
        }
        for (int i = 0; i < 9; i++) {
            if (input.down(static_cast<Key>(int(Key::Num1) + i))) {
                hud.selectSlot(i);
                client.sendHeldSlot(int16_t(i));
            }
        }
        if (input.down(Key::F3)) {
            hud.f3 = !hud.f3;
            input.release(Key::F3);
        }
        hud.tabOpen = input.down(Key::Tab);
        if (input.down(Key::BracketL)) {
            f3.viewDistance = std::max(2, f3.viewDistance - 1);
            input.release(Key::BracketL);
        }
        if (input.down(Key::BracketR)) {
            f3.viewDistance = std::min(32, f3.viewDistance + 1);
            input.release(Key::BracketR);
        }
        if (input.down(Key::T) && !hud.chatOpen) {
            hud.chatOpen = true;
            hud.inputLine.clear();
            input.release(Key::T);
            window->setPointerLocked(false);
        }
        if (input.down(Key::Slash) && !hud.chatOpen) {
            hud.chatOpen = true;
            hud.inputLine = "/";
            input.release(Key::Slash);
            window->setPointerLocked(false);
        }
        if (hud.chatOpen) {
            std::string typed = input.consumeCharsUtf8();
            for (char c : typed) {
                if (c == '\r' || c == '\n') continue;
                if (c == '\b') {
                    if (!hud.inputLine.empty()) hud.inputLine.pop_back();
                    continue;
                }
                if (c >= 32 && c != 0xA7 && hud.inputLine.size() < 256) hud.inputLine += c;
            }
            if (input.down(Key::Enter)) {
                if (!hud.inputLine.empty()) {
                    client.sendChatMessage(hud.inputLine);
                    hud.chatHistory.push_back(hud.inputLine);
                }
                hud.inputLine.clear();
                hud.chatOpen = false;
                input.release(Key::Enter);
                window->setPointerLocked(true);
            }
        } else {
            input.chars.clear();
            if (input.mouseLeft && input.pointerLocked) {
                int32_t bx, by, bz;
                int face;
                if (player.raycast(world, &bx, &by, &bz, &face)) {
                    if (!digging || bx != digTarget[0] || by != digTarget[1] ||
                        bz != digTarget[2]) {
                        digging = true;
                        digTarget[0] = bx;
                        digTarget[1] = by;
                        digTarget[2] = bz;
                        digFace = face >= 0 ? face : 1;
                        client.sendDigging(0, bx, by, bz, int8_t(digFace));
                        client.sendArmSwing();
                    }
                }
            } else if (digging) {
                client.sendDigging(2, digTarget[0], digTarget[1], digTarget[2],
                                   int8_t(digFace));
                digging = false;
            }
            if (input.mouseRight && input.pointerLocked) {
                int32_t bx, by, bz;
                int face;
                if (player.raycast(world, &bx, &by, &bz, &face) && face >= 0) {
                    client.sendBlockPlace(bx, by, bz, int8_t(face));
                    client.sendArmSwing();
                }
                input.mouseRight = false;
            }
            if (input.pointerLocked) {
                float dx = 0, dy = 0;
                input.consumeMouse(dx, dy);
                player.state.yaw += dx * 0.15f;
                player.state.pitch += dy * 0.15f;
                player.state.pitch = std::clamp(player.state.pitch, -89.9f, 89.9f);
                while (player.state.yaw >= 360) player.state.yaw -= 360;
                while (player.state.yaw < 0) player.state.yaw += 360;
            } else {
                float dx = 0, dy = 0;
                input.consumeMouse(dx, dy);
            }
        }

        // click to re-lock the pointer
        if (!hud.chatOpen && !input.pointerLocked &&
            (input.mouseLeft || input.mouseRight)) {
            window->setPointerLocked(true);
        }

        // ---- fixed 20 Hz tick ----
        tickAccum += dt;
        int tickCount = 0;
        while (tickAccum >= 0.05 && tickCount < 5) {
            tickAccum -= 0.05;
            tickCount++;
            PlayerInput in;
            in.forward = !hud.chatOpen && input.down(Key::W);
            in.back = !hud.chatOpen && input.down(Key::S);
            in.left = !hud.chatOpen && input.down(Key::A);
            in.right = !hud.chatOpen && input.down(Key::D);
            in.jump = !hud.chatOpen && input.down(Key::Space);
            in.sneak = !hud.chatOpen && input.down(Key::Shift);
            in.sprint = !hud.chatOpen && input.down(Key::Ctrl);
            in.yaw = player.state.yaw;
            in.pitch = player.state.pitch;

            // double-space toggles creative flight (vanilla behaviour)
            if (in.jump && !hud.chatOpen) {
                if (!jumpKeyDown) {
                    double nowS = nowSeconds();
                    if (lastSpacePress > 0 && nowS - lastSpacePress < 0.35) {
                        player.toggleFlight();
                        lastSpacePress = -1;
                    } else {
                        lastSpacePress = nowS;
                    }
                }
                jumpKeyDown = true;
            } else {
                jumpKeyDown = false;
            }

            // tell the server about sprint / sneak changes (entity action 0x0B)
            bool wantSprint = in.sprint && in.forward;
            bool wantSneak = in.sneak;
            if (wantSprint != serverSprint && client.isConnected()) {
                client.sendEntityAction(0 /* our entity id is 0 in 1.8 join */,
                                        wantSprint ? 3 : 4);
                serverSprint = wantSprint;
            }
            if (wantSneak != serverSneak && client.isConnected()) {
                client.sendEntityAction(0, wantSneak ? 0 : 1);
                serverSneak = wantSneak;
            }

            player.tick(in, world);
            if (client.isConnected()) {
                client.sendPositionLook(player.state.pos.x, player.state.pos.y,
                                        player.state.pos.z, player.state.yaw,
                                        player.state.pitch, player.state.onGround);
            }
        }

        // ---- rendering ----
        renderer.updateMeshes(world, player.state.pos.x, player.state.pos.z, f3.viewDistance, 4);

        Vec3d eye = player.eyePos();
        Vec3d dir = player.lookDir();
        Vec3f center = Vec3f(float(eye.x + dir.x * 8), float(eye.y + dir.y * 8),
                             float(eye.z + dir.z * 8));
        float farPlane = float(f3.viewDistance) * 16.0f * 1.6f + 64.0f;
        Mat4 proj = Mat4::perspective(70.0f, fbW > 0 ? float(fbW) / float(fbH) : 1.0f, 0.05f,
                                      farPlane);
        Mat4 view = Mat4::lookAt(Vec3f(float(eye.x), float(eye.y), float(eye.z)), center,
                                 Vec3f(0, 1, 0));
        Mat4 vp = Mat4::mul(proj, view);
        float fogFar = float(f3.viewDistance) * 16.0f - 8.0f;
        float fogNear = fogFar * 0.7f;

        const float clearColor[4] = {skyColor[0], skyColor[1], skyColor[2], 1.0f};
        if (ctx.beginFrame(clearColor)) {
            renderer.recordWorld(vp, Vec3f(float(eye.x), float(eye.y), float(eye.z)), fogNear,
                                 fogFar, skyColor);
            {
                std::vector<Entity> ents = client.entityManager().snapshot();
                renderer.recordEntities(vp, Vec3f(float(eye.x), float(eye.y), float(eye.z)),
                                         ents, float(now));
                f3.entitiesTracked = int(ents.size());
            }

            uiList.clear();
            f3.x = player.state.pos.x;
            f3.y = player.state.pos.y;
            f3.z = player.state.pos.z;
            f3.cx = int32_t(std::floor(player.state.pos.x / 16.0));
            f3.cz = int32_t(std::floor(player.state.pos.z / 16.0));
            f3.facing = player.facingName();
            f3.chunksLoaded = int(world.loadedCount());
            f3.onGround = player.state.onGround;
            f3.inWater = player.state.inWater;
            f3.sectionsDrawn = renderer.sectionsDrawn;
            f3.trisDrawn = renderer.trisDrawn;
            {
                TextRenderer text(renderer.atlas(), uiList, guiScale);
                hud.draw(uiList, text, renderer.atlas(), fbW, fbH, guiScale, now, f3);
            }
            renderer.recordUI(uiList, fbW, fbH);
            ctx.endFrame();
        }
        frames++;
        if (now - fpsTime >= 1.0) {
            f3.fps = float(frames) / float(now - fpsTime);
            frames = 0;
            fpsTime = now;
        }
    }

    client.shutdown();
    renderer.cleanup();
    ctx.cleanup();
    LOG_INFO("exited cleanly");
    return 0;
}

// ---------------------------------------------------------------- selftest

int runSelftest() {
    setLogLevel(LogLevel::Info);
    LOG_INFO("[selftest] starting (CPU-only: atlas, mesher, text, physics)");

    // 1) atlas without pack: procedural tiles + built-in font
    Atlas atlas;
    atlas.load("");
    AtlasTile stone = atlas.tile("stone");
    AtlasTile grass = atlas.tile("grass_top");
    AtlasTile missing = atlas.tile("missingno");
    int glyphW = 0, glyphH = 0;
    AtlasTile gA = atlas.glyph('A', &glyphW, &glyphH);
    int faW = 0, faH = 0;
    AtlasTile gFA = atlas.glyph(0xFDF2, &faW, &faH); // Persian char (no pack: empty)
    bool atlasOk = stone.u1 > stone.u0 && grass.u1 > grass.u0 && missing.u1 > missing.u0 &&
                   gA.u1 > gA.u0 && glyphW == 12 && glyphH == 16 && gFA.u1 == gFA.u0;
    LOG_INFO("[selftest] atlas: stone %ux%u grass %ux%u glyphA tile %ux%u px %dx%d -> %s",
             stone.u1 - stone.u0, stone.v1 - stone.v0, grass.u1 - grass.u0,
             grass.v1 - grass.v0, gA.u1 - gA.u0, gA.v1 - gA.v0, glyphW, glyphH,
             atlasOk ? "ok" : "FAIL");

    // 2) world with a synthetic flat chunk (like the mock server's)
    World world;
    auto chunk = std::make_shared<Chunk>(0, 0);
    for (int y = 0; y < 4; y++)
        for (int z = 0; z < 16; z++)
            for (int x = 0; x < 16; x++)
                chunk->setBlock(x, y, z, y == 3 ? 2 : 1, 0); // grass on stone
    for (int y = 0; y < 4; y++)
        for (int z = 0; z < 16; z++)
            for (int x = 0; x < 16; x++)
                chunk->setLight(x, y, z, 15);
    chunk->setBlock(5, 4, 5, 20, 0); // a glass block on top
    world.addChunk(chunk);

    // 3) mesher
    SectionMesh mesh;
    bool meshOk = meshSection(world, 0, 0, 0, atlas, mesh);
    size_t tris = (mesh.solid.size() + mesh.translucent.size()) / 3;
    // section y=0: 16x16 stone top face + sides + glass on y=4? (section 0 covers y0-15 incl glass)
    meshOk = meshOk && tris > 100;
    LOG_INFO("[selftest] mesher: solid=%zu translucent=%zu tris=%zu -> %s", mesh.solid.size(),
             mesh.translucent.size(), tris, meshOk ? "ok" : "FAIL");

    // 4) physics: fall onto the grass and land
    PlayerController player;
    player.teleport(8.5, 20, 8.5, 0, 0);
    for (int i = 0; i < 200; i++) {
        PlayerInput in;
        player.tick(in, world);
        if (i > 10 && player.state.onGround) break;
    }
    double y = player.state.pos.y;
    bool physOk = player.state.onGround && y > 3.9 && y < 4.2;
    LOG_INFO("[selftest] physics: landed at y=%.3f onGround=%d -> %s", y,
             player.state.onGround ? 1 : 0, physOk ? "ok" : "FAIL");

    // 5) UI draw list + text renderer with formatting codes
    UiDrawList list;
    bool uiOk = false;
    {
        TextRenderer text(atlas, list, 2.0f);
        float w = text.drawText(4, 4, "§aGreen §lBold §rWhite _OK_", 0xFFFFFF, true);
        list.rect(0, 0, 100, 100, 1, 1, 1, 0.5f, atlas);
        uiOk = list.vertexCount() > 100 && w > 40;
        LOG_INFO("[selftest] ui: verts=%zu textWidth=%.1f -> %s", list.vertexCount(), w,
                 uiOk ? "ok" : "FAIL");
    }

    // 6) entity system: spawn/move/destroy + HUD player list + vitals/xp
    EntityManager ents;
    // spawn coordinates are 1/32 fixed-point (vanilla), so 8.0 blocks = 256
    ents.spawnPlayer(100, "abcdefab-1234-5678-90ab-cdefabcdefab", 256, 128, 256, 0, 0, -1);
    ents.spawnLiving(101, 54, 320, 128, 320, 0, 0, 0);
    ents.spawnObject(102, 1, 384, 160, 384);
    ents.spawnOrb(103, 288, 160, 288, 5);
    ents.moveRel(100, 16, 0, 0); // +0.5 x
    ents.tick(0.2);
    ents.destroy({101, 103});
    Hud hudT;
    hudT.playerJoined("Alex", "abcdefab-1234-5678-90ab-cdefabcdefab");
    hudT.playerJoined("Steve", "11111111-2222-3333-4444-555555555555");
    hudT.playerLeft("11111111-2222-3333-4444-555555555555");
    hudT.setVitals(17.5f, 18);
    hudT.setExperience(0.5f, 7);
    auto snap = ents.snapshot();
    const Entity* playerEnt = nullptr;
    for (const Entity& e : snap)
        if (e.id == 100) playerEnt = &e;
    bool entOk = snap.size() == 2 && playerEnt != nullptr &&
                 playerEnt->type == EntityType::Player &&
                 std::abs(playerEnt->x - 8.5) < 1e-6 &&
                 hudT.playerList().size() == 1 && hudT.playerList()[0].name == "Alex";
    LOG_INFO("[selftest] entities: tracked=%zu playerX=%.2f tab=%zu name=%s -> %s", snap.size(),
             playerEnt ? playerEnt->x : -1.0, hudT.playerList().size(),
             hudT.playerList().empty() ? "?" : hudT.playerList()[0].name.c_str(),
             entOk ? "ok" : "FAIL");

    bool ok = atlasOk && meshOk && physOk && uiOk && entOk;
    LOG_INFO("[selftest] %s", ok ? "SELFTEST-OK" : "SELFTEST-FAIL");
    return ok ? 0 : 1;
}

} // namespace mcpp
