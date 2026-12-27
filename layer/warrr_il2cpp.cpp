// THE WARRR 1.26 IL2CPP bridge using libil2cpp exported runtime API.
// All managed interaction is reflection/runtime_invoke; no libil2cpp code patches here.
#include "warrr_il2cpp.h"
#include "warrr_mod_state.h"
#include "warrr_layer.h"

#include <android/log.h>
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdarg>
#include <algorithm>
#include <vector>
#include <time.h>

WarrrBridgeFrame g_bridge_frame;
WarrrModState g_mod_state;

namespace {

using namespace std;

// Native EOS Connect DeleteDeviceId callback (invoked on an EOS thread; only
// touches atomics, never IL2CPP).
struct EosDeleteDeviceIdCallbackInfo {
    int32_t ResultCode;
    int32_t _pad;
    void* ClientData;
};
typedef void (*EosDeleteDeviceIdCb)(const EosDeleteDeviceIdCallbackInfo*);
typedef void (*EosDeleteDeviceIdFn)(void*, const void*, void*, EosDeleteDeviceIdCb);
int g_eos_delete_result = -999;
void eos_delete_device_id_cb(const EosDeleteDeviceIdCallbackInfo* info) {
    int r = info ? info->ResultCode : -1;
    __atomic_store_n(&g_eos_delete_result, r, __ATOMIC_RELEASE);
}

typedef void* (*FnDomainGet)();
typedef void* (*FnThreadAttach)(void*);
typedef void* (*FnClassFromName)(void*, const char*, const char*);
typedef void* (*FnClassGetMethod)(void*, const char*, int);
typedef void* (*FnClassGetField)(void*, const char*);
typedef void* (*FnClassGetMethods)(void*, void**);
typedef void* (*FnClassGetFields)(void*, void**);
typedef const char* (*FnFieldGetName)(void*);
typedef size_t (*FnFieldGetOffset)(void*);
typedef void (*FnFieldGetValue)(void*, void*, void*);
typedef void (*FnFieldSetValue)(void*, void*, void*);
typedef void (*FnFieldStaticGetValue)(void*, void*);
typedef void (*FnFieldStaticSetValue)(void*, void*);
typedef void* (*FnRuntimeInvoke)(void*, void*, void**, void**);
typedef void* (*FnObjectUnbox)(void*);
typedef void* (*FnObjectNew)(void*);
typedef void* (*FnStringNew)(const char*);
typedef void* (*FnObjectGetClass)(void*);
typedef const char* (*FnClassGetName)(void*);
typedef void (*FnRuntimeClassInit)(void*);
typedef void* (*FnDomainGetAssemblies)(void*, size_t*);
typedef void* (*FnAssemblyGetImage)(void*);
typedef const char* (*FnImageGetName)(void*);
typedef uint32_t (*FnMethodGetParamCount)(void*);
typedef const char* (*FnMethodGetParamName)(void*, uint32_t);
typedef const char* (*FnMethodGetName)(void*);

struct Il2CppApi {
    void* base = nullptr;
    FnDomainGet domain_get = nullptr;
    FnThreadAttach thread_attach = nullptr;
    FnClassFromName class_from_name = nullptr;
    FnClassGetMethod class_get_method_from_name = nullptr;
    FnClassGetField class_get_field_from_name = nullptr;
    FnClassGetMethods class_get_methods = nullptr;
    FnClassGetFields class_get_fields = nullptr;
    FnFieldGetName field_get_name = nullptr;
    FnFieldGetOffset field_get_offset = nullptr;
    FnFieldGetValue field_get_value = nullptr;
    FnFieldSetValue field_set_value = nullptr;
    FnFieldStaticGetValue field_static_get_value = nullptr;
    FnFieldStaticSetValue field_static_set_value = nullptr;
    FnRuntimeInvoke runtime_invoke = nullptr;
    FnObjectUnbox object_unbox = nullptr;
    FnObjectNew object_new = nullptr;
    FnStringNew string_new = nullptr;
    FnObjectGetClass object_get_class = nullptr;
    FnClassGetName class_get_name = nullptr;
    FnRuntimeClassInit runtime_class_init = nullptr;
    FnDomainGetAssemblies domain_get_assemblies = nullptr;
    FnAssemblyGetImage assembly_get_image = nullptr;
    FnImageGetName image_get_name = nullptr;
    FnMethodGetParamCount method_get_param_count = nullptr;
    FnMethodGetParamName method_get_param_name = nullptr;
    FnMethodGetName method_get_name = nullptr;
};
Il2CppApi api;

uintptr_t find_libil2cpp_base() {
    struct Cb {
        static int cb(struct dl_phdr_info* info, size_t, void* data) {
            if (info->dlpi_name && strstr(info->dlpi_name, "libil2cpp.so")) {
                *(uintptr_t*)data = (uintptr_t)info->dlpi_addr;
                return 1;
            }
            return 0;
        }
    };
    uintptr_t base = 0;
    dl_iterate_phdr(Cb::cb, &base);
    return base;
}

template <typename T> void set_api(T& fn, uintptr_t base, uintptr_t rva) { fn = (T)(base + rva); }

bool resolve_api() {
    uintptr_t base = find_libil2cpp_base();
    if (!base) return false;
    api.base = (void*)base;
    void* h = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
    if (!h) h = dlopen("libil2cpp.so", RTLD_NOW);
    auto sym = [&](const char* n) -> void* {
        if (h) { void* p = dlsym(h, n); if (p) return p; }
        return nullptr;
    };
#define RESOLVE(field, name, rva) do { api.field = (decltype(api.field))sym(name); if (!api.field && (rva)) set_api(api.field, base, rva); } while (0)
    RESOLVE(domain_get, "il2cpp_domain_get", 0x17a37a4);
    RESOLVE(thread_attach, "il2cpp_thread_attach", 0x17a3c20);
    RESOLVE(class_from_name, "il2cpp_class_from_name", 0x17a32f8);
    RESOLVE(class_get_method_from_name, "il2cpp_class_get_method_from_name", 0x17a3320);
    RESOLVE(class_get_field_from_name, "il2cpp_class_get_field_from_name", 0x17a3318);
    RESOLVE(class_get_methods, "il2cpp_class_get_methods", 0x17a331c);
    RESOLVE(class_get_fields, "il2cpp_class_get_fields", 0x17a3304);
    RESOLVE(field_get_name, "il2cpp_field_get_name", 0x17a3970);
    RESOLVE(field_get_offset, "il2cpp_field_get_offset", 0x17a3990);
    RESOLVE(field_get_value, "il2cpp_field_get_value", 0x17a3998);
    RESOLVE(field_set_value, "il2cpp_field_set_value", 0x17a39a4);
    RESOLVE(field_static_get_value, "il2cpp_field_static_get_value", 0x17a39ac);
    RESOLVE(field_static_set_value, "il2cpp_field_static_set_value", 0x17a39b0);
    RESOLVE(runtime_invoke, "il2cpp_runtime_invoke", 0x17a3be8);
    RESOLVE(object_unbox, "il2cpp_object_unbox", 0x17a3bbc);
    RESOLVE(object_new, "il2cpp_object_new", 0x17a3b9c);
    RESOLVE(string_new, "il2cpp_string_new", 0x17a3c04);
    RESOLVE(object_get_class, "il2cpp_object_get_class", 0x17a3b8c);
    RESOLVE(class_get_name, "il2cpp_class_get_name", 0x17a3324);
    RESOLVE(runtime_class_init, "il2cpp_runtime_class_init", 0x17a3bec);
    RESOLVE(domain_get_assemblies, "il2cpp_domain_get_assemblies", 0x17a37b0);
    RESOLVE(assembly_get_image, "il2cpp_assembly_get_image", 0x17a32bc);
    RESOLVE(image_get_name, "il2cpp_image_get_name", 0x17a3e9c);
    RESOLVE(method_get_param_count, "il2cpp_method_get_param_count", 0x17a3b10);
    RESOLVE(method_get_param_name, "il2cpp_method_get_param_name", 0x17a3b58);
    RESOLVE(method_get_name, "il2cpp_method_get_name", 0x17a3b00);
#undef RESOLVE
    return api.domain_get && api.class_from_name && api.runtime_invoke && api.thread_attach;
}

struct Ctx {
    bool tried = false;
    bool ok = false;
    void* acs = nullptr;
    void* images[256] = {};
    size_t nimg = 0;

    void* cls_player = nullptr;
    void* cls_player_net = nullptr;
    void* cls_remote = nullptr;
    void* cls_warnet = nullptr;
    void* cls_teams = nullptr;
    void* cls_gunhands = nullptr;
    void* cls_hand = nullptr;
    void* cls_gun = nullptr;
    void* cls_armory = nullptr;
    void* cls_mimic = nullptr;
    void* cls_rockets = nullptr;
    void* cls_god = nullptr;
    void* cls_modtools = nullptr;
    void* cls_camera = nullptr;
    void* cls_transform = nullptr;
    void* cls_component = nullptr;
    void* cls_gameobject = nullptr;
    void* cls_physics = nullptr;
    void* cls_object = nullptr;
    void* cls_fairplay = nullptr;
    void* cls_killgift = nullptr;
    void* cls_smite = nullptr;
    void* cls_jumpscare = nullptr;
    void* cls_mapvote = nullptr;
    void* cls_gamemodes = nullptr;
    void* cls_traitors = nullptr;
    void* cls_rooms = nullptr;
    void* cls_audiolistener = nullptr;
    void* cls_audiosource = nullptr;
    void* cls_voicespeaker = nullptr;
    void* cls_eosmanager = nullptr;
    void* cls_playerstats = nullptr;
    void* cls_rules = nullptr;
    void* cls_badges = nullptr;
    void* cls_loudness = nullptr;

    // static/instance fields
    void* f_player_inst = nullptr;
    void* f_pn_inst = nullptr;
    void* f_pn_players = nullptr;
    void* f_wn_inst = nullptr;
    void* f_teams_inst = nullptr;
    void* f_teams_local = nullptr;
    void* f_gh_inst = nullptr;
    void* f_gh_hands = nullptr;
    void* f_armory_inst = nullptr;
    void* f_armory_guns = nullptr;
    void* f_armory_fade = nullptr;   // Armory.<fade/dropped-gun entries> list
    void* f_mimic_inst = nullptr;
    void* f_rockets_inst = nullptr;
    void* f_mapvote_inst = nullptr;
    void* f_gamemodes_inst = nullptr;
    void* f_traitors_inst = nullptr;
    void* f_rooms_inst = nullptr;
    void* f_rooms_status = nullptr;
    void* f_rooms_code = nullptr;
    void* f_rooms_small = nullptr;
    void* f_rooms_tiny = nullptr;
    void* f_rooms_gather_every = nullptr;
    void* f_rooms_gather_after = nullptr;
    void* f_rooms_gather_notice = nullptr;
    void* f_pn_max_crew = nullptr;
    void* f_pn_stranger_time = nullptr;
    void* f_badges_mine = nullptr;
    void* f_badges_myid = nullptr;

    // RemotePlayer fields
    void* f_rp_id = nullptr;
    void* f_rp_name = nullptr;
    void* f_rp_head = nullptr;
    void* f_rp_team = nullptr;
    void* f_rp_kills = nullptr;
    void* f_rp_deaths = nullptr;
    void* f_rp_hasstate = nullptr;
    void* f_rp_voice = nullptr;
    void* f_rp_speaker = nullptr;
    void* f_rp_earpiece = nullptr;
    void* f_vs_source = nullptr;

    // WarNet fields
    void* f_wn_health = nullptr;
    void* f_wn_maxhealth = nullptr;
    void* f_wn_dead = nullptr;
    void* f_wn_kills = nullptr;
    void* f_wn_deaths = nullptr;

    // Hand fields
    void* f_hand_index = nullptr;
    void* f_hand_gun = nullptr;

    // Gun fields
    void* f_gun_muzzle = nullptr;
    void* f_gun_title = nullptr;
    void* f_gun_action = nullptr;
    void* f_gun_capacity = nullptr;
    void* f_gun_damage = nullptr;
    void* f_gun_spread = nullptr;
    void* f_gun_firerate = nullptr;
    void* f_gun_kickback = nullptr;
    void* f_gun_netid = nullptr;     // Gun.<netId> (0x1CC)
    void* f_gun_claim = nullptr;     // Gun.<claimedBy> (0x1D0)
    void* f_gun_holder = nullptr;    // Gun.<droppedBy/heldBy> (0x1D8)
    void* f_gun_hand = nullptr;      // Gun.<handIndex> (0x1F0): >=0 while held
    void* f_gun_kickup = nullptr;
    void* f_gun_nextshot = nullptr;
    void* f_gun_rounds = nullptr;
    void* f_gun_chamber = nullptr;
    void* f_gun_pellets = nullptr;
    void* f_gun_range = nullptr;
    void* f_gun_push = nullptr;

    // ModTools fields
    void* f_modtools_inst = nullptr;
    void* f_modtools_flyspeed = nullptr;
    void* f_modtools_fastspeed = nullptr;
    void* f_modtools_reach = nullptr;

    // Player local hand transforms + movement tuning
    void* f_pl_left = nullptr;
    void* f_pl_right = nullptr;
    void* f_pl_vel_limit = nullptr;
    void* f_pl_max_jump = nullptr;
    void* f_pl_jump_mult = nullptr;
    void* f_pl_max_arm = nullptr;

    // Methods
    void* m_cam_main = nullptr;
    void* m_get_transform = nullptr;
    void* m_tr_get_position = nullptr;
    void* m_tr_set_position = nullptr;
    void* m_tr_get_rotation = nullptr;
    void* m_tr_set_rotation = nullptr;
    void* m_tr_get_local_rotation = nullptr;
    void* m_tr_set_local_rotation = nullptr;
    void* m_tr_get_forward = nullptr;
    void* m_obj_get_name = nullptr;
    void* m_pn_get_players = nullptr;
    void* m_pn_get_localid = nullptr;
    void* m_physics_raycast = nullptr;
    void* m_gun_shoot = nullptr;
    void* m_gun_pull = nullptr;
    void* m_gun_refill = nullptr;
    void* m_gh_give = nullptr;
    void* m_gh_give_belly = nullptr;
    void* m_armory_make_personal = nullptr;
    void* m_armory_get_gun = nullptr;
    void* m_wn_gun_release = nullptr; // WarNet.$REJyab(Gun): packet 14 (free world gun)
    void* m_wn_hit = nullptr;         // WarNet.$afpCtN(Vector3,Vector3,float,float): hitscan
    void* m_mimic_spawn = nullptr;
    void* m_rockets_spawn = nullptr;
    void* m_god_toggle = nullptr;
    void* m_god_get_on = nullptr;
    void* m_god_tell = nullptr;
    void* f_god_on_backing = nullptr;
    void* m_mt_fly = nullptr;
    void* m_mt_stop = nullptr;
    void* m_mt_get_flying = nullptr;
    void* m_mt_body = nullptr;
    void* f_mt_flying_backing = nullptr;
    void* cls_rigidbody = nullptr;
    void* m_rb_set_gravity = nullptr;
    void* m_wn_damage = nullptr;
    void* m_wn_heal = nullptr;
    void* m_wn_mend = nullptr;
    void* m_wn_blast = nullptr;
    void* m_wn_fry = nullptr;
    void* m_wn_me = nullptr;
    void* m_teams_choose = nullptr;
    void* m_gift_send = nullptr;
    void* m_smite_call = nullptr;
    void* m_jumpscare_send = nullptr;
    void* m_goto = nullptr;
    void* m_bring = nullptr;
    void* m_map_endmatch = nullptr;
    void* m_gm_set_mode = nullptr;
    void* m_gm_set_winner = nullptr;
    void* m_gm_begin = nullptr;
    void* m_gm_finish = nullptr;
    void* m_tr_deal = nullptr;
    void* m_tr_drop = nullptr;
    void* m_tr_show = nullptr;
    void* m_rooms_inroom = nullptr;
    void* m_rooms_public = nullptr;
    void* m_rooms_joincode = nullptr;
    void* m_rooms_joinrandom = nullptr;
    void* m_rooms_forceleave = nullptr;
    void* m_audio_set_volume = nullptr;
    void* m_audio_ignore_listener = nullptr;
    void* m_voice_set_master = nullptr;
    float last_game_volume = 1.0f;
    float last_voice_volume = -1.0f;
    double last_game_volume_ms = 0.0;
    double last_voice_ignore_ms = 0.0;

    // Account rotation (new name + fresh EOS device identity each rejoin)
    void* m_rooms_login = nullptr;
    void* m_rooms_loggedin = nullptr;
    void* m_rooms_busy = nullptr;
    void* m_rooms_setname = nullptr;
    void* m_playerstats_setname = nullptr;
    void* m_pn_announce_soon = nullptr;
    void* m_eos_get_instance = nullptr;
    void* cls_eos_singleton = nullptr;
    void* m_eos_get_connect = nullptr;
    void* f_rules_inst = nullptr;
    void* f_rules_unlocked = nullptr;
    void* f_rules_crew = nullptr;
    void* m_badges_get_mine = nullptr;
    void* m_badges_of = nullptr;
    void* m_badges_make_held = nullptr;
    void* m_rules_get_crew = nullptr;
    void* m_loud_get_game = nullptr;
    void* m_loud_set_game = nullptr;
    void* m_loud_get_mix = nullptr;
    void* m_loud_set_mix = nullptr;
    // 2.9 feature state/init trackers
    bool room_tuning_init = false;
    bool crew_tuning_init = false;
    bool loudness_init = false;
    float last_loud_game = -1.0f;
    float last_loud_mix = -1.0f;
    // badge/rank local spoof state
    bool spoof_mine_saved = false;
    void* spoof_mine_orig = nullptr;
    void* spoof_mine_active = nullptr;
    bool spoof_myid_saved = false;
    void* spoof_myid_orig = nullptr;
    bool spoof_myid_created = false;
    void* spoof_crew_obj = nullptr;
    bool spoof_crew_have_orig = false;
    bool spoof_crew_added = false;
    int spoof_crew_index = -1;
    int spoof_crew_orig_kind = 0;
    int spoof_real_badge = 0;
    bool spoof_real_badge_saved = false;
    char spoof_myid_value[96] = {};
    char spoof_local_id[96] = {};
    int spoof_applied_badge = -2;
    double last_badge_spoof_ms = 0.0;
    int rotate_state = 0;          // 0 idle, 1 deleting device id, 2 relogin
    double rotate_ms = 0.0;
    double leave_seen_ms = 0.0;
    double join_wait_since = 0.0;
    double started_ms = 0.0;
    bool want_rotate_after_leave = false;
    bool account_fresh = false;
    bool startup_rotate_done = false;
    int prev_room_inroom = 0;
    char rotate_old_id[96] = {};
    char rotate_name[32] = {};

    // dictionary reflection cache
    void* dict_entries_field = nullptr;
    void* dict_count_field = nullptr;
    void* dict_cls = nullptr;

    // weapon mods original values, cached per Gun instance so switching guns
    // never compounds a previous multiplier.
    struct GunOrig {
        void* gun = nullptr;
        float damage = 0, spread = 0, firerate = 0, kickback = 0, kickup = 0, range = 0, push = 0;
        int pellets = 1;
        int action = 1;
        bool valid = false;
        // Saved muzzle local rotation so silent aim can be cleanly released
        // when no target is inside the (right-hand aim) FOV cone.
        void* muzzle = nullptr;
        bool have_muzzle_local = false;
        WarrrQuat muzzle_local{0, 0, 0, 1};
    };
    GunOrig guns[24] = {};
    void* last_gun = nullptr;
    int last_gun_slot = -1;
    void* silent_muzzle = nullptr;
    bool silent_have_local = false;
    WarrrQuat silent_local{0, 0, 0, 1};

    // movement originals (GorillaLocomotion.Player)
    bool have_pl_orig = false;
    float orig_vel_limit = 0, orig_max_jump = 0, orig_jump_mult = 0, orig_max_arm = 0;

