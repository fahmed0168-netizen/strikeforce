#pragma once

#include <string>
#include <map>
#include <vector>

#include "Core/Time.h"
#include "Debug/Console.h"
#include "Debug/FrameStats.h"
#include "AI/NavMesh.h"
#include "Game/Bot.h"
#include "Game/BombPlan.h"
#include "Game/Economy.h"
#include "Game/Grenades.h"
#include "Audio/Audio.h"
#include "Game/BuyMenu.h"
#include "Game/Difficulty.h"
#include "Game/CharacterModel.h"
#include "Game/ImportedCharacter.h"
#include "Game/NetProtocol.h"
#include "Game/SquadIntel.h"
#include "Game/NetSession.h"
#include "Net/Socket.h"
#include "Game/Round.h"
#include "Game/CombatSystem.h"
#include "Game/MapBuilder.h"
#include "Game/PlayerController.h"
#include "Game/WeaponModels.h"
#include "Game/Viewmodel.h"
#include "Game/Maps.h"
#include "Game/Weapons.h"
#include "Graphics/Camera.h"
#include "Physics/Collision.h"
#include "Platform/Window.h"
#include "Renderer/DebugOverlay.h"
#include "Renderer/Ui.h"
#include "Renderer/LineRenderer.h"
#include "Renderer/SmokeRenderer.h"
#include "Renderer/Renderer.h"
#include "Scene/Scene.h"

namespace sf {

struct AppOptions {
    int width = 1280;
    int height = 720;
    /// No multisampling unless it is asked for: the compatibility target is a
    /// GT 210, where 4x MSAA at 1280x720 is fill rate it does not have.
    int msaa = 0;
    bool vsync = true;
    bool fullscreen = false;
    /// LOW is the safe default for the target hardware; the menu and the
    /// settings file can raise it.
    std::string qualityPreset = "LOW";
    /// Number of bots to spawn. Negative means use the milestone default.
    int botCount = -1;
    std::string screenshotDirectory;
    /// Greater than zero runs the scripted verification pass and exits.
    int captureFrames = 0;
    /// Length of the scripted verification pass, in simulated seconds.
    double captureSeconds = 11.0;
    /// Runs a whole match through the real game loop without drawing anything,
    /// for the acceptance checklist. Zero disables it.
    double simulateMatchSeconds = 0.0;
    /// Runs the key binding checklist and exits.
    bool checkKeys = false;
    /// Walks a route at player speed and logs the time it takes: "A", "B",
    /// "mid" from the attacker spawn, or "ctA"/"ctB" from the defender spawn.
    std::string walkRoute;
    /// Stages every animation pose in two rows and freezes the bots, so the
    /// character screenshots show one state per figure.
    bool characterLineup = false;
    bool benchmarkFiveVsFive = false;
    bool captureWeapons = false;
    /// Runs the bomb and halftime acceptance check without drawing.
    bool bombFlow = false;
    bool grenadeFlow = false;
    bool audioProbe = false;
    bool assetCheck = false;
    /// Which map to build; empty means the default.
    std::string mapId;
    /// Match mode from the command line: "defusal" (default) or "deathmatch".
    std::string modeId;
    bool pickupFlow = false;
    /// Runs the one-on-one duel table at every difficulty, headless.
    bool duelCheck = false;
    bool combatCheck = false;
    /// Headless: does the carrier pick a site, walk to it and plant there.
    bool bombSiteCheck = false;
    /// The connected player carrying the bomb, 0 when nobody connected is.
    /// Headless: two real clients over loopback against a real server.
    bool netCheck = false;
    /// Headless: the tactical behaviours that are about judgement, not aim.
    bool tacticsCheck = false;
    /// Seeds every random choice the match makes, so a headless run can be
    /// repeated and a batch can vary. Zero keeps the built-in behaviour.
    unsigned int seed = 0;
    /// Client side: point the camera at the nearest other player and save a few
    /// frames, so the interpolation can be looked at rather than only asserted.
    bool netWatch = false;
    /// Server side: walk the host's body in a small circle, so a connected client
    /// has something moving to look at.
    bool netDemoWalk = false;
    /// Client side: walk forward for this many seconds and report what prediction
    /// and reconciliation did. Zero disables it.
    double netPredictSeconds = 0.0;
    bool netDebug = false;
    /// Screenshots one menu screen and exits: menu, settings, controls, paused.
    std::string screenshotScreen;
    /// How hard the bots play, from the command line for checks.
    std::string difficulty;
    /// Host a match on this UDP port. Zero means single player.
    unsigned short serverPort = 0;
    /// Join a match at this host and port. Empty host means single player.
    std::string connectHost;
    unsigned short connectPort = 27015;
};

/// Owns the game loop, the player controller, the collision world and the test
/// environment.
class GameApp {
public:
    int run(const AppOptions& options);

private:
    /// Which screen the game is on. Everything except Playing pauses the
    /// simulation, so the world behind the menu is a still frame.
    enum class Screen { MainMenu, Settings, Controls, Playing, Paused, MatchOver };

