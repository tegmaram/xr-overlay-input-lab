// Shared mod state for THE WARRR 1.26 ImGui/XR layer.
#pragma once
#include <cstdint>

enum WarrrFeatureMode {
    WARRR_FM_OFF = 0,
    WARRR_FM_TOGGLE = 1,
    WARRR_FM_HOLD = 2,
};

struct WarrrModState {
    // UI
    int tab = 0;                 // 0 visuals, 1 aimbot, 2 spawner, 3 misc
    bool panel_visible = true;
    bool panel_minimized = false;
    bool hold_down = false;
    bool no_stick = false;

    // Visuals (minimal: enemy players always RED, teammates CYAN; team check
    // hides teammates). FOV ring and remote HP bars were removed: remote HP
    // is not replicated and the ring cluttered the stereo view.
    bool enable_esp = true;
    bool esp_boxes = true;
    bool esp_names = true;
    bool esp_health = false;
    bool esp_distance = true;
    bool esp_team = true;
    bool esp_info = true;
    bool esp_snaplines = false;
    bool esp_head_dot = true;
    bool esp_fov_circle = true;   // minimal green FOV ring around the muzzle hit crosshair
    bool esp_local_hud = true;
    bool esp_team_filter = true;
    bool esp_crosshair = true;    // minimal green crosshair at the muzzle ray hit point
    float esp_distance_max = 150.0f;
    float esp_box_scale = 1.0f;
    float col_player[4] = {1.00f, 0.16f, 0.14f, 1.0f};
    float col_friendly[4] = {0.25f, 0.86f, 1.00f, 1.0f};
    float col_enemy[4] = {1.00f, 0.16f, 0.14f, 1.0f};
    float col_team1[4] = {1.00f, 0.16f, 0.14f, 1.0f};
    float col_team2[4] = {1.00f, 0.16f, 0.14f, 1.0f};

    // Aimbot (silent aim rotates the held gun's muzzle transform, so the
    // visible gun/camera stay still while Gun::Shoot reads the aimed forward)
    bool aimbot = false;
    bool silent_wallbang = false; // silent aim: ignore world colliders, shoot through walls
    bool aim_head = true;
    bool aim_team_check = true;
    bool aim_trigger_only = false;
    bool aim_visible_only = false;
    bool auto_shoot = false;     // call Gun.Shoot while a target is locked
    int aim_mode = 0;            // 0 = closest crosshair, 1 = nearest distance
    float aim_fov = 14.0f;
    float aim_range = 90.0f;
    float aim_smooth = 1.0f;     // 1 = instant

    // Spawner
    int spawn_item = 0;
    int spawn_slot = 1;          // GunHands.Give slot (try 0/1)
    bool spawn_preview_enabled = true;
    bool spawn_ray = true;
    bool spawn_spiral = true;
    bool spawn_preview_team = false;
    float spawn_range = 25.0f;
    float spawn_spin_speed = 1.0f;
    float spawn_preview_scale = 1.0f;
    float col_spawn[4] = {0.55f, 0.95f, 1.00f, 1.0f};
    int req_spawn = 0;           // 1 = spawn at pointer, 2 = give to hand, 3 = give belly, 4 = mimic, 5 = rocket
    int req_spawn_item = -1;

    // Private room control (RoomManager.JoinCode / JoinRandom / ForceLeave)
    int req_join_code = 0;
    char join_code[12] = {};
    int req_join_random = 0;
    int req_leave_room = 0;

    // Misc / weapon mods
    bool no_recoil = false;
    bool no_spread = false;
    bool rapid_fire = false;
    float rapid_delay = 0.035f;   // seconds between shots when rapid fire is on
    bool infinite_ammo = false;
    float damage_mult = 1.0f;
    float gun_push_mult = 1.0f;   // Gun.push knockback multiplier
    float gun_range_mult = 1.0f;  // Gun.range multiplier
    int extra_pellets = 0;        // extra Gun.pellets per shot (0..20)
    bool feature_fly = false;
    bool feature_god = false;
    float fly_speed = 12.0f;
    float reach = 6.0f;
    int req_god = 0;
    int req_fly = 0;
    int req_refill = 0;
    int req_mimic = 0;
    int req_rocket = 0;
    int req_spawn_hand = 0;