    // timed features (monotonic milliseconds)
    double last_auto_shot_ms = 0;
    double last_heal_ms = 0;
    double last_aura_ms = 0;
    double last_op_log_ms = 0;
    double last_jumpscare_ms = 0;
    double last_smite_ms = 0;
    double last_fry_ms = 0;
    double last_gift_ms = 0;
    double last_blast_ms = 0;
    double last_damage_ms = 0;
    int auto_shoot_frames = 0;
    char gun_name[48] = {};

    // Network-spawned world guns (persist locally + periodically refresh remote clients)
    int spawned_net_ids[16] = {};
    int spawned_net_n = 0;
    double last_spawn_refresh_ms = 0.0;

    // catalog state
    char catalog[32][48] = {};
    int catalog_n = 0;
    bool catalog_tried = false;
    bool catalog_real = false;
    int catalog_fallback_ticks = 0;

    bool last_god = false;
    bool last_fly = false;
    int log_count = 0;
};

Ctx ctx;

void login(const char* fmt, ...) {
    if (ctx.log_count > 1500) return;
    ctx.log_count++;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "WARRR", "%s", buf);
}

void *invoke(void* method, void* obj, void** params, const char* tag) {
    if (!method || !api.runtime_invoke) return nullptr;
    void* exc = nullptr;
    void* res = api.runtime_invoke(method, obj, params, &exc);
    if (exc) {
        static int exc_logs = 0;
        if (exc_logs < 30) { exc_logs++; login("invoke exception: %s", tag ? tag : "?"); }
        return nullptr;
    }
    return res;
}

void* unbox_ptr(void* obj) { return (obj && api.object_unbox) ? api.object_unbox(obj) : nullptr; }
float read_f32_boxed(void* obj) { void* p = unbox_ptr(obj); return p ? *(float*)p : 0.0f; }
int read_i32_boxed(void* obj) { void* p = unbox_ptr(obj); return p ? *(int32_t*)p : 0; }
bool read_bool_boxed(void* obj) { void* p = unbox_ptr(obj); return p ? (*(uint8_t*)p != 0) : false; }

WarrrVec3 read_vec3_boxed(void* obj) {
    WarrrVec3 v{0,0,0};
    void* p = unbox_ptr(obj);
    if (p) memcpy(&v, p, sizeof(v));
    return v;
}
WarrrQuat read_quat_boxed(void* obj) {
    WarrrQuat q{0,0,0,1};
    void* p = unbox_ptr(obj);
    if (p) memcpy(&q, p, sizeof(q));
    return q;
}

void read_string(void* strObj, char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!strObj || (uintptr_t)strObj < 0x1000) return;
    const int32_t len = *(const int32_t*)((char*)strObj + 0x10);
    if (len <= 0 || len > 200) return;
    const uint16_t* chars = (const uint16_t*)((char*)strObj + 0x14);
    size_t n = (size_t)len;
    if (n + 1 > cap) n = cap - 1;
    for (size_t i = 0; i < n; i++) {
        uint16_t c = chars[i];
        out[i] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    out[n] = 0;
}

void* field_obj(void* obj, void* field) {
    if (!obj || !field || !api.field_get_value) return nullptr;
    void* v = nullptr;
    api.field_get_value(obj, field, &v);
    return v;
}
int field_i32(void* obj, void* field) {
    if (!obj || !field || !api.field_get_value) return 0;
    int32_t v = 0;
    api.field_get_value(obj, field, &v);
    return v;
}
float field_f32(void* obj, void* field) {
    if (!obj || !field || !api.field_get_value) return 0.0f;
    float v = 0.0f;
    api.field_get_value(obj, field, &v);
    return v;
}
bool field_bool(void* obj, void* field) {
    if (!obj || !field || !api.field_get_value) return false;
    uint8_t v = 0;
    api.field_get_value(obj, field, &v);
    return v != 0;
}
void set_field_f32(void* obj, void* field, float v) {
    if (obj && field && api.field_set_value) api.field_set_value(obj, field, &v);
}
void set_field_i32(void* obj, void* field, int32_t v) {
    if (obj && field && api.field_set_value) api.field_set_value(obj, field, &v);
}
void* static_obj(void* field) {
    if (!field || !api.field_static_get_value) return nullptr;
    void* v = nullptr;
    api.field_static_get_value(field, &v);
    return v;
}
int static_i32(void* field) {
    if (!field || !api.field_static_get_value) return 0;
    int32_t v = 0;
    api.field_static_get_value(field, &v);
    return v;
}
void set_static_u8(void* field, uint8_t v) {
    if (field && api.field_static_set_value) api.field_static_set_value(field, &v);
}
void* find_method(void* cls, const char* name, int argc, int checkIdx = -1, const char* checkParam = nullptr);

void set_static_i32(void* field, int32_t v) {
    if (field && api.field_static_set_value) api.field_static_set_value(field, &v);
}
void set_static_obj(void* field, void* v) {
    if (field && api.field_static_set_value) { void* p = v; api.field_static_set_value(field, &p); }
}
void* find_obj_field(void* obj, const char* name) {
    if (!obj || !name || !api.object_get_class || !api.class_get_field_from_name) return nullptr;
    return api.class_get_field_from_name(api.object_get_class(obj), name);
}
bool list_i32_get(void* list, int idx, int* out) {
    if (!list || idx < 0) return false;
    const int32_t n = *(int32_t*)((char*)list + 0x18);
    if (idx >= n) return false;
    void* arr = *(void**)((char*)list + 0x10);
    if (!arr) return false;
    if (out) *out = *(int32_t*)((char*)arr + 0x20 + (size_t)idx * 4);
    return true;
}
bool list_i32_set(void* list, int idx, int32_t v) {
    if (!list || idx < 0) return false;
    const int32_t n = *(int32_t*)((char*)list + 0x18);
    if (idx >= n) return false;
    void* arr = *(void**)((char*)list + 0x10);
    if (!arr) return false;
    *(int32_t*)((char*)arr + 0x20 + (size_t)idx * 4) = v;
    return true;
}
int list_str_index_of(void* list, const char* s) {
    if (!list || !s || !api.string_new || !api.object_get_class) return -1;
    void* str = api.string_new(s);
    void* m = find_method(api.object_get_class(list), "IndexOf", 1);
    if (!str || !m) return -1;
    void* args[1] = { str };
    void* r = invoke(m, list, args, "List<string>.IndexOf");
    return r ? read_i32_boxed(r) : -1;
}
void list_str_add(void* list, const char* s) {
    if (!list || !s || !api.string_new || !api.object_get_class) return;
    void* str = api.string_new(s);
    void* m = find_method(api.object_get_class(list), "Add", 1);
    if (!str || !m) return;
    void* args[1] = { str };
    invoke(m, list, args, "List<string>.Add");
}
void list_i32_add(void* list, int v) {
    if (!list || !api.object_get_class) return;
    void* m = find_method(api.object_get_class(list), "Add", 1);
    if (!m) return;
    int32_t val = v;
    void* args[1] = { &val };
    invoke(m, list, args, "List<int>.Add");
}
void list_remove_at(void* list, int idx) {
    if (!list || idx < 0 || !api.object_get_class) return;
    void* m = find_method(api.object_get_class(list), "RemoveAt", 1);
    if (!m) return;
    int32_t val = idx;
    void* args[1] = { &val };
    invoke(m, list, args, "List.RemoveAt");
}
void set_last_action(const char* fmt, ...) {
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    snprintf(g_bridge_frame.last_action, sizeof(g_bridge_frame.last_action), "%s", buf);
    login("action: %s", buf);
}
double now_ms() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}
void get_local_id(char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    void* wn = static_obj(ctx.f_wn_inst);
    if (wn && ctx.m_wn_me) {
        void* r = invoke(ctx.m_wn_me, wn, nullptr, "WarNet.get_Me");
        if (r) read_string(r, out, cap);
    }
    if (!out[0]) {
        void* pn = static_obj(ctx.f_pn_inst);
        if (pn && ctx.m_pn_get_localid) {
            void* r = invoke(ctx.m_pn_get_localid, pn, nullptr, "PlayerNetwork.get_LocalId");
            if (r) read_string(r, out, cap);
        }
    }
}
const char* result_text(void* res, char* tmp, size_t cap) {
    if (!tmp || cap == 0) return "";
    tmp[0] = 0;
    if (res) read_string(res, tmp, cap);
    return tmp;
}

const char* class_name_of(void* obj) {
    if (!obj || !api.object_get_class || !api.class_get_name) return "";
    return api.class_get_name(api.object_get_class(obj));
}

void* find_method(void* cls, const char* name, int argc, int checkIdx, const char* checkParam) {
    if (!cls) return nullptr;
    if (checkIdx >= 0 && api.class_get_methods && api.method_get_name) {
        void* iter = nullptr;
        void* m = nullptr;
        while ((m = api.class_get_methods(cls, &iter))) {
            const char* mn = api.method_get_name(m);
            if (!mn || strcmp(mn, name) != 0) continue;
            const uint32_t pc = api.method_get_param_count ? api.method_get_param_count(m) : 0xffffffffu;
            if ((int)pc != argc) continue;
            if (checkIdx >= 0 && checkParam) {
                const char* pn = api.method_get_param_name ? api.method_get_param_name(m, (uint32_t)checkIdx) : nullptr;
                if (!pn || strcmp(pn, checkParam) != 0) continue;
            }
            return m;
        }
        return nullptr;
    }
    return api.class_get_method_from_name ? api.class_get_method_from_name(cls, name, argc) : nullptr;
}

bool get_transform_pos_rot(void* tr, WarrrVec3* outPos, WarrrQuat* outRot) {
    if (!tr || !ctx.m_tr_get_position || !ctx.m_tr_get_rotation) return false;
    if (outPos) {
        void* r = invoke(ctx.m_tr_get_position, tr, nullptr, "Transform.get_position");
        if (!r) return false;
        *outPos = read_vec3_boxed(r);
    }
    if (outRot) {
        void* r = invoke(ctx.m_tr_get_rotation, tr, nullptr, "Transform.get_rotation");
        if (!r) return false;
        *outRot = read_quat_boxed(r);
    }
    return true;
}

bool get_pos(void* tr, WarrrVec3* outPos) { return get_transform_pos_rot(tr, outPos, nullptr); }

bool get_forward(void* tr, WarrrVec3* out) {
    if (!tr || !ctx.m_tr_get_forward || !out) return false;
    void* r = invoke(ctx.m_tr_get_forward, tr, nullptr, "Transform.get_forward");
    if (!r) return false;
    *out = read_vec3_boxed(r);
    return true;
}

void set_rotation(void* tr, WarrrQuat q) {
    if (!tr || !ctx.m_tr_set_rotation) return;
    void* args[1] = { &q };
    invoke(ctx.m_tr_set_rotation, tr, args, "Transform.set_rotation");
}
bool get_local_rotation(void* tr, WarrrQuat* out) {
    if (!tr || !out || !ctx.m_tr_get_local_rotation) return false;
    void* r = invoke(ctx.m_tr_get_local_rotation, tr, nullptr, "Transform.get_localRotation");
    if (!r) return false;
    *out = read_quat_boxed(r);
    return true;
}
void set_local_rotation(void* tr, WarrrQuat q) {
    if (!tr || !ctx.m_tr_set_local_rotation) return;
    void* args[1] = { &q };
    invoke(ctx.m_tr_set_local_rotation, tr, args, "Transform.set_localRotation");
}