    struct CaptureShot {
        double time = 0.0;
        const char* name = "";
        int presetIndex = -1; // -1 keeps the current preset
        float yawDegrees = 9999.0f;  // 9999 keeps the current view direction
        float pitchDegrees = 9999.0f;
        bool fired = false;
        bool requiresCombat = false;
        // When set, the capture moves the player here before taking the shot,
        // so a close-up always frames the same geometry.
        bool hasPosition = false;
        glm::vec3 position{0.0f};
        /// Points the camera at the nearest living bot, for the verification shot.
        bool aimAtNearestBot = false;
        /// Only taken in the character line-up pass.
        bool onlyInLineup = false;
    };

    bool initialize(const AppOptions& options);
    void shutdown();
    void processInput(double frameDelta);
    void simulate(double stepSeconds);
    void applyCameraInterpolation(double alpha);
    void drawFrame();
    void buildOverlay();
    void updateMenuInput();
    void drawMenu();
    void drawBuyMenu();
    /// Draws the key panels and returns the height they need, so the row under
    /// them never lands on top of one.
    float drawBindings(const UiTheme& theme, float x, float y, float width);
    bool buyItem(std::size_t index);
    /// Screen-space rectangles of the last frame's rows and cards, so the mouse
    /// hit tests the same layout that was drawn.
    struct UiHit {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        int index = 0;
    };
    std::vector<UiHit> m_menuHits;
    std::vector<UiHit> m_buyHits;
    int m_buyIndex = 0;
    void setScreen(Screen screen);
    void startMatch();
    int menuItemCount() const;
    std::string menuLabel(int index) const;
    std::string menuValue(int index) const;
    void activateMenuItem(int index);
    void adjustMenuItem(int index, int direction);
    bool menuIsOpen() const { return m_screen != Screen::Playing; }
    bool executeConsoleCommand(const std::string& command, const std::string& arguments,
                              std::string* output);
    void applyScriptedInput(double simulatedTime);
    void loadSettings();
    /// Reads only the graphics choices, before the window and renderer exist.
    bool readGraphicsSettings(int* msaa, std::string* preset) const;
    /// The individual graphics controls, applied on top of the preset. A preset
    /// sets all of them at once; the controls then move one at a time, so what the
    /// menu says is what the renderer is doing.
    struct GraphicsControls {
        bool shadows = false;
        int shadowMapSize = 512;
        int pointLights = 2;
        bool fog = true;
        bool anisotropy = false;
        float renderDistance = 400.0f;
        float renderScale = 1.0f;
        int particleQuality = 1;   // 0 low, 1 medium, 2 high
        int effectsQuality = 1;    // 0 low, 1 medium, 2 high
    };
    GraphicsControls m_graphics;
    /// Draws the frame spends on the view model, counted where they are issued.
    int m_viewModelDraws = 0;
    int m_smokeDrawsThisFrame = 0;
    /// Where the frame's CPU time goes, in milliseconds, accumulated per frame and
    /// reset at the start of each one: the simulation tick, character pose and
    /// skinning, AI and combat, render submission, and the rest.
    double m_profSimMs = 0.0;
    double m_profPoseMs = 0.0;
    double m_profAiMs = 0.0;
    double m_profRenderMs = 0.0;
    /// The preset the controls were last taken from, so the menu can name it.
    std::string m_presetName = "LOW";
    void applyGraphicsControls();
    void adoptPreset(const QualityPreset& preset);
    static std::string describeShadowQuality(const GraphicsControls& controls);
    void saveSettings() const;
    void spawnBots(int count);
    /// A clear patch of floor big enough to stand both line-up rows and the camera
    /// that photographs them, so the diagnostic frame actually contains the line-up.
    glm::vec3 findLineupSpot();
    void updateBots(float stepSeconds);
    void syncBotEntities(float stepSeconds = 0.0f);
    void damagePlayer(float amount, const glm::vec3& fromPosition);
    void resolveBotShots(float stepSeconds);
    void beginRoundSpawns();
    /// Places the weapons a deathmatch starts with.
    void seedDeathmatchPickups();
    void dropBombAt(const glm::vec3& at);
    bool canUseBomb() const;
    int playerRole() const { return m_round.playerRole(); }
    /// Headless check of the bomb flow and the halftime switch.
    int runBombFlow(double maxSeconds);
    /// Headless check of the grenades: smoke breaks a bot's line of sight, a
    /// flash blinds it, and both wear off.
    int runGrenadeFlow(double maxSeconds);
    /// Headless audio check: the per-ear gains for a sound at known points, and
    /// two offline mixes written as WAV files.
    int runAudioProbe();

