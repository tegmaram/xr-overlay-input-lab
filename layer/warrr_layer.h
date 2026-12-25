// Warrr OpenXR explicit API layer - shared state and declarations.
#pragma once

#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#ifndef XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#endif

#include <openxr/openxr.h>
#include <vulkan/vulkan.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>

#include <cstdint>
#include <cstddef>

#include "warrr_mod_state.h"

#define WARRR_EXPORT extern "C" __attribute__((visibility("default")))

static const uint32_t kWarrrMaxSwapchainImages = 8;
static const uint32_t kWarrrQuadWidth = 720;
static const uint32_t kWarrrQuadHeight = 1280;
static const uint32_t kWarrrEspCellW = 1536;  // per-eye ESP cell (high-res, ~1.2 FOV aspect)
static const uint32_t kWarrrEspCellH = 1280;
static const uint32_t kWarrrAtlasWidth = kWarrrQuadWidth + 2 * kWarrrEspCellW;
static const uint32_t kWarrrAtlasHeight = kWarrrEspCellH;
static const float kWarrrPanelWidth = 0.34f;   // metres
static const float kWarrrPanelHeight = 0.604f; // metres (matches 720x1280 menu cell)

// Our action set ("warrr_menu").
struct WarrrActions {
    XrActionSet actionSet = XR_NULL_HANDLE;
    XrAction leftGripPose = XR_NULL_HANDLE;
    XrAction rightAimPose = XR_NULL_HANDLE;
    XrAction rightTrigger = XR_NULL_HANDLE;
    XrAction rightThumbstick = XR_NULL_HANDLE;
    XrAction leftMenuClick = XR_NULL_HANDLE;
    XrAction leftYClick = XR_NULL_HANDLE;
    XrAction leftXClick = XR_NULL_HANDLE;
    XrAction rightBClick = XR_NULL_HANDLE;
    XrAction rightAClick = XR_NULL_HANDLE;
    XrSpace leftGripSpace = XR_NULL_HANDLE;
    XrSpace rightAimSpace = XR_NULL_HANDLE;
    static const int kMaxProfiles = 4;
    XrPath profilePaths[kMaxProfiles] = {XR_NULL_PATH, XR_NULL_PATH, XR_NULL_PATH, XR_NULL_PATH};
    bool profileSuggested[kMaxProfiles] = {false, false, false, false};
    bool created = false;
    bool attached = false;
    bool spacesCreated = false;
    bool syncLogged = false;
    int syncCount = 0;
    bool menuDown = false;
    bool yDown = false;
    bool xDown = false;
    bool bDown = false;
    bool aDown = false;
};

// Our Vulkan quad swapchain + ImGui backend state.
struct WarrrQuad {
    bool ready = false;
    XrSwapchain swapchain = XR_NULL_HANDLE;
    uint32_t width = 720;
    uint32_t height = 900;
    int64_t format = 0;
    VkFormat vkFormat = VK_FORMAT_UNDEFINED;
    uint32_t imageCount = 0;
    XrSwapchainImageVulkanKHR images[kWarrrMaxSwapchainImages];
    VkImageView views[kWarrrMaxSwapchainImages];
    VkFramebuffer framebuffers[kWarrrMaxSwapchainImages];
    VkCommandBuffer commands[kWarrrMaxSwapchainImages];
    VkFence fences[kWarrrMaxSwapchainImages];
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    bool imguiReady = false;

    // Per frame
    XrPosef pose;   // quad pose in local space
    bool poseValid = false;
    bool imageReady = false;
    uint32_t imageIndex = 0;
    bool pointerHit = false;
    float pointerX = 0.0f;
    float pointerY = 0.0f;
};

struct WarrrState {
    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId systemId = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace localSpace = XR_NULL_HANDLE;
    XrSpace viewSpace = XR_NULL_HANDLE;

    PFN_xrGetInstanceProcAddr nextGipa = nullptr;

    // Next-layer entry points we wrap.
    PFN_xrCreateSession createSession = nullptr;
    PFN_xrDestroySession destroySession = nullptr;
    PFN_xrSuggestInteractionProfileBindings suggestBindings = nullptr;
    PFN_xrAttachSessionActionSets attachActionSets = nullptr;
    PFN_xrSyncActions syncActions = nullptr;
    PFN_xrWaitFrame waitFrame = nullptr;
    PFN_xrBeginFrame beginFrame = nullptr;
    PFN_xrEndFrame endFrame = nullptr;
    PFN_xrCreateReferenceSpace createReferenceSpace = nullptr;
    PFN_xrLocateSpace locateSpace = nullptr;
    PFN_xrDestroySpace destroySpace = nullptr;
    PFN_xrCreateActionSet createActionSet = nullptr;
    PFN_xrCreateAction createAction = nullptr;
    PFN_xrCreateActionSpace createActionSpace = nullptr;
    PFN_xrDestroyActionSet destroyActionSet = nullptr;
    PFN_xrStringToPath stringToPath = nullptr;
    PFN_xrPathToString pathToString = nullptr;
    PFN_xrGetActionStatePose getActionStatePose = nullptr;
    PFN_xrGetActionStateFloat getActionStateFloat = nullptr;
    PFN_xrGetActionStateVector2f getActionStateVector2f = nullptr;
    PFN_xrGetActionStateBoolean getActionStateBoolean = nullptr;
    PFN_xrCreateSwapchain createSwapchain = nullptr;
    PFN_xrEnumerateSwapchainFormats enumerateSwapchainFormats = nullptr;
    PFN_xrEnumerateSwapchainImages enumerateSwapchainImages = nullptr;
    PFN_xrAcquireSwapchainImage acquireSwapchainImage = nullptr;
    PFN_xrWaitSwapchainImage waitSwapchainImage = nullptr;
    PFN_xrReleaseSwapchainImage releaseSwapchainImage = nullptr;
    PFN_xrDestroySwapchain destroySwapchain = nullptr;
    PFN_xrGetSystemProperties getSystemProperties = nullptr;
    uint32_t maxLayerCount = 8;