WarrrVec3 rot_q(WarrrQuat q, WarrrVec3 v) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float tx = 2.0f * (y * v.z - z * v.y);
    const float ty = 2.0f * (z * v.x - x * v.z);
    const float tz = 2.0f * (x * v.y - y * v.x);
    return {v.x + w * tx + (y * tz - z * ty),
            v.y + w * ty + (z * tx - x * tz),
            v.z + w * tz + (x * ty - y * tx)};
}
WarrrQuat quat_conj(WarrrQuat q) { return {-q.x, -q.y, -q.z, q.w}; }
float vlen(WarrrVec3 v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
WarrrVec3 vnorm(WarrrVec3 v) { float l = vlen(v); if (l < 1e-5f) return {0,0,1}; return {v.x/l, v.y/l, v.z/l}; }
float vdot(WarrrVec3 a, WarrrVec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
WarrrVec3 vcross(WarrrVec3 a, WarrrVec3 b) { return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x}; }
WarrrVec3 vsub(WarrrVec3 a, WarrrVec3 b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
WarrrVec3 vadd(WarrrVec3 a, WarrrVec3 b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
WarrrVec3 vmul(WarrrVec3 a, float s) { return {a.x*s, a.y*s, a.z*s}; }

WarrrQuat quat_look_rotation(WarrrVec3 fwd, WarrrVec3 up) {
    fwd = vnorm(fwd);
    WarrrVec3 right = vcross(up, fwd);
    if (vlen(right) < 1e-4f) { up = {0,0,1}; right = vcross(up, fwd); }
    right = vnorm(right);
    WarrrVec3 u = vcross(fwd, right);
    // Columns are right, up, forward (Unity left-handed).
    float m00 = right.x, m01 = u.x, m02 = fwd.x;
    float m10 = right.y, m11 = u.y, m12 = fwd.y;
    float m20 = right.z, m21 = u.z, m22 = fwd.z;
    float tr = m00 + m11 + m22;
    WarrrQuat q{0,0,0,1};
    if (tr > 0.0f) {
        float s = sqrtf(tr + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        float s = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        float s = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        float s = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    return q;
}

WarrrQuat quat_slerp(WarrrQuat a, WarrrQuat b, float t) {
    float d = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
    if (d < 0.0f) { b.x=-b.x; b.y=-b.y; b.z=-b.z; b.w=-b.w; d=-d; }
    if (d > 0.9995f) {
        WarrrQuat r{a.x + t*(b.x-a.x), a.y + t*(b.y-a.y), a.z + t*(b.z-a.z), a.w + t*(b.w-a.w)};
        float l = sqrtf(r.x*r.x+r.y*r.y+r.z*r.z+r.w*r.w); if (l > 1e-5f) { r.x/=l;r.y/=l;r.z/=l;r.w/=l; }
        return r;
    }
    float th0 = acosf(std::min(1.0f, std::max(-1.0f, d)));
    float th = th0 * t;
    float s0 = sinf(th0 - th) / sinf(th0);
    float s1 = sinf(th) / sinf(th0);
    return {a.x*s0 + b.x*s1, a.y*s0 + b.y*s1, a.z*s0 + b.z*s1, a.w*s0 + b.w*s1};
}

void for_each_array_or_list(void* obj, void (*fn)(void* elem, int idx, void* user), void* user) {
    if (!obj) return;
    const char* cn = class_name_of(obj);
    if (cn && strstr(cn, "[]")) {
        const int32_t n = *(int32_t*)((char*)obj + 0x18);
        if (n <= 0 || n > 512) return;
        for (int32_t i = 0; i < n; i++) {
            void* e = *(void**)((char*)obj + 0x20 + (size_t)i * 8);
            fn(e, i, user);
        }
        return;
    }
    // List<T>
    void* items = *(void**)((char*)obj + 0x10);
    int32_t n = *(int32_t*)((char*)obj + 0x18);
    if (!items || n <= 0 || n > 512) return;
    for (int32_t i = 0; i < n; i++) {
        void* e = *(void**)((char*)items + 0x20 + (size_t)i * 8);
        fn(e, i, user);
    }
}

void resolve_dict_fields(void* dict) {
    if (!dict || ctx.dict_entries_field) return;
    void* cls = api.object_get_class ? api.object_get_class(dict) : nullptr;
    if (!cls) return;
    ctx.dict_cls = cls;
    void* iter = nullptr;
    void* f = nullptr;
    while ((f = api.class_get_fields ? api.class_get_fields(cls, &iter) : nullptr)) {
        const char* nm = api.field_get_name ? api.field_get_name(f) : nullptr;
        if (!nm) continue;
        if (strstr(nm, "entries")) ctx.dict_entries_field = f;
        else if (strcmp(nm, "count") == 0 || strcmp(nm, "_count") == 0) ctx.dict_count_field = f;
    }
}

template <typename Fn>
void for_each_dict_value(void* dict, Fn fn) {
    if (!dict) return;
    resolve_dict_fields(dict);
    if (!ctx.dict_entries_field || !ctx.dict_count_field) return;
    int32_t cnt = 0;
    api.field_get_value(dict, ctx.dict_count_field, &cnt);
    void* entries = nullptr;
    api.field_get_value(dict, ctx.dict_entries_field, &entries);
    if (!entries || cnt <= 0 || cnt > 512) return;
    const int32_t alen = *(int32_t*)((char*)entries + 0x18);
    if (alen <= 0) return;
    int lim = cnt < alen ? cnt : alen;
    for (int i = 0; i < lim; i++) {
        char* base = (char*)entries + 0x20 + (size_t)i * 24;
        void* val = *(void**)(base + 16);
        if (val && (uintptr_t)val > 0x1000) fn(val);
    }
}

void refresh_catalog() {
    if (ctx.catalog_real) return;
    void* armory = static_obj(ctx.f_armory_inst);
    if (!armory) {
        if (ctx.catalog_n == 0) {
            const char* fb[] = {"AKM","GLOCK 17","M1911","M4A1","SHOTGUN","SILENCED PISTOL","MACHETE","SNIPER"};
            for (int i = 0; i < 8; i++) {
                snprintf(ctx.catalog[i], sizeof(ctx.catalog[i]), "%s", fb[i]);
                snprintf(g_bridge_frame.item_names[i], sizeof(g_bridge_frame.item_names[i]), "%s", fb[i]);
                g_bridge_frame.item_types[i] = i;
            }
            ctx.catalog_n = 8;
            g_bridge_frame.item_count = 8;
        }
        return;
    }
    void* guns = field_obj(armory, ctx.f_armory_guns);
    ctx.catalog_n = 0;
    if (guns) {
        struct CatCtx { int n; } cc{0};
        for_each_array_or_list(guns, [](void* e, int idx, void* user) {
            CatCtx* c = (CatCtx*)user;
            if (!e || c->n >= 32) return;
            char nm[48] = {0};
            // Armory.MakePersonal/Give/GiveBelly index Armory.guns[] directly
            // with this value. 1.29 template prefabs all report Gun.typeIndex=0,
            // which made every spawner entry resolve to guns[0] (Glock). Use
            // the original array slot instead; Make() writes typeIndex itself
            // on the spawned clone.
            int typeIndex = idx;
            const char* cn = class_name_of(e);
            if (cn && strstr(cn, "Gun")) {
                void* title = ctx.f_gun_title ? field_obj(e, ctx.f_gun_title) : nullptr;
                if (title) read_string(title, nm, sizeof(nm));
            }
            if (!nm[0] && ctx.m_obj_get_name) {
                void* rs = invoke(ctx.m_obj_get_name, e, nullptr, "Object.get_name");
                if (rs) read_string(rs, nm, sizeof(nm));
            }
            if (!nm[0]) snprintf(nm, sizeof(nm), "Gun %d", idx);
            int k = c->n++;
            snprintf(ctx.catalog[k], sizeof(ctx.catalog[k]), "%s", nm);
            snprintf(g_bridge_frame.item_names[k], sizeof(g_bridge_frame.item_names[k]), "%s", nm);
            g_bridge_frame.item_types[k] = typeIndex;
        }, &cc);
        ctx.catalog_n = cc.n;
        if (ctx.catalog_n > 0) ctx.catalog_real = true;
    }
    if (ctx.catalog_n > 0) {
        g_bridge_frame.item_count = ctx.catalog_n;
        login("catalog: %d items, first='%s'", ctx.catalog_n, g_bridge_frame.item_names[0]);
    }
}

void* get_held_gun(int* out_hand_index = nullptr) {
    void* gh = static_obj(ctx.f_gh_inst);
    if (!gh) return nullptr;
    void* hands = field_obj(gh, ctx.f_gh_hands);
    if (!hands) return nullptr;
    void* best = nullptr;
    int best_idx = -1;
    const char* cn = class_name_of(hands);
    int n = 0;
    if (cn && strstr(cn, "[]")) n = *(int32_t*)((char*)hands + 0x18);
    else { void* items = *(void**)((char*)hands + 0x10); n = items ? *(int32_t*)((char*)items + 0x18) : 0; }
    if (n <= 0 || n > 8) return nullptr;
    void* arr = (cn && strstr(cn, "[]")) ? (void*)((char*)hands + 0x20) : *(void**)((char*)hands + 0x10);
    if (!arr) return nullptr;
    void* elems_base = (cn && strstr(cn, "[]")) ? (void*)((char*)hands + 0x20) : (void*)((char*)arr + 0x20);
    for (int i = 0; i < n; i++) {
        void* h = *(void**)((char*)elems_base + (size_t)i * 8);
        if (!h || (uintptr_t)h < 0x1000) continue;
        // GunHands.Hand is a NESTED class ("GunHands.Hand"), so top-level
        // il2cpp_class_from_name("Hand") resolved the wrong type and left
        // f_hand_gun/f_hand_index null -> no held gun was ever found (breaking
        // silent aim, rapid fire, infinite ammo and every weapon mod).
        // Use the verified 1.26 layout directly: index @0x10, gun @0x38.
        void* g = *(void**)((char*)h + 0x38);
        if (!g || (uintptr_t)g < 0x1000) continue;
        int hi = *(int32_t*)((char*)h + 0x10);
        if (!best || hi == 1) { best = g; best_idx = hi; }
        if (hi == 1) break;
    }
    if (out_hand_index) *out_hand_index = best_idx;
    return best;
}

bool raycast_unity(WarrrVec3 origin, WarrrVec3 dir, float maxDist, WarrrVec3* outHit, WarrrVec3* outNormal) {
    if (!ctx.m_physics_raycast) return false;
    unsigned char hit[96];
    memset(hit, 0, sizeof(hit));
    float md = maxDist;
    int mask = -1;
    void* args[5] = { &origin, &dir, hit, &md, &mask };
    void* r = invoke(ctx.m_physics_raycast, nullptr, args, "Physics.Raycast");
    if (!r || !read_bool_boxed(r)) return false;
    if (outHit) memcpy(outHit, hit + 0, sizeof(float)*3);
    if (outNormal) memcpy(outNormal, hit + 12, sizeof(float)*3);
    return true;
}

bool init_bridge() {
    if (ctx.ok) return true;
    static int attempts = 0;
    if (++attempts > 12) return false;
    if (!resolve_api()) { login("resolve_api failed"); return false; }
    void* domain = api.domain_get();
    if (!domain) { login("no domain"); return false; }
    api.thread_attach(domain);
    size_t nasc = 0;
    void* const* asms = (void* const*)api.domain_get_assemblies(domain, &nasc);
    if (!asms || nasc == 0) { login("no assemblies"); return false; }
    ctx.nimg = 0;
    void* acs_img = nullptr;
    for (size_t i = 0; i < nasc && ctx.nimg < 256; i++) {
        if (!asms[i]) continue;
        void* img = api.assembly_get_image(asms[i]);
        if (!img) continue;
        ctx.images[ctx.nimg++] = img;
        const char* nm = api.image_get_name(img);
        if (nm && strcmp(nm, "Assembly-CSharp.dll") == 0) acs_img = img;
    }
    ctx.acs = acs_img;
    if (!acs_img) { login("Assembly-CSharp.dll not found"); return false; }
    auto find_cls = [&](const char* ns, const char* nm) -> void* {
        void* c = api.class_from_name(acs_img, ns, nm);
        if (c) return c;
        for (size_t i = 0; i < ctx.nimg; i++) {
            c = api.class_from_name(ctx.images[i], ns, nm);
            if (c) return c;
        }
        return nullptr;
    };
    auto ff = [&](void* cls, const char* nm) -> void* {
        return (cls && api.class_get_field_from_name) ? api.class_get_field_from_name(cls, nm) : nullptr;
    };
    auto fm = [&](void* cls, const char* nm, int argc) -> void* {
        return find_method(cls, nm, argc);
    };
    auto rc = [&](void* cls) { if (cls && api.runtime_class_init) api.runtime_class_init(cls); };

    ctx.cls_player = find_cls("GorillaLocomotion", "Player");
    ctx.cls_player_net = find_cls("", "PlayerNetwork");
    ctx.cls_remote = find_cls("", "RemotePlayer");
    ctx.cls_warnet = find_cls("", "WarNet");
    ctx.cls_teams = find_cls("", "Teams");
    ctx.cls_gunhands = find_cls("", "GunHands");
    ctx.cls_hand = find_cls("", "$QseWeQ");
    ctx.cls_gun = find_cls("", "Gun");
    ctx.cls_armory = find_cls("", "Armory");
    ctx.cls_mimic = find_cls("", "MimicBot");
    ctx.cls_rockets = find_cls("", "Rockets");
    ctx.cls_god = find_cls("", "$cZihgO");
    ctx.cls_modtools = find_cls("", "ModTools");
    ctx.cls_camera = find_cls("UnityEngine", "Camera");
    ctx.cls_transform = find_cls("UnityEngine", "Transform");
    ctx.cls_component = find_cls("UnityEngine", "Component");
    ctx.cls_gameobject = find_cls("UnityEngine", "GameObject");
    ctx.cls_physics = find_cls("UnityEngine", "Physics");
    ctx.cls_rigidbody = find_cls("UnityEngine", "Rigidbody");
    ctx.cls_object = find_cls("UnityEngine", "Object");
    ctx.cls_fairplay = find_cls("", "$nrbnta");
    ctx.cls_killgift = find_cls("", "$fUyeGG");
    ctx.cls_smite = find_cls("", "Smite");
    ctx.cls_jumpscare = find_cls("", "Jumpscare");
    ctx.cls_mapvote = find_cls("", "MapVote");
    ctx.cls_gamemodes = find_cls("", "GameModes");
    ctx.cls_traitors = find_cls("", "Traitors");
    ctx.cls_rooms = find_cls("", "RoomManager");
    ctx.cls_audiolistener = find_cls("UnityEngine", "AudioListener");
    ctx.cls_audiosource = find_cls("UnityEngine", "AudioSource");
    ctx.cls_voicespeaker = find_cls("", "VoiceSpeaker");
    ctx.cls_eosmanager = find_cls("", "EOSManager");
    ctx.cls_playerstats = find_cls("", "PlayerStats");
    ctx.cls_rules = find_cls("", "SessionRules");
    ctx.cls_badges = find_cls("", "$ONdImP");
    ctx.cls_loudness = find_cls("", "Loudness");

    for (void* c : {ctx.cls_player, ctx.cls_player_net, ctx.cls_remote, ctx.cls_warnet, ctx.cls_teams,
                    ctx.cls_gunhands, ctx.cls_hand, ctx.cls_gun, ctx.cls_armory, ctx.cls_mimic,
                    ctx.cls_rockets, ctx.cls_god, ctx.cls_modtools, ctx.cls_camera, ctx.cls_transform,
                    ctx.cls_physics, ctx.cls_rigidbody, ctx.cls_killgift, ctx.cls_smite, ctx.cls_jumpscare,
                    ctx.cls_mapvote, ctx.cls_gamemodes, ctx.cls_traitors, ctx.cls_rooms, ctx.cls_audiolistener,
                    ctx.cls_audiosource, ctx.cls_voicespeaker, ctx.cls_eosmanager, ctx.cls_playerstats,
                    ctx.cls_rules, ctx.cls_badges, ctx.cls_loudness}) rc(c);

    ctx.f_player_inst = ff(ctx.cls_player, "$YKzldz");
    ctx.f_pl_left = ff(ctx.cls_player, "leftHandTransform");
    ctx.f_pl_right = ff(ctx.cls_player, "rightHandTransform");
    ctx.f_pl_vel_limit = ff(ctx.cls_player, "velocityLimit");
    ctx.f_pl_max_jump = ff(ctx.cls_player, "maxJumpSpeed");
    ctx.f_pl_jump_mult = ff(ctx.cls_player, "jumpMultiplier");
    ctx.f_pl_max_arm = ff(ctx.cls_player, "maxArmLength");
    ctx.f_pn_inst = ff(ctx.cls_player_net, "$uZsViJ");
    ctx.f_pn_players = ff(ctx.cls_player_net, "$XlRGPu");
    ctx.f_pn_max_crew = ff(ctx.cls_player_net, "maxCrew");
    ctx.f_pn_stranger_time = ff(ctx.cls_player_net, "strangerTime");
    ctx.m_pn_get_players = fm(ctx.cls_player_net, "$WcRRJb", 0);
    ctx.m_pn_get_localid = fm(ctx.cls_player_net, "$VOIfHX", 0);
    ctx.f_wn_inst = ff(ctx.cls_warnet, "$gVFkZN");
    ctx.f_wn_health = ff(ctx.cls_warnet, "$aoTjzc");
    ctx.f_wn_maxhealth = ff(ctx.cls_warnet, "maxHealth");
    ctx.f_wn_dead = ff(ctx.cls_warnet, "$JaPsCt");
    ctx.f_wn_kills = ff(ctx.cls_warnet, "$ROTcOj");
    ctx.f_wn_deaths = ff(ctx.cls_warnet, "$aHROCZ");
    ctx.f_teams_inst = ff(ctx.cls_teams, "$IOsZGL");
    ctx.f_teams_local = ff(ctx.cls_teams, "$Yaekjc");
    ctx.f_gh_inst = ff(ctx.cls_gunhands, "$rFJjwy");
    ctx.f_gh_hands = ff(ctx.cls_gunhands, "hands");
    ctx.f_armory_inst = ff(ctx.cls_armory, "$VnPgvg");
    ctx.f_armory_guns = ff(ctx.cls_armory, "guns");
    ctx.f_armory_fade = ff(ctx.cls_armory, "$xtCqJy");
    ctx.f_mimic_inst = ff(ctx.cls_mimic, "$bmOHZT");
    ctx.f_rockets_inst = ff(ctx.cls_rockets, "$omFaEi");
    ctx.f_mapvote_inst = ff(ctx.cls_mapvote, "$UamVUb");
    ctx.f_gamemodes_inst = ff(ctx.cls_gamemodes, "$aNnsXC");
    ctx.f_traitors_inst = ff(ctx.cls_traitors, "$LMzBMB");
    ctx.f_rooms_inst = ff(ctx.cls_rooms, "$IyxVUb");
    ctx.f_rooms_status = ff(ctx.cls_rooms, "$RmWViN");
    ctx.f_rooms_code = ff(ctx.cls_rooms, "$thAwdv");
    ctx.f_rooms_small = ff(ctx.cls_rooms, "smallRoom");
    ctx.f_rooms_tiny = ff(ctx.cls_rooms, "tinyRoom");
    ctx.f_rooms_gather_every = ff(ctx.cls_rooms, "gatherEvery");
    ctx.f_rooms_gather_after = ff(ctx.cls_rooms, "gatherAfter");
    ctx.f_rooms_gather_notice = ff(ctx.cls_rooms, "gatherNotice");

    ctx.f_rp_id = ff(ctx.cls_remote, "Id");
    ctx.f_rp_name = ff(ctx.cls_remote, "DisplayName");
    ctx.f_rp_head = ff(ctx.cls_remote, "head");
    ctx.f_rp_team = ff(ctx.cls_remote, "$xZVyJK");
    ctx.f_rp_kills = ff(ctx.cls_remote, "$choPTJ");
    ctx.f_rp_deaths = ff(ctx.cls_remote, "$hxpDMu");
    ctx.f_rp_hasstate = ff(ctx.cls_remote, "$ClPXUZ");
    ctx.f_rp_voice = ff(ctx.cls_remote, "$YbyUfO");
    ctx.f_rp_speaker = ff(ctx.cls_remote, "$XEKAYe");
    ctx.f_rp_earpiece = ff(ctx.cls_remote, "$HbJyXx");
    ctx.f_vs_source = ff(ctx.cls_voicespeaker, "$CQyzbk");

    ctx.f_hand_index = ff(ctx.cls_hand, "$ieOjYy");
    ctx.f_hand_gun = ff(ctx.cls_hand, "$YEdzXN");
    ctx.f_gun_muzzle = ff(ctx.cls_gun, "muzzle");
    ctx.f_gun_title = ff(ctx.cls_gun, "title");
    ctx.f_gun_action = ff(ctx.cls_gun, "action");
    ctx.f_gun_capacity = ff(ctx.cls_gun, "capacity");
    ctx.f_gun_damage = ff(ctx.cls_gun, "damage");
    ctx.f_gun_spread = ff(ctx.cls_gun, "spread");
    ctx.f_gun_firerate = ff(ctx.cls_gun, "fireRate");
    ctx.f_gun_kickback = ff(ctx.cls_gun, "kickBack");
    ctx.f_gun_netid = ff(ctx.cls_gun, "$yUiDTL");
    ctx.f_gun_claim = ff(ctx.cls_gun, "$Nsxzns");
    ctx.f_gun_holder = ff(ctx.cls_gun, "$cZWngL");
    ctx.f_gun_hand = ff(ctx.cls_gun, "$nikTFC");
    ctx.f_gun_kickup = ff(ctx.cls_gun, "kickUp");
    ctx.f_gun_nextshot = ff(ctx.cls_gun, "$VXHHTS");
    ctx.f_gun_rounds = ff(ctx.cls_gun, "rounds");
    ctx.f_gun_chamber = ff(ctx.cls_gun, "chamber");
    ctx.f_gun_pellets = ff(ctx.cls_gun, "pellets");
    ctx.f_gun_range = ff(ctx.cls_gun, "range");
    ctx.f_gun_push = ff(ctx.cls_gun, "push");

    ctx.f_modtools_inst = ff(ctx.cls_modtools, "$GAZvUh");
    ctx.f_modtools_flyspeed = ff(ctx.cls_modtools, "flySpeed");
    ctx.f_modtools_fastspeed = ff(ctx.cls_modtools, "fastSpeed");
    ctx.f_modtools_reach = ff(ctx.cls_modtools, "reach");

    ctx.m_cam_main = fm(ctx.cls_camera, "get_main", 0);
    // Transform methods are in UnityEngine.CoreModule class
    ctx.m_get_transform = fm(ctx.cls_component, "get_transform", 0);
    ctx.m_tr_get_position = fm(ctx.cls_transform, "get_position", 0);
    ctx.m_tr_set_position = fm(ctx.cls_transform, "set_position", 1);
    ctx.m_tr_get_rotation = fm(ctx.cls_transform, "get_rotation", 0);
    ctx.m_tr_set_rotation = fm(ctx.cls_transform, "set_rotation", 1);
    ctx.m_tr_get_local_rotation = fm(ctx.cls_transform, "get_localRotation", 0);
    ctx.m_tr_set_local_rotation = fm(ctx.cls_transform, "set_localRotation", 1);
    ctx.m_tr_get_forward = fm(ctx.cls_transform, "get_forward", 0);
    ctx.m_obj_get_name = fm(ctx.cls_object, "get_name", 0);
    ctx.m_physics_raycast = find_method(ctx.cls_physics, "Raycast", 5, 2, "hitInfo");
    ctx.m_gun_shoot = fm(ctx.cls_gun, "$ZZAfsX", 0);
    ctx.m_gun_pull = fm(ctx.cls_gun, "$IEodBB", 2);
    ctx.m_gun_refill = fm(ctx.cls_gun, "$HNUoQM", 0);
    ctx.m_gh_give = fm(ctx.cls_gunhands, "$zAoyUn", 2);
    ctx.m_gh_give_belly = fm(ctx.cls_gunhands, "$LPTjrt", 1);
    ctx.m_armory_make_personal = fm(ctx.cls_armory, "$dBpzRO", 3);
    ctx.m_armory_get_gun = fm(ctx.cls_armory, "$VXelVV", 1);
    ctx.m_wn_gun_release = fm(ctx.cls_warnet, "$REJyab", 1);
    ctx.m_wn_hit = fm(ctx.cls_warnet, "$afpCtN", 4);
    ctx.m_mimic_spawn = fm(ctx.cls_mimic, "$xKACdm", 0);
    ctx.m_rockets_spawn = fm(ctx.cls_rockets, "$UfIIvY", 5);
    ctx.m_god_toggle = fm(ctx.cls_god, "$pmssVU", 0);
    ctx.m_god_get_on = fm(ctx.cls_god, "$NTBJUY", 0);
    ctx.m_god_tell = fm(ctx.cls_god, "$sLMKrC", 1);
    ctx.f_god_on_backing = ff(ctx.cls_god, "$xufbiQ");
    ctx.m_mt_fly = fm(ctx.cls_modtools, "$gKheCM", 0);
    ctx.m_mt_stop = fm(ctx.cls_modtools, "$ZqXYqp", 0);
    ctx.m_mt_get_flying = fm(ctx.cls_modtools, "$exWELy", 0);
    ctx.m_mt_body = fm(ctx.cls_modtools, "$dhHlBE", 0);
    ctx.f_mt_flying_backing = ff(ctx.cls_modtools, "$XTFErO");
    ctx.m_rb_set_gravity = fm(ctx.cls_rigidbody, "set_useGravity", 1);
    ctx.m_wn_damage = fm(ctx.cls_warnet, "$aHUaHL", 5);
    ctx.m_wn_heal = fm(ctx.cls_warnet, "$kmpLys", 1);
    ctx.m_wn_mend = fm(ctx.cls_warnet, "$pDRdat", 0);
    ctx.m_wn_blast = fm(ctx.cls_warnet, "$DSOTej", 4);
    ctx.m_wn_fry = fm(ctx.cls_warnet, "$rDVwtU", 2);
    ctx.m_wn_me = fm(ctx.cls_warnet, "$XkCYik", 0);
    ctx.m_teams_choose = fm(ctx.cls_teams, "$HLNRCL", 1);
    ctx.m_gift_send = fm(ctx.cls_killgift, "$UnrfBo", 2);
    ctx.m_smite_call = fm(ctx.cls_smite, "$mdbWoG", 1);
    ctx.m_jumpscare_send = fm(ctx.cls_jumpscare, "$Yjkdyd", 2);
    ctx.m_goto = fm(ctx.cls_modtools, "$zepdEH", 2);
    ctx.m_bring = fm(ctx.cls_modtools, "$EVmUws", 2);
    ctx.m_map_endmatch = fm(ctx.cls_mapvote, "$UqFpRD", 1);
    ctx.m_gm_set_mode = fm(ctx.cls_gamemodes, "$INOzzi", 1);
    ctx.m_gm_set_winner = fm(ctx.cls_gamemodes, "$xZvfco", 1);
    ctx.m_gm_begin = fm(ctx.cls_gamemodes, "$Mrjpsl", 1);
    ctx.m_gm_finish = fm(ctx.cls_gamemodes, "$jMQpNm", 1);
    ctx.m_tr_deal = fm(ctx.cls_traitors, "$QDTCHQ", 0);
    ctx.m_tr_drop = fm(ctx.cls_traitors, "$LEGQEB", 0);
    ctx.m_tr_show = fm(ctx.cls_traitors, "$uHbsjr", 0);
    ctx.m_rooms_inroom = fm(ctx.cls_rooms, "$DQijVL", 0);
    ctx.m_rooms_public = fm(ctx.cls_rooms, "$jxUNLv", 0);
    ctx.m_rooms_joincode = fm(ctx.cls_rooms, "$fstZhH", 1);
    ctx.m_rooms_joinrandom = fm(ctx.cls_rooms, "$ICmmHS", 0);
    ctx.m_rooms_forceleave = fm(ctx.cls_rooms, "$PmlvBY", 0);
    ctx.m_audio_set_volume = fm(ctx.cls_audiolistener, "set_volume", 1);
    ctx.m_audio_ignore_listener = fm(ctx.cls_audiosource, "set_ignoreListenerVolume", 1);
    ctx.m_voice_set_master = fm(ctx.cls_remote, "$fTxNeF", 1);
    ctx.m_rooms_login = fm(ctx.cls_rooms, "Login", 0);
    ctx.m_rooms_loggedin = fm(ctx.cls_rooms, "$dSzwDn", 0);
    ctx.m_rooms_busy = fm(ctx.cls_rooms, "$kzeVyU", 0);
    ctx.m_rooms_setname = fm(ctx.cls_rooms, "$DCVSFl", 1);
    ctx.m_playerstats_setname = fm(ctx.cls_playerstats, "$FdRvxG", 1);
    ctx.m_pn_announce_soon = fm(ctx.cls_player_net, "$HeWAuz", 0);
    ctx.m_eos_get_instance = fm(ctx.cls_eosmanager, "get_Instance", 0);
    ctx.f_rules_inst = ff(ctx.cls_rules, "$kzeVyU");
    ctx.f_rules_unlocked = ff(ctx.cls_rules, "$djHgzV");
    ctx.f_rules_crew = ff(ctx.cls_rules, "$HoqBPN");
    ctx.m_badges_get_mine = fm(ctx.cls_badges, "$lBUvOk", 0);
    ctx.m_badges_of = fm(ctx.cls_badges, "$YFzqjp", 1);
    ctx.f_badges_mine = ff(ctx.cls_badges, "$xhSUZT");
    ctx.f_badges_myid = ff(ctx.cls_badges, "$rwsaRO");
    ctx.m_badges_make_held = fm(ctx.cls_badges, "$LiRylZ", 3);
    ctx.m_rules_get_crew = fm(ctx.cls_rules, "$sRYSdO", 0);
    ctx.m_loud_get_game = fm(ctx.cls_loudness, "$GQQLGa", 0);
    ctx.m_loud_set_game = fm(ctx.cls_loudness, "$QpjkcY", 1);
    ctx.m_loud_get_mix = fm(ctx.cls_loudness, "$zqSGer", 0);
    ctx.m_loud_set_mix = fm(ctx.cls_loudness, "$pqloaX", 1);
    ctx.started_ms = now_ms();

    ctx.ok = ctx.cls_camera && ctx.m_cam_main && ctx.m_tr_get_position &&
             ctx.m_tr_get_rotation && ctx.cls_player_net && ctx.f_pn_players && ctx.cls_remote;
    login("init ok=%d acs=%p player=%p pn=%p remote=%p warnet=%p gh=%p armory=%p gun=%p physics=%p raycast=%p",
          (int)ctx.ok, ctx.acs, ctx.cls_player, ctx.cls_player_net, ctx.cls_remote, ctx.cls_warnet,
          ctx.cls_gunhands, ctx.cls_armory, ctx.cls_gun, ctx.cls_physics, ctx.m_physics_raycast);
    login("methods: shoot=%p refill=%p dmg=%p heal=%p mend=%p blast=%p fry=%p jumpscare=%p smite=%p gift=%p goto=%p bring=%p fly=%p god=%p teamChoose=%p",
          ctx.m_gun_shoot, ctx.m_gun_refill, ctx.m_wn_damage, ctx.m_wn_heal, ctx.m_wn_mend, ctx.m_wn_blast,
          ctx.m_wn_fry, ctx.m_jumpscare_send, ctx.m_smite_call, ctx.m_gift_send, ctx.m_goto, ctx.m_bring,
          ctx.m_mt_fly, ctx.m_god_toggle, ctx.m_teams_choose);
    login("audio: setvol=%p ignoreListener=%p setVoiceMaster=%p rpVoice=%p rpSpeaker=%p rpEarpiece=%p vsSource=%p",
          ctx.m_audio_set_volume, ctx.m_audio_ignore_listener, ctx.m_voice_set_master,
          ctx.f_rp_voice, ctx.f_rp_speaker, ctx.f_rp_earpiece, ctx.f_vs_source);
    login("account: login=%p loggedIn=%p busy=%p setName=%p statsSetName=%p announce=%p eosInst=%p",
          ctx.m_rooms_login, ctx.m_rooms_loggedin, ctx.m_rooms_busy, ctx.m_rooms_setname,
          ctx.m_playerstats_setname, ctx.m_pn_announce_soon, ctx.m_eos_get_instance);
    login("staff: rulesInst=%p unlockedField=%p badgesMine=%p getMay=%p canHand=%p canMake=%p",
          ctx.f_rules_inst, ctx.f_rules_unlocked, ctx.m_badges_get_mine,
          fm(ctx.cls_god, "$LmrJuh", 0), fm(ctx.cls_rules, "$NgonQT", 0),
          fm(ctx.cls_rules, "$wmLgZj", 0));
    ctx.tried = true;
    return ctx.ok;
}

void update_local() {
    auto& f = g_bridge_frame;
    f.has_camera = false;
    if (ctx.m_cam_main) {
        void* cam = invoke(ctx.m_cam_main, nullptr, nullptr, "Camera.get_main");
        if (cam) {
            void* tr = ctx.m_get_transform ? invoke(ctx.m_get_transform, cam, nullptr, "Component.get_transform") : nullptr;
            if (tr && get_transform_pos_rot(tr, &f.cam_pos, &f.cam_rot)) f.has_camera = true;
        }
    }
    void* player = static_obj(ctx.f_player_inst);
    f.local_found = player && (uintptr_t)player > 0x1000;
    if (f.local_found) {
        void* lt = field_obj(player, ctx.f_pl_left);
        void* rt = field_obj(player, ctx.f_pl_right);
        if (lt) get_pos(lt, &f.local_hand_l);
        if (rt) get_pos(rt, &f.local_hand_r);
    }
    void* wn = static_obj(ctx.f_wn_inst);
    if (wn) {
        f.local_health = field_f32(wn, ctx.f_wn_health);
        f.local_max_health = field_f32(wn, ctx.f_wn_maxhealth);
        if (f.local_max_health <= 1.0f) f.local_max_health = 100.0f;
        f.local_dead = field_bool(wn, ctx.f_wn_dead);
        f.local_kills = field_i32(wn, ctx.f_wn_kills);
        f.local_deaths = field_i32(wn, ctx.f_wn_deaths);
    }
    // Teams.Local is a STATIC int backing field; reading it off the instance
    // returned garbage (broke team check, ESP colors and aimbot filtering).
    f.local_team = ctx.f_teams_local ? static_i32(ctx.f_teams_local) : -1;

    // RoomManager state for the private-room join UI.
    void* rooms = static_obj(ctx.f_rooms_inst);
    f.room_inroom = false;
    f.room_public = false;
    f.room_code[0] = 0;
    f.room_status[0] = 0;
    if (rooms) {
        void* st = ctx.f_rooms_status ? field_obj(rooms, ctx.f_rooms_status) : nullptr;
        if (st) read_string(st, f.room_status, sizeof(f.room_status));
        void* cd = ctx.f_rooms_code ? field_obj(rooms, ctx.f_rooms_code) : nullptr;
        if (cd) read_string(cd, f.room_code, sizeof(f.room_code));
        if (ctx.m_rooms_inroom) {
            void* r = invoke(ctx.m_rooms_inroom, rooms, nullptr, "RoomManager.get_InRoom");
            if (r) f.room_inroom = read_bool_boxed(r);
        }
        if (ctx.m_rooms_public) {
            void* r = invoke(ctx.m_rooms_public, rooms, nullptr, "RoomManager.get_IsPublic");
            if (r) f.room_public = read_bool_boxed(r);
        }
    }
}

void collect_targets() {
    auto& f = g_bridge_frame;
    f.target_count = 0;
    f.player_count_online = 0;
    void* pn = static_obj(ctx.f_pn_inst);
    if (!pn) return;
    void* players = field_obj(pn, ctx.f_pn_players);
    struct CtxT { int n; } c{0};
    int rank_cache_badge[64] = {};
    double rank_cache_ms[64] = {};
    char rank_cache_id[64][96] = {};
    // Badge names for ESP info (0=None)
    static const char* kRankNames[10] = { "NONE", "OWNER", "CREATOR", "MOD", "TRIAL", "DEV", "MANAGER", "HEADADMIN", "ADMIN", "HEADMOD" };
    for_each_dict_value(players, [&](void* rp) {
        if (f.target_count >= 64) return;
        char cn[64] = {0};
        const char* rcn = class_name_of(rp);
        if (rcn) snprintf(cn, sizeof(cn), "%s", rcn);
        if (strcmp(cn, "RemotePlayer") != 0) return;
        void* head = field_obj(rp, ctx.f_rp_head);
        if (!head || (uintptr_t)head < 0x1000) return;
        if (ctx.f_rp_hasstate && !field_bool(rp, ctx.f_rp_hasstate)) return;
        WarrrVec3 hp;
        if (!get_pos(head, &hp)) return;
        if (fabsf(hp.x) < 1e-3f && fabsf(hp.y) < 1e-3f && fabsf(hp.z) < 1e-3f) return;
        WarrrEspTarget& t = f.targets[f.target_count++];
        t = WarrrEspTarget{};
        t.center = {hp.x, hp.y - 0.72f, hp.z};
        t.extents = {0.32f, 0.72f, 0.32f};
        t.team = ctx.f_rp_team ? field_i32(rp, ctx.f_rp_team) : -1;
        t.kills = field_i32(rp, ctx.f_rp_kills);
        t.deaths = field_i32(rp, ctx.f_rp_deaths);
        t.health = 100.0f;
        t.has_health = 0;
        t.local = 0;
        void* idobj = field_obj(rp, ctx.f_rp_id);
        if (idobj) read_string(idobj, t.id, sizeof(t.id));
        void* nm = field_obj(rp, ctx.f_rp_name);
        if (nm) read_string(nm, t.name, sizeof(t.name));
        if (!t.name[0]) {
            if (t.id[0]) snprintf(t.name, sizeof(t.name), "%s", t.id);
        }
        if (!t.name[0]) snprintf(t.name, sizeof(t.name), "Player");
        int rb = 0;
        if (ctx.m_badges_of && t.id[0]) {
            const int slot = f.target_count - 1;
            const double now = now_ms();
            if (strcmp(rank_cache_id[slot], t.id) == 0 && (now - rank_cache_ms[slot]) < 1000.0) {
                rb = rank_cache_badge[slot];
            } else {
                if (api.string_new) {
                    void* sid = api.string_new(t.id);
                    if (sid) {
                        void* args[1] = { sid };
                        void* r = invoke(ctx.m_badges_of, nullptr, args, "Badges.Of");
                        if (r) rb = read_i32_boxed(r);
                    }
                }
                snprintf(rank_cache_id[slot], sizeof(rank_cache_id[slot]), "%s", t.id);
                rank_cache_badge[slot] = rb;
                rank_cache_ms[slot] = now;
            }
        }
        if (rb > 0 && rb < 10)
            snprintf(t.info, sizeof(t.info), "T%d  K:%d D:%d  [%s]", t.team, t.kills, t.deaths, kRankNames[rb]);
        else
            snprintf(t.info, sizeof(t.info), "T%d  K:%d D:%d", t.team, t.kills, t.deaths);
        float dx = t.center.x - f.cam_pos.x, dy = t.center.y - f.cam_pos.y, dz = t.center.z - f.cam_pos.z;
        t.distance = sqrtf(dx*dx + dy*dy + dz*dz);
    });
    f.player_count_online = f.target_count;
}

// ---------------------------------------------------------------------------
// Silent aim (wallbang): bypass the world Physics.Raycast at the start of
// WarNet.$afpCtN so its hit test runs against the full gun range instead of
// stopping at walls.  The no-hit path is the game's own "shot at open sky"
// path (collider null, distance = weapon range), so it is safe to enter it.
// Toggleable at runtime from the menu on the Unity main thread.
// ---------------------------------------------------------------------------
bool g_wallbang_on = false;
bool g_wallbang_check_failed = false;
uintptr_t g_wallbang_addr = 0;
uint32_t g_wallbang_orig = 0;

bool patch_code_word(uintptr_t addr, uint32_t word) {
    long ps = sysconf(_SC_PAGESIZE);
    if (ps <= 0) return false;
    const uintptr_t page = addr & ~(uintptr_t)(ps - 1);
    const size_t len = (size_t)(addr - page) + sizeof(uint32_t);
    bool rwx = mprotect((void*)page, len, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
    if (!rwx && mprotect((void*)page, len, PROT_READ | PROT_WRITE) != 0) return false;
    *(volatile uint32_t*)addr = word;
    __builtin___clear_cache((char*)addr, (char*)(addr + sizeof(uint32_t)));
    if (mprotect((void*)page, len, PROT_READ | PROT_EXEC) != 0) return false;
    return true;
}

void update_silent_wallbang() {
    const bool want = g_mod_state.silent_wallbang != 0;
    if (want == g_wallbang_on) return;
    if (!ctx.m_wn_hit) {
        if (!g_wallbang_check_failed) {
            g_wallbang_check_failed = true;
            login("wallbang: WarNet.$afpCtN method unresolved");
        }
        return;
    }
    if (!g_wallbang_addr) {
        void** h = (void**)ctx.m_wn_hit;
        void* fn = h[0] ? h[0] : h[1];
        if (!fn) return;
        // Offset of the Physics.Raycast call from the start of WarNet.$afpCtN
        // (0x19ddde4 - 0x19ddc28 in THE WARRR 2.9 libil2cpp.so).
        const uintptr_t site = (uintptr_t)fn + (uintptr_t)(0x19ddde4u - 0x19ddc28u);
        const uint32_t orig = *(volatile uint32_t*)site;
        const uint32_t kOrigRaycastBl = 0x9477a9cfu; // bl 0x37c8520 (Physics.Raycast)
        if (orig != kOrigRaycastBl) {
            g_wallbang_check_failed = true;
            login("wallbang: unexpected instruction 0x%08x at %p (game code changed?)",
                  (unsigned)orig, (void*)site);
            return;
        }
        g_wallbang_addr = site;
        g_wallbang_orig = orig;
    }
    const uint32_t word = want ? 0x52800000u /* mov w0, #0 */ : g_wallbang_orig;
    if (!patch_code_word(g_wallbang_addr, word)) {
        if (!g_wallbang_check_failed) {
            g_wallbang_check_failed = true;
            login("wallbang: mprotect/patch failed at %p errno=%d", (void*)g_wallbang_addr, errno);
        }
        return;
    }
    g_wallbang_on = want;
    login("wallbang/silent aim: %s (raycast site=%p)", want ? "ON" : "OFF", (void*)g_wallbang_addr);
}

void update_aimbot() {
    auto& f = g_bridge_frame;
    auto release_silent = [&]() {
        if (ctx.silent_muzzle && ctx.silent_have_local)
            set_local_rotation(ctx.silent_muzzle, ctx.silent_local);
        ctx.silent_muzzle = nullptr;
        ctx.silent_have_local = false;
    };
    f.aim_active = false;
    f.aim_target = -1;
    f.aim_angle = 0.0f;
    f.aim_name[0] = 0;
    if (!g_mod_state.aimbot || !f.has_camera) { release_silent(); return; }
    void* gun = get_held_gun();
    if (!gun) { release_silent(); return; }
    void* muzzle = field_obj(gun, ctx.f_gun_muzzle);
    if (!muzzle) { release_silent(); return; }
    if (ctx.silent_muzzle && ctx.silent_muzzle != muzzle) release_silent();
    WarrrVec3 mp;
    WarrrQuat mrot;
    if (!get_transform_pos_rot(muzzle, &mp, &mrot)) { release_silent(); return; }

    // FOV cone is based on the PHYSICAL right-hand aim direction (OpenXR right
    // aim pose mapped into Unity world), not the muzzle forward that silent aim
    // overwrote last frame. Using muzzle.forward caused the lock to stick to a
    // target even after turning around ("locks behind you").
    WarrrVec3 coneDir;
    if (g_aim_valid) {
        WarrrVec3 dh{g_aim_head_x, g_aim_head_y, -g_aim_head_z};
        coneDir = vnorm(rot_q(f.cam_rot, dh));
    } else {
        coneDir = vnorm(rot_q(f.cam_rot, {0, 0, 1}));
    }
    const bool trigger = g_trigger_down && !g_ui_hover;
    if (g_mod_state.aim_trigger_only && !trigger) { release_silent(); return; }

    int best = -1;
    float bestAng = 1e9f;
    float bestDist = 1e9f;
    const bool nearestMode = (g_mod_state.aim_mode == 1);
    for (int i = 0; i < f.target_count; i++) {
        const WarrrEspTarget& t = f.targets[i];
        if (g_mod_state.aim_team_check && f.local_team >= 0 && t.team == f.local_team) continue;
        if (t.distance > g_mod_state.aim_range) continue;
        WarrrVec3 tp = {t.center.x, g_mod_state.aim_head ? (t.center.y + t.extents.y) : (t.center.y + t.extents.y * 0.35f), t.center.z};
        WarrrVec3 dir = vnorm(vsub(tp, mp));
        float dot = std::max(-1.0f, std::min(1.0f, vdot(coneDir, dir)));
        float ang = acosf(dot) * 57.29578f;
        if (ang > g_mod_state.aim_fov) continue;
        bool better = false;
        if (nearestMode) {
            better = t.distance < bestDist - 0.001f || (fabsf(t.distance - bestDist) < 0.001f && ang < bestAng);
        } else {
            better = ang < bestAng - 0.001f || (fabsf(ang - bestAng) < 0.001f && t.distance < bestDist);
        }
        if (better) { bestAng = ang; bestDist = t.distance; best = i; }
    }
    if (best < 0) { release_silent(); return; }

    const WarrrEspTarget& t = f.targets[best];
    WarrrVec3 targetPos = {t.center.x, g_mod_state.aim_head ? (t.center.y + t.extents.y) : (t.center.y + t.extents.y * 0.35f), t.center.z};
    WarrrVec3 dir = vnorm(vsub(targetPos, mp));
    WarrrQuat want = quat_look_rotation(dir, {0, 1, 0});
    WarrrQuat cur = mrot;
    float smooth = g_mod_state.aim_smooth;
    if (smooth > 1.01f) {
        float alpha = 1.0f / std::max(1.0f, smooth);
        want = quat_slerp(cur, want, alpha);
    }
    // Remember the muzzle's original local rotation so releasing the lock
    // restores the physical gun aim cleanly.
    ctx.silent_muzzle = muzzle;
    ctx.silent_have_local = false;
    for (int i = 0; i < 24; i++) {
        if (ctx.guns[i].valid && ctx.guns[i].gun == gun && ctx.guns[i].muzzle == muzzle && ctx.guns[i].have_muzzle_local) {
            ctx.silent_local = ctx.guns[i].muzzle_local;
            ctx.silent_have_local = true;
            break;
        }
    }
    set_rotation(muzzle, want);
    f.aim_active = true;
    f.aim_target = best;
    f.aim_angle = bestAng;
    snprintf(f.aim_name, sizeof(f.aim_name), "%s", t.name);

    // Auto shoot: drive the game's own public Gun.Pull(pressed, held) instead
    // of calling the private Shoot() directly. Pull performs the real readiness
    // checks (stashed/holstered/remote/nextShot/ammo/cylinder) and invokes
    // Shoot safely; calling Shoot directly bypassed those guards and crashed
    // in libunity (null deref at 0x90).
    if (g_mod_state.auto_shoot && ctx.m_gun_pull && !g_ui_hover) {
        bool pressed = true, held = true;
        void* args[2] = { &pressed, &held };
        invoke(ctx.m_gun_pull, gun, args, "Gun.Pull(auto)");
    }
}

void update_gun_ray() {
    auto& f = g_bridge_frame;
    f.gun_ray_valid = false;
    f.gun_ray_hit = false;
    void* gun = get_held_gun();
    if (!gun) return;
    void* muzzle = ctx.f_gun_muzzle ? field_obj(gun, ctx.f_gun_muzzle) : nullptr;
    if (!muzzle) return;
    WarrrVec3 mp{}, fwd{};
    WarrrQuat mrot{0, 0, 0, 1};
    if (!get_transform_pos_rot(muzzle, &mp, &mrot)) return;
    // Always use the real muzzle forward after silent aim has rotated it, so
    // the green crosshair is the exact point the next shot will hit.
    if (!get_forward(muzzle, &fwd)) {
        if (f.aim_active && f.aim_target >= 0 && f.aim_target < f.target_count) {
            const WarrrEspTarget& t = f.targets[f.aim_target];
            WarrrVec3 tp{t.center.x, g_mod_state.aim_head ? (t.center.y + t.extents.y) : (t.center.y + t.extents.y * 0.35f), t.center.z};
            fwd = vnorm(vsub(tp, mp));
        } else {
            fwd = rot_q(mrot, {0, 0, 1});
        }
    }
    fwd = vnorm(fwd);
    const WarrrVec3 from = vadd(mp, vmul(fwd, 0.15f));
    f.gun_ray_from = from;
    f.gun_ray_dir = fwd;
    float maxDist = 80.0f;
    if (ctx.f_gun_range) {
        float gr = field_f32(gun, ctx.f_gun_range);
        if (gr > 5.0f) maxDist = std::min(gr, 200.0f);
    }
    WarrrVec3 hit{}, n{0, 1, 0};
    if (raycast_unity(from, fwd, maxDist, &hit, &n)) {
        f.gun_ray_hit = true;
        f.gun_ray_point = hit;
    } else {
        f.gun_ray_hit = false;
        f.gun_ray_point = vadd(from, vmul(fwd, std::min(maxDist, 60.0f)));
    }
    f.gun_ray_valid = true;
}

void update_spawner() {
    auto& f = g_bridge_frame;
    f.spawn_has_hit = false;
    f.spawn_preview = false;
    // Always trace the right-hand pointer when tracking is valid, so chaos
    // actions (rocket storm, spawn at pointer) work from any tab.
    if (!f.has_camera || !g_aim_valid) return;
    // OpenXR right-hand aim in head-local coords -> Unity world.
    WarrrVec3 handHead{g_hand_head_x, g_hand_head_y, -g_hand_head_z};
    WarrrVec3 dirHead{g_aim_head_x, g_aim_head_y, -g_aim_head_z};
    WarrrVec3 handWorld = vadd(f.cam_pos, rot_q(f.cam_rot, handHead));
    WarrrVec3 dirWorld = vnorm(rot_q(f.cam_rot, dirHead));
    f.spawn_from = handWorld;
    f.spawn_dir = dirWorld;
    WarrrVec3 ro = vadd(handWorld, vmul(dirWorld, 0.12f));
    WarrrVec3 hitp{}, hitn{0,1,0};
    if (raycast_unity(ro, dirWorld, g_mod_state.spawn_range, &hitp, &hitn)) {
        f.spawn_has_hit = true;
        f.spawn_preview = true;
        f.spawn_hit = hitp;
        f.spawn_normal = (vlen(hitn) > 1e-4f) ? vnorm(hitn) : WarrrVec3{0,1,0};
        f.spawn_distance = vlen(vsub(hitp, handWorld));
        snprintf(f.spawn_target, sizeof(f.spawn_target), "SURFACE %.1fm", f.spawn_distance);
    }
}

int gun_net_id(void* gun) {
    if (!gun) return -1;
    if (ctx.f_gun_netid) return field_i32(gun, ctx.f_gun_netid);
    return *(int32_t*)((char*)gun + 0x1cc);
}

// Personal spawned guns are put in Armory's dropped-gun fade list; left there
// they fade out and get destroyed even while the player still wants the gun
// around. Drop the fade entry for spawned world guns so they stay pickable.
void forget_armory_fade(void* gun) {
    if (!gun || !ctx.f_armory_fade) return;
    void* armory = static_obj(ctx.f_armory_inst);
    if (!armory) return;
    void* list = field_obj(armory, ctx.f_armory_fade);
    if (!list) return;
    void* items = *(void**)((char*)list + 0x10);
    int32_t size = *(int32_t*)((char*)list + 0x18);
    if (!items || size <= 0 || size > 512) return;
    for (int i = 0; i < size; i++) {
        char* slot = (char*)items + 0x20 + (size_t)i * 8;
        void* entry = *(void**)slot;
        if (entry && *(void**)((char*)entry + 0x10) == gun) {
            for (int j = i; j < size - 1; j++)
                *(void**)((char*)items + 0x20 + (size_t)j * 8) =
                    *(void**)((char*)items + 0x20 + (size_t)(j + 1) * 8);
            *(void**)((char*)items + 0x20 + (size_t)(size - 1) * 8) = nullptr;
            *(int32_t*)((char*)list + 0x18) = size - 1;
            return;
        }
    }
}

void remember_spawned_net_gun(int id) {
    if (id < 0) return;
    for (int i = 0; i < ctx.spawned_net_n; i++)
        if (ctx.spawned_net_ids[i] == id) return;
    if (ctx.spawned_net_n < 16) ctx.spawned_net_ids[ctx.spawned_net_n++] = id;
    else {
        for (int i = 1; i < 16; i++) ctx.spawned_net_ids[i - 1] = ctx.spawned_net_ids[i];
        ctx.spawned_net_ids[15] = id;
    }
}

// Broadcast a locally spawned gun as a free world pickup. Packet type 14
// carries id, position, rotation and ammo; remote clients call
// Armory.<CreateWorldGun>(id, pos, rot) from it, then keep it as a normal
// free gun (collider enabled, kinematic) that any player can claim.
void broadcast_world_gun(void* gun, const char* tag) {
    if (!gun || !ctx.m_wn_gun_release) return;
    void* args[1] = { gun };
    invoke(ctx.m_wn_gun_release, nullptr, args, tag);
}

void refresh_spawned_world_guns(double now) {
    if (ctx.spawned_net_n <= 0 || !ctx.m_armory_get_gun || !ctx.m_wn_gun_release) return;
    if (now - ctx.last_spawn_refresh_ms < 9000.0) return;
    ctx.last_spawn_refresh_ms = now;
    void* armory = static_obj(ctx.f_armory_inst);
    if (!armory) return;
    for (int i = 0; i < ctx.spawned_net_n; i++) {
        int id = ctx.spawned_net_ids[i];
        void* arg = &id;
        void* probed = invoke(ctx.m_armory_get_gun, armory, &arg, "Armory.GetGun(refresh)");
        // Armory.GetGun returns the object directly through runtime_invoke.
        void* gun = probed;
        if (!gun || (uintptr_t)gun < 0x1000) continue;
        int hand = ctx.f_gun_hand ? field_i32(gun, ctx.f_gun_hand) : *(int32_t*)((char*)gun + 0x1f0);
        if (hand >= 0) continue; // held locally; don't overwrite hand state
        void* claim = ctx.f_gun_claim ? field_obj(gun, ctx.f_gun_claim) : *(void**)((char*)gun + 0x1d0);
        if (claim && (uintptr_t)claim > 0x1000) continue; // owned/held by a remote player
        broadcast_world_gun(gun, "WarNet.GunRelease(refresh)");
    }
}

void spawn_selected(int kind) {
    refresh_catalog();
    int item = g_mod_state.spawn_item;
    if (item < 0) item = 0;
    if (item >= ctx.catalog_n) item = ctx.catalog_n ? ctx.catalog_n - 1 : 0;
    int type = (item < 32) ? g_bridge_frame.item_types[item] : item;
    const char* nm = (item < ctx.catalog_n) ? g_bridge_frame.item_names[item] : "item";
    auto& f = g_bridge_frame;
    if (kind == 2 || kind == 3) {
        void* gh = static_obj(ctx.f_gh_inst);
        if (!gh) { login("spawner: GunHands.Instance null"); set_last_action("Give: GunHands unavailable"); return; }
        if (kind == 2) {
            if (!ctx.m_gh_give) { login("spawner: Give missing"); set_last_action("Give: method missing"); return; }
            int slot = g_mod_state.spawn_slot;
            void* args[2] = { &slot, &type };
            invoke(ctx.m_gh_give, gh, args, "GunHands.Give");
            login("spawner: Give(slot=%d,type=%d) %s", slot, type, nm);
            set_last_action("Gave %s to hand slot %d", nm, slot);
        } else {
            if (!ctx.m_gh_give_belly) { login("spawner: GiveBelly missing"); set_last_action("GiveBelly: method missing"); return; }
            void* args[1] = { &type };
            invoke(ctx.m_gh_give_belly, gh, args, "GunHands.GiveBelly");
            login("spawner: GiveBelly(type=%d) %s", type, nm);
            set_last_action("Gave %s to belly", nm);
        }
    } else if (kind == 4) {
        void* mb = static_obj(ctx.f_mimic_inst);
        if (mb && ctx.m_mimic_spawn) {
            invoke(ctx.m_mimic_spawn, mb, nullptr, "MimicBot.Spawn");
            login("spawner: MimicBot.Spawn()");
            set_last_action("MimicBot spawned (local)");
        } else { login("spawner: MimicBot missing"); set_last_action("MimicBot unavailable"); }
    } else if (kind == 5) {
        void* rockets = static_obj(ctx.f_rockets_inst);
        if (rockets && ctx.m_rockets_spawn && f.spawn_has_hit) {
            int id = 1; char owner[64] = {};
            get_local_id(owner, sizeof(owner));
            bool remote = false;
            WarrrVec3 at = f.spawn_hit;
            WarrrVec3 vel = {f.spawn_dir.x * 20.0f, f.spawn_dir.y * 20.0f + 2.0f, f.spawn_dir.z * 20.0f};
            void* args[5] = { &id, api.string_new ? api.string_new(owner[0] ? owner : "local") : nullptr, &remote, &at, &vel };
            invoke(ctx.m_rockets_spawn, rockets, args, "Rockets.Spawn");
            login("spawner: Rockets.Spawn at pointer");
            set_last_action("Rocket spawned at pointer");
        } else { login("spawner: rocket unavailable"); set_last_action(f.spawn_has_hit ? "Rocket: Rockets unavailable" : "Rocket: aim at a surface"); }
    } else {
        // spawn at pointer
        void* armory = static_obj(ctx.f_armory_inst);
        if (!armory || !ctx.m_armory_make_personal) { login("spawner: Armory missing"); set_last_action("Spawn: Armory unavailable"); return; }
        if (!f.spawn_has_hit) { login("spawner: no pointer hit"); set_last_action("Spawn: aim right hand at a surface"); return; }
        WarrrVec3 pos = vadd(f.spawn_hit, vmul(f.spawn_normal, 0.06f));
        WarrrQuat rot{0,0,0,1};
        void* args[3] = { &type, &pos, &rot };
        void* res = invoke(ctx.m_armory_make_personal, armory, args, "Armory.MakePersonal");
        int nid = gun_net_id(res);
        if (res) {
            // Make the spawned gun a real free network world gun. A freshly
            // cloned prefab can still carry handIndex=0 from the template;
            // clear that so the gun is not treated as already held.
            if (ctx.f_gun_hand) set_field_i32(res, ctx.f_gun_hand, -1);
            else *(int32_t*)((char*)res + 0x1f0) = -1;
            void* nullref = nullptr;
            if (ctx.f_gun_claim && api.field_set_value) api.field_set_value(res, ctx.f_gun_claim, &nullref);
            if (ctx.f_gun_holder && api.field_set_value) api.field_set_value(res, ctx.f_gun_holder, &nullref);
            // Do not let Armory's dropped-gun fade list destroy/return it.
            forget_armory_fade(res);
            // Packet 14 (Gun.Released): remote clients create the gun from id,
            // position, rotation and ammo and keep it as a free pickup.
            broadcast_world_gun(res, "WarNet.GunRelease(spawn)");
            remember_spawned_net_gun(nid);
        }
        login("spawner: MakePersonal(type=%d,pos=%.2f,%.2f,%.2f) '%s' netId=%d release=%p -> %p",
              type, pos.x, pos.y, pos.z, nm, nid, ctx.m_wn_gun_release, res);
        if (res)
            set_last_action(ctx.m_wn_gun_release ? "Spawned %s for all (net %d)" : "Spawned %s locally (net %d)",
                            nm, nid);
        else
            set_last_action("Spawn failed: %s", nm);
    }
}


int local_badge_kind() {
    if (!ctx.m_badges_get_mine) return 0;
    void* r = invoke(ctx.m_badges_get_mine, nullptr, nullptr, "Badges.get_Mine");
    return r ? read_i32_boxed(r) : 0;
}

// The real badge kind, ignoring our local Held override. Used by EOS account
// rotation so a local-only badge spoof never blocks fresh device identities.
int real_badge_kind() {
    if (ctx.spoof_real_badge_saved) return ctx.spoof_real_badge;
    return local_badge_kind();
}

// Our static TryUnlock patch returns true without writing the private
// <Unlocked> backing field. SessionRules.Update and SessionPanel read that
// field directly (skipping Refresh/Track and building only the partial
// layout when it is false), so force it true on the live singleton.
void update_staff_unlock() {
    if (!ctx.f_rules_inst || !ctx.f_rules_unlocked) return;
    void* rules = static_obj(ctx.f_rules_inst);
    if (!rules || (uintptr_t)rules < 0x1000) return;
    uint8_t v = 0;
    if (api.field_get_value) api.field_get_value(rules, ctx.f_rules_unlocked, &v);
    if (!v) {
        v = 1;
        if (api.field_set_value) api.field_set_value(rules, ctx.f_rules_unlocked, &v);
        login("staff: forced SessionRules.<Unlocked> backing field = true");
    }
}

bool read_room_bool(void* rooms, void* method, const char* tag) {
    if (!rooms || !method) return false;
    void* r = invoke(method, rooms, nullptr, tag);
    return r ? read_bool_boxed(r) : false;
}

void* eos_connect_inner_handle() {
    if (!ctx.m_eos_get_instance) return nullptr;
    void* eos = invoke(ctx.m_eos_get_instance, nullptr, nullptr, "EOSManager.get_Instance");
    if (!eos || (uintptr_t)eos < 0x1000) return nullptr;
    if (!ctx.m_eos_get_connect) {
        void* cls = api.object_get_class ? api.object_get_class(eos) : nullptr;
        if (cls) {
            ctx.cls_eos_singleton = cls;
            ctx.m_eos_get_connect = find_method(cls, "GetEOSConnectInterface", 0);
        }
    }
    if (!ctx.m_eos_get_connect) return nullptr;
    void* connect = invoke(ctx.m_eos_get_connect, eos, nullptr, "EOSManager.GetEOSConnectInterface");
    if (!connect || (uintptr_t)connect < 0x1000) return nullptr;
    // Handle.<InnerHandle>k__BackingField is at +0x10 (verified in dump.cs).
    void* handle = *(void**)((char*)connect + 0x10);
    return handle;
}

void* resolve_eos_delete_fn() {
    static void* fn = nullptr;
    if (fn) return fn;
    void* h = dlopen("libEOSSDK.so", RTLD_NOW | RTLD_NOLOAD);
    if (h) fn = dlsym(h, "EOS_Connect_DeleteDeviceId");
    if (!fn) {
        h = dlopen("libEOSSDK.so", RTLD_NOW);
        if (h) fn = dlsym(h, "EOS_Connect_DeleteDeviceId");
    }
    if (!fn) fn = dlsym(RTLD_DEFAULT, "EOS_Connect_DeleteDeviceId");
    return fn;
}

void make_random_account_name(char* out, size_t cap) {
    static uint32_t seq = 0;
    seq += 7919u;
    uint64_t t = (uint64_t)(now_ms() * 1000.0);
    uint32_t x = (uint32_t)(t ^ (t >> 32)) ^ (seq * 2654435761u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    unsigned num = 100000u + (x % 900000u);
    snprintf(out, cap, "Guest%u", num);
}

void begin_account_rotation(double now) {
    if (ctx.rotate_state != 0 || !g_mod_state.new_account_rejoin) return;
    char nm[32] = {};
    make_random_account_name(nm, sizeof(nm));
    snprintf(ctx.rotate_name, sizeof(ctx.rotate_name), "%s", nm);
    ctx.rotate_old_id[0] = 0;
    get_local_id(ctx.rotate_old_id, sizeof(ctx.rotate_old_id));
    void* rooms = static_obj(ctx.f_rooms_inst);
    void* s = api.string_new ? api.string_new(nm) : nullptr;
    if (s && ctx.m_playerstats_setname) {
        void* args[1] = { s };
        invoke(ctx.m_playerstats_setname, nullptr, args, "PlayerStats.SetName");
    }
    if (s && rooms && ctx.m_rooms_setname) {
        void* args[1] = { s };
        invoke(ctx.m_rooms_setname, rooms, args, "RoomManager.SetName");
    }
    const int badge = real_badge_kind();
    if (badge != 0) {
        // Badge proofs are cryptographically bound to the EOS ProductUserId;
        // rotating the device identity would invalidate staff/mod badges and
        // break the in-game staff panel. Keep the account, change only name.
        login("account: badge=%d detected; preserving EOS account/badge (name-only change to '%s')", badge, nm);
        set_last_action("New name: %s (badge kept)", nm);
        ctx.account_fresh = true;
        ctx.want_rotate_after_leave = false;
        return;
    }
    void* eos_handle = eos_connect_inner_handle();
    void* fnp = resolve_eos_delete_fn();
    if (!eos_handle || !fnp) {
        login("account: new name '%s' (EOS rotate unavailable handle=%p fn=%p)", nm, eos_handle, fnp);
        set_last_action("New name: %s", nm);
        ctx.account_fresh = true;
        ctx.want_rotate_after_leave = false;
        return;
    }
    __atomic_store_n(&g_eos_delete_result, -999, __ATOMIC_RELEASE);
    struct { int32_t ApiVersion; int32_t pad; } opts = { 1, 0 };
    ((EosDeleteDeviceIdFn)fnp)(eos_handle, &opts, nullptr, &eos_delete_device_id_cb);
    ctx.rotate_ms = now;
    ctx.rotate_state = 1;
    login("account: deleting old EOS device id for new identity (name='%s' old_id='%s')", nm, ctx.rotate_old_id);
    set_last_action("Creating new account %s ...", nm);
}

void update_account_rotation(double now) {
    const bool inroom = g_bridge_frame.room_inroom != 0;
    if (inroom && ctx.prev_room_inroom == 0) {
        ctx.account_fresh = false;
        ctx.want_rotate_after_leave = false;
        if (ctx.rotate_state != 0) {
            login("account: entered room while rotate_state=%d; aborting rotation", ctx.rotate_state);
            ctx.rotate_state = 0;
        }
    } else if (!inroom && ctx.prev_room_inroom != 0) {
        ctx.leave_seen_ms = now;
        ctx.want_rotate_after_leave = g_mod_state.new_account_rejoin;
        ctx.account_fresh = false;
        login("account: left room; scheduling new account for next rejoin");
    }
    ctx.prev_room_inroom = inroom ? 1 : 0;

    if (ctx.rotate_state == 1) {
        int res = __atomic_load_n(&g_eos_delete_result, __ATOMIC_ACQUIRE);
        if (res != -999) {
            if (res == 0) {
                void* rooms = static_obj(ctx.f_rooms_inst);
                if (!inroom && rooms && ctx.m_rooms_login) {
                    invoke(ctx.m_rooms_login, rooms, nullptr, "RoomManager.Login");
                    ctx.rotate_state = 2;
                    ctx.rotate_ms = now;
                    login("account: device id deleted; re-login started");
                    return;
                }
                login("account: cannot relogin (inroom=%d rooms=%p login=%p)", (int)inroom, rooms, ctx.m_rooms_login);
            } else {
                login("account: DeleteDeviceId result=%d; name-only identity change", res);
                set_last_action("New name: %s", ctx.rotate_name);
            }
            ctx.rotate_state = 0;
            ctx.account_fresh = true;
            ctx.want_rotate_after_leave = false;
        } else if (now - ctx.rotate_ms > 6000.0) {
            login("account: DeleteDeviceId timeout; name-only identity change");
            set_last_action("New name: %s (rotate timeout)", ctx.rotate_name);
            ctx.rotate_state = 0;
            ctx.account_fresh = true;
            ctx.want_rotate_after_leave = false;
        }
        return;
    }
    if (ctx.rotate_state == 2) {
        char cur[96] = {};
        get_local_id(cur, sizeof(cur));
        if (cur[0] && strcmp(cur, ctx.rotate_old_id) != 0) {
            login("account: NEW ACCOUNT READY name='%s' id='%s' (old='%s')", ctx.rotate_name, cur, ctx.rotate_old_id);
            set_last_action("New account: %s", ctx.rotate_name);
            ctx.rotate_state = 0;
            ctx.account_fresh = true;
            ctx.want_rotate_after_leave = false;
        } else if (now - ctx.rotate_ms > 12000.0) {
            login("account: relogin timeout; id='%s' old='%s' name='%s'", cur, ctx.rotate_old_id, ctx.rotate_name);
            set_last_action("New name: %s (relogin timeout)", ctx.rotate_name);
            ctx.rotate_state = 0;
            ctx.account_fresh = true;
            ctx.want_rotate_after_leave = false;
        }
        return;
    }

    if (!g_mod_state.new_account_rejoin) {
        ctx.want_rotate_after_leave = false;
        return;
    }
    if (inroom || ctx.account_fresh) return;

    const bool join_req = (g_mod_state.req_join_code != 0) || (g_mod_state.req_join_random != 0);
    bool start = false;
    if (join_req) {
        if (ctx.join_wait_since == 0.0) ctx.join_wait_since = now;
        if (now - ctx.join_wait_since > 4000.0) {
            ctx.account_fresh = true;
            ctx.join_wait_since = 0.0;
            return;
        }
        start = true;
    } else {
        ctx.join_wait_since = 0.0;
        if (ctx.want_rotate_after_leave) start = true;
    }
    if (!start) return;

    void* rooms = static_obj(ctx.f_rooms_inst);
    bool busy = read_room_bool(rooms, ctx.m_rooms_busy, "RoomManager.get_Busy");
    bool logged = read_room_bool(rooms, ctx.m_rooms_loggedin, "RoomManager.get_LoggedIn");
    const char* st = g_bridge_frame.room_status;
    bool transitioning = st && (strstr(st, "JOIN") || strstr(st, "SEARCH") || strstr(st, "CONNECT") || strstr(st, "LEAV"));
    if (busy || transitioning || (rooms && ctx.m_rooms_loggedin && !logged)) return;
    begin_account_rotation(now);
}

void update_room_tuning() {
    void* rooms = static_obj(ctx.f_rooms_inst);
    if (!rooms || (uintptr_t)rooms < 0x1000) return;
    if (!ctx.f_rooms_small || !ctx.f_rooms_tiny || !ctx.f_rooms_gather_every ||
        !ctx.f_rooms_gather_after || !ctx.f_rooms_gather_notice) return;
    if (!ctx.room_tuning_init) {
        g_mod_state.room_small = field_i32(rooms, ctx.f_rooms_small);
        g_mod_state.room_tiny = field_i32(rooms, ctx.f_rooms_tiny);
        g_mod_state.room_gather_every = field_f32(rooms, ctx.f_rooms_gather_every);
        g_mod_state.room_gather_after = field_f32(rooms, ctx.f_rooms_gather_after);
        g_mod_state.room_gather_notice = field_f32(rooms, ctx.f_rooms_gather_notice);
        ctx.room_tuning_init = true;
        login("room2.9 init: small=%d tiny=%d gatherEvery=%.2f gatherAfter=%.2f gatherNotice=%.2f",
              g_mod_state.room_small, g_mod_state.room_tiny, g_mod_state.room_gather_every,
              g_mod_state.room_gather_after, g_mod_state.room_gather_notice);
        return;
    }
    const int sm = std::max(0, std::min(64, g_mod_state.room_small));
    const int ty = std::max(0, std::min(64, g_mod_state.room_tiny));
    const float ge = std::max(0.0f, std::min(3600.0f, g_mod_state.room_gather_every));
    const float ga = std::max(0.0f, std::min(600.0f, g_mod_state.room_gather_after));
    const float gn = std::max(0.0f, std::min(600.0f, g_mod_state.room_gather_notice));
    if (field_i32(rooms, ctx.f_rooms_small) != sm) set_field_i32(rooms, ctx.f_rooms_small, sm);
    if (field_i32(rooms, ctx.f_rooms_tiny) != ty) set_field_i32(rooms, ctx.f_rooms_tiny, ty);
    if (fabsf(field_f32(rooms, ctx.f_rooms_gather_every) - ge) > 0.001f) set_field_f32(rooms, ctx.f_rooms_gather_every, ge);
    if (fabsf(field_f32(rooms, ctx.f_rooms_gather_after) - ga) > 0.001f) set_field_f32(rooms, ctx.f_rooms_gather_after, ga);
    if (fabsf(field_f32(rooms, ctx.f_rooms_gather_notice) - gn) > 0.001f) set_field_f32(rooms, ctx.f_rooms_gather_notice, gn);
}

void update_crew_tuning() {
    void* pn = static_obj(ctx.f_pn_inst);
    if (!pn || (uintptr_t)pn < 0x1000) return;
    if (!ctx.f_pn_max_crew || !ctx.f_pn_stranger_time) return;
    if (!ctx.crew_tuning_init) {
        g_mod_state.pn_max_crew = field_i32(pn, ctx.f_pn_max_crew);
        g_mod_state.pn_stranger_time = field_f32(pn, ctx.f_pn_stranger_time);
        ctx.crew_tuning_init = true;
        login("crew2.9 init: maxCrew=%d strangerTime=%.2f", g_mod_state.pn_max_crew, g_mod_state.pn_stranger_time);
        return;
    }
    const int mc = std::max(0, std::min(64, g_mod_state.pn_max_crew));
    const float st = std::max(0.0f, std::min(600.0f, g_mod_state.pn_stranger_time));
    if (field_i32(pn, ctx.f_pn_max_crew) != mc) set_field_i32(pn, ctx.f_pn_max_crew, mc);
    if (fabsf(field_f32(pn, ctx.f_pn_stranger_time) - st) > 0.001f) set_field_f32(pn, ctx.f_pn_stranger_time, st);
}

void update_loudness() {
    if (!ctx.m_loud_get_game && !ctx.m_loud_set_game) return;
    if (!ctx.loudness_init) {
        float gv = 1.0f, mv = 1.0f;
        if (ctx.m_loud_get_game) {
            void* r = invoke(ctx.m_loud_get_game, nullptr, nullptr, "Loudness.get_GameVolume");
            if (r) gv = read_f32_boxed(r);
        }
        if (ctx.m_loud_get_mix) {
            void* r = invoke(ctx.m_loud_get_mix, nullptr, nullptr, "Loudness.get_Mix");
            if (r) mv = read_f32_boxed(r);
        }
        gv = std::max(0.0f, std::min(1.0f, gv));
        mv = std::max(0.0f, std::min(1.0f, mv));
        g_mod_state.loudness_game = gv * 100.0f;
        g_mod_state.loudness_mix = mv * 100.0f;
        ctx.last_loud_game = gv;
        ctx.last_loud_mix = mv;
        ctx.loudness_init = true;
        login("loudness2.9 init: game=%.2f mix=%.2f", gv, mv);
        return;
    }
    const float gv = std::max(0.0f, std::min(1.0f, g_mod_state.loudness_game / 100.0f));
    if (ctx.m_loud_set_game && fabsf(gv - ctx.last_loud_game) > 0.001f) {
        ctx.last_loud_game = gv;
        void* args[1] = { (void*)&gv };
        invoke(ctx.m_loud_set_game, nullptr, args, "Loudness.set_GameVolume");
        set_last_action("2.9 Loudness game volume %.0f%%", (double)gv * 100.0);
    }
    const float mv = std::max(0.0f, std::min(1.0f, g_mod_state.loudness_mix / 100.0f));
    if (ctx.m_loud_set_mix && fabsf(mv - ctx.last_loud_mix) > 0.001f) {
        ctx.last_loud_mix = mv;
        void* args[1] = { (void*)&mv };
        invoke(ctx.m_loud_set_mix, nullptr, args, "Loudness.set_Mix");
        set_last_action("2.9 Loudness extra mix %.0f%%", (double)mv * 100.0);
    }
}

void restore_badge_spoof_state() {
    if (ctx.spoof_mine_saved && ctx.f_badges_mine) {
        set_static_obj(ctx.f_badges_mine, ctx.spoof_mine_orig);
    }
    ctx.spoof_mine_saved = false;
    ctx.spoof_mine_orig = nullptr;
    ctx.spoof_mine_active = nullptr;
    ctx.spoof_real_badge_saved = false;
    ctx.spoof_real_badge = 0;
    if (ctx.spoof_myid_saved && ctx.spoof_myid_created && ctx.f_badges_myid) {
        set_static_obj(ctx.f_badges_myid, ctx.spoof_myid_orig);
    }
    ctx.spoof_myid_saved = false;
    ctx.spoof_myid_orig = nullptr;
    ctx.spoof_myid_created = false;
    ctx.spoof_myid_value[0] = 0;
    if (ctx.spoof_crew_obj && ctx.spoof_crew_have_orig) {
        void* rules = ctx.f_rules_inst ? static_obj(ctx.f_rules_inst) : nullptr;
        if (!rules || !ctx.f_rules_crew || field_obj(rules, ctx.f_rules_crew) != ctx.spoof_crew_obj) {
            ctx.spoof_crew_obj = nullptr;
            ctx.spoof_crew_have_orig = false;
            ctx.spoof_crew_added = false;
            ctx.spoof_crew_index = -1;
            ctx.spoof_local_id[0] = 0;
            ctx.spoof_applied_badge = -2;
            return;
        }
        void* crew = ctx.spoof_crew_obj;
        void* ids = field_obj(crew, find_obj_field(crew, "ids"));
        void* kinds = field_obj(crew, find_obj_field(crew, "kinds"));
        if (ids && kinds) {
            if (ctx.spoof_crew_added) {
                int idx = list_str_index_of(ids, ctx.spoof_local_id);
                int probe = 0;
                if (idx >= 0 && list_i32_get(kinds, idx, &probe)) {
                    list_remove_at(kinds, idx);
                    list_remove_at(ids, idx);
                }
            } else if (ctx.spoof_crew_index >= 0) {
                list_i32_set(kinds, ctx.spoof_crew_index, ctx.spoof_crew_orig_kind);
            }
        }
    }
    ctx.spoof_crew_obj = nullptr;
    ctx.spoof_crew_have_orig = false;
    ctx.spoof_crew_added = false;
    ctx.spoof_crew_index = -1;
    ctx.spoof_local_id[0] = 0;
    ctx.spoof_applied_badge = -2;
}

void apply_badge_spoof(int badge, const char* local_id) {
    if (ctx.f_badges_mine && ctx.m_badges_make_held) {
        if (!ctx.spoof_mine_saved) {
            ctx.spoof_mine_orig = static_obj(ctx.f_badges_mine);
            ctx.spoof_mine_saved = true;
            ctx.spoof_real_badge = ctx.spoof_mine_orig
                ? *(int*)((char*)ctx.spoof_mine_orig + 0x10) : 0;
            ctx.spoof_real_badge_saved = true;
        }
        if (!ctx.spoof_myid_saved && ctx.f_badges_myid) {
            void* cur = static_obj(ctx.f_badges_myid);
            ctx.spoof_myid_orig = cur;
            ctx.spoof_myid_saved = true;
            if (!cur && api.string_new && local_id && local_id[0]) {
                void* sid = api.string_new(local_id);
                if (sid) {
                    set_static_obj(ctx.f_badges_myid, sid);
                    ctx.spoof_myid_created = true;
                    snprintf(ctx.spoof_myid_value, sizeof(ctx.spoof_myid_value), "%s", local_id);
                }
            }
        } else if (ctx.spoof_myid_created && ctx.f_badges_myid && local_id &&
                   strcmp(ctx.spoof_myid_value, local_id) != 0 && api.string_new) {
            void* sid = api.string_new(local_id);
            if (sid) {
                set_static_obj(ctx.f_badges_myid, sid);
                snprintf(ctx.spoof_myid_value, sizeof(ctx.spoof_myid_value), "%s", local_id);
                login("badge spoof: myId updated to '%s'", local_id);
            }
        }
        if (ctx.spoof_applied_badge != badge || !ctx.spoof_mine_active ||
            static_obj(ctx.f_badges_mine) != ctx.spoof_mine_active) {
            int kind = badge;
            void* args[3] = { &kind, nullptr, nullptr };
            void* held = invoke(ctx.m_badges_make_held, nullptr, args, "Badges.makeHeld");
            if (held) {
                set_static_obj(ctx.f_badges_mine, held);
                ctx.spoof_mine_active = held;
                login("badge spoof: mine badge=%d held=%p", badge, held);
            } else {
                login("badge spoof: Badges.makeHeld failed");
            }
        }
    }
    if (ctx.f_rules_inst && ctx.m_rules_get_crew && local_id && local_id[0]) {
        void* rules = static_obj(ctx.f_rules_inst);
        if (!rules || (uintptr_t)rules < 0x1000) return;
        void* crew = invoke(ctx.m_rules_get_crew, rules, nullptr, "SessionRules.Mods");
        if (!crew || (uintptr_t)crew < 0x1000) return;
        void* ids = field_obj(crew, find_obj_field(crew, "ids"));
        void* kinds = field_obj(crew, find_obj_field(crew, "kinds"));
        if (!ids || !kinds) return;
        if (ctx.spoof_crew_obj == crew && ctx.spoof_local_id[0] &&
            strcmp(ctx.spoof_local_id, local_id) != 0) {
            // EOS identity rotated while the badge spoof stayed on: undo the
            // entry recorded for the old local id before adding the new one.
            int old_idx = list_str_index_of(ids, ctx.spoof_local_id);
            if (old_idx >= 0) {
                if (ctx.spoof_crew_added) {
                    list_remove_at(kinds, old_idx);
                    list_remove_at(ids, old_idx);
                } else if (old_idx == ctx.spoof_crew_index) {
                    list_i32_set(kinds, old_idx, ctx.spoof_crew_orig_kind);
                }
            }
            ctx.spoof_crew_have_orig = false;
            ctx.spoof_crew_added = false;
            ctx.spoof_crew_index = -1;
            snprintf(ctx.spoof_local_id, sizeof(ctx.spoof_local_id), "%s", local_id);
        }
        if (ctx.spoof_crew_obj != crew) {
            ctx.spoof_crew_obj = crew;
            ctx.spoof_crew_have_orig = false;
            ctx.spoof_crew_added = false;
            ctx.spoof_crew_index = -1;
            snprintf(ctx.spoof_local_id, sizeof(ctx.spoof_local_id), "%s", local_id);
        }
        int idx = list_str_index_of(ids, local_id);
        if (!ctx.spoof_crew_have_orig) {
            if (idx >= 0) {
                int orig = 0;
                list_i32_get(kinds, idx, &orig);
                ctx.spoof_crew_have_orig = true;
                ctx.spoof_crew_added = false;
                ctx.spoof_crew_index = idx;
                ctx.spoof_crew_orig_kind = orig;
            } else {
                list_str_add(ids, local_id);
                list_i32_add(kinds, badge);
                ctx.spoof_crew_have_orig = true;
                ctx.spoof_crew_added = true;
                ctx.spoof_crew_index = list_str_index_of(ids, local_id);
                login("badge spoof: added local id to Crew at %d", ctx.spoof_crew_index);
                idx = ctx.spoof_crew_index;
            }
        }
        if (idx < 0) {
            list_str_add(ids, local_id);
            list_i32_add(kinds, badge);
            idx = list_str_index_of(ids, local_id);
            if (idx >= 0) { ctx.spoof_crew_added = true; ctx.spoof_crew_index = idx; }
        }
        if (idx >= 0) {
            if (!list_i32_set(kinds, idx, badge)) list_i32_add(kinds, badge);
            ctx.spoof_crew_index = idx;
        }
    }
}

void update_badge_spoof(double now) {
    int desired = g_mod_state.badge_spoof;
    if (desired > 9) desired = 9;
    if (desired < 0) {
        if (ctx.spoof_applied_badge != -2) {
            restore_badge_spoof_state();
            login("badge spoof: off (restored)");
            set_last_action("Local badge spoof OFF");
        }
        g_bridge_frame.local_badge_spoof = -1;
        if (ctx.m_badges_get_mine) g_bridge_frame.local_badge = local_badge_kind();
        return;
    }
    if (now - ctx.last_badge_spoof_ms < 250.0 && ctx.spoof_applied_badge == desired) return;
    ctx.last_badge_spoof_ms = now;
    char local_id[96] = {};
    get_local_id(local_id, sizeof(local_id));
    if (!local_id[0]) return;
    if (ctx.spoof_applied_badge != desired) ctx.spoof_mine_active = nullptr;
    apply_badge_spoof(desired, local_id);
    if (ctx.spoof_applied_badge != desired) {
        ctx.spoof_applied_badge = desired;
        set_last_action("Local badge spoof: rank %d", desired);
        login("badge spoof: local badge=%d id='%s'", desired, local_id);
    }
    g_bridge_frame.local_badge_spoof = desired;
}

void update_misc_mods() {
    auto& f = g_bridge_frame;
    const double now = now_ms();
    update_staff_unlock();
    update_account_rotation(now);
    update_room_tuning();
    update_crew_tuning();
    update_loudness();
    update_badge_spoof(now);
    char tmp[96] = {};
    auto make_il2cpp_str = [](const char* s) -> void* {
        return (api.string_new && s && s[0]) ? api.string_new(s) : nullptr;
    };

    // ---------------- God mode / flight ----------------
    if (g_mod_state.req_god == 1) {
        g_mod_state.req_god = 0;
        const bool wasOn = f.god_on;
        const char* msg = "";
        if (ctx.m_god_toggle) {
            void* r = invoke(ctx.m_god_toggle, nullptr, nullptr, "GodMode.Toggle");
            msg = result_text(r, tmp, sizeof(tmp));
            if (msg[0]) set_last_action("God: %s", msg);
        }
        // Refresh On and bypass rank gating if Toggle refused: set the backing
        // field directly and broadcast GodMode.Tell(1) over the packet channel.
        bool on = false;
        if (ctx.m_god_get_on) {
            void* r = invoke(ctx.m_god_get_on, nullptr, nullptr, "GodMode.get_On");
            if (r) on = read_bool_boxed(r);
        }
        if (!on && !wasOn) {
            if (ctx.f_god_on_backing) {
                set_static_u8(ctx.f_god_on_backing, 1);
                on = true;
                if (ctx.m_god_tell) { uint8_t tv = 1; void* args[1] = { &tv }; invoke(ctx.m_god_tell, nullptr, args, "GodMode.Tell"); }
                set_last_action("God mode forced ON");
            }
        }
        f.god_on = on;
    } else if (ctx.m_god_get_on) {
        void* r = invoke(ctx.m_god_get_on, nullptr, nullptr, "GodMode.get_On");
        if (r) f.god_on = read_bool_boxed(r);
    }
    if (g_mod_state.req_fly == 1) {
        g_mod_state.req_fly = 0;
        if (g_mod_state.feature_fly) {
            const char* msg = "";
            if (ctx.m_mt_fly) {
                void* r = invoke(ctx.m_mt_fly, nullptr, nullptr, "ModTools.Fly");
                msg = result_text(r, tmp, sizeof(tmp));
            }
            bool nowFlying = false;
            if (ctx.m_mt_get_flying) {
                void* r = invoke(ctx.m_mt_get_flying, nullptr, nullptr, "ModTools.get_Flying");
                if (r) nowFlying = read_bool_boxed(r);
            }
            if (!nowFlying && ctx.f_mt_flying_backing) {
                set_static_u8(ctx.f_mt_flying_backing, 1);
                if (ctx.m_mt_body && ctx.m_rb_set_gravity) {
                    void* body = invoke(ctx.m_mt_body, nullptr, nullptr, "ModTools.Body");
                    if (body) { bool ug = false; void* a[1] = { &ug }; invoke(ctx.m_rb_set_gravity, body, a, "Rigidbody.set_useGravity(false)"); }
                }
                nowFlying = true;
                set_last_action("Fly forced ON");
            } else if (msg[0]) {
                set_last_action("Fly: %s", msg);
            } else {
                set_last_action("Flying ON");
            }
            f.flying_on = nowFlying;
        } else {
            if (ctx.m_mt_stop) invoke(ctx.m_mt_stop, nullptr, nullptr, "ModTools.Stop");
            if (ctx.f_mt_flying_backing) set_static_u8(ctx.f_mt_flying_backing, 0);
            if (ctx.m_mt_body && ctx.m_rb_set_gravity) {
                void* body = invoke(ctx.m_mt_body, nullptr, nullptr, "ModTools.Body");
                if (body) { bool ug = true; void* a[1] = { &ug }; invoke(ctx.m_rb_set_gravity, body, a, "Rigidbody.set_useGravity(true)"); }
            }
            f.flying_on = false;
            set_last_action("Fly stopped");
        }
    } else if (ctx.m_mt_get_flying) {
        void* r = invoke(ctx.m_mt_get_flying, nullptr, nullptr, "ModTools.get_Flying");
        if (r) f.flying_on = read_bool_boxed(r);
    }
    void* mt = static_obj(ctx.f_modtools_inst);
    if (mt) {
        set_field_f32(mt, ctx.f_modtools_flyspeed, std::max(1.0f, g_mod_state.fly_speed));
        set_field_f32(mt, ctx.f_modtools_fastspeed, std::max(1.0f, g_mod_state.fly_speed * 1.6f));
        set_field_f32(mt, ctx.f_modtools_reach, std::max(2.0f, g_mod_state.reach));
    }

    // ---------------- Movement (GorillaLocomotion.Player) ----------------
    {
        void* pl = static_obj(ctx.f_player_inst);
        if (pl && ctx.f_pl_vel_limit) {
            if (!ctx.have_pl_orig) {
                float vl = field_f32(pl, ctx.f_pl_vel_limit);
                float mj = field_f32(pl, ctx.f_pl_max_jump);
                float jm = field_f32(pl, ctx.f_pl_jump_mult);
                float ma = field_f32(pl, ctx.f_pl_max_arm);
                if (vl > 0.01f && mj > 0.01f) {
                    ctx.orig_vel_limit = vl; ctx.orig_max_jump = mj;
                    ctx.orig_jump_mult = jm > 0.01f ? jm : 1.0f;
                    ctx.orig_max_arm = ma > 0.01f ? ma : 1.0f;
                    ctx.have_pl_orig = true;
                    login("movement orig: vel=%.2f jump=%.2f jmult=%.2f arm=%.2f", vl, mj, jm, ma);
                    // One-time write/readback self-test so logcat proves field_set_value works.
                    set_field_f32(pl, ctx.f_pl_vel_limit, ctx.orig_vel_limit * 2.0f);
                    float rb = field_f32(pl, ctx.f_pl_vel_limit);
                    set_field_f32(pl, ctx.f_pl_vel_limit, ctx.orig_vel_limit);
                    login("movement field_set test: wrote %.3f readback %.3f (expect %.3f)",
                          ctx.orig_vel_limit * 2.0f, rb, ctx.orig_vel_limit * 2.0f);
                }
            }
            if (ctx.have_pl_orig) {
                const float sm = std::max(1.0f, std::min(5.0f, g_mod_state.speed_mult));
                const float jm = std::max(1.0f, std::min(5.0f, g_mod_state.jump_mult));
                const float la = std::max(1.0f, std::min(3.0f, g_mod_state.long_arms));
                set_field_f32(pl, ctx.f_pl_vel_limit, ctx.orig_vel_limit * sm);
                set_field_f32(pl, ctx.f_pl_max_jump, ctx.orig_max_jump * jm);
                set_field_f32(pl, ctx.f_pl_jump_mult, ctx.orig_jump_mult * jm);
                set_field_f32(pl, ctx.f_pl_max_arm, ctx.orig_max_arm * la);
                static int mv_logs = 0;
                if ((mv_logs++ % 720) == 0) {
                    login("move apply: mult spd=%.2f jump=%.2f arm=%.2f -> readback vel=%.3f jump=%.3f jmult=%.3f arm=%.3f",
                          sm, jm, la,
                          field_f32(pl, ctx.f_pl_vel_limit), field_f32(pl, ctx.f_pl_max_jump),
                          field_f32(pl, ctx.f_pl_jump_mult), field_f32(pl, ctx.f_pl_max_arm));
                }
            }
        }
    }

    // ---------------- Survival / score ----------------
    {
        void* wn = static_obj(ctx.f_wn_inst);
        auto do_heal = [&](bool force) -> bool {
            if (!wn) return false;
            float mh = field_f32(wn, ctx.f_wn_maxhealth);
            if (mh <= 1.0f) mh = 100.0f;
            if (force || field_f32(wn, ctx.f_wn_health) < mh - 0.5f) {
                set_field_f32(wn, ctx.f_wn_health, mh);
                if (ctx.m_wn_heal) { float amt = 10000.0f; void* args[1] = { &amt }; invoke(ctx.m_wn_heal, wn, args, "WarNet.Heal"); }
                return true;
            }
            return false;
        };
        if (g_mod_state.req_heal_full == 1) {
            g_mod_state.req_heal_full = 0;
            if (do_heal(true)) set_last_action("Healed to full HP");
            else set_last_action("Heal failed: WarNet missing");
        }
        if (g_mod_state.req_mend == 1) {
            g_mod_state.req_mend = 0;
            if (wn && ctx.m_wn_mend) {
                invoke(ctx.m_wn_mend, wn, nullptr, "WarNet.Mend");
                do_heal(true);
                set_last_action("Mend / revive called");
            } else set_last_action("WarNet.Mend unavailable");
        }
        if (g_mod_state.auto_heal && wn && (now - ctx.last_heal_ms) >= 300.0) {
            ctx.last_heal_ms = now;
            do_heal(false);
        }
        if (g_mod_state.req_add_kills) {
            int add = g_mod_state.req_add_kills;
            g_mod_state.req_add_kills = 0;
            if (wn && ctx.f_wn_kills) {
                int nv = field_i32(wn, ctx.f_wn_kills) + add;
                set_field_i32(wn, ctx.f_wn_kills, nv);
                set_last_action("Kills -> %d (+%d)", nv, add);
            } else set_last_action("Kills field unavailable");
        }
        if (g_mod_state.req_reset_deaths == 1) {
            g_mod_state.req_reset_deaths = 0;
            if (wn && ctx.f_wn_deaths) {
                set_field_i32(wn, ctx.f_wn_deaths, 0);
                set_last_action("Deaths -> 0");
            } else set_last_action("Deaths field unavailable");
        }
        if (g_mod_state.req_team >= 0) {
            int team = g_mod_state.req_team;
            g_mod_state.req_team = -1;
            void* teams = static_obj(ctx.f_teams_inst);
            if (teams && ctx.m_teams_choose) {
                void* args[1] = { &team };
                invoke(ctx.m_teams_choose, teams, args, "Teams.Choose");
                set_last_action("Teams.Choose(%d)", team);
            } else set_last_action("Teams.Choose unavailable");
        }
    }

    // ---------------- Held gun mods ----------------
    void* gun = get_held_gun();
    if (gun) {
        int slot = ctx.last_gun_slot;
        if (ctx.last_gun != gun) {
            slot = -1;
            for (int i = 0; i < 24; i++) {
                if (ctx.guns[i].valid && ctx.guns[i].gun == gun) { slot = i; break; }
            }
            if (slot < 0) {
                for (int i = 0; i < 24; i++) {
                    if (!ctx.guns[i].valid) {
                        Ctx::GunOrig& g = ctx.guns[i];
                        g.gun = gun;
                        g.damage = field_f32(gun, ctx.f_gun_damage);
                        g.spread = field_f32(gun, ctx.f_gun_spread);
                        g.firerate = field_f32(gun, ctx.f_gun_firerate);
                        g.kickback = field_f32(gun, ctx.f_gun_kickback);
                        g.kickup = field_f32(gun, ctx.f_gun_kickup);
                        g.range = field_f32(gun, ctx.f_gun_range);
                        g.push = field_f32(gun, ctx.f_gun_push);
                        g.pellets = ctx.f_gun_pellets ? field_i32(gun, ctx.f_gun_pellets) : 1;
                        if (g.pellets < 1) g.pellets = 1;
                        g.action = ctx.f_gun_action ? field_i32(gun, ctx.f_gun_action) : 1;
                        g.muzzle = ctx.f_gun_muzzle ? field_obj(gun, ctx.f_gun_muzzle) : nullptr;
                        g.have_muzzle_local = g.muzzle && get_local_rotation(g.muzzle, &g.muzzle_local);
                        g.valid = true;
                        slot = i;
                        login("gun: cached orig #%d dmg=%.1f spread=%.3f rate=%.3f range=%.1f push=%.1f pellets=%d",
                              i, g.damage, g.spread, g.firerate, g.range, g.push, g.pellets);
                        break;
                    }
                }
            }
            ctx.last_gun = gun;
            ctx.last_gun_slot = slot;
            ctx.gun_name[0] = 0;
            void* title = ctx.f_gun_title ? field_obj(gun, ctx.f_gun_title) : nullptr;
            if (title) read_string(title, ctx.gun_name, sizeof(ctx.gun_name));
            set_last_action("Holding %s", ctx.gun_name[0] ? ctx.gun_name : "gun");
        }
        if (slot >= 0) {
            const Ctx::GunOrig& g = ctx.guns[slot];
            const float dmgMult = std::max(0.1f, std::min(100.0f, g_mod_state.damage_mult));
            const float rfDelay = std::max(0.010f, std::min(0.500f, g_mod_state.rapid_delay));
            const float rangeMult = std::max(1.0f, std::min(10.0f, g_mod_state.gun_range_mult));
            const float pushMult = std::max(1.0f, std::min(20.0f, g_mod_state.gun_push_mult));
            const int extraPel = std::max(0, std::min(20, g_mod_state.extra_pellets));
            if (g.damage > 0.0f) set_field_f32(gun, ctx.f_gun_damage, g.damage * dmgMult);
            set_field_f32(gun, ctx.f_gun_spread, g_mod_state.no_spread ? 0.0f : g.spread);
            // Static analysis of Gun.Pull: Semi/Revolver use arg1 (trigger
            // press edge) while Auto (action==1) uses arg2 (trigger held).
            // Temporarily turning rapid-fire guns into action Auto makes
            // semi-auto/pump/bolt weapons fire continuously while the
            // trigger is held, instead of requiring repeated trigger pulls.
            // nextShot = Time.time + 60 / fireRate, so rapid fire also raises
            // fireRate and zeroes nextShot every tick for full-auto cadence.
            if (ctx.f_gun_action)
                set_field_i32(gun, ctx.f_gun_action, g_mod_state.rapid_fire ? 1 : g.action);
            if (g.firerate > 0.0f)
                set_field_f32(gun, ctx.f_gun_firerate,
                              g_mod_state.rapid_fire ? std::max(g.firerate, 60.0f / rfDelay) : g.firerate);
            set_field_f32(gun, ctx.f_gun_kickback, g_mod_state.no_recoil ? 0.0f : g.kickback);
            set_field_f32(gun, ctx.f_gun_kickup, g_mod_state.no_recoil ? 0.0f : g.kickup);
            if (ctx.f_gun_range && g.range > 0.01f) set_field_f32(gun, ctx.f_gun_range, g.range * rangeMult);
            if (ctx.f_gun_push) set_field_f32(gun, ctx.f_gun_push, g.push * pushMult);
            if (ctx.f_gun_pellets) set_field_i32(gun, ctx.f_gun_pellets, g.pellets + extraPel);
            if (g_mod_state.infinite_ammo && ctx.f_gun_rounds && ctx.f_gun_capacity) {
                int cap = field_i32(gun, ctx.f_gun_capacity);
                if (cap > 0 && field_i32(gun, ctx.f_gun_rounds) != cap) {
                    set_field_i32(gun, ctx.f_gun_rounds, cap);
                    if (ctx.f_gun_chamber) set_field_i32(gun, ctx.f_gun_chamber, 1);
                }
            }
            if (g_mod_state.req_refill == 1) {
                g_mod_state.req_refill = 0;
                if (ctx.m_gun_refill) {
                    invoke(ctx.m_gun_refill, gun, nullptr, "Gun.Refill");
                    set_last_action("Refilled %s", ctx.gun_name[0] ? ctx.gun_name : "gun");
                } else set_last_action("Gun.Refill unavailable");
            }
            if (g_mod_state.rapid_fire && ctx.f_gun_nextshot) {
                set_field_f32(gun, ctx.f_gun_nextshot, 0.0f);
            }
        }
    } else if (g_mod_state.req_refill == 1) {
        g_mod_state.req_refill = 0;
        set_last_action("Refill: no gun in hand");
    }

    // ---------------- Remote target helpers ----------------
    const auto& bf = g_bridge_frame;
    int n_targets = bf.target_count;
    if (g_mod_state.op_target >= n_targets) g_mod_state.op_target = n_targets > 0 ? n_targets - 1 : 0;
    if (g_mod_state.op_target < 0) g_mod_state.op_target = 0;

    // 2.9 targets run FairPlay hit checks inside WarNet.TakeHit. A direct
    // WarNet.Damage packet is dropped as "aim" if a non-headshot hit is over
    // the 135/300 damage cap, and as "rapid" after ~31 hits/second from one
    // sender. Route every remote damage feature through one packet helper
    // with headshot=true (allowed at any damage value) and keep damaging
    // loops at safe cadences. Cosmetic/local-only Blast/Fry/Smite calls are
    // not used as damage: they never hurt the remote victim.
    auto hit_target = [&](const WarrrEspTarget& t, float amount, const char* tag) -> bool {
        if (!ctx.m_wn_damage || !t.id[0]) return false;
        void* vid = make_il2cpp_str(t.id);
        if (!vid) return false;
        float amt = std::max(1.0f, std::min(100000.0f, amount));
        WarrrVec3 impulse{0.0f, 0.0f, 0.0f};
        bool hs = true;
        bool heavy = true;
        void* args[5] = { vid, &amt, &impulse, &hs, &heavy };
        invoke(ctx.m_wn_damage, nullptr, args, tag);
        return true;
    };
    auto op_damage_all = [&]() -> int {
        if (!ctx.m_wn_damage) return -1;
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            if (hit_target(bf.targets[i], g_mod_state.op_damage, "WarNet.Damage(all)")) sent++;
        }
        return sent;
    };
    auto op_smite_all = [&]() -> int {
        if (!ctx.m_smite_call && !ctx.m_wn_damage) return -1;
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            const WarrrEspTarget& t = bf.targets[i];
            if (!t.id[0]) continue;
            if (ctx.m_smite_call) {
                void* id = make_il2cpp_str(t.id);
                if (id) {
                    void* args[1] = { id };
                    invoke(ctx.m_smite_call, nullptr, args, "Smite.Call(all)");
                }
            }
            if (hit_target(t, g_mod_state.op_damage, "WarNet.Damage(smite)")) sent++;
        }
        return sent;
    };
    auto op_jumpscare_all = [&]() -> int {
        if (!ctx.m_jumpscare_send && !ctx.m_wn_damage) return -1;
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            const WarrrEspTarget& t = bf.targets[i];
            if (!t.id[0]) continue;
            if (ctx.m_jumpscare_send) {
                void* id = make_il2cpp_str(t.id);
                void* nm = make_il2cpp_str(t.name[0] ? t.name : "hack");
                if (id && nm) {
                    void* args[2] = { id, nm };
                    invoke(ctx.m_jumpscare_send, nullptr, args, "Jumpscare.Send(all)");
                }
            }
            if (hit_target(t, g_mod_state.op_damage, "WarNet.Damage(jumpscare)")) sent++;
        }
        return sent;
    };
    auto op_gift_all = [&]() -> int {
        if (!ctx.m_gift_send && !ctx.m_wn_damage) return -1;
        int sent = 0;
        int amount = std::max(1, std::min(99999, g_mod_state.op_gift_amount));
        for (int i = 0; i < n_targets; i++) {
            const WarrrEspTarget& t = bf.targets[i];
            if (!t.id[0]) continue;
            if (ctx.m_gift_send) {
                void* id = make_il2cpp_str(t.id);
                if (id) {
                    void* args[2] = { id, &amount };
                    invoke(ctx.m_gift_send, nullptr, args, "KillGift.Send(all)");
                }
            }
            if (hit_target(t, g_mod_state.op_damage, "WarNet.Damage(gift)")) sent++;
        }
        return sent;
    };
    auto op_blast_all = [&]() -> int {
        if (!ctx.m_wn_damage) return -1;
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            if (hit_target(bf.targets[i], g_mod_state.op_damage, "WarNet.Damage(blast)")) sent++;
        }
        return sent;
    };
    auto op_fry_all = [&]() -> int {
        if (!ctx.m_wn_damage) return -1;
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            if (hit_target(bf.targets[i], g_mod_state.op_damage, "WarNet.Damage(fry)")) sent++;
        }
        return sent;
    };
    auto op_bring_all = [&]() -> int {
        if (!ctx.m_bring) return -1;
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            const WarrrEspTarget& t = bf.targets[i];
            void* id = make_il2cpp_str(t.id);
            void* nm = make_il2cpp_str(t.name[0] ? t.name : "Player");
            if (!id || !nm) continue;
            void* args[2] = { id, nm };
            invoke(ctx.m_bring, nullptr, args, "ModTools.Bring(all)");
            sent++;
        }
        return sent;
    };

    auto report_targets = [&](const char* name, int result, const char* extra) {
        if (result == -1) set_last_action("%s: method unavailable", name);
        else if (result == -2) set_last_action("%s: local id unavailable", name);
        else if (result == 0) set_last_action("%s: no remote players in room", name);
        else set_last_action("%s: %d players%s%s", name, result, extra && extra[0] ? " · " : "", extra ? extra : "");
    };
    auto loop_due = [&](double& last, float interval, double minSec) -> bool {
        const double gap = std::max(minSec, (double)interval) * 1000.0;
        if (now - last < gap) return false;
        last = now;
        return true;
    };

    // ---------------- One-shot OP actions ----------------
    if (g_mod_state.req_damage_all) {
        g_mod_state.req_damage_all = 0;
        snprintf(tmp, sizeof(tmp), "%.0f dmg", g_mod_state.op_damage);
        report_targets("Annihilate", op_damage_all(), tmp);
    }
    if (g_mod_state.req_smite_all) {
        g_mod_state.req_smite_all = 0;
        report_targets("Smite", op_smite_all(), nullptr);
    }
    if (g_mod_state.req_jumpscare_all) {
        g_mod_state.req_jumpscare_all = 0;
        report_targets("Jumpscare", op_jumpscare_all(), nullptr);
    }
    if (g_mod_state.req_gift_kills) {
        g_mod_state.req_gift_kills = 0;
        snprintf(tmp, sizeof(tmp), "gift %d", std::max(1, std::min(99999, g_mod_state.op_gift_amount)));
        report_targets("KillGift", op_gift_all(), tmp);
    }
    if (g_mod_state.req_blast_all) {
        g_mod_state.req_blast_all = 0;
        snprintf(tmp, sizeof(tmp), "r=%.0fm dmg=%.0f", g_mod_state.blast_radius, g_mod_state.op_damage);
        report_targets("Blast", op_blast_all(), tmp);
    }
    if (g_mod_state.req_fry_all) {
        g_mod_state.req_fry_all = 0;
        report_targets("Fry", op_fry_all(), nullptr);
    }
    if (g_mod_state.req_bring_all) {
        g_mod_state.req_bring_all = 0;
        report_targets("Bring all", op_bring_all(), nullptr);
    }
    if (g_mod_state.req_goto_target || g_mod_state.req_bring_target) {
        int which = g_mod_state.req_goto_target ? 1 : 2;
        g_mod_state.req_goto_target = 0; g_mod_state.req_bring_target = 0;
        if (n_targets > 0 && ctx.m_goto && ctx.m_bring) {
            const WarrrEspTarget& t = bf.targets[std::max(0, std::min(g_mod_state.op_target, n_targets - 1))];
            void* id = make_il2cpp_str(t.id);
            void* nm = make_il2cpp_str(t.name[0] ? t.name : "Player");
            if (id && nm) {
                void* args[2] = { id, nm };
                void* r = invoke(which == 1 ? ctx.m_goto : ctx.m_bring, nullptr, args, which == 1 ? "ModTools.GoTo" : "ModTools.Bring");
                const char* msg = result_text(r, tmp, sizeof(tmp));
                set_last_action("%s %s%s%s", which == 1 ? "GoTo" : "Bring", t.name, msg[0] ? " · " : "", msg);
            } else set_last_action("%s: target id unavailable", which == 1 ? "GoTo" : "Bring");
        } else set_last_action("%s: no remote players / ModTools unavailable", which == 1 ? "GoTo" : "Bring");
    }
    if (g_mod_state.req_end_match >= 0) {
        int w = g_mod_state.req_end_match; g_mod_state.req_end_match = -1;
        void* mv = static_obj(ctx.f_mapvote_inst);
        if (mv && ctx.m_map_endmatch) {
            void* args[1] = { &w };
            invoke(ctx.m_map_endmatch, mv, args, "MapVote.EndMatch");
            set_last_action("EndMatch winner=%d", w);
        } else set_last_action("MapVote.EndMatch unavailable");
    }
    if (g_mod_state.req_gm_begin >= 0) {
        int m = g_mod_state.req_gm_begin; g_mod_state.req_gm_begin = -1;
        void* gm = static_obj(ctx.f_gamemodes_inst);
        if (gm && ctx.m_gm_begin) {
            void* args[1] = { &m };
            invoke(ctx.m_gm_begin, gm, args, "GameModes.Begin");
            set_last_action("GameModes.Begin(%d)", m);
        } else set_last_action("GameModes.Begin unavailable");
    }
    if (g_mod_state.req_gm_finish >= 0) {
        int w = g_mod_state.req_gm_finish; g_mod_state.req_gm_finish = -1;
        void* gm = static_obj(ctx.f_gamemodes_inst);
        if (gm && ctx.m_gm_finish) {
            void* args[1] = { &w };
            invoke(ctx.m_gm_finish, gm, args, "GameModes.Finish");
            set_last_action("GameModes.Finish(%d)", w);
        } else set_last_action("GameModes.Finish unavailable");
    }
    if (g_mod_state.req_gm_mode >= 0) {
        int m = g_mod_state.req_gm_mode; g_mod_state.req_gm_mode = -1;
        void* gm = static_obj(ctx.f_gamemodes_inst);
        if (gm && ctx.m_gm_set_mode) {
            void* args[1] = { &m };
            invoke(ctx.m_gm_set_mode, gm, args, "GameModes.set_Mode");
            set_last_action("GameModes.set_Mode(%d)", m);
        } else set_last_action("GameModes.set_Mode unavailable");
    }
    if (g_mod_state.req_gm_winner >= 0) {
        int w = g_mod_state.req_gm_winner; g_mod_state.req_gm_winner = -1;
        void* gm = static_obj(ctx.f_gamemodes_inst);
        if (gm && ctx.m_gm_set_winner) {
            void* args[1] = { &w };
            invoke(ctx.m_gm_set_winner, gm, args, "GameModes.set_Winner");
            set_last_action("GameModes.set_Winner(%d)", w);
        } else set_last_action("GameModes.set_Winner unavailable");
    }
    if (g_mod_state.req_traitor_deal || g_mod_state.req_drop_glock || g_mod_state.req_show_glock) {
        int which = g_mod_state.req_traitor_deal ? 1 : (g_mod_state.req_drop_glock ? 2 : 3);
        g_mod_state.req_traitor_deal = 0; g_mod_state.req_drop_glock = 0; g_mod_state.req_show_glock = 0;
        void* tr = static_obj(ctx.f_traitors_inst);
        void* meth = which == 1 ? ctx.m_tr_deal : (which == 2 ? ctx.m_tr_drop : ctx.m_tr_show);
        if (tr && meth) {
            invoke(meth, tr, nullptr, which == 1 ? "Traitors.Deal" : (which == 2 ? "Traitors.DropGlock" : "Traitors.ShowGlock"));
            set_last_action("Traitors: %s", which == 1 ? "Deal" : (which == 2 ? "DropGlock" : "ShowGlock"));
        } else set_last_action("Traitors action unavailable");
    }

    // ---------------- Chaos loops ----------------
    if (g_mod_state.chaos_jumpscare && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_jumpscare_ms, g_mod_state.chaos_jumpscare_interval, 20.0)) {
        int sent = op_jumpscare_all();
        set_last_action("Jumpscare loop: %d players", sent);
    }
    if (g_mod_state.chaos_smite && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_smite_ms, g_mod_state.chaos_smite_interval, 0.5)) {
        int sent = op_smite_all();
        set_last_action("Smite loop: %d players", sent);
    }
    if (g_mod_state.chaos_fry && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_fry_ms, g_mod_state.chaos_fry_interval, 0.5)) {
        int sent = op_fry_all();
        set_last_action("Fry loop: %d players", sent);
    }
    if (g_mod_state.chaos_gift && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_gift_ms, g_mod_state.chaos_gift_interval, 1.0)) {
        int sent = op_gift_all();
        set_last_action("KillGift loop: %d players", sent);
    }
    if (g_mod_state.chaos_blast && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_blast_ms, g_mod_state.chaos_blast_interval, 1.0)) {
        int sent = op_blast_all();
        set_last_action("Blast loop: %d players", sent);
    }
    if (g_mod_state.chaos_damage && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_damage_ms, g_mod_state.chaos_damage_interval, 0.25)) {
        int sent = op_damage_all();
        set_last_action("Damage loop: %d players · %.0f dmg", sent, (double)g_mod_state.op_damage);
    }
    if (g_mod_state.auto_aura && n_targets > 0 && ctx.m_wn_damage &&
        loop_due(ctx.last_aura_ms, g_mod_state.aura_interval, 0.1)) {
        const float range = std::max(1.0f, std::min(60.0f, g_mod_state.aura_range));
        int sent = 0;
        for (int i = 0; i < n_targets; i++) {
            const WarrrEspTarget& t = bf.targets[i];
            if (!t.id[0]) continue;
            if (g_mod_state.aim_team_check && bf.local_team >= 0 && t.team == bf.local_team) continue;
            float dx = t.center.x - bf.cam_pos.x, dy = t.center.y - bf.cam_pos.y, dz = t.center.z - bf.cam_pos.z;
            if (sqrtf(dx*dx + dy*dy + dz*dz) > range) continue;
            if (hit_target(t, g_mod_state.aura_damage, "WarNet.Damage(aura)")) sent++;
        }
        if (sent > 0) set_last_action("Aura: %d players within %.0fm", sent, range);
    }

    // ---------------- Rocket storm ----------------
    if (g_mod_state.req_rocket_storm) {
        g_mod_state.req_rocket_storm = 0;
        void* rockets = static_obj(ctx.f_rockets_inst);
        if (!rockets || !ctx.m_rockets_spawn) set_last_action("Rocket storm unavailable");
        else if (!f.spawn_has_hit) set_last_action("Rocket storm: aim right hand at a surface");
        else {
            int count = std::max(1, std::min(12, g_mod_state.rocket_storm_count));
            char owner[64] = {};
            get_local_id(owner, sizeof(owner));
            if (!owner[0]) snprintf(owner, sizeof(owner), "local");
            WarrrVec3 up{0.0f, 1.0f, 0.0f};
            WarrrVec3 right = vcross(up, f.spawn_dir);
            if (vlen(right) < 0.05f) right = WarrrVec3{1.0f, 0.0f, 0.0f};
            right = vnorm(right);
            int sent = 0;
            for (int i = 0; i < count; i++) {
                int id = 100 + i;
                bool remote = false;
                float fi = (float)i - (float)(count - 1) * 0.5f;
                WarrrVec3 at = vadd(f.spawn_hit, vadd(vmul(up, 0.08f * (float)i), vmul(right, 0.06f * fi)));
                WarrrVec3 vel = { f.spawn_dir.x * 22.0f + right.x * fi * 1.6f,
                                  f.spawn_dir.y * 22.0f + 2.5f + 0.6f * (float)i,
                                  f.spawn_dir.z * 22.0f + right.z * fi * 1.6f };
                void* args[5] = { &id, api.string_new ? api.string_new(owner) : nullptr, &remote, &at, &vel };
                invoke(ctx.m_rockets_spawn, rockets, args, "Rockets.Spawn(storm)");
                sent++;
            }
            set_last_action("Rocket storm: %d rockets", sent);
        }
    }

    // ---------------- Audio: lower game, keep voices loud ----------------
    // AudioListener.volume scales *all* audio. Remote voice sources are marked
    // ignoreListenerVolume so only in-game SFX/music go quiet; RemotePlayer.
    // VoiceMaster (the game's own voice volume, 0..2) stays high / max.
    {
        float gv = std::max(0.0f, std::min(1.0f, g_mod_state.game_volume / 100.0f));
        const bool gv_changed = fabsf(gv - ctx.last_game_volume) > 0.001f;
        const bool gv_reapply = (gv < 0.999f) && (now - ctx.last_game_volume_ms >= 1000.0);
        if (ctx.m_audio_set_volume && (gv_changed || gv_reapply)) {
            ctx.last_game_volume = gv;
            ctx.last_game_volume_ms = now;
            void* args[1] = { &gv };
            invoke(ctx.m_audio_set_volume, nullptr, args, "AudioListener.set_volume");
            if (gv_changed) set_last_action("In-game audio %.0f%% (voices kept loud)", (double)gv * 100.0);
        }

        float vv = std::max(0.0f, std::min(2.0f, g_mod_state.voice_volume));
        if (ctx.m_voice_set_master && fabsf(vv - ctx.last_voice_volume) > 0.001f) {
            ctx.last_voice_volume = vv;
            void* args[1] = { &vv };
            invoke(ctx.m_voice_set_master, nullptr, args, "RemotePlayer.set_VoiceMaster");
            set_last_action("Voice volume %.2fx", vv);
        }

        const bool want_ignore = (gv < 0.999f) || (vv > 1.001f);
        if (want_ignore && ctx.m_audio_ignore_listener &&
            (now - ctx.last_voice_ignore_ms >= 1000.0)) {
            ctx.last_voice_ignore_ms = now;
            void* pn = static_obj(ctx.f_pn_inst);
            void* players = pn ? field_obj(pn, ctx.f_pn_players) : nullptr;
            bool tv = true;
            int remotes = 0;
            auto mark_src = [&](void* src) {
                if (!src || (uintptr_t)src < 0x1000) return;
                void* a[1] = { &tv };
                invoke(ctx.m_audio_ignore_listener, src, a, "AudioSource.set_ignoreListenerVolume");
            };
            for_each_dict_value(players, [&](void* rp) {
                if (!rp || (uintptr_t)rp < 0x1000) return;
                const char* rcn = class_name_of(rp);
                if (!rcn || strcmp(rcn, "RemotePlayer") != 0) return;
                mark_src(field_obj(rp, ctx.f_rp_voice));
                void* sp = ctx.f_rp_speaker ? field_obj(rp, ctx.f_rp_speaker) : nullptr;
                if (sp && (uintptr_t)sp >= 0x1000 && ctx.f_vs_source)
                    mark_src(field_obj(sp, ctx.f_vs_source));
                void* ep = ctx.f_rp_earpiece ? field_obj(rp, ctx.f_rp_earpiece) : nullptr;
                if (ep && (uintptr_t)ep >= 0x1000 && ctx.f_vs_source)
                    mark_src(field_obj(ep, ctx.f_vs_source));
                remotes++;
            });
            static int logged_remotes = -1;
            if (remotes != logged_remotes) {
                logged_remotes = remotes;
                login("audio: game=%.0f%% voice=%.2fx voices-ignoring-listener=%d",
                      (double)gv * 100.0, (double)vv, remotes);
            }
        }
    }

    // ---------------- Private room requests ----------------
    const bool account_rotate_wait = g_mod_state.new_account_rejoin && !g_bridge_frame.room_inroom &&
        !ctx.account_fresh && (ctx.rotate_state != 0 || ctx.want_rotate_after_leave ||
                               g_mod_state.req_join_code || g_mod_state.req_join_random);
    if (!account_rotate_wait && g_mod_state.req_join_code) {
        g_mod_state.req_join_code = 0;
        char code[12] = {};
        int n = 0;
        for (int i = 0; i < 10 && g_mod_state.join_code[i]; i++) {
            char c = g_mod_state.join_code[i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) code[n++] = c;
        }
        code[n] = 0;
        void* rooms = static_obj(ctx.f_rooms_inst);
        if (!rooms || !ctx.m_rooms_joincode) set_last_action("RoomManager.JoinCode unavailable");
        else if (!code[0]) set_last_action("Enter a room code first");
        else {
            void* s = api.string_new ? api.string_new(code) : nullptr;
            void* args[1] = { s };
            invoke(ctx.m_rooms_joincode, rooms, args, "RoomManager.JoinCode");
            set_last_action("Joining private room %s (account %s)...", code, ctx.rotate_name[0] ? ctx.rotate_name : "-");
        }
    }
    if (!account_rotate_wait && g_mod_state.req_join_random) {
        g_mod_state.req_join_random = 0;
        void* rooms = static_obj(ctx.f_rooms_inst);
        if (rooms && ctx.m_rooms_joinrandom) {
            invoke(ctx.m_rooms_joinrandom, rooms, nullptr, "RoomManager.JoinRandom");
            set_last_action("Joining random public room (account %s)...", ctx.rotate_name[0] ? ctx.rotate_name : "-");
        } else set_last_action("RoomManager.JoinRandom unavailable");
    }
    if (g_mod_state.req_leave_room) {
        g_mod_state.req_leave_room = 0;
        void* rooms = static_obj(ctx.f_rooms_inst);
        if (rooms && ctx.m_rooms_forceleave) {
            invoke(ctx.m_rooms_forceleave, rooms, nullptr, "RoomManager.ForceLeave");
            set_last_action("Leaving current room...");
        } else set_last_action("RoomManager.ForceLeave unavailable");
    }

    // ---------------- Spawner requests ----------------
    refresh_spawned_world_guns(now_ms());
    if (g_mod_state.req_spawn) { int k = g_mod_state.req_spawn; g_mod_state.req_spawn = 0; spawn_selected(k); }
    if (g_mod_state.req_spawn_hand) { g_mod_state.req_spawn_hand = 0; spawn_selected(2); }
    if (g_mod_state.req_mimic) { g_mod_state.req_mimic = 0; spawn_selected(4); }
    if (g_mod_state.req_rocket) { g_mod_state.req_rocket = 0; spawn_selected(5); }
}

} // namespace