    /// Proves the embedded pack against the generator's fingerprints and, when
    /// an Assets folder is present, against the loose files themselves.
    int runAssetCheck();
    void throwGrenade(GrenadeKind kind);
    /// Drops a weapon on the ground where a player can pick it up.
    void dropWeapon(const std::string& id, const glm::vec3& position, int magazine);
    /// The weapon within reach of the player and in front of him, or nullptr.
    struct GroundWeapon {
        std::string id;
        glm::vec3 position{0.0f};
        int magazine = 0;
        EntityId entity = kInvalidEntity;
        /// This weapon's own material, so the highlight can be lit on the one he
        /// can reach without touching any other gun in the level.
        uint32_t material = 0;
        glm::vec3 baseEmissive{0.0f};
    };
    /// Drives the slow pulse on the weapon he can pick up. Off for everything
    /// else, so the level is not covered in glowing guns.
    void updateGroundWeaponHighlight(float stepSeconds);
    const GroundWeapon* weaponInReach() const;
    bool pickUpWeapon();
    void clearGroundWeapons();
    int runPickupFlow(double maxSeconds);
    /// One bot against a player who stands in the open and does not shoot back,
    /// at each difficulty, so a level is a row of numbers and not an opinion.
    int runDuelCheck(double seconds);

    /// One player trigger pull: builds the body list from the bots, resolves the
    /// shot through the shared combat system and applies the hits. The live
    /// trigger and --combat-check both come through here.
    ShotOutcome firePlayerShot(const ShotRequest& shot);

    /// Headless check: one bot in an open lane, shot through firePlayerShot.
    int runCombatCheck();

    /// Headless check: the attacking side picks a site, the carrier walks to it
    /// and plants there, for both sites.
    int runBombSiteCheck(double maxSeconds);
    /// Headless: two real clients over loopback against the real server loop.
    int runNetCheck();
    /// Headless: breaking contact when badly hurt, and a callout turning a bot
    /// that cannot see the enemy.
    int runTacticsCheck();

    /// Every bot spends its own money on a weapon from the database, and the
    /// mesh in its hands is set to that weapon.
    void assignBotWeapons();

