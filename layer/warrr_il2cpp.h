// IL2CPP bridge for THE WARRR 1.26 (data-only reflection + runtime_invoke).
#pragma once
#include <cstdint>

struct WarrrVec3 { float x, y, z; };
struct WarrrQuat { float x, y, z, w; };

struct WarrrEspTarget {
    WarrrVec3 center;
    WarrrVec3 extents;
    float health;
    float distance;
    int team;
    int kills;
    int deaths;
    uint8_t has_health;   // remote health is not replicated by the game
    uint8_t local;
    char name[40];
    char id[64];
    char info[64];
};

struct WarrrBridgeFrame {
    bool bridge_up = false;
    bool has_camera = false;
    WarrrVec3 cam_pos{0, 0, 0};
    WarrrQuat cam_rot{0, 0, 0, 1};
    WarrrVec3 local_hand_l{0, 0, 0};
    WarrrVec3 local_hand_r{0, 0, 0};

    int target_count = 0;
    WarrrEspTarget targets[64];

    bool local_found = false;
    bool local_dead = false;
    float local_health = 0.0f;
    float local_max_health = 100.0f;
    int local_team = 0;
    int local_kills = 0;
    int local_deaths = 0;

    // Aimbot feedback
    bool aim_active = false;
    int aim_target = -1;
    float aim_angle = 0.0f;
    char aim_name[40] = {};

    // Where the held gun will actually hit (muzzle ray / silent-aim lock).
    bool gun_ray_valid = false;
    bool gun_ray_hit = false;
    WarrrVec3 gun_ray_from{0, 0, 0};
    WarrrVec3 gun_ray_point{0, 0, 0};
    WarrrVec3 gun_ray_dir{0, 0, 1};

    // Spawner pointer/preview state (Unity world coords)
    bool spawn_has_hit = false;
    bool spawn_preview = false;
    WarrrVec3 spawn_from{0, 0, 0};
    WarrrVec3 spawn_dir{0, 0, -1};
    WarrrVec3 spawn_hit{0, 0, 0};
    WarrrVec3 spawn_normal{0, 1, 0};
    float spawn_distance = 0.0f;
    char spawn_target[40] = {};

    // Armory catalog
    int item_count = 0;
    char item_names[32][48] = {};
    int item_types[32] = {};

    // Misc/status
    int player_count_online = 0;
    bool god_on = false;
    bool flying_on = false;
    char status[128] = "init";
    char last_action[128] = "ready";

    // RoomManager state (for private room join UI)
    bool room_inroom = false;
    bool room_public = false;
    char room_code[16] = {};
    char room_status[96] = {};

    // 2.9 badge/rank state (local spoof preview)
    int local_badge = 0;
    int local_badge_spoof = -1;
};

extern WarrrBridgeFrame g_bridge_frame;

// Installs a Unity main-thread hook (Player.Update) and runs the IL2CPP bridge
// there. Call once per OpenXR frame; returns quickly once installed.
bool warrr_bridge_install_main_thread_hook();

// Kept for compatibility; the layer now ticks from the main-thread hook.
void warrr_bridge_tick();