namespace {
bool g_bridge_ready = false;
bool g_main_hook_installed = false;
bool g_in_bridge_tick = false;
void* g_player_update_orig = nullptr;

void bridge_tick_main() {
    if (!g_bridge_ready) return;
    g_bridge_frame.bridge_up = true;
    update_local();
    collect_targets();
    refresh_catalog();
    update_silent_wallbang();
    update_aimbot();
    update_gun_ray();
    update_spawner();
    update_misc_mods();
    snprintf(g_bridge_frame.status, sizeof(g_bridge_frame.status), "ok  players=%d  items=%d",
             g_bridge_frame.target_count, g_bridge_frame.item_count);
    static int frames = 0;
    if ((frames++ % 360) == 0) {
        login("tick(main): cam=%d targets=%d local_hp=%.0f team=%d aim=%d(%s %.1f) spawn=%d items=%d",
              (int)g_bridge_frame.has_camera, g_bridge_frame.target_count,
              g_bridge_frame.local_health, g_bridge_frame.local_team,
              (int)g_bridge_frame.aim_active, g_bridge_frame.aim_name, g_bridge_frame.aim_angle,
              (int)g_bridge_frame.spawn_has_hit, g_bridge_frame.item_count);
    }
    // Log RoomManager transitions (useful for diagnosing join attempts).
    static char last_room_status[96] = {};
    static char last_room_code[16] = {};
    static int last_room_inroom = -1;
    if ((strcmp(last_room_status, g_bridge_frame.room_status) != 0) ||
        (strcmp(last_room_code, g_bridge_frame.room_code) != 0) ||
        (last_room_inroom != (int)g_bridge_frame.room_inroom)) {
        snprintf(last_room_status, sizeof(last_room_status), "%s", g_bridge_frame.room_status);
        snprintf(last_room_code, sizeof(last_room_code), "%s", g_bridge_frame.room_code);
        last_room_inroom = (int)g_bridge_frame.room_inroom;
        login("room: inroom=%d public=%d code='%s' status='%s'",
              (int)g_bridge_frame.room_inroom, (int)g_bridge_frame.room_public,
              g_bridge_frame.room_code, g_bridge_frame.room_status);
        if (g_bridge_frame.room_inroom)
            set_last_action("IN ROOM (%s) code %s", g_bridge_frame.room_public ? "PUBLIC" : "PRIVATE",
                            g_bridge_frame.room_code[0] ? g_bridge_frame.room_code : "-");
        else if (g_bridge_frame.room_status[0])
            set_last_action("Room: %s", g_bridge_frame.room_status);
    }
}

// Runs on Unity's MAIN thread because it replaces Player.Update (a Unity
// message invoked by the engine on the main thread).
void player_update_hook(void* self) {
    if (g_player_update_orig) ((void (*)(void*))g_player_update_orig)(self);
    if (g_in_bridge_tick) return;
    g_in_bridge_tick = true;
    static int hook_logs = 0;
    if (hook_logs == 0) { hook_logs++; login("main-thread hook: Player.Update -> bridge tick active"); }
    bridge_tick_main();
    g_in_bridge_tick = false;
}
} // namespace