    /// Re-scores both bomb sites for the carrier and moves the attacking side's
    /// objectives with it. Re-evaluated on a timer, and the carrier only turns
    /// for the other site when it is clearly better.
    void updateBombPlan(float stepSeconds);
    /// Where the attacking side is going this round: 0 is site A, 1 is site B.
    glm::vec3 bombTargetPosition() const;
    uint32_t botWeaponMesh(const std::string& weaponId);
    float botWeaponReach(const std::string& weaponId);
    void updateGrenades(float stepSeconds);
    void drawSmoke();
    void updateRound(float stepSeconds);
    bool playerAtBombSite() const;
    bool playerAtBomb() const;
    void placeBombVisual(bool visible);
    /// Points around the planted bomb an attacker can hold and still see it.
    const std::vector<glm::vec3>& postPlantHolds();
    /// Wide waypoint for the second element of a two-bearing entry.
    glm::vec3 flankWaypoint(const glm::vec3& site);
    bool captureScreenshot(const std::string& name);
    /// Points this client's camera at the nearest other player's body.
    void watchNearestPlayer();
    /// Client-side prediction: moves this client's own body by its own input, so
    /// the view does not wait for a round trip.
    void predictLocalFrame(float deltaSeconds);
    int runKeyChecks();
    void updateNetworking(double frameDelta);
    void sendSnapshot();
    void applySnapshot(const SnapshotMessage& snapshot);

