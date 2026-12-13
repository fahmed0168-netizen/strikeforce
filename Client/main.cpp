// STRIKEFORCE client entry point.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "Core/FileSystem.h"
#include "Core/Log.h"
#include "Core/Version.h"
#include "Game/GameApp.h"

namespace {

void printUsage() {
    std::printf(SF_VERSION_DISPLAY "\n"
                "  --version           print the build's version and exit\n"
                "  --width <px>        window width (default 1280)\n"
                "  --height <px>       window height (default 720)\n"
                "  --msaa <0|2|4>      multisample count requested at startup (default 0)\n"
                "  --preset <name>     LOW, MEDIUM or HIGH (default LOW)\n"
                "  --fullscreen        start fullscreen\n"
                "  --no-vsync          disable vertical sync\n"
                "  --capture-frames N  run the scripted verification pass and exit\n"
                "  --capture-dir PATH  where the verification screenshots are written\n"
                "  --capture-seconds S length of the scripted verification pass\n"
                "  --benchmark-5v5     run and measure a nine-bot match on LOW\n"
                "  --character-lineup  hold every animation pose in two rows for the\n"
                "                      character screenshots\n");
}

} // namespace

int main(int argc, char** argv) {
    sf::AppOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        auto nextValue = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", name);
                return nullptr;
            }
            return argv[++i];
        };

        if (argument == "--width") {
            const char* value = nextValue("--width");
            if (!value) return 2;
            options.width = std::atoi(value);
        } else if (argument == "--height") {
            const char* value = nextValue("--height");
            if (!value) return 2;
            options.height = std::atoi(value);
        } else if (argument == "--server") {
            const char* value = nextValue("--server");
            if (!value) return 1;
            options.serverPort = static_cast<unsigned short>(std::atoi(value));
        } else if (argument == "--connect") {
            const char* value = nextValue("--connect");
            if (!value) return 1;
            const std::string target = value;
            const std::size_t colon = target.find(':');
            if (colon == std::string::npos) {
                options.connectHost = target;
            } else {
                options.connectHost = target.substr(0, colon);
                options.connectPort = static_cast<unsigned short>(std::atoi(target.substr(colon + 1).c_str()));
            }
        } else if (argument == "--difficulty") {
            const char* value = nextValue("--difficulty");
            if (value == nullptr) return 1;
            options.difficulty = value;
        } else if (argument == "--screenshot-screen") {
            const char* value = nextValue("--screenshot-screen");
            if (!value) return 1;
            options.screenshotScreen = value;
        } else if (argument == "--check-keys") {
            options.checkKeys = true;
        } else if (argument == "--walk-route") {
            const char* value = nextValue("--walk-route");
            if (!value) return 1;
            options.walkRoute = value;
        } else if (argument == "--simulate-match") {
            const char* value = nextValue("--simulate-match");
            if (!value) return 1;
            options.simulateMatchSeconds = std::atof(value);
        } else if (argument == "--bomb-flow") {
            options.bombFlow = true;
        } else if (argument == "--grenade-flow") {
            options.grenadeFlow = true;
        } else if (argument == "--audio-probe") {
            options.audioProbe = true;
        } else if (argument == "--asset-check") {
            options.assetCheck = true;
        } else if (argument == "--map") {
            const char* value = nextValue("--map");
            if (!value) return 1;
            options.mapId = value;
        } else if (argument == "--mode") {
            const char* value = nextValue("--mode");
            if (!value) return 1;
            options.modeId = value;
        } else if (argument == "--pickup-flow") {
            options.pickupFlow = true;
        } else if (argument == "--duel-check") {
            options.duelCheck = true;
        } else if (argument == "--combat-check") {
            options.combatCheck = true;
        } else if (argument == "--bomb-site-check") {
            options.bombSiteCheck = true;
        } else if (argument == "--net-check") {
            options.netCheck = true;
        } else if (argument == "--tactics-check") {
            options.tacticsCheck = true;
        } else if (argument == "--seed") {
            const char* value = nextValue("--seed");
            if (!value) return 1;
            options.seed = static_cast<unsigned int>(std::strtoul(value, nullptr, 10));
        } else if (argument == "--net-debug") {
            options.netDebug = true;
        } else if (argument == "--net-watch") {
            options.netWatch = true;
        } else if (argument == "--net-demo-walk") {
            options.netDemoWalk = true;
        } else if (argument == "--net-predict") {
            const char* value = nextValue("--net-predict");
            if (!value) return 1;
            options.netPredictSeconds = std::atof(value);
        } else if (argument == "--bots") {
            const char* value = nextValue("--bots");
            if (!value) return 1;
            options.botCount = std::atoi(value);
        } else if (argument == "--msaa") {
            const char* value = nextValue("--msaa");
            if (!value) return 2;
            options.msaa = std::atoi(value);
        } else if (argument == "--preset") {
            const char* value = nextValue("--preset");
            if (!value) return 2;
            options.qualityPreset = value;
        } else if (argument == "--fullscreen") {
            options.fullscreen = true;
        } else if (argument == "--no-vsync") {
            options.vsync = false;
        } else if (argument == "--capture-weapons") {
            options.captureWeapons = true;
        } else if (argument == "--benchmark-5v5") {
            options.benchmarkFiveVsFive = true;
        } else if (argument == "--character-lineup") {
            options.characterLineup = true;
        } else if (argument == "--capture-frames") {
            const char* value = nextValue("--capture-frames");
            if (!value) return 2;
            options.captureFrames = std::atoi(value);
        } else if (argument == "--capture-seconds") {
            const char* value = nextValue("--capture-seconds");
            if (!value) return 2;
            options.captureSeconds = std::atof(value);
        } else if (argument == "--capture-dir") {
            const char* value = nextValue("--capture-dir");
            if (!value) return 2;
            options.screenshotDirectory = value;
        } else if (argument == "--version") {
            // Ask any build which build it is, without opening a window. The
            // answer comes from the same header the overlay and the title use.
            std::printf("%s\n", SF_VERSION_DISPLAY);
            return 0;
        } else if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        } else {
            std::fprintf(stderr, "Unknown argument: %s\n", argument.c_str());
            printUsage();
            return 2;
        }
    }

    const std::string logPath =
        sf::fsutil::joinPath(sf::fsutil::executableDirectory(), "strikeforce-log.txt");
    sf::Log::init(logPath);
    SF_INFO(SF_VERSION_DISPLAY " starting (log: %s)", logPath.c_str());
    SF_INFO("Asset root: %s", sf::fsutil::assetRoot().c_str());

    sf::GameApp app;
    const int exitCode = app.run(options);
    SF_INFO("STRIKEFORCE exiting with code %d", exitCode);
    sf::Log::shutdown();
    return exitCode;
}