bool warrr_bridge_install_main_thread_hook() {
    if (g_main_hook_installed) return true;
    if (!init_bridge()) {
        snprintf(g_bridge_frame.status, sizeof(g_bridge_frame.status), "IL2CPP bridge not ready");
        return false;
    }
    g_bridge_ready = true;
    // IL2CPP v108 MethodInfo: [0] methodPointer, [1] virtualMethodPointer.
    void* mi = find_method(ctx.cls_player, "Update", 0);
    if (mi) {
        void** h = (void**)mi;
        void* orig = h[0] ? h[0] : h[1];
        if (orig) {
            g_player_update_orig = orig;
            h[0] = (void*)&player_update_hook;
            h[1] = (void*)&player_update_hook;
            g_main_hook_installed = true;
            g_bridge_frame.bridge_up = true;
            login("main-thread hook installed: Player.Update mi=%p orig=%p hook=%p (joincode=%p joinrandom=%p)",
                  mi, orig, (void*)&player_update_hook, ctx.m_rooms_joincode, ctx.m_rooms_joinrandom);
            static bool first_tick_log = true;
            if (first_tick_log) {
                first_tick_log = false;
                login("main-thread hook waiting for next Player.Update ...");
            }
            return true;
        }
    }
    login("main-thread hook FAILED: Player.Update mi=%p", mi);
    return false;
}

void warrr_bridge_tick() {
    // Legacy entry point: never call Unity APIs from the OpenXR render thread.
    // The layer calls warrr_bridge_install_main_thread_hook() instead.
}