    Window m_window;
    Renderer m_renderer;
    DebugOverlay m_overlay;
    FrameStats m_stats;
    Console m_console;
    Scene m_scene;
    CollisionWorld m_world;
    PlayerController m_player;
    WeaponDatabase m_weaponDatabase;
    Arsenal m_arsenal;
    CombatSystem m_combat;
    NavMesh m_nav;
    std::vector<glm::vec3> m_botSpawnFeet;
    std::vector<Bot> m_bots;
    std::vector<CharacterRig> m_botRigs;
    /// Real skinned soldier shared by every bot; the box rig stays as fallback.
    ImportedCharacter m_importedCharacter;
    std::vector<CharacterInstance> m_botCharacters;
    bool m_useImportedCharacter = false;
    /// Set by --character-lineup: bots stand still and hold one pose each.
    bool m_characterLineup = false;
    glm::vec3 m_lineupSpot{0.0f, 0.0f, 26.0f};
    float m_lineupHalfWidth = 5.4f;
    float m_lineupTime = 0.0f;
    std::vector<CharacterMotion> m_lineupMotions;
    CharacterMeshes m_characterMeshes;
    uint32_t m_uniforms[3]{};
    std::vector<float> m_botWalkPhase;
    std::vector<float> m_botFall;
    std::vector<glm::vec3> m_botLastFeet;
    float m_playerHealth = 100.0f;
    bool m_playerAlive = true;
    float m_playerRespawnTimer = 0.0f;
    float m_botHitTimer = 0.0f;
    int m_botKills = 0;
    double m_botUpdateMs = 0.0;
    double m_botUpdateMsPerBot = 0.0;
    double m_botUpdateMsMax = 0.0;
    std::vector<BotShot> m_botShots;
    std::vector<ActorView> m_actors;
    RoundManager m_round;
    BuyMenu m_buyMenu;
    Audio m_audio;
    float m_volume = 0.8f;
    float m_footstepTimer = 0.0f;
    float m_bombBeepTimer = 0.0f;
    bool m_wasGrounded = true;
    SoundId m_lastWeaponSound = SoundId::RifleShot;
    bool m_buyMenuOpen = false;
    Economy m_economy;
    int m_playerMoney = 800;
    // -1 is the player, nonnegative is a bot index, -2 is no carrier.
    int m_bombCarrier = -2;
    /// The connected player carrying the bomb, 0 when nobody connected is.
    int m_bombPlayerCarrier = 0;
    /// The wide waypoint the second element of a two-bearing entry takes, and its
    /// cache. How far wide of the direct line it swings, in metres.
    glm::vec3 m_flankWaypoint{0.0f};
    int m_flankWaypointSite = -1;
    bool m_flankWaypointSet = false;
    static constexpr float kFlankWidth = 11.0f;
    /// Points around a planted bomb that can see it, best cover first.
    std::vector<glm::vec3> m_postPlantHolds;
    bool m_postPlantHoldsReady = false;
    /// Post-plant: when the bomb went down, how long the first defender took to
    /// reach it, and whether that moment has been logged.
    float m_postPlantClock = -1.0f;
    float m_firstDefenderAtBomb = -1.0f;
    bool m_postPlantLogged = false;
    /// How far off the site a defender holds the approach, in metres.
    static constexpr float kDefenderHoldDistance = 9.0f;
    /// How far along its line a thrown grenade actually lands, as a fraction of
    /// the distance it was aimed at. Used to judge who a burst will catch and
    /// where a cloud will sit.
    static constexpr float kLobLandingFraction = 0.6f;
    /// No smoke lands this close to the site the round is being fought over: it
    /// would fog the side's own entry as much as the enemy's.
    static constexpr float kSmokeSiteKeepOut = 12.0f;
    /// When each attacker first reached the site this round, and whether the
    /// togetherness of the first arrival has been recorded.
    std::vector<float> m_attackArrivals;
    bool m_firstArrivalLogged = false;
    /// What each team knows about the enemy, as opposed to what each bot can see.
    SquadIntel m_squadIntel[2];
    /// How many frames the two-process interpolation capture has written.
    int m_netWatchFrames = 0;
    /// One input the client has sent and the server has not acknowledged yet.
    struct PendingInput {
        std::uint32_t sequence = 0;
        PlayerInputState input;
        float dt = 0.0f;
    };
    /// Client-side prediction: this frame's input, and the inputs still waiting to
    /// be acknowledged so they can be replayed on top of the server's position.
    PlayerInputState m_clientFrameInput;
    std::uint32_t m_clientFrameSequence = 0;
    std::vector<PendingInput> m_pendingInputs;
    float m_predictedTravel = 0.0f;
    float m_maxReplayError = 0.0f;
    int m_clientSnaps = 0;
    bool m_clientPlaced = false;
    float m_firstPlacementGap = 0.0f;
    /// The fixed camera the interpolation capture watches from.
    bool m_netWatchPlaced = false;
    glm::vec3 m_netWatchEye{0.0f};
    float m_netWatchYaw = 0.0f;
    float m_netWatchPitch = 0.0f;
    /// How far the watched body travelled across the fixed camera, and how far the
    /// drawn position trailed the newest snapshot, over the captured frames.
    float m_netWatchMinX = 1.0e9f;
    float m_netWatchMaxX = -1.0e9f;
    float m_netWatchMaxLag = 0.0f;
    int m_dropper = -2;
    float m_pickupCooldown = 0;
    BombSites m_bombSites;
    MapSpawns m_mapSpawns;
    std::string m_mapId;
    GameMode m_mode = GameMode::Defusal;
    int m_matchMinutes = 5;
    float m_respawnTimer = 0.0f;
    glm::vec3 m_bombPosition{0.0f};
    EntityId m_bombEntity = kInvalidEntity;
    EntityId m_bombLampEntity = kInvalidEntity;
    uint32_t m_bombLampMaterial = 0;
    float m_bombLampPhase = 0.0f;
    EntityId m_siteEntity = kInvalidEntity;
    float m_roundShotsAtStart = 0.0f;
    bool m_roundSettled = false;
    bool m_bombPlantedThisRound = false;
    int m_allyCount = 2;
    float m_playerArmour = 0.0f;
    LineRenderer m_lines;
    SmokeRenderer m_smoke;
    GrenadeSystem m_grenades;
    /// Grenades carried into the round, bought in the buy phase.
    int m_smokeGrenades = 0;
    int m_flashGrenades = 0;
    /// How much of a flash is still in the player's eyes, in seconds.
    float m_flashBlind = 0.0f;
    float m_flashPeak = 0.0f;
    bool m_smokeThrowEdge = false;
    bool m_flashThrowEdge = false;
    struct FlashVisual {
        glm::vec3 position{0.0f};
        float age = 0.0f;
    };
    std::vector<FlashVisual> m_flashVisuals;
    /// Per-bot footstep timing and reload watch, so a bot walking or reloading
    /// is heard where it stands.
    std::vector<float> m_botStepTimers;
    std::vector<bool> m_botReloading;
    /// Which weapon each bot carries, so a dead bot leaves that weapon behind.
    /// Each bot's own wallet. A bot buys from the same weapon table the player
    /// does, with the money it has earned, so what it carries is a decision and
    /// not a decoration.
    std::vector<int> m_botMoney;
    /// Third person weapon meshes, built once per weapon id.
    std::map<std::string, uint32_t> m_botWeaponMeshes;
    /// How far a bot reaches for each weapon, so a pistol is not held out at a
    /// rifle's fore-end.
    std::map<std::string, float> m_botWeaponReach;
    /// One connected client, as the server runs it: its own body, its own
    /// controller, its own last input. Nothing here can touch the host's player.
    struct RemotePlayer {
        std::uint32_t id = 0;
        PlayerController controller;
        PlayerInputState input;
        float yaw = 0.0f;
        float pitch = 0.0f;
        /// The server's weapon state for this player: the same Arsenal the host
        /// uses, so ammunition, fire rate and reloads are the server's call.
        Arsenal arsenal;
        bool triggerHeld = false;
        /// True while this player holds the use key: pick up, plant, defuse.
        bool useHeld = false;
        /// Grenades this player still carries. The server counts them, the same
        /// way it counts the rounds in their magazine.
        int smokeGrenades = 1;
        int flashGrenades = 1;
        bool triggerWasHeld = false;
        float horizontalSpeed = 0.0f;
        glm::vec3 spawnFeet{0.0f};
        int team = 1;
        float health = 100.0f;
        bool alive = true;
        CharacterRig rig;
        float walkPhase = 0.0f;
        /// Where this body was drawn last frame, for the walk cycle.
        glm::vec3 lastDrawnFeet{0.0f};
        /// True once a snapshot has described this body.
        bool inSnapshot = false;
    };
    std::vector<RemotePlayer> m_remotePlayers;
    NetSession m_netSession;
    /// The client's copy of the world, for the bodies it does not own.
    SnapshotBuffer m_snapshots;
    std::uint32_t m_localPlayerId = 0;
    /// How far the client's own body is allowed to drift from the server's word
    /// before it is snapped into place instead of nudged.
    static constexpr float kReconcileSnapDistance = 1.5f;

