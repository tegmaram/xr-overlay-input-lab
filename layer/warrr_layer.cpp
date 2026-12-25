// Warrr OpenXR explicit API layer: entry points, layer chain and OpenXR hooks.
#include "warrr_layer.h"
#include "warrr_il2cpp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

WARRR_EXPORT XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function);

WarrrState g_state;
float g_move_x = 0.0f;
float g_move_y = 0.0f;
bool g_trigger_down = false;
bool g_ui_hover = false;
bool g_aim_valid = false;
float g_aim_head_x = 0.0f, g_aim_head_y = 0.0f, g_aim_head_z = -1.0f;
float g_hand_head_x = 0.0f, g_hand_head_y = 0.0f, g_hand_head_z = 0.0f;
WarrrEspView g_esp_views[2];
int g_esp_view_count = 0;
XrSpace g_esp_space = XR_NULL_HANDLE;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

template <typename T>
static const T* find_struct(const void* next, XrStructureType type) {
    const XrBaseInStructure* base = (const XrBaseInStructure*)next;
    while (base) {
        if (base->type == type) return (const T*)base;
        base = (const XrBaseInStructure*)base->next;
    }
    return nullptr;
}

static bool has_struct(const void* next, XrStructureType type) {
    const XrBaseInStructure* base = (const XrBaseInStructure*)next;
    while (base) {
        if (base->type == type) return true;
        base = (const XrBaseInStructure*)base->next;
    }
    return false;
}

static XrPath warrr_path(const char* path) {
    XrPath p = XR_NULL_PATH;
    if (g_state.stringToPath && g_state.instance != XR_NULL_HANDLE) {
        g_state.stringToPath(g_state.instance, path, &p);
    }
    return p;
}