    // Movement mods (GorillaLocomotion.Player movement fields)
    float speed_mult = 1.0f;      // velocityLimit multiplier
    float jump_mult = 1.0f;       // maxJumpSpeed + jumpMultiplier multiplier
    float long_arms = 1.0f;       // maxArmLength multiplier

    // Survival / score (WarNet / Teams)
    bool auto_heal = false;       // keep HP topped up in addition to patched damage immunity
    float game_volume = 100.0f;   // AudioListener.volume percent (0..100); voices bypass it
    float voice_volume = 2.0f;    // RemotePlayer.VoiceMaster (0..2); keeps voices loud when game volume is low
    float loudness_game = 100.0f; // 2.9 Loudness game volume percent
    float loudness_mix = 100.0f;  // 2.9 Loudness extra mix percent
    bool new_account_rejoin = true; // new random name + fresh EOS device identity after every leave/rejoin
    int req_heal_full = 0;
    int req_mend = 0;
    int req_add_kills = 0;        // one-shot: add N local kills
    int req_reset_deaths = 0;
    int req_team = -1;            // one-shot: Teams.Choose(team)

    // OP / game-breaking actions (all methods confirmed in Assembly-CSharp)
    int op_target = 0;
    int req_damage_all = 0;
    float op_damage = 2000.0f;
    bool op_headshot = true;
    bool op_heavy = true;
    int req_smite_all = 0;
    int req_jumpscare_all = 0;
    int req_gift_kills = 0;
    int op_gift_amount = 100;
    int req_goto_target = 0;
    int req_bring_target = 0;
    int req_end_match = -1;       // 0 or 1 winner
    int req_gm_begin = -1;        // begin mode
    int req_gm_finish = -1;       // finish winner
    int req_gm_mode = -1;         // GameModes.set_Mode
    int req_gm_winner = -1;       // GameModes.set_Winner
    int req_traitor_deal = 0;
    int req_drop_glock = 0;
    int req_show_glock = 0;
    bool auto_aura = false;       // periodic WarNet.Damage around local player
    float aura_range = 8.0f;
    float aura_damage = 500.0f;
    float aura_interval = 0.5f;
    int req_blast_all = 0;
    float blast_radius = 8.0f;
    int req_bring_all = 0;
    // 2.9 additions: badge/rank, room tuning, crew tuning
    int badge_spoof = -1;          // -1 real, 0..9 local Badge spoof
    int room_small = 0;            // RoomManager.smallRoom
    int room_tiny = 0;             // RoomManager.tinyRoom
    float room_gather_every = 0.0f;
    float room_gather_after = 0.0f;
    float room_gather_notice = 0.0f;
    int pn_max_crew = 0;           // PlayerNetwork.maxCrew
    float pn_stranger_time = 0.0f; // PlayerNetwork.strangerTime

    // Chaos loops: all of these call Assembly-CSharp network packet methods.
    bool chaos_jumpscare = false; // Jumpscare.Send all (game cooldown ~20s)
    float chaos_jumpscare_interval = 21.0f;
    bool chaos_smite = false;     // Smite.Call all
    float chaos_smite_interval = 2.0f;
    bool chaos_fry = false;       // WarNet.Fry all
    float chaos_fry_interval = 2.0f;
    bool chaos_gift = false;      // KillGift.Send all
    float chaos_gift_interval = 5.0f;
    bool chaos_blast = false;     // WarNet.Blast all
    float chaos_blast_interval = 3.0f;
    bool chaos_damage = false;    // WarNet.Damage all every interval
    float chaos_damage_interval = 1.0f;
    int req_fry_all = 0;
    int req_rocket_storm = 0;
    int rocket_storm_count = 8;

    // Runtime resolved state
    bool resolve_modes() { return enable_esp; }
};

extern WarrrModState g_mod_state;