    void updateRemotePlayers(double stepSeconds);
    /// Resolves this tick's trigger pulls for every remote player against the
    /// bodies around them, so damage is the server's to deal.
    void updateRemoteCombat(double stepSeconds);
    void dropRemotePlayer(std::uint32_t id);
    void reconcileLocalPlayer(const SnapshotMessage& snapshot);
    void syncRemotePlayerEntities();
    std::vector<GroundWeapon> m_groundWeapons;
    /// The plan the attacking side is playing to this round.
    BombPlan m_bombPlan;
    /// Check hook: forces the plan onto one site so a headless run can prove the
    /// carrier walks to B as well as A. -1 means the plan decides.
    int m_forcedBombSite = -1;
    float m_bombPlanTimer = 0.0f;
    bool m_bombPlanValid = false;
    Difficulty m_difficulty = Difficulty::Regular;
    /// Counters for the difficulty table: every shot the bots fired, every one
    /// that landed on the player, and the damage it did.
    int m_botShotsFired = 0;
    int m_botShotsOnPlayer = 0;
    float m_botDamageToPlayer = 0.0f;
    float m_pickupPulse = 0.0f;
    /// Clouds alive last step, so the pop sound fires once per canister.
    std::size_t m_cloudsSeen = 0;
    ArenaHandles m_arenaHandles;