// Fill our suggested bindings; returns number written (max `max`).
static uint32_t build_our_bindings(XrActionSuggestedBinding* out, uint32_t max) {
    const WarrrActions& a = g_state.actions;
    struct Entry { XrAction action; const char* path; };
    const Entry entries[] = {
        {a.leftGripPose, "/user/hand/left/input/grip/pose"},
        {a.rightAimPose, "/user/hand/right/input/aim/pose"},
        {a.rightTrigger, "/user/hand/right/input/trigger/value"},
        {a.rightThumbstick, "/user/hand/right/input/thumbstick"},
        {a.leftMenuClick, "/user/hand/left/input/menu/click"},
        {a.leftYClick, "/user/hand/left/input/y/click"},
        {a.leftXClick, "/user/hand/left/input/x/click"},
        {a.rightBClick, "/user/hand/right/input/b/click"},
        {a.rightAClick, "/user/hand/right/input/a/click"},
    };
    uint32_t n = 0;
    for (const Entry& e : entries) {
        if (n >= max) break;
        if (e.action == XR_NULL_HANDLE) continue;
        XrPath p = warrr_path(e.path);
        if (p == XR_NULL_PATH) continue;
        out[n].action = e.action;
        out[n].binding = p;
        n++;
    }
    return n;
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void warrr_actions_create() {
    WarrrActions& a = g_state.actions;
    if (a.created || !g_state.createActionSet || g_state.session == XR_NULL_HANDLE) return;

    XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    snprintf(setInfo.actionSetName, sizeof(setInfo.actionSetName), "warrr_menu");
    snprintf(setInfo.localizedActionSetName, sizeof(setInfo.localizedActionSetName), "Warrr Menu");
    setInfo.priority = 0;
    XrResult res = g_state.createActionSet(g_state.instance, &setInfo, &a.actionSet);
    if (XR_FAILED(res)) {
        warrr_log("createActionSet failed: %d", (int)res);
        a.actionSet = XR_NULL_HANDLE;
        return;
    }

    const XrPath left = warrr_path("/user/hand/left");
    const XrPath right = warrr_path("/user/hand/right");

    auto makeAction = [](XrAction* action, const char* name, const char* localized,
                         XrActionType type, uint32_t subCount, const XrPath* subs) {
        XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
        snprintf(ci.actionName, sizeof(ci.actionName), "%s", name);
        snprintf(ci.localizedActionName, sizeof(ci.localizedActionName), "%s", localized);
        ci.actionType = type;
        ci.countSubactionPaths = subCount;
        ci.subactionPaths = subs;
        return g_state.createAction(g_state.actions.actionSet, &ci, action);
    };

    int err = 0;
    err |= (int)makeAction(&a.leftGripPose, "left_grip_pose", "Left Grip Pose", XR_ACTION_TYPE_POSE_INPUT, 1, &left);
    err |= (int)makeAction(&a.rightAimPose, "right_aim_pose", "Right Aim Pose", XR_ACTION_TYPE_POSE_INPUT, 1, &right);
    err |= (int)makeAction(&a.rightTrigger, "right_trigger", "Right Trigger", XR_ACTION_TYPE_FLOAT_INPUT, 1, &right);
    err |= (int)makeAction(&a.rightThumbstick, "right_thumbstick", "Right Thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT, 1, &right);
    err |= (int)makeAction(&a.leftMenuClick, "left_menu_click", "Left Menu", XR_ACTION_TYPE_BOOLEAN_INPUT, 1, &left);
    err |= (int)makeAction(&a.leftYClick, "left_y_click", "Left Y", XR_ACTION_TYPE_BOOLEAN_INPUT, 1, &left);
    err |= (int)makeAction(&a.leftXClick, "left_x_click", "Left X", XR_ACTION_TYPE_BOOLEAN_INPUT, 1, &left);
    err |= (int)makeAction(&a.rightBClick, "right_b_click", "Right B", XR_ACTION_TYPE_BOOLEAN_INPUT, 1, &right);
    err |= (int)makeAction(&a.rightAClick, "right_a_click", "Right A", XR_ACTION_TYPE_BOOLEAN_INPUT, 1, &right);
    if (err != 0) {
        warrr_log("createAction failed: %d", err);
        return;
    }

    // NOTE: action spaces must be created AFTER the action set is attached
    // (see warrr_actions_create_spaces, called from xrAttachSessionActionSets).
    a.created = true;

    // Cover every touch profile a Quest can activate: Quest 2 / Touch,
    // Quest 3 / 3S Touch Plus and Quest Pro Touch Pro.
    const char* kProfiles[WarrrActions::kMaxProfiles] = {
        "/interaction_profiles/oculus/touch_controller",
        "/interaction_profiles/meta/touch_controller_plus",
        "/interaction_profiles/oculus/touch_controller_pro",
        "/interaction_profiles/facebook/touch_controller_pro",
    };
    for (int i = 0; i < WarrrActions::kMaxProfiles; i++) {
        a.profilePaths[i] = warrr_path(kProfiles[i]);
        a.profileSuggested[i] = false;
    }
    warrr_log("action set created (touch=%llu plus=%llu pro=%llu)",
              (unsigned long long)a.profilePaths[0], (unsigned long long)a.profilePaths[1],
              (unsigned long long)a.profilePaths[2]);
}

void warrr_actions_create_spaces() {
    WarrrActions& a = g_state.actions;
    if (a.spacesCreated || !a.created || !a.attached || g_state.session == XR_NULL_HANDLE) return;
    const XrPath left = warrr_path("/user/hand/left");
    const XrPath right = warrr_path("/user/hand/right");
    XrActionSpaceCreateInfo spaceInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};
    spaceInfo.poseInActionSpace = xr_pose_identity();
    spaceInfo.action = a.leftGripPose;
    spaceInfo.subactionPath = left;
    XrResult r = g_state.createActionSpace ? g_state.createActionSpace(g_state.session, &spaceInfo, &a.leftGripSpace) : XR_ERROR_FUNCTION_UNSUPPORTED;
    spaceInfo.action = a.rightAimPose;
    spaceInfo.subactionPath = right;
    XrResult r2 = g_state.createActionSpace ? g_state.createActionSpace(g_state.session, &spaceInfo, &a.rightAimSpace) : XR_ERROR_FUNCTION_UNSUPPORTED;
    if (XR_FAILED(r)) warrr_log("createActionSpace(left) failed: %d", (int)r);
    if (XR_FAILED(r2)) warrr_log("createActionSpace(right) failed: %d", (int)r2);
    if (XR_SUCCEEDED(r) && XR_SUCCEEDED(r2)) {
        a.spacesCreated = true;
        warrr_log("action spaces created after attach (left=%p right=%p)",
                  (void*)a.leftGripSpace, (void*)a.rightAimSpace);
    }
}

void warrr_actions_destroy() {
    WarrrActions& a = g_state.actions;
    if (a.leftGripSpace != XR_NULL_HANDLE && g_state.destroySpace) g_state.destroySpace(a.leftGripSpace);
    if (a.rightAimSpace != XR_NULL_HANDLE && g_state.destroySpace) g_state.destroySpace(a.rightAimSpace);
    a.leftGripSpace = a.rightAimSpace = XR_NULL_HANDLE;
    // The action set is destroyed by the runtime with the session.
    a.actionSet = XR_NULL_HANDLE;
    a.created = false;
    a.attached = false;
    a.spacesCreated = false;
    a.syncLogged = false;
    a.syncCount = 0;
    for (int i = 0; i < WarrrActions::kMaxProfiles; i++) a.profileSuggested[i] = false;
    a.menuDown = false;
    a.yDown = false;
    a.xDown = false;
    a.bDown = false;
    a.aDown = false;
}

void warrr_poll_menu_toggle(XrTime predictedDisplayTime) {
    (void)predictedDisplayTime;
    WarrrActions& a = g_state.actions;
    if (!a.created || !g_state.getActionStateBoolean) return;
    auto poll = [&](XrAction act) -> bool {
        if (act == XR_NULL_HANDLE) return false;
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = act;
        XrActionStateBoolean st{XR_TYPE_ACTION_STATE_BOOLEAN};
        if (XR_FAILED(g_state.getActionStateBoolean(g_state.session, &gi, &st))) return false;
        return st.isActive && st.currentState;
    };
    const bool m = poll(a.leftMenuClick);
    const bool y = poll(a.leftYClick);
    const bool x = poll(a.leftXClick);
    const bool b = poll(a.rightBClick);
    const bool eMenu = m && !a.menuDown;
    const bool eY = y && !a.yDown;
    const bool eX = x && !a.xDown;
    const bool eB = b && !a.bDown;
    const bool anyEdge = eMenu || eY || eX || eB;
    const int sel = std::max(0, std::min(3, g_mod_state.menu_button));
    const bool selEdge = sel == 0 ? eY : (sel == 1 ? eMenu : (sel == 2 ? eX : eB));
    static const char* kNames[4] = { "Y", "MENU", "X", "B" };
    if (g_mod_state.panel_minimized) {
        // While closed, ANY bound button reopens the panel so rebinding can
        // never lock the user out.
        if (anyEdge) {
            g_mod_state.panel_minimized = false;
            warrr_log("menu opened via %s (selected=%s)", eY ? "Y" : (eMenu ? "MENU" : (eX ? "X" : "B")), kNames[sel]);
        }
    } else if (selEdge) {
        // While open, only the selected menu button closes it.
        g_mod_state.panel_minimized = true;
        warrr_log("menu closed via selected button %s", kNames[sel]);
    }
    a.menuDown = m; a.yDown = y; a.xDown = x; a.bDown = b;
}

void warrr_poll_buttons() {
    WarrrActions& a = g_state.actions;
    if (!a.created || a.rightAClick == XR_NULL_HANDLE || !g_state.getActionStateBoolean) return;
    XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
    gi.action = a.rightAClick;
    XrActionStateBoolean st{XR_TYPE_ACTION_STATE_BOOLEAN};
    if (XR_FAILED(g_state.getActionStateBoolean(g_state.session, &gi, &st))) return;
    const bool down = st.isActive && st.currentState;
    if (down && !a.aDown && g_mod_state.tab == 2 && g_mod_state.spawn_preview_enabled) {
        if (g_bridge_frame.spawn_has_hit) {
            g_mod_state.req_spawn = 1;
            g_mod_state.req_spawn_item = g_mod_state.spawn_item;
            warrr_log("spawner: right A -> spawn item=%d at pointer", g_mod_state.spawn_item);
        } else {
            warrr_log("spawner: right A pressed but no pointer hit");
        }
    }
    a.aDown = down;
}

void warrr_get_pointer_inputs(bool* triggerDown, float* scrollY) {
    *triggerDown = false;
    *scrollY = 0.0f;
    WarrrActions& a = g_state.actions;
    if (!a.created) return;
    if (a.rightTrigger != XR_NULL_HANDLE && g_state.getActionStateFloat) {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a.rightTrigger;
        XrActionStateFloat st{XR_TYPE_ACTION_STATE_FLOAT};
        if (XR_SUCCEEDED(g_state.getActionStateFloat(g_state.session, &gi, &st)) && st.isActive) {
            *triggerDown = st.currentState > 0.5f;
        }
        static bool last_trig_log = false;
        static int trig_logs = 0;
        if (*triggerDown != last_trig_log && trig_logs < 20) {
            last_trig_log = *triggerDown;
            trig_logs++;
            warrr_log("trigger=%d active=%d state=%.2f", (int)*triggerDown, (int)st.isActive, st.currentState);
        }
    }
    g_trigger_down = *triggerDown;
    g_move_x = 0.0f;
    g_move_y = 0.0f;
    if (a.rightThumbstick != XR_NULL_HANDLE && g_state.getActionStateVector2f) {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.action = a.rightThumbstick;
        XrActionStateVector2f st{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (XR_SUCCEEDED(g_state.getActionStateVector2f(g_state.session, &gi, &st)) && st.isActive) {
            if (std::fabs(st.currentState.y) > 0.2f) *scrollY = st.currentState.y;
            g_move_x = st.currentState.x;
            g_move_y = st.currentState.y;
            if (std::fabs(g_move_x) < 0.15f) g_move_x = 0.0f;
            if (std::fabs(g_move_y) < 0.15f) g_move_y = 0.0f;
        }
    }
}

// ---------------------------------------------------------------------------
// Hooked OpenXR functions
// ---------------------------------------------------------------------------

static XrResult warrr_xrCreateSession(XrInstance instance, const XrSessionCreateInfo* info, XrSession* session) {
    if (instance == XR_NULL_HANDLE) instance = g_state.instance;
    warrr_log("warrr_xrCreateSession enter: instance=%p createSession=%p info=%p session=%p systemId=%llu",
              (void*)instance, (void*)g_state.createSession, (const void*)info, (void*)session,
              info ? (unsigned long long)info->systemId : 0ULL);
    if (!g_state.createSession) return XR_ERROR_FUNCTION_UNSUPPORTED;
    XrResult res = g_state.createSession(instance, info, session);
    warrr_log("warrr_xrCreateSession real -> %d session=%p", (int)res, session ? (void*)*session : nullptr);
    if (XR_FAILED(res) || !session || *session == XR_NULL_HANDLE) return res;

    if (instance != XR_NULL_HANDLE) g_state.instance = instance;
    g_state.session = *session;
    g_state.systemId = info ? info->systemId : XR_NULL_SYSTEM_ID;
    g_state.sessionCreated = true;
    if (g_state.getSystemProperties && g_state.systemId != XR_NULL_SYSTEM_ID) {
        XrSystemProperties props{XR_TYPE_SYSTEM_PROPERTIES};
        if (XR_SUCCEEDED(g_state.getSystemProperties(g_state.instance, g_state.systemId, &props))) {
            if (props.graphicsProperties.maxLayerCount > 0)
                g_state.maxLayerCount = props.graphicsProperties.maxLayerCount;
            warrr_log("system props: maxLayerCount=%u", props.graphicsProperties.maxLayerCount);
        }
    }

    const XrGraphicsBindingVulkanKHR* vk =
        info ? find_struct<XrGraphicsBindingVulkanKHR>(info->next, XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR) : nullptr;
    if (vk) {
        g_state.vulkanBinding = true;
        g_state.vkInstance = vk->instance;
        g_state.vkPhysicalDevice = vk->physicalDevice;
        g_state.vkDevice = vk->device;
        g_state.queueFamilyIndex = vk->queueFamilyIndex;
        g_state.queueIndex = vk->queueIndex;
        if (g_state.vkDevice != VK_NULL_HANDLE) {
            vkGetDeviceQueue(g_state.vkDevice, g_state.queueFamilyIndex, g_state.queueIndex, &g_state.vkQueue);
        }
        warrr_log("session created with Vulkan binding dev=%p qf=%u qi=%u queue=%p",
                  (void*)g_state.vkDevice, g_state.queueFamilyIndex, g_state.queueIndex, (void*)g_state.vkQueue);
    } else if (info && has_struct(info->next, XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR)) {
        warrr_log("session created with OpenGL ES binding - Vulkan overlay disabled");
    } else {
        warrr_log("session created without a known graphics binding");
    }

    // Our own LOCAL reference space.
    if (g_state.createReferenceSpace) {
        XrReferenceSpaceCreateInfo rsci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        rsci.poseInReferenceSpace = xr_pose_identity();
        XrResult r = g_state.createReferenceSpace(g_state.session, &rsci, &g_state.localSpace);
        if (XR_FAILED(r)) {
            g_state.localSpace = XR_NULL_HANDLE;
            warrr_log("createReferenceSpace(LOCAL) failed: %d", (int)r);
        }
        rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        r = g_state.createReferenceSpace(g_state.session, &rsci, &g_state.viewSpace);
        if (XR_FAILED(r)) {
            g_state.viewSpace = XR_NULL_HANDLE;
            warrr_log("createReferenceSpace(VIEW) failed: %d", (int)r);
        }
    }

    warrr_actions_create();

    if (g_state.vulkanBinding && g_state.vkDevice != VK_NULL_HANDLE) {
        if (!warrr_render_init()) warrr_log("render init failed - overlay disabled");
    }
    // xrCreateSession runs on Unity's main thread: install the main-thread
    // bridge hook here when possible (xrEndFrame fallback runs on render thread).
    warrr_bridge_install_main_thread_hook();
    return res;  // Never fail the app's session because of the overlay.
}

static XrResult warrr_xrDestroySession(XrSession session) {
    if (session == XR_NULL_HANDLE) session = g_state.session;
    const bool isOurs = session == g_state.session;
    XrActionSet ourSet = XR_NULL_HANDLE;
    if (isOurs) {
        warrr_render_shutdown();
        ourSet = g_state.actions.actionSet;
        warrr_actions_destroy();  // destroys our spaces (must happen before session)
        if (g_state.localSpace != XR_NULL_HANDLE && g_state.destroySpace) {
            g_state.destroySpace(g_state.localSpace);
        }
        g_state.localSpace = XR_NULL_HANDLE;
    }
    XrResult res = g_state.destroySession ? g_state.destroySession(session) : XR_ERROR_FUNCTION_UNSUPPORTED;
    if (isOurs) {
        if (ourSet != XR_NULL_HANDLE && g_state.destroyActionSet) g_state.destroyActionSet(ourSet);
        g_state.session = XR_NULL_HANDLE;
        g_state.sessionCreated = false;
        g_state.frameBegun = false;
        warrr_log("session destroyed");
    }
    return res;
}

static int our_profile_index(XrPath p) {
    if (p == XR_NULL_PATH) return -1;
    for (int i = 0; i < WarrrActions::kMaxProfiles; i++) {
        if (g_state.actions.profilePaths[i] != XR_NULL_PATH && g_state.actions.profilePaths[i] == p) return i;
    }
    return -1;
}

static void log_profile(const char* prefix, XrPath p, uint32_t appCount, uint32_t total, uint32_t ours) {
    char buf[XR_MAX_PATH_LENGTH] = {};
    uint32_t len = 0;
    if (g_state.pathToString && p != XR_NULL_PATH)
        g_state.pathToString(g_state.instance, p, sizeof(buf), &len, buf);
    if (!buf[0]) snprintf(buf, sizeof(buf), "path#%llu", (unsigned long long)p);
    const char* leaf = strrchr(buf, '/');
    warrr_log("%s %s (app %u + ours %u = %u)", prefix, leaf ? leaf + 1 : buf, appCount, ours, total);
}

static XrResult warrr_xrSuggestInteractionProfileBindings(XrInstance instance, const XrInteractionProfileSuggestedBinding* info) {
    if (!g_state.suggestBindings) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (instance == XR_NULL_HANDLE) instance = g_state.instance;
    WarrrActions& a = g_state.actions;
    if (!info || !info->suggestedBindings) return g_state.suggestBindings(instance, info);
    const int pi = a.created ? our_profile_index(info->interactionProfile) : -1;

    if (pi < 0) {
        // Log which non-touch profiles the app suggests (hand tracking etc.)
        // so link failures are diagnosable in logcat.
        if (a.created && g_state.pathToString) {
            log_profile("app suggested profile", info->interactionProfile, info->countSuggestedBindings,
                        info->countSuggestedBindings, 0);
        }
        return g_state.suggestBindings(instance, info);
    }
    if (a.profileSuggested[pi]) return g_state.suggestBindings(instance, info);

    // Merge our bindings into the app's suggestion for this touch profile,
    // keeping EVERY app binding (the old 24-entry cap broke gameplay input).
    const uint32_t appCount = info->countSuggestedBindings;
    if (appCount > 512) return g_state.suggestBindings(instance, info);
    std::vector<XrActionSuggestedBinding> merged;
    merged.reserve(appCount + 12);
    for (uint32_t i = 0; i < appCount; i++) merged.push_back(info->suggestedBindings[i]);
    XrActionSuggestedBinding ours[12];
    uint32_t nours = build_our_bindings(ours, 12);
    for (uint32_t i = 0; i < nours; i++) merged.push_back(ours[i]);

    XrInteractionProfileSuggestedBinding mergedInfo = *info;
    mergedInfo.countSuggestedBindings = (uint32_t)merged.size();
    mergedInfo.suggestedBindings = merged.data();
    XrResult res = g_state.suggestBindings(instance, &mergedInfo);
    if (XR_SUCCEEDED(res)) {
        a.profileSuggested[pi] = true;
        log_profile("suggested merged bindings for", info->interactionProfile, appCount,
                    (uint32_t)merged.size(), nours);
        return res;
    }
    warrr_log("merged binding suggestion failed for profile idx %d: %d - retrying app-only", pi, (int)res);
    return g_state.suggestBindings(instance, info);
}

static XrResult warrr_xrAttachSessionActionSets(XrSession session, const XrSessionActionSetsAttachInfo* info) {
    if (!g_state.attachActionSets) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (session == XR_NULL_HANDLE) session = g_state.session;
    WarrrActions& a = g_state.actions;
    if (!a.created || a.attached || !info) return g_state.attachActionSets(session, info);

    // Make sure our actions are bound on every touch profile the runtime may
    // activate, even if the app never suggested that profile itself.
    if (g_state.suggestBindings) {
        XrActionSuggestedBinding b[12];
        uint32_t n = build_our_bindings(b, 12);
        for (int i = 0; i < WarrrActions::kMaxProfiles; i++) {
            if (a.profileSuggested[i] || a.profilePaths[i] == XR_NULL_PATH) continue;
            XrInteractionProfileSuggestedBinding s{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
            s.interactionProfile = a.profilePaths[i];
            s.countSuggestedBindings = n;
            s.suggestedBindings = b;
            XrResult r = g_state.suggestBindings(g_state.instance, &s);
            if (XR_SUCCEEDED(r)) {
                a.profileSuggested[i] = true;
                log_profile("suggested our bindings at attach time for", a.profilePaths[i], 0, n, n);
            } else {
                warrr_log("attach-time suggestion profile idx %d failed: %d (continuing)", i, (int)r);
            }
        }
    }

    std::vector<XrActionSet> sets;
    if (info->actionSets) sets.assign(info->actionSets, info->actionSets + info->countActionSets);
    sets.push_back(a.actionSet);

    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = (uint32_t)sets.size();
    attach.actionSets = sets.data();
    XrResult res = g_state.attachActionSets(session, &attach);
    if (XR_SUCCEEDED(res)) {
        a.attached = true;
        // Critical: create action spaces only after the attach succeeds.
        warrr_actions_create_spaces();
        warrr_log("attached our action set (total %u)", (uint32_t)sets.size());
        return res;
    }
    warrr_log("attach with our action set failed: %d - retrying app-only", (int)res);
    return g_state.attachActionSets(session, info);
}

static XrResult warrr_xrSyncActions(XrSession session, const XrActionsSyncInfo* info) {
    if (!g_state.syncActions) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (session == XR_NULL_HANDLE) session = g_state.session;
    WarrrActions& a = g_state.actions;
    if (!a.attached || !info) return g_state.syncActions(session, info);

    std::vector<XrActiveActionSet> sets;
    if (info->activeActionSets) sets.assign(info->activeActionSets, info->activeActionSets + info->countActiveActionSets);
    XrActiveActionSet ours;
    ours.actionSet = a.actionSet;
    ours.subactionPath = XR_NULL_PATH;
    sets.push_back(ours);

    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = (uint32_t)sets.size();
    sync.activeActionSets = sets.data();
    XrResult res = g_state.syncActions(session, &sync);
    if (XR_SUCCEEDED(res)) {
        a.syncCount++;
        if (!a.syncLogged) {
            a.syncLogged = true;
            bool lp = false, rp = false;
            if (g_state.getActionStatePose) {
                XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
                XrActionStatePose st{XR_TYPE_ACTION_STATE_POSE};
                gi.action = a.leftGripPose; st.isActive = XR_FALSE;
                if (XR_SUCCEEDED(g_state.getActionStatePose(session, &gi, &st))) lp = st.isActive != XR_FALSE;
                gi.action = a.rightAimPose; st.isActive = XR_FALSE;
                if (XR_SUCCEEDED(g_state.getActionStatePose(session, &gi, &st))) rp = st.isActive != XR_FALSE;
            }
            warrr_log("sync #1: synced %u action sets (ours appended), poseActive left=%d right=%d",
                      (uint32_t)sets.size(), (int)lp, (int)rp);
        }
        if ((a.syncCount % 720) == 0 && g_state.getActionStatePose) {
            XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
            XrActionStatePose st{XR_TYPE_ACTION_STATE_POSE};
            gi.action = a.leftGripPose; st.isActive = XR_FALSE;
            XrResult r1 = g_state.getActionStatePose(session, &gi, &st);
            const bool lp = XR_SUCCEEDED(r1) && st.isActive != XR_FALSE;
            gi.action = a.rightAimPose; st.isActive = XR_FALSE;
            XrResult r2 = g_state.getActionStatePose(session, &gi, &st);
            const bool rp = XR_SUCCEEDED(r2) && st.isActive != XR_FALSE;
            warrr_log("sync #%d: poseActive left=%d(r=%d) right=%d(r=%d)", a.syncCount,
                      (int)lp, (int)r1, (int)rp, (int)r2);
        }
        return res;
    }
    return g_state.syncActions(session, info);
}

static XrResult warrr_xrWaitFrame(XrSession session, const XrFrameWaitInfo* info, XrFrameState* state) {
    if (!g_state.waitFrame) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (session == XR_NULL_HANDLE) session = g_state.session;
    XrResult res = g_state.waitFrame(session, info, state);
    if (XR_SUCCEEDED(res) && state) {
        g_state.predictedDisplayTime = state->predictedDisplayTime;
        g_state.shouldRender = state->shouldRender;
    }
    return res;
}

static XrResult warrr_xrBeginFrame(XrSession session, const XrFrameBeginInfo* info) {
    if (!g_state.beginFrame) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (session == XR_NULL_HANDLE) session = g_state.session;
    XrResult res = g_state.beginFrame(session, info);
    if (XR_SUCCEEDED(res)) g_state.frameBegun = true;
    return res;
}

static void extract_esp_views(const XrFrameEndInfo* info) {
    g_esp_view_count = 0;
    g_esp_space = XR_NULL_HANDLE;
    if (!info || !info->layers || info->layerCount == 0) return;
    for (uint32_t i = 0; i < info->layerCount; i++) {
        const XrCompositionLayerBaseHeader* base = info->layers[i];
        if (!base || base->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) continue;
        const XrCompositionLayerProjection* p = (const XrCompositionLayerProjection*)base;
        if (!p->views || p->viewCount == 0) continue;
        const uint32_t n = p->viewCount < 2 ? p->viewCount : 2;
        g_esp_space = p->space;
        for (uint32_t j = 0; j < n; j++) {
            g_esp_views[j].valid = true;
            g_esp_views[j].pose = p->views[j].pose;
            g_esp_views[j].fov = p->views[j].fov;
        }
        g_esp_view_count = (int)n;
        return;
    }
}

static void warrr_update_aim() {
    g_aim_valid = false;
    if (g_state.viewSpace == XR_NULL_HANDLE || g_state.localSpace == XR_NULL_HANDLE ||
        g_state.actions.rightAimSpace == XR_NULL_HANDLE || !g_state.locateSpace) return;
    XrTime t = g_state.predictedDisplayTime;
    XrSpaceLocation hl{XR_TYPE_SPACE_LOCATION}, al{XR_TYPE_SPACE_LOCATION};
    XrResult r1 = g_state.locateSpace(g_state.viewSpace, g_state.localSpace, t, &hl);
    XrResult r2 = g_state.locateSpace(g_state.actions.rightAimSpace, g_state.localSpace, t, &al);
    static int aim_logs = 0;
    if ((aim_logs++ % 720) == 0) {
        warrr_log("aim locate: view r=%d flags=0x%llx | rightAim r=%d flags=0x%llx (tracked=%d)",
                  (int)r1, (unsigned long long)hl.locationFlags, (int)r2, (unsigned long long)al.locationFlags,
                  (int)((al.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT) != 0));
    }
    if (XR_FAILED(r1) || XR_FAILED(r2)) return;
    const XrSpaceLocationFlags need = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if ((hl.locationFlags & need) != need || (al.locationFlags & need) != need) return;
    XrVector3f fwd{0.0f, 0.0f, -1.0f};
    XrVector3f aimLocal = xr_vec_rotate(al.pose.orientation, fwd);
    XrQuaternionf invHead{-hl.pose.orientation.x, -hl.pose.orientation.y,
                          -hl.pose.orientation.z, hl.pose.orientation.w};
    XrVector3f headDir = xr_vec_rotate(invHead, aimLocal);
    g_aim_head_x = headDir.x;
    g_aim_head_y = headDir.y;
    g_aim_head_z = headDir.z;
    if (al.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) {
        XrVector3f relPos{al.pose.position.x - hl.pose.position.x,
                          al.pose.position.y - hl.pose.position.y,
                          al.pose.position.z - hl.pose.position.z};
        XrVector3f hp = xr_vec_rotate(invHead, relPos);
        g_hand_head_x = hp.x;
        g_hand_head_y = hp.y;
        g_hand_head_z = hp.z;
    }
    g_aim_valid = true;
}

static XrResult warrr_xrEndFrame(XrSession session, const XrFrameEndInfo* info) {
    if (!g_state.endFrame) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (session == XR_NULL_HANDLE) session = g_state.session;
    const bool frameActive = g_state.frameBegun;
    extract_esp_views(info);

    if (frameActive && g_state.shouldRender && g_state.sessionCreated) {
        warrr_poll_menu_toggle(g_state.predictedDisplayTime);
        warrr_poll_buttons();
        warrr_update_aim();
        {
            bool td = false; float sy = 0.0f;
            warrr_get_pointer_inputs(&td, &sy);
            g_trigger_down = td;
        }
        g_mod_state.hold_down = g_trigger_down && !g_ui_hover;
        g_mod_state.resolve_modes();
        // IMPORTANT: xrEndFrame runs on Unity's render thread (Thread-N), NOT
        // the Unity main thread. All IL2CPP/Unity API calls must happen from
        // the main-thread hook installed here (Player.Update wrapper).
        warrr_bridge_install_main_thread_hook();
        g_mod_state.panel_visible = true;
        warrr_render_frame(g_state.predictedDisplayTime);
    }
    static int end_log_count = 0;
    if (end_log_count < 3 || (end_log_count % 720) == 0) {
        warrr_log("endFrame #%d active=%d render=%d quadReady=%d layers=%u views=%d maxLayers=%u",
                  end_log_count, (int)frameActive, (int)g_state.shouldRender,
                  (int)g_state.quad.imageReady, info ? info->layerCount : 0u,
                  g_esp_view_count, g_state.maxLayerCount);
    }
    end_log_count++;

    XrResult res;
    const bool can_compose = g_state.quad.imageReady && info && g_state.localSpace != XR_NULL_HANDLE &&
                             (info->layerCount == 0 || info->layers) && info->layerCount < 120;
    if (can_compose) {
        const uint32_t appN = info->layerCount;
        XrCompositionLayerQuad quads[3];
        int nq = 0;
        int menu_idx = -1;
        int esp_idx[2] = {-1, -1};

        const XrCompositionLayerFlags kLayerFlags =
            XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT |
            XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;

        // Menu panel (cell 0 of the atlas).
        if (appN + 1 <= g_state.maxLayerCount) {
            XrCompositionLayerQuad& quad = quads[nq];
            quad = XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
            quad.next = nullptr;
            quad.layerFlags = kLayerFlags;
            quad.space = g_state.localSpace;
            quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
            quad.subImage.swapchain = g_state.quad.swapchain;
            quad.subImage.imageRect.offset.x = 0;
            quad.subImage.imageRect.offset.y = 0;
            quad.subImage.imageRect.extent.width = (int32_t)kWarrrQuadWidth;
            quad.subImage.imageRect.extent.height = (int32_t)g_state.menu_tex_h;
            quad.subImage.imageArrayIndex = 0;
            quad.pose = g_state.quad.pose;
            quad.size.width = g_state.menu_world_w;
            quad.size.height = g_state.menu_world_h;
            menu_idx = nq++;
        }

        // Stereo ESP overlay quads (cells 1 and 2) derived from the app's
        // projection views; each eye sees only its own projected image.
        const bool want_esp = (g_mod_state.enable_esp || g_mod_state.spawn_preview_enabled) &&
                              g_esp_view_count > 0 && g_esp_space != XR_NULL_HANDLE;
        if (want_esp) {
            const float d = 0.6f;
            for (int j = 0; j < g_esp_view_count; j++) {
                if (appN + (uint32_t)nq + 1 > g_state.maxLayerCount) break;
                const XrPosef& eye = g_esp_views[j].pose;
                const XrFovf& fov = g_esp_views[j].fov;
                const float tanL = tanf(fov.angleLeft), tanR = tanf(fov.angleRight);
                const float tanU = tanf(fov.angleUp), tanD = tanf(fov.angleDown);
                XrVector3f centerEye{d * 0.5f * (tanR + tanL), d * 0.5f * (tanU + tanD), -d};
                XrVector3f center = xr_vec_rotate(eye.orientation, centerEye);

                XrCompositionLayerQuad& quad = quads[nq];
                quad = XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
                quad.next = nullptr;
                quad.layerFlags = kLayerFlags;
                quad.space = g_esp_space;
                quad.eyeVisibility = g_esp_view_count == 1 ? XR_EYE_VISIBILITY_BOTH
                                     : (j == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT);
                quad.subImage.swapchain = g_state.quad.swapchain;
                quad.subImage.imageRect.offset.x = (int32_t)(kWarrrQuadWidth + kWarrrEspCellW * j);
                quad.subImage.imageRect.offset.y = 0;
                quad.subImage.imageRect.extent.width = (int32_t)kWarrrEspCellW;
                quad.subImage.imageRect.extent.height = (int32_t)kWarrrEspCellH;
                quad.subImage.imageArrayIndex = 0;
                quad.pose.orientation = eye.orientation;
                quad.pose.position = XrVector3f{eye.position.x + center.x,
                                                eye.position.y + center.y,
                                                eye.position.z + center.z};
                quad.size.width = d * (tanR - tanL);
                quad.size.height = d * (tanU - tanD);
                esp_idx[j] = nq++;
            }
        }

        if (nq == 0) {
            res = g_state.endFrame(session, info);
        } else {
            const XrCompositionLayerBaseHeader* layers[128];
            for (uint32_t i = 0; i < appN; i++) layers[i] = info->layers[i];
            for (int i = 0; i < nq; i++) layers[appN + i] = (const XrCompositionLayerBaseHeader*)&quads[i];
            XrFrameEndInfo endInfo = *info;
            endInfo.layerCount = appN + (uint32_t)nq;
            endInfo.layers = layers;
            res = g_state.endFrame(session, &endInfo);
        }
    } else {
        res = g_state.endFrame(session, info);
    }

    g_state.quad.imageReady = false;
    g_state.frameBegun = false;
    return res;
}

// ---------------------------------------------------------------------------
// Layer entry points
// ---------------------------------------------------------------------------

static XrResult warrr_xrGetActionStateVector2f(XrSession session, const XrActionStateGetInfo* info,
                                               XrActionStateVector2f* state) {
    if (!g_state.getActionStateVector2f) return XR_ERROR_FUNCTION_UNSUPPORTED;
    if (session == XR_NULL_HANDLE) session = g_state.session;
    XrResult res = g_state.getActionStateVector2f(session, info, state);
    if (XR_SUCCEEDED(res) && state && g_mod_state.no_stick) {
        // Misc -> No Stick: zero thumbstick drift for all Vector2f actions
        // the game polls. Our own menu scroll polls the next-layer pointer
        // directly, so the mod menu is unaffected.
        state->currentState.x = 0.0f;
        state->currentState.y = 0.0f;
    }
    return res;
}

static PFN_xrVoidFunction hook_for(const char* name) {
    struct Entry { const char* name; PFN_xrVoidFunction fn; };
    const Entry entries[] = {
        {"xrGetInstanceProcAddr", (PFN_xrVoidFunction)&xrGetInstanceProcAddr},
        {"xrCreateSession", (PFN_xrVoidFunction)&warrr_xrCreateSession},
        {"xrDestroySession", (PFN_xrVoidFunction)&warrr_xrDestroySession},
        {"xrSuggestInteractionProfileBindings", (PFN_xrVoidFunction)&warrr_xrSuggestInteractionProfileBindings},
        {"xrAttachSessionActionSets", (PFN_xrVoidFunction)&warrr_xrAttachSessionActionSets},
        {"xrSyncActions", (PFN_xrVoidFunction)&warrr_xrSyncActions},
        {"xrWaitFrame", (PFN_xrVoidFunction)&warrr_xrWaitFrame},
        {"xrBeginFrame", (PFN_xrVoidFunction)&warrr_xrBeginFrame},
        {"xrEndFrame", (PFN_xrVoidFunction)&warrr_xrEndFrame},
        {"xrGetActionStateVector2f", (PFN_xrVoidFunction)&warrr_xrGetActionStateVector2f},
    };
    for (const Entry& e : entries) {
        if (strcmp(name, e.name) == 0) return e.fn;
    }
    return nullptr;
}

WARRR_EXPORT XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function) {
    if (!name || !function) return XR_ERROR_VALIDATION_FAILURE;
    PFN_xrVoidFunction hooked = hook_for(name);
    if (hooked) {
        if (strcmp(name, "xrCreateSession") == 0 || strcmp(name, "xrDestroySession") == 0 || strcmp(name, "xrEndFrame") == 0)
            warrr_log("gipa(%p, %s) -> hook %p (our instance=%p)", (void*)instance, name, (void*)hooked, (void*)g_state.instance);
        *function = hooked;
        return XR_SUCCESS;
    }
    if (g_state.nextGipa) return g_state.nextGipa(instance, name, function);
    return instance == XR_NULL_HANDLE ? XR_ERROR_HANDLE_INVALID : XR_ERROR_FUNCTION_UNSUPPORTED;
}

// Resolve the next layer's entry points through the instance.
#define WARRR_RESOLVE(field, fname)                                                        \
    do {                                                                                  \
        PFN_xrVoidFunction fn = nullptr;                                                   \
        if (g_state.nextGipa && XR_SUCCEEDED(g_state.nextGipa(instance, #fname, &fn)) && fn) \
            g_state.field = (PFN_##fname)fn;                                               \
    } while (0)

static void resolve_instance_functions(XrInstance instance) {
    WARRR_RESOLVE(createSession, xrCreateSession);
    WARRR_RESOLVE(destroySession, xrDestroySession);
    WARRR_RESOLVE(suggestBindings, xrSuggestInteractionProfileBindings);
    WARRR_RESOLVE(attachActionSets, xrAttachSessionActionSets);
    WARRR_RESOLVE(syncActions, xrSyncActions);
    WARRR_RESOLVE(waitFrame, xrWaitFrame);
    WARRR_RESOLVE(beginFrame, xrBeginFrame);
    WARRR_RESOLVE(endFrame, xrEndFrame);
    WARRR_RESOLVE(createReferenceSpace, xrCreateReferenceSpace);
    WARRR_RESOLVE(locateSpace, xrLocateSpace);
    WARRR_RESOLVE(destroySpace, xrDestroySpace);
    WARRR_RESOLVE(createActionSet, xrCreateActionSet);
    WARRR_RESOLVE(createAction, xrCreateAction);
    WARRR_RESOLVE(createActionSpace, xrCreateActionSpace);
    WARRR_RESOLVE(destroyActionSet, xrDestroyActionSet);
    WARRR_RESOLVE(stringToPath, xrStringToPath);
    WARRR_RESOLVE(pathToString, xrPathToString);
    WARRR_RESOLVE(getActionStatePose, xrGetActionStatePose);
    WARRR_RESOLVE(getActionStateFloat, xrGetActionStateFloat);
    WARRR_RESOLVE(getActionStateVector2f, xrGetActionStateVector2f);
    WARRR_RESOLVE(getActionStateBoolean, xrGetActionStateBoolean);
    WARRR_RESOLVE(createSwapchain, xrCreateSwapchain);
    WARRR_RESOLVE(enumerateSwapchainFormats, xrEnumerateSwapchainFormats);
    WARRR_RESOLVE(enumerateSwapchainImages, xrEnumerateSwapchainImages);
    WARRR_RESOLVE(acquireSwapchainImage, xrAcquireSwapchainImage);
    WARRR_RESOLVE(waitSwapchainImage, xrWaitSwapchainImage);
    WARRR_RESOLVE(releaseSwapchainImage, xrReleaseSwapchainImage);
    WARRR_RESOLVE(destroySwapchain, xrDestroySwapchain);
    WARRR_RESOLVE(getSystemProperties, xrGetSystemProperties);
}

WARRR_EXPORT XrResult XRAPI_CALL xrCreateApiLayerInstance(const XrInstanceCreateInfo* info,
                                                          const XrApiLayerCreateInfo* layerInfo,
                                                          XrInstance* instance) {
    if (!layerInfo || !layerInfo->nextInfo || !instance) return XR_ERROR_INITIALIZATION_FAILED;
    XrApiLayerNextInfo* nextInfo = layerInfo->nextInfo;
    if (!nextInfo->nextCreateApiLayerInstance) return XR_ERROR_INITIALIZATION_FAILED;

    g_state.nextGipa = nextInfo->nextGetInstanceProcAddr;

    XrApiLayerCreateInfo newLayerInfo = *layerInfo;
    newLayerInfo.nextInfo = nextInfo->next;
    XrResult res = nextInfo->nextCreateApiLayerInstance(info, &newLayerInfo, instance);
    if (XR_SUCCEEDED(res) && *instance != XR_NULL_HANDLE) {
        g_state.instance = *instance;
        resolve_instance_functions(*instance);
        warrr_log("instance created (%p), next gipa=%p", (void*)g_state.instance, (void*)g_state.nextGipa);
    }
    return res;
}

WARRR_EXPORT XrResult XRAPI_CALL xrNegotiateLoaderApiLayerInterface(const XrNegotiateLoaderInfo* loaderInfo,
                                                                    const char* layerName,
                                                                    XrNegotiateApiLayerRequest* apiLayerRequest) {
    if (!loaderInfo || !apiLayerRequest) return XR_ERROR_INITIALIZATION_FAILED;
    if (loaderInfo->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO) return XR_ERROR_INITIALIZATION_FAILED;
    if (loaderInfo->structVersion != XR_LOADER_INFO_STRUCT_VERSION) return XR_ERROR_INITIALIZATION_FAILED;
    if (loaderInfo->structSize != sizeof(XrNegotiateLoaderInfo)) return XR_ERROR_INITIALIZATION_FAILED;
    if (apiLayerRequest->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST) return XR_ERROR_INITIALIZATION_FAILED;
    if (apiLayerRequest->structVersion != XR_API_LAYER_INFO_STRUCT_VERSION) return XR_ERROR_INITIALIZATION_FAILED;
    if (apiLayerRequest->structSize != sizeof(XrNegotiateApiLayerRequest)) return XR_ERROR_INITIALIZATION_FAILED;
    if (loaderInfo->minInterfaceVersion > XR_CURRENT_LOADER_API_LAYER_VERSION ||
        loaderInfo->maxInterfaceVersion < XR_CURRENT_LOADER_API_LAYER_VERSION) {
        return XR_ERROR_INITIALIZATION_FAILED;
    }

    XrVersion apiVersion = XR_MAKE_VERSION(1, 0, 0);
    if (apiVersion < loaderInfo->minApiVersion) apiVersion = loaderInfo->minApiVersion;
    if (apiVersion > loaderInfo->maxApiVersion) apiVersion = loaderInfo->maxApiVersion;

    apiLayerRequest->layerInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    apiLayerRequest->layerApiVersion = apiVersion;
    apiLayerRequest->getInstanceProcAddr = &xrGetInstanceProcAddr;
    apiLayerRequest->createApiLayerInstance = &xrCreateApiLayerInstance;
    warrr_log("negotiated as layer '%s' (api %llx)", layerName ? layerName : "?", (unsigned long long)apiVersion);
    return XR_SUCCESS;
}
