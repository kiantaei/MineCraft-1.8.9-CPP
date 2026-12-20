// MineCraft-CPP: entry point + CLI
#include "app/game.h"
#include "core/log.h"
#include "net/mcclient.h"
#include "core/json.h"
#include "core/util.h"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cctype>
#include <string>

namespace {

void usage() {
    std::fprintf(stderr,
                 "MineCraft-CPP 1.8.9 (Vulkan) — offline-mode client\n"
                 "\n"
                 "Usage:\n"
                 "  minecraft-cpp --server HOST[:PORT] [options]\n"
                 "\n"
                 "Options:\n"
                 "  --server ADDR      server address (default 127.0.0.1:25565)\n"
                 "  --name NAME        player name (default Player)\n"
                 "  --distance N       render distance in chunks, 2..32 (default 8)\n"
                 "  --pack PATH        resource pack (.zip or directory)\n"
                 "  --width N --height N  window size (default 1280x720)\n"
                 "  --ping ADDR        only ping a server (status/MOTD) and exit\n"
                 "  --headless [SEC]   protocol-only test mode, no window\n"
                 "  --auto-chat MSG    headless: send a chat message after joining\n"
                 "  --auto-dig X,Y,Z   headless: send digging packets\n"
                 "  --auto-place X,Y,Z headless: send a block placement packet\n");
}

} // namespace

int main(int argc, char** argv) {
    mcpp::GameOptions opts;
    bool pingOnly = false;
    std::string pingAddr;
    int headlessArg = -1;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&](const char* def = "") -> std::string {
            if (i + 1 < argc) return argv[++i];
            return def;
        };
        if (a == "--server" || a == "-s") {
            opts.server = next("127.0.0.1:25565");
        } else if (a == "--name" || a == "-n") {
            opts.name = next("Player");
        } else if (a == "--distance" || a == "-d") {
            opts.viewDistance = std::atoi(next("8").c_str());
            opts.viewDistance = std::max(2, std::min(32, opts.viewDistance));
        } else if (a == "--pack" || a == "-p") {
            opts.packPath = next();
        } else if (a == "--width") {
            opts.width = std::atoi(next("1280").c_str());
        } else if (a == "--height") {
            opts.height = std::atoi(next("720").c_str());
        } else if (a == "--ping") {
            pingOnly = true;
            pingAddr = next("127.0.0.1:25565");
        } else if (a == "--headless") {
            opts.headless = true;
            headlessArg = 12;
            // optional seconds value
            if (i + 1 < argc && std::all_of(std::string(argv[i + 1]).begin(),
                                            std::string(argv[i + 1]).end(), ::isdigit)) {
                headlessArg = std::atoi(argv[++i]);
            }
        } else if (a == "--auto-chat") {
            opts.autoChat = next();
        } else if (a == "--auto-dig") {
            opts.autoDig = next();
        } else if (a == "--auto-place") {
            opts.autoPlace = next();
        } else if (a == "--selftest") {
            return mcpp::runSelftest();
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", a.c_str());
            usage();
            return 1;
        }
    }
    if (headlessArg >= 0 && opts.headless) opts.headlessSeconds = headlessArg;

    if (pingOnly) {
        std::string host;
        uint16_t port;
        mcpp::splitHostPort(pingAddr, host, port);
        std::string json, err;
        long long latency = 0;
        if (mcpp::McClient::pingServer(host, port, json, latency, err)) {
            mcpp::JsonValue j = mcpp::jsonParse(json);
            const mcpp::JsonValue* desc = j.find("description");
            const mcpp::JsonValue* ver = j.find("version");
            const mcpp::JsonValue* players = j.find("players");
            std::string motd = desc ? mcpp::chatComponentToPlain(*desc) : "";
            std::printf("server  : %s:%u\n", host.c_str(), unsigned(port));
            std::printf("motd    : %s\n", motd.c_str());
            if (ver) {
                const mcpp::JsonValue* vn = ver->find("name");
                const mcpp::JsonValue* vp = ver->find("protocol");
                std::printf("version : %s (protocol %d)\n", vn ? vn->asString().c_str() : "?",
                            vp ? int(vp->asNumber()) : -1);
            }
            if (players) {
                const mcpp::JsonValue* on = players->find("online");
                const mcpp::JsonValue* mx = players->find("max");
                std::printf("players : %d / %d\n", int(on ? on->asNumber() : 0),
                            int(mx ? mx->asNumber() : 0));
            }
            std::printf("latency : %lld ms\n", latency);
            return 0;
        }
        std::fprintf(stderr, "ping failed: %s\n", err.c_str());
        return 1;
    }

    if (opts.headless) return mcpp::runHeadless(opts);
    return mcpp::runGame(opts);
}