    /// One held-weapon mesh per weapon in the database, built once at start up
    /// so the thing in the player's hands costs two draw calls, not eight.
    struct HeldWeapon {
        std::string id;
        uint32_t bodyMesh = 0;
        uint32_t handsMesh = 0;
        /// Material for an imported body mesh; zero uses the procedural one.
        uint32_t material = 0;
        WeaponGeometry geometry;
        bool gripOrigin = false;
        glm::vec3 muzzle{0.0f};
        glm::vec3 heldBase{0.0f};
        glm::vec2 heldAngles{0.0f};
        /// The same weapon with its magazine as a separate piece, plus the hands
        /// split apart, so a reload can move the magazine and the support hand
        /// independently. Drawn only while a reload is running.
        uint32_t bodyNoMagMesh = 0;
        uint32_t leftHandMesh = 0;
        uint32_t rightHandMesh = 0;
        uint32_t magazineMesh = 0;
        glm::vec3 magazineAnchor{0.0f};
        glm::vec3 supportHandAnchor{0.0f};
        ReloadStyle reloadStyle = ReloadStyle::Magazine;
    };
    std::vector<HeldWeapon> m_heldWeapons;

    // Scripted walk along a route, used to measure the map rather than guess it.
    std::vector<glm::vec3> m_walkWaypoints;
    std::size_t m_walkIndex = 0;
    float m_walkSeconds = 0.0f;
    bool m_walkFinished = false;
    float m_tourHoldRemaining = 0.0f;
    float m_tourLookYaw = 0.0f;
    const char* m_tourArea = "Attacker Spawn";
    bool updateWalkRoute(float stepSeconds);
    std::string m_walkRouteName;
    uint32_t m_gloveMaterial = 0;
    const HeldWeapon* heldWeaponFor(const std::string& id) const;
    void buildHeldWeapons();
    SpawnPoint m_spawnPoint;
    unsigned int m_randomState = 0x51ED2701u;
    float m_muzzleFlash = 0.0f;
    float m_weaponKick = 0.0f;
    bool m_triggerEdge = false;
    PlayerInputState m_playerInput;
    Camera m_camera;
    AppOptions m_options;

    glm::vec3 m_previousEyePosition{0.0f};
    float m_previousYawDegrees = -90.0f;
    float m_previousPitchDegrees = 0.0f;

    float m_pendingLookX = 0.0f;
    float m_pendingLookY = 0.0f;
    // Degrees of view rotation per pixel of mouse movement. 0.30 puts a 180
    // degree turn at roughly 600 pixels, which is a normal desktop feel; the
    // range allows both much slower and much faster settings.
    float m_sensitivity = 0.30f;
    float m_fieldOfView = 75.0f;
    std::string m_settingsPath;

    Screen m_screen = Screen::MainMenu;
    int m_menuIndex = 0;
    Screen m_screenBeforeSettings = Screen::MainMenu;
    UdpSocket m_net;
    bool m_isServer = false;
    bool m_isClient = false;
    std::string m_clientHost;
    std::string m_connectHost;
    unsigned short m_connectPort = 27015;
    unsigned short m_clientPort = 0;
    bool m_clientKnown = false;
    float m_snapshotTimer = 0.0f;
    int m_snapshotsSent = 0;
    int m_snapshotsReceived = 0;
    int m_inputsReceived = 0;
    uint32_t m_inputSequence = 0;
    bool m_showDebugOverlay = false;
    bool m_running = true;
    bool m_cursorCaptured = false;
    bool m_captureActive = false;
    double m_captureTime = 0.0;
    double m_lastFrameSeconds = 0.0;
    double m_maxPenetration = 0.0;
    int m_framesRendered = 0;
    int m_captureIndex = 0;

    FixedStepClock m_fixedClock{1.0 / 120.0};
};

} // namespace sf