    // Auto-resized menu quad dimensions (updated from ImGui auto-fit each frame).
    uint32_t menu_tex_h = kWarrrQuadHeight;
    float menu_world_w = kWarrrPanelWidth;
    float menu_world_h = kWarrrPanelHeight;

    // Vulkan binding captured from xrCreateSession.
    bool vulkanBinding = false;
    VkInstance vkInstance = VK_NULL_HANDLE;
    VkPhysicalDevice vkPhysicalDevice = VK_NULL_HANDLE;
    VkDevice vkDevice = VK_NULL_HANDLE;
    uint32_t queueFamilyIndex = 0;
    uint32_t queueIndex = 0;
    VkQueue vkQueue = VK_NULL_HANDLE;

    // Frame state
    XrTime predictedDisplayTime = 0;
    bool shouldRender = false;
    bool frameBegun = false;
    bool sessionCreated = false;

    WarrrActions actions;
    WarrrQuad quad;
};

extern WarrrState g_state;

// Per-frame projection views captured from the app's projection layer in
// xrEndFrame (used to place the stereo ESP overlay quads).
struct WarrrEspView {
    bool valid = false;
    XrPosef pose{};
    XrFovf fov{};
};
extern float g_move_x;
extern float g_move_y;
extern bool g_trigger_down;
extern bool g_ui_hover;
extern bool g_aim_valid;
extern float g_aim_head_x, g_aim_head_y, g_aim_head_z;  // aim dir in OpenXR head-local axes
extern float g_hand_head_x, g_hand_head_y, g_hand_head_z;  // right hand pos in OpenXR head-local axes
extern WarrrEspView g_esp_views[2];
extern int g_esp_view_count;
extern XrSpace g_esp_space;

// Logging (only when /data/local/tmp/.dt/m/y exists or WARRR_DEBUG is set).
bool warrr_log_enabled();
void warrr_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// Render / UI (warrr_render.cpp)
bool warrr_render_init();
void warrr_render_shutdown();
void warrr_render_frame(XrTime predictedDisplayTime);

// Actions / input helpers (warrr_layer.cpp)
void warrr_poll_menu_toggle(XrTime predictedDisplayTime);
void warrr_get_pointer_inputs(bool* triggerDown, float* scrollY);
void warrr_actions_create();
void warrr_actions_create_spaces();
void warrr_actions_destroy();

// Small math helpers.
inline XrVector3f xr_vec_rotate(const XrQuaternionf& q, const XrVector3f& v) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float tx = 2.0f * (y * v.z - z * v.y);
    const float ty = 2.0f * (z * v.x - x * v.z);
    const float tz = 2.0f * (x * v.y - y * v.x);
    XrVector3f r;
    r.x = v.x + w * tx + (y * tz - z * ty);
    r.y = v.y + w * ty + (z * tx - x * tz);
    r.z = v.z + w * tz + (x * ty - y * tx);
    return r;
}

inline XrQuaternionf xr_quat_mul(const XrQuaternionf& a, const XrQuaternionf& b) {
    XrQuaternionf r;
    r.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
    r.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
    r.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
    r.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
    return r;
}

inline XrPosef xr_pose_mul(const XrPosef& a, const XrPosef& b) {
    XrPosef r;
    r.orientation = xr_quat_mul(a.orientation, b.orientation);
    XrVector3f t = xr_vec_rotate(a.orientation, b.position);
    r.position.x = a.position.x + t.x;
    r.position.y = a.position.y + t.y;
    r.position.z = a.position.z + t.z;
    return r;
}

inline XrPosef xr_pose_identity() {
    XrPosef p;
    p.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    p.position = {0.0f, 0.0f, 0.0f};
    return p;
}

inline XrQuaternionf xr_quat_axis_angle(float ax, float ay, float az, float degrees) {
    const float rad = degrees * 3.14159265358979323846f / 180.0f;
    const float s = 0.5f * rad;
    const float sn = __builtin_sinf(s);
    XrQuaternionf q;
    q.x = ax * sn;
    q.y = ay * sn;
    q.z = az * sn;
    q.w = __builtin_cosf(s);
    return q;
}
