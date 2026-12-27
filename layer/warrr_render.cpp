// Warrr layer Vulkan quad swapchain + Dear ImGui panel + pointer.
#include "warrr_layer.h"
#include "warrr_il2cpp.h"

#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui.h>
#include <imgui_impl_vulkan.h>

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <vector>

// Shared UI metrics: wider panel, smaller type and controls, tighter rounding.
static constexpr float kUiBodyPx = 18.0f;
static constexpr float kUiSmallPx = 12.0f;
static constexpr float kUiLabelPx = 13.5f;
static constexpr float kUiRowH = 32.0f;
static constexpr float kUiBtnH = 30.0f;

static float v_len(const WarrrVec3& v) { return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z); }
static WarrrVec3 v_norm(WarrrVec3 v) { float l = v_len(v); if (l < 1e-5f) return {0,0,1}; return {v.x/l, v.y/l, v.z/l}; }
static WarrrVec3 v_cross(WarrrVec3 a, WarrrVec3 b) { return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x}; }
static WarrrVec3 v_add(WarrrVec3 a, WarrrVec3 b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
static WarrrVec3 v_mul(WarrrVec3 a, float s) { return {a.x*s, a.y*s, a.z*s}; }

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static XrPosef pose_inverse(const XrPosef& p) {
    XrPosef inv;
    inv.orientation = {-p.orientation.x, -p.orientation.y, -p.orientation.z, p.orientation.w};
    XrVector3f neg = {-p.position.x, -p.position.y, -p.position.z};
    inv.position = xr_vec_rotate(inv.orientation, neg);
    return inv;
}

static bool locate_space(XrSpace space, XrTime time, XrPosef* out) {
    if (!g_state.locateSpace || space == XR_NULL_HANDLE || g_state.localSpace == XR_NULL_HANDLE || !out) return false;
    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
    if (XR_FAILED(g_state.locateSpace(space, g_state.localSpace, time, &loc))) return false;
    const XrSpaceLocationFlags need = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if ((loc.locationFlags & need) != need) return false;
    *out = loc.pose;
    return true;
}

// Panel pose: anchored above the left controller grip, facing the player.
static XrPosef compute_quad_pose(XrTime time) {
    static int pose_calls = 0, pose_fallbacks = 0;
    pose_calls++;
    XrPosef grip;
    if (locate_space(g_state.actions.leftGripSpace, time, &grip)) {
        XrPosef offset = xr_pose_identity();
        offset.position.x = 0.0f;
        offset.position.y = 0.12f;
        offset.position.z = -0.05f;
        offset.orientation = xr_quat_axis_angle(1.0f, 0.0f, 0.0f, -25.0f);
        return xr_pose_mul(grip, offset);
    }
    pose_fallbacks++;
    if ((pose_calls % 720) == 0)
        warrr_log("pose: calls=%d fallbacks=%d", pose_calls, pose_fallbacks);
    XrPosef fallback = xr_pose_identity();
    fallback.position.x = -0.40f;
    fallback.position.y = 0.10f;
    fallback.position.z = -0.72f;
    return fallback;
}

// Ray/panel intersection. Returns panel pixel coordinates on hit.
static bool pointer_intersect(const XrPosef& aim, const XrPosef& quad, float width, float height,
                              float* px, float* py) {
    const XrPosef inv = pose_inverse(quad);
    const XrVector3f rel = {aim.position.x - quad.position.x,
                            aim.position.y - quad.position.y,
                            aim.position.z - quad.position.z};
    const XrVector3f originLocal = xr_vec_rotate(inv.orientation, rel);
    const XrVector3f forward = {0.0f, 0.0f, -1.0f};
    const XrVector3f dir = xr_vec_rotate(aim.orientation, forward);
    const XrVector3f dirLocal = xr_vec_rotate(inv.orientation, dir);

    if (std::fabs(dirLocal.z) < 1e-4f) return false;
    const float t = -originLocal.z / dirLocal.z;
    if (t < 0.0f) return false;

    const float hx = originLocal.x + dirLocal.x * t;
    const float hy = originLocal.y + dirLocal.y * t;
    const float halfW = g_state.menu_world_w * 0.5f;
    const float halfH = g_state.menu_world_h * 0.5f;
    if (std::fabs(hx) > halfW || std::fabs(hy) > halfH) return false;

    const float u = (hx + halfW) / (2.0f * halfW);
    const float v = (hy + halfH) / (2.0f * halfH);
    *px = u * width;
    *py = (1.0f - v) * height;  // Flip: texture V is bottom-up, ImGui is top-down.
    return true;
}

// ---------------------------------------------------------------------------
// Vulkan setup
// ---------------------------------------------------------------------------

static VkFormat pick_format(const int64_t* formats, uint32_t count, int64_t* chosen) {
    const VkFormat prefer[] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM,
                               VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB};
    for (VkFormat want : prefer) {
        for (uint32_t i = 0; i < count; i++) {
            if (formats[i] == (int64_t)want) {
                *chosen = formats[i];
                return want;
            }
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        const VkFormat f = (VkFormat)formats[i];
        if (f == VK_FORMAT_R8G8B8A8_SRGB || f == VK_FORMAT_R8G8B8A8_UNORM ||
            f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_B8G8R8A8_UNORM) {
            *chosen = formats[i];
            return f;
        }
    }
    return VK_FORMAT_UNDEFINED;
}

static bool create_swapchain() {
    WarrrQuad& q = g_state.quad;
    if (!g_state.enumerateSwapchainFormats || !g_state.createSwapchain || g_state.session == XR_NULL_HANDLE) return false;

    uint32_t formatCount = 0;
    if (XR_FAILED(g_state.enumerateSwapchainFormats(g_state.session, 0, &formatCount, nullptr)) || formatCount == 0) {
        warrr_log("enumerateSwapchainFormats failed");
        return false;
    }
    if (formatCount == 0 || formatCount > 1024) {
        warrr_log("enumerateSwapchainFormats unexpected count=%u", formatCount);
        return false;
    }
    std::vector<int64_t> formats(formatCount);
    uint32_t outCount = formatCount;
    XrResult fmtRes = g_state.enumerateSwapchainFormats(g_state.session, formatCount, &outCount, formats.data());
    formatCount = outCount < formats.size() ? outCount : (uint32_t)formats.size();
    if (XR_FAILED(fmtRes) || formatCount == 0) {
        warrr_log("enumerateSwapchainFormats(list) failed res=%d count=%u", (int)fmtRes, formatCount);
        return false;
    }
    q.vkFormat = pick_format(formats.data(), formatCount, &q.format);
    if (q.vkFormat == VK_FORMAT_UNDEFINED) {
        warrr_log("no swapchain format available");
        return false;
    }

    XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    ci.createFlags = 0;
    ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    ci.format = q.format;
    ci.sampleCount = 1;
    ci.width = q.width;
    ci.height = q.height;
    ci.faceCount = 1;
    ci.arraySize = 1;
    ci.mipCount = 1;
    XrResult res = g_state.createSwapchain(g_state.session, &ci, &q.swapchain);
    if (XR_FAILED(res)) {
        warrr_log("createSwapchain(%ux%u fmt=%lld) failed: %d", q.width, q.height, (long long)q.format, (int)res);
        q.swapchain = XR_NULL_HANDLE;
        return false;
    }

    uint32_t imageCount = 0;
    if (XR_FAILED(g_state.enumerateSwapchainImages(q.swapchain, 0, &imageCount, nullptr)) || imageCount == 0) {
        warrr_log("enumerateSwapchainImages(count) failed");
        return false;
    }
    if (imageCount > kWarrrMaxSwapchainImages) {
        warrr_log("swapchain has %u images, clamping to %u", imageCount, kWarrrMaxSwapchainImages);
        imageCount = kWarrrMaxSwapchainImages;
    }
    q.imageCount = imageCount;
    for (uint32_t i = 0; i < imageCount; i++) {
        q.images[i] = XrSwapchainImageVulkanKHR{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR};
        q.images[i].next = nullptr;
    }
    if (XR_FAILED(g_state.enumerateSwapchainImages(q.swapchain, imageCount, &imageCount,
                                                   (XrSwapchainImageBaseHeader*)q.images))) {
        warrr_log("enumerateSwapchainImages(list) failed");
        return false;
    }
    warrr_log("atlas swapchain: %ux%u format=%lld images=%u", q.width, q.height, (long long)q.format, q.imageCount);
    return true;
}

static bool create_vulkan_objects() {
    WarrrQuad& q = g_state.quad;
    VkDevice dev = g_state.vkDevice;

    VkAttachmentDescription color{};
    color.format = q.vkFormat;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;

    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rpci.attachmentCount = 1;
    rpci.pAttachments = &color;
    rpci.subpassCount = 1;
    rpci.pSubpasses = &subpass;
    rpci.dependencyCount = 1;
    rpci.pDependencies = &dep;
    if (vkCreateRenderPass(dev, &rpci, nullptr, &q.renderPass) != VK_SUCCESS) {
        warrr_log("vkCreateRenderPass failed");
        return false;
    }

    for (uint32_t i = 0; i < q.imageCount; i++) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = q.images[i].image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = q.vkFormat;
        vci.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                          VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(dev, &vci, nullptr, &q.views[i]) != VK_SUCCESS) {
            warrr_log("vkCreateImageView(%u) failed", i);
            return false;
        }
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = q.renderPass;
        fci.attachmentCount = 1;
        fci.pAttachments = &q.views[i];
        fci.width = q.width;
        fci.height = q.height;
        fci.layers = 1;
        if (vkCreateFramebuffer(dev, &fci, nullptr, &q.framebuffers[i]) != VK_SUCCESS) {
            warrr_log("vkCreateFramebuffer(%u) failed", i);
            return false;
        }
    }

    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = g_state.queueFamilyIndex;
    if (vkCreateCommandPool(dev, &pci, nullptr, &q.commandPool) != VK_SUCCESS) {
        warrr_log("vkCreateCommandPool failed");
        return false;
    }
    VkCommandBufferAllocateInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbi.commandPool = q.commandPool;
    cbi.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbi.commandBufferCount = q.imageCount;
    if (vkAllocateCommandBuffers(dev, &cbi, q.commands) != VK_SUCCESS) {
        warrr_log("vkAllocateCommandBuffers failed");
        return false;
    }

    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (uint32_t i = 0; i < q.imageCount; i++) {
        if (vkCreateFence(dev, &fci, nullptr, &q.fences[i]) != VK_SUCCESS) {
            warrr_log("vkCreateFence(%u) failed", i);
            return false;
        }
    }
    return true;
}

// Loader handed to the ImGui Vulkan backend (compiled with IMGUI_IMPL_VULKAN_NO_PROTOTYPES).
static PFN_vkVoidFunction imgui_vulkan_loader(const char* name, void* user) {
    (void)user;
    if (g_state.vkDevice != VK_NULL_HANDLE) {
        PFN_vkVoidFunction fn = vkGetDeviceProcAddr(g_state.vkDevice, name);
        if (fn) return fn;
    }
    if (g_state.vkInstance != VK_NULL_HANDLE) return vkGetInstanceProcAddr(g_state.vkInstance, name);
    return nullptr;
}

static ImGuiContext* g_imguiContext = nullptr;
static ImFont* g_fontSmall = nullptr;

static bool init_imgui() {
    WarrrQuad& q = g_state.quad;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    g_imguiContext = ImGui::GetCurrentContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2((float)q.width, (float)q.height);
    io.DeltaTime = 1.0f / 72.0f;

    // Prefer a real system font; slightly smaller than the old 24px text so
    // the wider menu stays airy instead of bunching every control together.
    ImFont* font = io.Fonts->AddFontFromFileTTF("/system/fonts/Roboto-Regular.ttf", kUiBodyPx);
    g_fontSmall = io.Fonts->AddFontFromFileTTF("/system/fonts/Roboto-Regular.ttf", kUiSmallPx);
    if (!font) {
        io.Fonts->AddFontDefault();
        io.FontGlobalScale = 1.5f;
        warrr_log("ImGui: using scaled default font");
    } else {
        warrr_log("ImGui: loaded Roboto %.0fpx + %.0fpx", kUiBodyPx, kUiSmallPx);
    }

    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 8.0f;
    st.WindowBorderSize = 1.0f;
    st.FrameRounding = 6.0f;
    st.GrabRounding = 4.0f;
    st.PopupRounding = 6.0f;
    st.ScrollbarRounding = 4.0f;
    st.TabRounding = 5.0f;
    st.ChildRounding = 6.0f;
    st.WindowPadding = ImVec2(14.0f, 10.0f);
    st.FramePadding = ImVec2(7.0f, 3.0f);
    st.ItemSpacing = ImVec2(6.0f, 3.0f);
    st.ItemInnerSpacing = ImVec2(6.0f, 3.0f);
    st.ScrollbarSize = 8.0f;
    st.GrabMinSize = 12.0f;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = ImVec4(0.95f, 0.95f, 0.96f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.60f, 0.60f, 0.63f, 1.0f);
    c[ImGuiCol_WindowBg] = ImVec4(0.059f, 0.059f, 0.063f, 0.985f);
    c[ImGuiCol_ChildBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.08f, 0.085f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.23f, 0.23f, 0.25f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.11f, 0.11f, 0.12f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.17f, 0.19f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.21f, 0.21f, 0.23f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.145f, 0.145f, 0.16f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.22f, 0.24f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.85f, 0.85f, 0.88f, 1.0f);
    c[ImGuiCol_Separator] = ImVec4(0.30f, 0.30f, 0.32f, 0.65f);
    c[ImGuiCol_Header] = ImVec4(0.085f, 0.115f, 0.16f, 0.95f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.12f, 0.19f, 0.28f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.16f, 0.26f, 0.38f, 1.0f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0.08f, 0.08f, 0.085f, 0.6f);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(0.33f, 0.33f, 0.36f, 1.0f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.42f, 0.42f, 0.46f, 1.0f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.50f, 0.50f, 0.55f, 1.0f);

    ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_1, g_state.vkDevice, imgui_vulkan_loader, nullptr);

    ImGui_ImplVulkan_InitInfo ii{};
    ii.ApiVersion = VK_API_VERSION_1_1;
    ii.Instance = g_state.vkInstance;
    ii.PhysicalDevice = g_state.vkPhysicalDevice;
    ii.Device = g_state.vkDevice;
    ii.QueueFamily = g_state.queueFamilyIndex;
    ii.Queue = g_state.vkQueue;
    ii.DescriptorPoolSize = 16;
    ii.MinImageCount = q.imageCount >= 2 ? q.imageCount : 2;
    ii.ImageCount = ii.MinImageCount;
    ii.PipelineInfoMain.RenderPass = q.renderPass;
    ii.PipelineInfoMain.Subpass = 0;
    ii.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    if (!ImGui_ImplVulkan_Init(&ii)) {
        warrr_log("ImGui_ImplVulkan_Init failed");
        return false;
    }
    q.imguiReady = true;
    return true;
}

bool warrr_render_init() {
    WarrrQuad& q = g_state.quad;
    if (q.ready) return true;
    if (!g_state.vulkanBinding || g_state.vkDevice == VK_NULL_HANDLE || g_state.vkQueue == VK_NULL_HANDLE) {
        warrr_log("render init skipped: no Vulkan session binding");
        return false;
    }
    q.width = kWarrrAtlasWidth;      // menu cell | left-eye ESP cell | right-eye ESP cell
    q.height = kWarrrAtlasHeight;
    memset(q.images, 0, sizeof(q.images));
    memset(q.views, 0, sizeof(q.views));
    memset(q.framebuffers, 0, sizeof(q.framebuffers));
    memset(q.commands, 0, sizeof(q.commands));
    memset(q.fences, 0, sizeof(q.fences));

    if (!create_swapchain()) return false;
    if (!create_vulkan_objects()) return false;
    if (!init_imgui()) return false;
    q.ready = true;
    warrr_log("render ready (ImGui %s)", IMGUI_VERSION);
    return true;
}

void warrr_render_shutdown() {
    WarrrQuad& q = g_state.quad;
    if (q.imguiReady) {
        if (g_imguiContext) ImGui::SetCurrentContext(g_imguiContext);
        ImGui_ImplVulkan_Shutdown();
        ImGui::DestroyContext();
        g_imguiContext = nullptr;
        q.imguiReady = false;
    }
    VkDevice dev = g_state.vkDevice;
    if (dev != VK_NULL_HANDLE) {
        for (uint32_t i = 0; i < q.imageCount; i++) {
            if (q.fences[i]) vkDestroyFence(dev, q.fences[i], nullptr);
            if (q.framebuffers[i]) vkDestroyFramebuffer(dev, q.framebuffers[i], nullptr);
            if (q.views[i]) vkDestroyImageView(dev, q.views[i], nullptr);
            q.fences[i] = VK_NULL_HANDLE;
            q.framebuffers[i] = VK_NULL_HANDLE;
            q.views[i] = VK_NULL_HANDLE;
        }
        if (q.commandPool) vkDestroyCommandPool(dev, q.commandPool, nullptr);
        if (q.renderPass) vkDestroyRenderPass(dev, q.renderPass, nullptr);
    }
    q.commandPool = VK_NULL_HANDLE;
    q.renderPass = VK_NULL_HANDLE;
    if (q.swapchain != XR_NULL_HANDLE && g_state.destroySwapchain) g_state.destroySwapchain(q.swapchain);
    q.swapchain = XR_NULL_HANDLE;
    q.imageCount = 0;
    q.ready = false;
}

// ---------------------------------------------------------------------------
// Per-frame UI + render
// ---------------------------------------------------------------------------

static void draw_fit_text(ImDrawList* dl, ImVec2 pos, float maxW, ImU32 col, const char* text,
                          ImFont* font = nullptr, float fsize = 0.0f) {
    if (!text || !text[0] || maxW < 6.0f) return;
    if (font) ImGui::PushFont(font, fsize > 0.0f ? fsize : font->LegacySize);
    if (ImGui::CalcTextSize(text).x <= maxW) {
        dl->AddText(pos, col, text);
    } else {
        char out[160];
        const size_t n = std::min(sizeof(out) - 1, strlen(text));
        memcpy(out, text, n);
        out[n] = 0;
        const float w = ImGui::CalcTextSize(out).x;
        if (w > maxW) {
            int k = (int)n;
            while (k > 3) {
                out[k - 2] = '.'; out[k - 1] = '.'; out[k] = 0;
                if (ImGui::CalcTextSize(out).x <= maxW) break;
                k--;
            }
        }
        dl->AddText(pos, col, out);
    }
    if (font) ImGui::PopFont();
}

// ---------------------------------------------------------------------------
// Minimal UI widgets (compact, high-contrast, VR-friendly, no icon clutter)
// ---------------------------------------------------------------------------

static void section_label(const char* title) {
    if (g_fontSmall) ImGui::PushFont(g_fontSmall, kUiLabelPx);
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    ImGui::TextColored(ImVec4(0.48f, 0.72f, 0.98f, 1.0f), "%s", title);
    if (g_fontSmall) ImGui::PopFont();
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
}

static bool group_header(const char* id, const char* title, const char* summary, bool default_open) {
    char label[256];
    if (summary && summary[0])
        snprintf(label, sizeof(label), "%s   %s###%s", title, summary, id);
    else
        snprintf(label, sizeof(label), "%s###%s", title, id);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
    if (default_open) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.075f, 0.10f, 0.14f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.11f, 0.17f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.14f, 0.23f, 0.34f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
    const bool open = ImGui::CollapsingHeader(label, flags);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    if (open) ImGui::Dummy(ImVec2(1.0f, 1.0f));
    return open;
}

// Compact toggle row: label left, ON/OFF pill right.
static bool min_toggle(const char* id, const char* label, bool* value, float width) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = kUiRowH;
    const bool clicked = ImGui::InvisibleButton("##t", ImVec2(width, h));
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 b(p.x + width, p.y + h);
    const ImU32 bg = *value ? IM_COL32(22, 84, 126, hovered ? 255 : 235)
                            : (hovered ? IM_COL32(30, 36, 47, 245) : IM_COL32(18, 22, 29, 240));
    dl->AddRectFilled(p, b, bg, 6.0f);
    dl->AddRect(p, b, *value ? IM_COL32(70, 150, 205, 220) : IM_COL32(42, 50, 64, 200), 6.0f, 0, 1.0f);
    const float ty = p.y + (h - ImGui::GetFontSize()) * 0.5f;
    dl->AddText(ImVec2(p.x + 10.0f, ty), IM_COL32(240, 245, 252, 255), label);
    const char* state = *value ? "ON" : "OFF";
    const ImVec2 ts = ImGui::CalcTextSize(state);
    const float pillW = 48.0f, pillH = 20.0f;
    const ImVec2 pp(p.x + width - pillW - 8.0f, p.y + (h - pillH) * 0.5f);
    dl->AddRectFilled(pp, ImVec2(pp.x + pillW, pp.y + pillH),
                      *value ? IM_COL32(105, 192, 255, 255) : IM_COL32(48, 56, 72, 255), pillH * 0.5f);
    dl->AddText(ImVec2(pp.x + (pillW - ts.x) * 0.5f, pp.y + (pillH - ts.y) * 0.5f),
                *value ? IM_COL32(8, 22, 34, 255) : IM_COL32(170, 180, 198, 255), state);
    ImGui::PopID();
    if (clicked) *value = !*value;
    return clicked;
}

static void min_slider(const char* id, const char* label, float* val, float mn, float mx, const char* fmt, float width) {
    ImGui::PushID(id);
    if (g_fontSmall) ImGui::PushFont(g_fontSmall, kUiLabelPx);
    ImGui::TextUnformatted(label);
    if (g_fontSmall) ImGui::PopFont();
    ImGui::SetNextItemWidth(width);
    ImGui::SliderFloat("##s", val, mn, mx, fmt);
    ImGui::PopID();
}

static void min_slider_int(const char* id, const char* label, int* val, int mn, int mx, const char* fmt, float width) {
    ImGui::PushID(id);
    if (g_fontSmall) ImGui::PushFont(g_fontSmall, kUiLabelPx);
    ImGui::TextUnformatted(label);
    if (g_fontSmall) ImGui::PopFont();
    ImGui::SetNextItemWidth(width);
    ImGui::SliderInt("##s", val, mn, mx, fmt);
    ImGui::PopID();
}

static int min_segment(const char* id, const char* label, int* value, const char* const* opts, int n, float width) {
    ImGui::PushID(id);
    if (label && label[0]) {
        if (g_fontSmall) ImGui::PushFont(g_fontSmall, kUiLabelPx);
        ImGui::TextUnformatted(label);
        if (g_fontSmall) ImGui::PopFont();
    }
    const float gap = 4.0f;
    const float bw = (width - gap * (float)(n - 1)) / (float)n;
    int clicked = *value;
    for (int i = 0; i < n; i++) {
        ImGui::PushID(i);
        const bool active = (*value == i);
        if (i) ImGui::SameLine(0.0f, gap);
        ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(0.82f, 0.93f, 1.0f, 1.0f) : ImVec4(0.09f, 0.11f, 0.15f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? ImVec4(0.90f, 0.96f, 1.0f, 1.0f) : ImVec4(0.14f, 0.18f, 0.24f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, active ? ImVec4(0.82f, 0.93f, 1.0f, 1.0f) : ImVec4(0.10f, 0.13f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.04f, 0.09f, 0.14f, 1.0f) : ImVec4(0.80f, 0.85f, 0.92f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
        if (ImGui::Button(opts[i], ImVec2(bw, 26.0f))) clicked = i;
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
        ImGui::PopID();
    }
    ImGui::PopID();
    *value = clicked;
    return clicked;
}

enum MinBtnStyle { MB_NORMAL = 0, MB_BLUE = 1, MB_PURPLE = 2, MB_RED = 3 };

static bool min_button(const char* label, float width, float height = kUiBtnH, MinBtnStyle style = MB_NORMAL) {
    if (height > kUiBtnH) height = kUiBtnH;
    ImVec4 bg, hov, act, txt;
    switch (style) {
        case MB_BLUE:   bg = ImVec4(0.12f, 0.42f, 0.64f, 1.0f); hov = ImVec4(0.17f, 0.53f, 0.77f, 1.0f); act = ImVec4(0.10f, 0.34f, 0.52f, 1.0f); txt = ImVec4(0.95f, 0.98f, 1.0f, 1.0f); break;
        case MB_PURPLE: bg = ImVec4(0.34f, 0.24f, 0.58f, 1.0f); hov = ImVec4(0.44f, 0.33f, 0.72f, 1.0f); act = ImVec4(0.27f, 0.18f, 0.48f, 1.0f); txt = ImVec4(0.96f, 0.94f, 1.0f, 1.0f); break;
        case MB_RED:    bg = ImVec4(0.48f, 0.15f, 0.17f, 1.0f); hov = ImVec4(0.64f, 0.22f, 0.25f, 1.0f); act = ImVec4(0.38f, 0.11f, 0.13f, 1.0f); txt = ImVec4(1.0f, 0.93f, 0.93f, 1.0f); break;
        default:        bg = ImVec4(0.075f, 0.095f, 0.13f, 1.0f); hov = ImVec4(0.13f, 0.17f, 0.23f, 1.0f); act = ImVec4(0.09f, 0.12f, 0.17f, 1.0f); txt = ImVec4(0.88f, 0.92f, 0.97f, 1.0f); break;
    }
    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
    ImGui::PushStyleColor(ImGuiCol_Text, txt);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
    const bool clicked = ImGui::Button(label, ImVec2(width, height));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return clicked;
}

static int draw_tabs_min(float contentW, int active, const char* const* names, int n) {
    const float gap = 6.0f;
    const float w = (contentW - gap * (float)(n - 1)) / (float)n;
    int clicked = active;
    for (int i = 0; i < n; i++) {
        ImGui::PushID(i);
        if (i) ImGui::SameLine(0.0f, gap);
        const bool on = (i == active);
        ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.82f, 0.93f, 1.0f, 1.0f) : ImVec4(0.07f, 0.09f, 0.12f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? ImVec4(0.90f, 0.96f, 1.0f, 1.0f) : ImVec4(0.12f, 0.16f, 0.22f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, on ? ImVec4(0.82f, 0.93f, 1.0f, 1.0f) : ImVec4(0.09f, 0.12f, 0.17f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, on ? ImVec4(0.04f, 0.09f, 0.14f, 1.0f) : ImVec4(0.80f, 0.85f, 0.92f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
        if (ImGui::Button(names[i], ImVec2(w, 28.0f))) clicked = i;
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
        ImGui::PopID();
    }
    return clicked;
}

static void apply_max_gun_preset() {
    g_mod_state.damage_mult = 25.0f;
    g_mod_state.no_recoil = true;
    g_mod_state.no_spread = true;
    g_mod_state.rapid_fire = true;
    g_mod_state.rapid_delay = 0.025f;
    g_mod_state.infinite_ammo = true;
    g_mod_state.gun_push_mult = 5.0f;
    g_mod_state.gun_range_mult = 3.0f;
    g_mod_state.extra_pellets = 4;
}

static void draw_ui(float width, float height) {
    static int tab = 0;
    if (g_mod_state.panel_minimized) return;
    if (g_mod_state.tab < 0 || g_mod_state.tab > 3) g_mod_state.tab = 0;
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, height));
    ImGui::Begin("##WarrrMod", nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings);

    const float contentW = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    // Minimal header.
    draw_fit_text(dl, p0 + ImVec2(0, 0), 260.0f, IM_COL32(245, 247, 250, 255), "THE WARRR");
    char fps[32];
    snprintf(fps, sizeof(fps), "%.0f FPS · 2.9", ImGui::GetIO().Framerate);
    const float fw = g_fontSmall ? g_fontSmall->CalcTextSizeA(kUiSmallPx, 1000.0f, 0.0f, fps).x : 0.0f;
    if (g_fontSmall) draw_fit_text(dl, p0 + ImVec2(contentW - fw, 6.0f), fw + 2.0f, IM_COL32(130, 142, 160, 255), fps, g_fontSmall, kUiSmallPx);
    ImGui::Dummy(ImVec2(1.0f, 22.0f));

    static const char* kTabs[4] = { "VISUALS", "AIMBOT", "SPAWNER", "MISC" };
    const int nt = draw_tabs_min(contentW, tab, kTabs, 4);
    if (nt != tab) tab = nt;
    g_mod_state.tab = tab;
    ImGui::Dummy(ImVec2(1.0f, 2.0f));

    if (tab == 0) {
        // ---------------- VISUALS ----------------
        min_toggle("esp", "ESP", &g_mod_state.enable_esp, contentW);
        if (g_mod_state.enable_esp) {
            min_toggle("teamchk", "TEAM CHECK", &g_mod_state.esp_team_filter, contentW);
            min_toggle("boxes", "BOXES", &g_mod_state.esp_boxes, contentW);
            min_toggle("names", "NAMES", &g_mod_state.esp_names, contentW);
            min_toggle("dist", "DISTANCE", &g_mod_state.esp_distance, contentW);
            min_toggle("info", "K/D INFO", &g_mod_state.esp_info, contentW);
            min_toggle("dot", "HEAD MARKER", &g_mod_state.esp_head_dot, contentW);
            min_toggle("lines", "SNAPLINES", &g_mod_state.esp_snaplines, contentW);
            min_toggle("hud", "LOCAL HUD", &g_mod_state.esp_local_hud, contentW);
            min_toggle("cross", "GREEN HIT CROSSHAIR", &g_mod_state.esp_crosshair, contentW);
            min_toggle("fovring", "AIM FOV RING (AROUND CROSSHAIR)", &g_mod_state.esp_fov_circle, contentW);
            min_slider("range", "MAX DISTANCE", &g_mod_state.esp_distance_max, 10.0f, 300.0f, "%.0f m", contentW);
            if (g_fontSmall) {
                ImGui::PushFont(g_fontSmall, kUiSmallPx);
                ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "Enemies RED · teammates CYAN · crosshair = muzzle hit point");
                ImGui::PopFont();
            }
        }
        {
            if (g_fontSmall) {
                ImGui::PushFont(g_fontSmall, kUiSmallPx);
                ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "Menu toggle: LEFT Y only. Enemies RED · teammates CYAN · crosshair = muzzle hit point");
                ImGui::PopFont();
            }
        }
    } else if (tab == 1) {
        // ---------------- AIMBOT ----------------
        min_toggle("aim", "AIMBOT", &g_mod_state.aimbot, contentW);
        min_toggle("wallbang", "SILENT AIM (SHOOT THROUGH WALLS)", &g_mod_state.silent_wallbang, contentW);
        {
            static const char* kModes[2] = { "CROSSHAIR", "NEAREST" };
            min_segment("aimmode", "PRIORITY", &g_mod_state.aim_mode, kModes, 2, contentW);
        }
        min_toggle("autoshoot", "AUTO SHOOT", &g_mod_state.auto_shoot, contentW);
        min_toggle("head", "TARGET HEAD", &g_mod_state.aim_head, contentW);
        min_toggle("teamchk", "IGNORE TEAMMATES", &g_mod_state.aim_team_check, contentW);
        min_toggle("trig", "ONLY WHILE TRIGGER", &g_mod_state.aim_trigger_only, contentW);
        min_slider("fov", "FOV CONE", &g_mod_state.aim_fov, 1.0f, 60.0f, "%.1f deg", contentW);
        min_slider("range", "MAX RANGE", &g_mod_state.aim_range, 5.0f, 150.0f, "%.0f m", contentW);
        min_slider("smooth", "MUZZLE SMOOTH", &g_mod_state.aim_smooth, 1.0f, 10.0f, "%.1fx", contentW);
        if (g_fontSmall) {
            ImGui::PushFont(g_fontSmall, kUiSmallPx);
            if (g_bridge_frame.aim_active)
                ImGui::TextColored(ImVec4(0.45f, 0.88f, 0.62f, 1.0f), "LOCK: %s  %.1f°", g_bridge_frame.aim_name, g_bridge_frame.aim_angle);
            else
                ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "LOCK: none inside FOV");
            ImGui::PopFont();
        }
    } else if (tab == 2) {
        // ---------------- SPAWNER ----------------
        min_toggle("prev", "RAY + SPIRAL PREVIEW", &g_mod_state.spawn_preview_enabled, contentW);
        if (group_header("spawn_style", "PREVIEW STYLE", "range · speed · hand slot", false)) {
            min_toggle("ray", "POINTER RAY", &g_mod_state.spawn_ray, contentW);
            min_toggle("spiral", "ANIMATED SPIRAL", &g_mod_state.spawn_spiral, contentW);
            static const char* kSlots[2] = { "SLOT 0", "SLOT 1" };
            min_segment("slot", "GIVE SLOT", &g_mod_state.spawn_slot, kSlots, 2, contentW);
            min_slider("range", "POINTER RANGE", &g_mod_state.spawn_range, 3.0f, 60.0f, "%.0f m", contentW);
            min_slider("spin", "SPIRAL SPEED", &g_mod_state.spawn_spin_speed, 0.1f, 3.0f, "%.2fx", contentW);
            min_slider("pscale", "SPIRAL SIZE", &g_mod_state.spawn_preview_scale, 0.3f, 2.5f, "%.2fx", contentW);
        }
        const int nitems = g_bridge_frame.item_count;
        {
            char cur[96];
            snprintf(cur, sizeof(cur), "SELECTED: %s",
                     (nitems > 0 && g_mod_state.spawn_item >= 0 && g_mod_state.spawn_item < nitems)
                         ? g_bridge_frame.item_names[g_mod_state.spawn_item] : "none");
            if (g_fontSmall) {
                ImGui::PushFont(g_fontSmall, kUiLabelPx);
                ImGui::TextColored(ImVec4(0.55f, 0.80f, 1.0f, 1.0f), "%s", cur);
                ImGui::PopFont();
            }
        }
        ImGui::BeginChild("##spawn_items", ImVec2(contentW, 200.0f), true, ImGuiWindowFlags_NoSavedSettings);
        if (nitems <= 0) {
            ImGui::TextUnformatted("Catalog not loaded yet (join a room).");
        } else {
            for (int i = 0; i < nitems; i++) {
                const bool sel = (i == g_mod_state.spawn_item);
                ImGui::PushID(i);
                if (sel) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.42f, 0.62f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.52f, 0.74f, 1.0f));
                }
                char row[96];
                snprintf(row, sizeof(row), "%s%s  [%d]", sel ? "> " : "  ", g_bridge_frame.item_names[i], g_bridge_frame.item_types[i]);
                if (ImGui::Button(row, ImVec2(contentW - 26.0f, 32.0f))) g_mod_state.spawn_item = i;
                if (sel) ImGui::PopStyleColor(2);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        const float bw = (contentW - 8.0f) * 0.5f;
        if (min_button("SPAWN AT POINTER (ALL) [A]", bw, 38.0f, MB_BLUE)) { g_mod_state.req_spawn = 1; g_mod_state.req_spawn_item = g_mod_state.spawn_item; }
        ImGui::SameLine(0.0f, 8.0f);
        if (min_button("GIVE TO HAND", bw, 38.0f)) { g_mod_state.req_spawn = 2; g_mod_state.req_spawn_item = g_mod_state.spawn_item; }
        if (min_button("GIVE TO BELLY", bw, 38.0f)) { g_mod_state.req_spawn = 3; g_mod_state.req_spawn_item = g_mod_state.spawn_item; }
        ImGui::SameLine(0.0f, 8.0f);
        if (min_button("ROCKET AT POINTER", bw, 38.0f)) { g_mod_state.req_spawn = 5; }
        if (min_button("SPAWN MIMIC (LOCAL)", bw, 38.0f, MB_PURPLE)) { g_mod_state.req_spawn = 4; }
        ImGui::SameLine(0.0f, 8.0f);
        if (min_button("RESET SELECTION", bw, 38.0f)) g_mod_state.spawn_item = 0;
        if (g_fontSmall) {
            ImGui::PushFont(g_fontSmall, kUiSmallPx);
            if (g_bridge_frame.spawn_has_hit)
                ImGui::Text("POINTER: %.1fm on surface", g_bridge_frame.spawn_distance);
            else
                ImGui::TextColored(ImVec4(0.72f, 0.60f, 0.42f, 1.0f), "POINTER: aim right hand at floor/object");
            ImGui::PopFont();
        }
    } else {
        // ---------------- MISC (minimal groups, scrollable) ----------------
        // AlwaysAutoResize windows clip instead of scrolling; use a child with
        // a fixed max height so lower groups (PRIVATE ROOM / ENTER button,
        // CHAOS, ROUND) stay reachable via pointer drag or right-thumbstick scroll.
        const float miscH = height - 240.0f;
        ImGui::BeginChild("##misc_scroll", ImVec2(contentW, miscH), false,
                          ImGuiWindowFlags_AlwaysVerticalScrollbar);
        const float cw = ImGui::GetContentRegionAvail().x;
        const float pw = (cw - 12.0f) / 3.0f;
        if (min_button("MAX GUN", pw, 36.0f, MB_BLUE)) apply_max_gun_preset();
        ImGui::SameLine(0.0f, 6.0f);
        if (min_button("RAGE MODE", pw, 36.0f, MB_PURPLE)) {
            apply_max_gun_preset();
            g_mod_state.aimbot = true;
            g_mod_state.silent_wallbang = true;
            g_mod_state.auto_shoot = true;
            g_mod_state.aim_trigger_only = false;
            g_mod_state.aim_smooth = 1.0f;
            g_mod_state.auto_heal = true;
            g_mod_state.speed_mult = 2.5f;
            g_mod_state.jump_mult = 2.0f;
            g_mod_state.long_arms = 1.5f;
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (min_button("ALL OFF", pw, 36.0f, MB_RED)) {
            g_mod_state.no_recoil = false; g_mod_state.no_spread = false;
            g_mod_state.rapid_fire = false; g_mod_state.rapid_delay = 0.035f;
            g_mod_state.infinite_ammo = false; g_mod_state.damage_mult = 1.0f;
            g_mod_state.gun_push_mult = 1.0f; g_mod_state.gun_range_mult = 1.0f; g_mod_state.extra_pellets = 0;
            g_mod_state.aimbot = false; g_mod_state.silent_wallbang = false; g_mod_state.auto_shoot = false;
            g_mod_state.auto_heal = false; g_mod_state.auto_aura = false;
            g_mod_state.chaos_jumpscare = g_mod_state.chaos_smite = g_mod_state.chaos_fry = false;
            g_mod_state.chaos_gift = g_mod_state.chaos_blast = g_mod_state.chaos_damage = false;
            g_mod_state.speed_mult = 1.0f; g_mod_state.jump_mult = 1.0f; g_mod_state.long_arms = 1.0f;
            g_mod_state.no_stick = false;
            g_mod_state.badge_spoof = -1;
            if (g_mod_state.feature_fly) { g_mod_state.feature_fly = false; g_mod_state.req_fly = 1; }
        }

        {
            char sum[96];
            snprintf(sum, sizeof(sum), "rapid %s · inf %s · %.0fx dmg", g_mod_state.rapid_fire ? "ON" : "off",
                     g_mod_state.infinite_ammo ? "ON" : "off", g_mod_state.damage_mult);
            if (group_header("g_weapon", "WEAPON", sum, true)) {
                min_toggle("rapid", "RAPID FIRE", &g_mod_state.rapid_fire, cw);
                min_slider("rapiddelay", "FIRE DELAY (LOWER = FASTER)", &g_mod_state.rapid_delay, 0.010f, 0.250f, "%.3f s", cw);
                min_toggle("infammo", "INFINITE AMMO", &g_mod_state.infinite_ammo, cw);
                min_toggle("autoshoot", "AUTO SHOOT (NEEDS AIMBOT)", &g_mod_state.auto_shoot, cw);
                min_toggle("norecoil", "NO RECOIL", &g_mod_state.no_recoil, cw);
                min_toggle("nospread", "NO SPREAD", &g_mod_state.no_spread, cw);
                min_slider("dmg", "DAMAGE", &g_mod_state.damage_mult, 1.0f, 50.0f, "%.1fx", cw);
                min_slider("push", "KNOCKBACK", &g_mod_state.gun_push_mult, 1.0f, 20.0f, "%.1fx", cw);
                min_slider("grange", "GUN RANGE", &g_mod_state.gun_range_mult, 1.0f, 10.0f, "%.1fx", cw);
                min_slider_int("pellets", "EXTRA PELLETS", &g_mod_state.extra_pellets, 0, 20, "%d", cw);
                if (min_button("REFILL HELD GUN", cw, 36.0f)) g_mod_state.req_refill = 1;
            }
        }

        {
            char sum[96];
            snprintf(sum, sizeof(sum), "speed %.1fx · jump %.1fx · fly %s", g_mod_state.speed_mult,
                     g_mod_state.jump_mult, g_bridge_frame.flying_on ? "ON" : "off");
            if (group_header("g_move", "MOVEMENT", sum, false)) {
                min_slider("speed", "SPEED", &g_mod_state.speed_mult, 1.0f, 5.0f, "%.2fx", cw);
                min_slider("jump", "JUMP POWER", &g_mod_state.jump_mult, 1.0f, 5.0f, "%.2fx", cw);
                min_slider("arms", "LONG ARMS", &g_mod_state.long_arms, 1.0f, 3.0f, "%.2fx", cw);
                min_toggle("nostick", "NO STICK DRIFT", &g_mod_state.no_stick, cw);
                bool flyState = g_mod_state.feature_fly;
                if (min_toggle("fly", "FLY (ModTools)", &flyState, cw)) {
                    g_mod_state.feature_fly = flyState;
                    g_mod_state.req_fly = 1;
                }
                min_slider("flyspeed", "FLY SPEED", &g_mod_state.fly_speed, 2.0f, 40.0f, "%.1f m/s", cw);
                min_slider("reach", "MOD REACH", &g_mod_state.reach, 2.0f, 20.0f, "%.1f m", cw);
            }
        }

        {
            char sum[96];
            snprintf(sum, sizeof(sum), "GOD MODE · HP %.0f · team %d",
                     g_bridge_frame.local_health, g_bridge_frame.local_team);
            if (group_header("g_player", "PLAYER", sum, false)) {
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.55f, 1.0f),
                        "GOD MODE ACTIVE: damage, blades, explosions, bleed, fall & vehicle kills blocked.");
                    ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.55f, 1.0f),
                        "ANTI-JUMPSCARE + ANTI-KICK ACTIVE: incoming jumpscare, kick, ban & smite packets blocked.");
                    ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.55f, 1.0f),
                        "STAFF PANEL UNLOCKED: full panel, player list refresh, MOD TOOLS & GOD MODE enabled.");
                    ImGui::PopFont();
                }
                min_toggle("autoheal", "AUTO HEAL (KEEP HP FULL)", &g_mod_state.auto_heal, cw);
                min_slider("gvol", "IN-GAME AUDIO (SFX / MUSIC)", &g_mod_state.game_volume, 0.0f, 100.0f, "%.0f%%", cw);
                min_slider("vvol", "VOICE VOLUME (REMOTE PLAYERS)", &g_mod_state.voice_volume, 1.0f, 2.0f, "%.2fx", cw);
                min_slider("loudg", "2.9 LOUDNESS GAME VOLUME", &g_mod_state.loudness_game, 0.0f, 100.0f, "%.0f%%", cw);
                min_slider("loudm", "2.9 LOUDNESS EXTRA MIX", &g_mod_state.loudness_mix, 0.0f, 100.0f, "%.0f%%", cw);
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "Voices ignore the In-Game Audio slider and stay at your Voice Volume.");
                    ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "2.9 Loudness applies to the new AudioSource manager and persists game volume.");
                    ImGui::PopFont();
                }
                const float bw = (cw - 8.0f) * 0.5f;
                if (min_button("HEAL TO FULL", bw)) g_mod_state.req_heal_full = 1;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("MEND / REVIVE", bw)) g_mod_state.req_mend = 1;
                if (min_button("ADD +10 KILLS", bw)) g_mod_state.req_add_kills = 10;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("RESET DEATHS", bw)) g_mod_state.req_reset_deaths = 1;
                if (min_button("JOIN TEAM 0", bw)) g_mod_state.req_team = 0;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("JOIN TEAM 1", bw)) g_mod_state.req_team = 1;
            }
        }

        {
            char sum[128];
            snprintf(sum, sizeof(sum), "loops %s%s%s%s · %d players",
                     g_mod_state.chaos_jumpscare ? "JS " : "", g_mod_state.chaos_smite ? "SM " : "",
                     g_mod_state.chaos_gift ? "GIFT " : "", g_mod_state.chaos_damage ? "DMG" : "",
                     g_bridge_frame.target_count);
            if (group_header("g_chaos", "CHAOS / REMOTE", sum, false)) {
                if (g_bridge_frame.target_count <= 0 && g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.80f, 0.66f, 0.42f, 1.0f), "Join a room with players to use remote actions.");
                    ImGui::PopFont();
                }
                const float bw = (cw - 8.0f) * 0.5f;
                min_slider("opdmg", "DAMAGE / AURA DAMAGE", &g_mod_state.op_damage, 10.0f, 100000.0f, "%.0f", cw);
                if (min_button("ANNIHILATE ALL", bw, 38.0f, MB_RED)) g_mod_state.req_damage_all = 1;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("JUMPSCARE ALL", bw, 38.0f, MB_RED)) g_mod_state.req_jumpscare_all = 1;
                if (min_button("SMITE ALL", bw, 38.0f, MB_RED)) g_mod_state.req_smite_all = 1;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("BRING ALL", bw, 38.0f, MB_PURPLE)) g_mod_state.req_bring_all = 1;
                if (min_button("GO TO TARGET", bw)) g_mod_state.req_goto_target = 1;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("BRING TARGET", bw)) g_mod_state.req_bring_target = 1;
                {
                    char ot[96];
                    if (g_bridge_frame.target_count > 0) {
                        int ti = std::max(0, std::min(g_mod_state.op_target, g_bridge_frame.target_count - 1));
                        snprintf(ot, sizeof(ot), "TARGET %d/%d: %s", ti + 1, g_bridge_frame.target_count, g_bridge_frame.targets[ti].name);
                    } else {
                        snprintf(ot, sizeof(ot), "TARGET: none");
                    }
                    if (g_fontSmall) {
                        ImGui::PushFont(g_fontSmall, kUiSmallPx);
                        ImGui::TextColored(ImVec4(0.55f, 0.78f, 1.0f, 1.0f), "%s", ot);
                        ImGui::PopFont();
                    }
                    const float tw = (cw - 8.0f) * 0.5f;
                    if (min_button("PREV TARGET", tw, 32.0f)) { if (g_mod_state.op_target > 0) g_mod_state.op_target--; }
                    ImGui::SameLine(0.0f, 8.0f);
                    if (min_button("NEXT TARGET", tw, 32.0f)) { if (g_mod_state.op_target + 1 < g_bridge_frame.target_count) g_mod_state.op_target++; }
                }
                min_slider_int("gift", "KILL GIFT AMOUNT", &g_mod_state.op_gift_amount, 1, 99999, "%d", cw);
                if (min_button("GIFT KILLS ALL", cw, 36.0f, MB_RED)) g_mod_state.req_gift_kills = 1;
                min_slider_int("rockets", "ROCKET STORM COUNT (LOCAL ROCKETS)", &g_mod_state.rocket_storm_count, 1, 12, "%d", cw);
                if (min_button("ROCKET STORM (AT POINTER)", cw, 36.0f, MB_PURPLE)) g_mod_state.req_rocket_storm = 1;

                section_label("CHAOS LOOPS (NETWORK PACKETS)");
                min_toggle("ljump", "JUMPSCARE LOOP", &g_mod_state.chaos_jumpscare, cw);
                if (g_mod_state.chaos_jumpscare) min_slider("ljumpi", "JUMPSCARE INTERVAL", &g_mod_state.chaos_jumpscare_interval, 20.0f, 60.0f, "%.0f s", cw);
                min_toggle("lsmite", "SMITE LOOP", &g_mod_state.chaos_smite, cw);
                if (g_mod_state.chaos_smite) min_slider("lsmitei", "SMITE INTERVAL", &g_mod_state.chaos_smite_interval, 0.5f, 10.0f, "%.1f s", cw);
                min_toggle("lgift", "KILL GIFT LOOP", &g_mod_state.chaos_gift, cw);
                if (g_mod_state.chaos_gift) min_slider("lgifti", "GIFT INTERVAL", &g_mod_state.chaos_gift_interval, 1.0f, 30.0f, "%.1f s", cw);
                min_toggle("ldmg", "DAMAGE ALL LOOP", &g_mod_state.chaos_damage, cw);
                if (g_mod_state.chaos_damage) min_slider("ldmgi", "DAMAGE LOOP INTERVAL", &g_mod_state.chaos_damage_interval, 0.25f, 10.0f, "%.2f s", cw);
                min_toggle("laura", "AUTO AURA DAMAGE", &g_mod_state.auto_aura, cw);
                if (g_mod_state.auto_aura) {
                    min_slider("aurarange", "AURA RANGE", &g_mod_state.aura_range, 1.0f, 40.0f, "%.1f m", cw);
                    min_slider("auradmg", "AURA DAMAGE", &g_mod_state.aura_damage, 10.0f, 10000.0f, "%.0f", cw);
                    min_slider("auradelay", "AURA INTERVAL", &g_mod_state.aura_interval, 0.1f, 3.0f, "%.2f s", cw);
                }
            }
        }

        {
            char sum[128];
            snprintf(sum, sizeof(sum), "%s%s%s",
                     g_bridge_frame.room_inroom ? (g_bridge_frame.room_public ? "public" : "PRIVATE") : "not in room",
                     g_bridge_frame.room_code[0] ? " · " : "", g_bridge_frame.room_code);
            if (group_header("g_room", "PRIVATE ROOM", sum, false)) {
                static char codeInput[12] = {};
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.55f, 0.78f, 1.0f, 1.0f), "ROOM: %s   CODE: %s",
                                       g_bridge_frame.room_inroom ? (g_bridge_frame.room_public ? "PUBLIC" : "PRIVATE") : "NOT IN ROOM",
                                       g_bridge_frame.room_code[0] ? g_bridge_frame.room_code : "-");
                    if (g_bridge_frame.room_status[0])
                        ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "STATUS: %s", g_bridge_frame.room_status);
                    ImGui::TextColored(ImVec4(0.80f, 0.93f, 0.82f, 1.0f), "ENTER CODE: %s", codeInput[0] ? codeInput : "_");
                    ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f), "Point + trigger the keys, then press ENTER / JOIN. Physical keyboard Enter is not read by the game.");
                    ImGui::PopFont();
                }
                static const char* kLetters = "ABCDEFGHJKLMNPQRSTUVWXYZ";
                const int cols = 6;
                const float gap = 4.0f;
                const float kw = (cw - gap * (float)(cols - 1)) / (float)cols;
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
                int keyCount = 0;
                for (int i = 0; kLetters[i]; i++) {
                    if (i % cols) ImGui::SameLine(0.0f, gap);
                    char lbl[2] = { kLetters[i], 0 };
                    ImGui::PushID(i);
                    if (ImGui::Button(lbl, ImVec2(kw, 34.0f))) {
                        size_t n = strlen(codeInput);
                        if (n < 10) { codeInput[n] = kLetters[i]; codeInput[n + 1] = 0; }
                    }
                    ImGui::PopID();
                    keyCount++;
                }
                // ENTER key directly in the keypad grid.
                if (keyCount % cols) ImGui::SameLine(0.0f, gap);
                ImGui::PushID(999);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.42f, 0.64f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.17f, 0.53f, 0.77f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.10f, 0.34f, 0.52f, 1.0f));
                if (ImGui::Button("ENTER", ImVec2(kw * 2.0f + gap, 34.0f))) {
                    memset(g_mod_state.join_code, 0, sizeof(g_mod_state.join_code));
                    snprintf(g_mod_state.join_code, sizeof(g_mod_state.join_code), "%s", codeInput);
                    g_mod_state.req_join_code = 1;
                    warrr_log("room ui: ENTER pressed code='%s'", codeInput);
                }
                ImGui::PopStyleColor(3);
                ImGui::PopID();
                ImGui::PopStyleVar();
                const float bw = (cw - 8.0f) * 0.5f;
                if (min_button("BACKSPACE", bw, 34.0f)) {
                    size_t n = strlen(codeInput);
                    if (n > 0) codeInput[n - 1] = 0;
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("CLEAR", bw, 34.0f)) codeInput[0] = 0;
                if (min_button("ENTER / JOIN PRIVATE ROOM", cw, 38.0f, MB_BLUE)) {
                    memset(g_mod_state.join_code, 0, sizeof(g_mod_state.join_code));
                    snprintf(g_mod_state.join_code, sizeof(g_mod_state.join_code), "%s", codeInput);
                    g_mod_state.req_join_code = 1;
                    warrr_log("room ui: JOIN pressed code='%s'", codeInput);
                }
                if (min_button("JOIN RANDOM", bw, 34.0f)) g_mod_state.req_join_random = 1;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("LEAVE ROOM", bw, 34.0f, MB_RED)) g_mod_state.req_leave_room = 1;
                min_toggle("newacct", "NEW ACCOUNT EVERY REJOIN (NEW NAME + EOS ID)", &g_mod_state.new_account_rejoin, cw);
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f),
                        "Fresh name every rejoin; fresh EOS ID only when you have no in-game badge (badges stay intact).");
                    ImGui::PopFont();
                }
            }
        }

        {
            static const char* kSpoofNames[11] = {
                "OFF (REAL)", "NONE", "OWNER", "CREATOR", "MOD", "TRIAL",
                "DEV", "MANAGER", "HEAD ADMIN", "ADMIN", "HEAD MOD"
            };
            static const int kSpoofVals[11] = { -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
            auto spoof_idx = [](int v) -> int {
                for (int i = 0; i < 11; i++) if (kSpoofVals[i] == v) return i;
                return 0;
            };
            const int cur = spoof_idx(g_mod_state.badge_spoof);
            char sum[128];
            const int realIdx = (g_bridge_frame.local_badge >= 0 && g_bridge_frame.local_badge <= 9)
                                    ? g_bridge_frame.local_badge + 1 : 0;
            snprintf(sum, sizeof(sum), "real %s · local spoof %s", kSpoofNames[realIdx], kSpoofNames[cur]);
            if (group_header("g_badge", "BADGE / RANK (2.9)", sum, false)) {
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.80f, 0.66f, 0.42f, 1.0f),
                        "LOCAL CLIENT ONLY: patches your own rank/badge display + staff checks.");
                    ImGui::TextColored(ImVec4(0.80f, 0.66f, 0.42f, 1.0f),
                        "Other players validate RSA-signed badge proofs and keep seeing your real badge.");
                    ImGui::PopFont();
                }
                const float bw = (cw - 8.0f) * 0.5f;
                int next = cur;
                if (min_button("PREV RANK", bw, 34.0f)) next = (cur + 10) % 11;
                ImGui::SameLine(0.0f, 8.0f);
                if (min_button("NEXT RANK", bw, 34.0f)) next = (cur + 1) % 11;
                g_mod_state.badge_spoof = kSpoofVals[next];
                if (min_button("RESET TO REAL BADGE", cw, 34.0f, MB_BLUE)) g_mod_state.badge_spoof = -1;
                const float qw = (cw - 18.0f) / 4.0f;
                if (min_button("OWNER", qw, 32.0f, MB_PURPLE)) g_mod_state.badge_spoof = 1;
                ImGui::SameLine(0.0f, 6.0f);
                if (min_button("DEV", qw, 32.0f, MB_PURPLE)) g_mod_state.badge_spoof = 5;
                ImGui::SameLine(0.0f, 6.0f);
                if (min_button("ADMIN", qw, 32.0f, MB_PURPLE)) g_mod_state.badge_spoof = 8;
                ImGui::SameLine(0.0f, 6.0f);
                if (min_button("HEADMOD", qw, 32.0f, MB_PURPLE)) g_mod_state.badge_spoof = 9;
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.55f, 0.78f, 1.0f, 1.0f), "SELECTED: %s", kSpoofNames[spoof_idx(g_mod_state.badge_spoof)]);
                    ImGui::PopFont();
                }
            }
        }

        {
            char sum[128];
            snprintf(sum, sizeof(sum), "small %d / tiny %d · crew %d · stranger %.0fs",
                     g_mod_state.room_small, g_mod_state.room_tiny,
                     g_mod_state.pn_max_crew, g_mod_state.pn_stranger_time);
            if (group_header("g_29tune", "2.9 ROOM / CREW TUNING", sum, false)) {
                if (g_fontSmall) {
                    ImGui::PushFont(g_fontSmall, kUiSmallPx);
                    ImGui::TextColored(ImVec4(0.55f, 0.62f, 0.72f, 1.0f),
                        "Live 2.9 fields: RoomManager smallRoom/tinyRoom/gather*, PlayerNetwork maxCrew/strangerTime.");
                    ImGui::PopFont();
                }
                section_label("ROOMMANAGER");
                min_slider_int("rsmall", "SMALL ROOM", &g_mod_state.room_small, 0, 64, "%d", cw);
                min_slider_int("rtiny", "TINY ROOM", &g_mod_state.room_tiny, 0, 64, "%d", cw);
                min_slider("rgevery", "GATHER EVERY (s)", &g_mod_state.room_gather_every, 0.0f, 300.0f, "%.1f s", cw);
                min_slider("rgafter", "GATHER AFTER (s)", &g_mod_state.room_gather_after, 0.0f, 120.0f, "%.1f s", cw);
                min_slider("rgn", "GATHER NOTICE (s)", &g_mod_state.room_gather_notice, 0.0f, 120.0f, "%.1f s", cw);
                section_label("PLAYERNETWORK");
                min_slider_int("maxcrew", "MAX CREW", &g_mod_state.pn_max_crew, 0, 64, "%d", cw);
                min_slider("stranger", "STRANGER TIME (s)", &g_mod_state.pn_stranger_time, 0.0f, 600.0f, "%.1f s", cw);
            }
        }

        if (group_header("g_round", "ROUND / ROLE", "modes · winner · traitors", false)) {
            const float bw = (cw - 12.0f) / 3.0f;
            if (min_button("END MATCH: WIN", bw)) g_mod_state.req_end_match = 1;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("END MATCH: LOSE", bw)) g_mod_state.req_end_match = 0;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("GM FINISH WIN", bw)) g_mod_state.req_gm_finish = 1;
            if (min_button("GM FINISH LOSE", bw)) g_mod_state.req_gm_finish = 0;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("GM BEGIN 0", bw)) g_mod_state.req_gm_begin = 0;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("GM BEGIN 1", bw)) g_mod_state.req_gm_begin = 1;
            if (min_button("FORCE MODE 0", bw)) g_mod_state.req_gm_mode = 0;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("FORCE MODE 1", bw)) g_mod_state.req_gm_mode = 1;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("FORCE MODE 2", bw)) g_mod_state.req_gm_mode = 2;
            if (min_button("SET WINNER 0", bw)) g_mod_state.req_gm_winner = 0;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("SET WINNER 1", bw)) g_mod_state.req_gm_winner = 1;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("TRAITORS: DEAL", bw)) g_mod_state.req_traitor_deal = 1;
            if (min_button("DROP GLOCK", bw)) g_mod_state.req_drop_glock = 1;
            ImGui::SameLine(0.0f, 6.0f);
            if (min_button("SHOW GLOCK", bw)) g_mod_state.req_show_glock = 1;
        }
        ImGui::EndChild();

        // Always-visible slim status footer: last action + local state.
        if (g_fontSmall) {
            ImGui::PushFont(g_fontSmall, kUiSmallPx);
            ImGui::Dummy(ImVec2(1.0f, 2.0f));
            ImGui::TextColored(ImVec4(0.63f, 0.84f, 1.0f, 1.0f), "%s", g_bridge_frame.last_action);
            ImGui::TextColored(ImVec4(0.50f, 0.57f, 0.67f, 1.0f), "HP %.0f  TEAM %d  K/D %d/%d  PLAYERS %d  ITEMS %d",
                               g_bridge_frame.local_health, g_bridge_frame.local_team,
                               g_bridge_frame.local_kills, g_bridge_frame.local_deaths,
                               g_bridge_frame.target_count, g_bridge_frame.item_count);
            ImGui::PopFont();
        }
    }

    ImGui::Dummy(ImVec2(1.0f, 2.0f));
    if (min_button("CLOSE MENU", contentW, 30.0f)) {
        g_mod_state.panel_minimized = true;
        warrr_log("menu: closed from UI (left Y reopens)");
    }
    const ImVec2 ws = ImGui::GetWindowSize();
    ImGui::End();
    float mh = ceilf(ws.y);
    if (mh < 120.0f) mh = 120.0f;
    if (mh > height) mh = height;
    g_state.menu_tex_h = (uint32_t)mh;
    g_state.menu_world_w = kWarrrPanelWidth;
    g_state.menu_world_h = kWarrrPanelWidth * ((float)g_state.menu_tex_h / (float)kWarrrQuadWidth);
    if (g_state.quad.pointerHit) {
        ImGui::GetForegroundDrawList()->AddCircleFilled(ImVec2(g_state.quad.pointerX, g_state.quad.pointerY),
                                                        9.0f, IM_COL32(255, 255, 255, 255));
        ImGui::GetForegroundDrawList()->AddCircle(ImVec2(g_state.quad.pointerX, g_state.quad.pointerY),
                                                  16.0f, IM_COL32(255, 255, 255, 150), 40, 2.5f);
    }
}

// ---------------------------------------------------------------------------
// ESP / chams overlay (one cell per eye, projected from the XR projection view)
// ---------------------------------------------------------------------------

static WarrrQuat quat_conj(WarrrQuat q) { return {-q.x, -q.y, -q.z, q.w}; }

static WarrrVec3 xr_rotate_q(XrQuaternionf q, WarrrVec3 v) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float tx = 2.0f * (y * v.z - z * v.y);
    const float ty = 2.0f * (z * v.x - x * v.z);
    const float tz = 2.0f * (x * v.y - y * v.x);
    return {v.x + w * tx + (y * tz - z * ty),
            v.y + w * ty + (z * tx - x * tz),
            v.z + w * tz + (x * ty - y * tx)};
}

static WarrrVec3 unity_rotate(WarrrQuat q, WarrrVec3 v) {
    XrQuaternionf xq{q.x, q.y, q.z, q.w};
    WarrrVec3 r = xr_rotate_q(xq, v);
    return r;
}

struct EspProj {
    XrPosef view;
    XrVector3f hpos;
    XrQuaternionf hrot;
    float tanL, tanR, tanU, tanD, w, h;
};

static bool project_point(const WarrrVec3& unityWorld, const EspProj& vp, float* u, float* v) {
    const WarrrBridgeFrame& bf = g_bridge_frame;
    WarrrVec3 d{unityWorld.x - bf.cam_pos.x, unityWorld.y - bf.cam_pos.y, unityWorld.z - bf.cam_pos.z};
    WarrrVec3 localU = unity_rotate(quat_conj(bf.cam_rot), d);
    // Unity left-handed -> OpenXR right-handed (flip forward axis).
    WarrrVec3 localXr{localU.x, localU.y, -localU.z};
    WarrrVec3 trackRel = xr_rotate_q(vp.hrot, localXr);
    WarrrVec3 track{vp.hpos.x + trackRel.x, vp.hpos.y + trackRel.y, vp.hpos.z + trackRel.z};

    XrQuaternionf invEye{ -vp.view.orientation.x, -vp.view.orientation.y,
                          -vp.view.orientation.z, vp.view.orientation.w };
    WarrrVec3 rel{track.x - vp.view.position.x, track.y - vp.view.position.y,
                  track.z - vp.view.position.z};
    WarrrVec3 eye = xr_rotate_q(invEye, rel);
    if (eye.z > -0.05f) return false;
    const float tx = eye.x / -eye.z;
    const float ty = eye.y / -eye.z;
    *u = (tx - vp.tanL) / vp.w;
    *v = (vp.tanU - ty) / vp.h;
    return true;
}

// Rotate text vertices around a center so glyphs align with a projected world axis.
static void draw_rot_text(ImDrawList* dl, ImFont* font, float fsize, ImVec2 center, ImU32 col,
                          const char* text, float angle) {
    if (!font || !text || !text[0]) return;
    const ImVec2 sz = font->CalcTextSizeA(fsize, 100000.0f, 0.0f, text);
    const ImVec2 start(center.x - sz.x * 0.5f, center.y - sz.y * 0.5f);
    const int v0 = dl->VtxBuffer.Size;
    dl->AddText(font, fsize, start, col, text);
    const int v1 = dl->VtxBuffer.Size;
    if (fabsf(angle) < 1e-4f) return;
    const float cs = cosf(angle), sn = sinf(angle);
    for (int i = v0; i < v1; i++) {
        const float x = dl->VtxBuffer[i].pos.x - center.x;
        const float y = dl->VtxBuffer[i].pos.y - center.y;
        dl->VtxBuffer[i].pos.x = center.x + x * cs - y * sn;
        dl->VtxBuffer[i].pos.y = center.y + x * sn + y * cs;
    }
}

static ImU32 col_from(const float c[4], int alpha = 255) {
    return IM_COL32((int)(c[0] * 255.0f), (int)(c[1] * 255.0f), (int)(c[2] * 255.0f), alpha);
}

static void draw_esp_cell(int eyeIndex, float cellX, float cellW, float cellH) {
    if (!g_bridge_frame.has_camera || g_esp_view_count <= 0) return;
    const int vi = (eyeIndex < g_esp_view_count) ? eyeIndex : 0;
    const WarrrEspView& view = g_esp_views[vi];
    if (!view.valid) return;

    XrVector3f hpos{0, 0, 0};
    for (int i = 0; i < g_esp_view_count; i++) {
        hpos.x += g_esp_views[i].pose.position.x;
        hpos.y += g_esp_views[i].pose.position.y;
        hpos.z += g_esp_views[i].pose.position.z;
    }
    hpos.x /= (float)g_esp_view_count; hpos.y /= (float)g_esp_view_count; hpos.z /= (float)g_esp_view_count;
    XrQuaternionf hrot = g_esp_views[0].pose.orientation;
    if (g_esp_view_count > 1) {
        XrQuaternionf q1 = g_esp_views[1].pose.orientation;
        float dot = hrot.x * q1.x + hrot.y * q1.y + hrot.z * q1.z + hrot.w * q1.w;
        if (dot < 0.0f) { q1.x = -q1.x; q1.y = -q1.y; q1.z = -q1.z; q1.w = -q1.w; }
        hrot.x += q1.x; hrot.y += q1.y; hrot.z += q1.z; hrot.w += q1.w;
        const float n = sqrtf(hrot.x * hrot.x + hrot.y * hrot.y + hrot.z * hrot.z + hrot.w * hrot.w);
        if (n > 1e-4f) { hrot.x /= n; hrot.y /= n; hrot.z /= n; hrot.w /= n; }
    }

    EspProj vp;
    vp.view = view.pose;
    vp.hpos = hpos;
    vp.hrot = hrot;
    vp.tanL = tanf(view.fov.angleLeft);
    vp.tanR = tanf(view.fov.angleRight);
    vp.tanU = tanf(view.fov.angleUp);
    vp.tanD = tanf(view.fov.angleDown);
    vp.w = vp.tanR - vp.tanL;
    vp.h = vp.tanU - vp.tanD;
    if (vp.w < 1e-4f || vp.h < 1e-4f) return;

    auto P = [&](const WarrrVec3& p, float& ox, float& oy) -> bool {
        float u, v;
        if (!project_point(p, vp, &u, &v)) return false;
        ox = cellX + u * cellW;
        oy = v * cellH;
        return true;
    };

    const float px = cellH / 1280.0f;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->PushClipRect(ImVec2(cellX, 0.0f), ImVec2(cellX + cellW, cellH), true);
    const WarrrBridgeFrame& bf = g_bridge_frame;

    if (g_mod_state.enable_esp) {
        const float maxDist = g_mod_state.esp_distance_max > 1.0f ? g_mod_state.esp_distance_max : 150.0f;
        const float bscale = g_mod_state.esp_box_scale > 0.1f ? g_mod_state.esp_box_scale : 1.0f;
        for (int i = 0; i < bf.target_count; i++) {
            const WarrrEspTarget& t = bf.targets[i];
            if (t.distance > maxDist) continue;
            if (g_mod_state.esp_team_filter && bf.local_team >= 0 && t.team == bf.local_team) continue;

            // Enemy players are ALWAYS red. Teammates are cyan, and only reach
            // this point when TEAM CHECK is off (team check hides them above).
            const float* tc = g_mod_state.col_enemy;
            if (bf.local_team >= 0 && t.team == bf.local_team) tc = g_mod_state.col_friendly;
            const ImU32 col = col_from(tc, 255);
            const ImU32 colSoft = col_from(tc, 210);
            const ImU32 shadow = IM_COL32(0, 0, 0, 205);

            const WarrrVec3 c = t.center;
            const WarrrVec3 e{t.extents.x * bscale, t.extents.y * bscale, t.extents.z * bscale};
            const WarrrVec3 corners[8] = {
                {c.x - e.x, c.y - e.y, c.z - e.z}, {c.x + e.x, c.y - e.y, c.z - e.z},
                {c.x + e.x, c.y - e.y, c.z + e.z}, {c.x - e.x, c.y - e.y, c.z + e.z},
                {c.x - e.x, c.y + e.y, c.z - e.z}, {c.x + e.x, c.y + e.y, c.z - e.z},
                {c.x + e.x, c.y + e.y, c.z + e.z}, {c.x - e.x, c.y + e.y, c.z + e.z}
            };
            static const int kEdges[12][2] = {
                {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
            };
            ImVec2 cp[8];
            float bminx = 1e9f, bmaxx = -1e9f, bminy = 1e9f, bmaxy = -1e9f;
            bool corners_ok = true;
            for (int k = 0; k < 8; k++) {
                float ux, uy;
                if (!P(corners[k], ux, uy)) { corners_ok = false; break; }
                cp[k] = ImVec2(ux, uy);
                if (ux < bminx) bminx = ux; if (ux > bmaxx) bmaxx = ux;
                if (uy < bminy) bminy = uy; if (uy > bmaxy) bmaxy = uy;
            }
            if (!corners_ok) continue;
            if (bmaxx < cellX || bminx > cellX + cellW || bmaxy < 0.0f || bminy > cellH) continue;
            const ImVec2 pC{(bminx + bmaxx) * 0.5f, (bminy + bmaxy) * 0.5f};

            if (g_mod_state.esp_snaplines) {
                ImVec2 origin{cellX + cellW * 0.5f, cellH};
                dl->AddLine(origin, pC, shadow, 4.0f * px);
                dl->AddLine(origin, pC, colSoft, 1.6f * px);
            }

            if (g_mod_state.esp_boxes) {
                float ws = 8.0f / (t.distance > 1.0f ? t.distance : 1.0f);
                ws = std::max(0.65f, std::min(1.6f, ws));
                const float shw = 3.6f * px * ws, lw = 2.0f * px * ws;
                for (int eidx = 0; eidx < 12; eidx++)
                    dl->AddLine(cp[kEdges[eidx][0]], cp[kEdges[eidx][1]], shadow, shw);
                for (int eidx = 0; eidx < 12; eidx++)
                    dl->AddLine(cp[kEdges[eidx][0]], cp[kEdges[eidx][1]], col, lw);
            }

            // Health bar: real only when replicated (has_health); remote HP is not in RemotePlayer.
            if (g_mod_state.esp_health && t.has_health) {
                const float frac = std::max(0.0f, std::min(1.0f, t.health / 100.0f));
                const float bw = 4.0f * px;
                const float fullH = std::max(bmaxy - bminy, 2.0f * px);
                const float bx = bminx - bw - 6.0f * px;
                dl->AddRectFilled(ImVec2(bx - 1.0f, bminy - 1.0f), ImVec2(bx + bw + 1.0f, bminy + fullH + 1.0f), shadow);
                dl->AddRectFilled(ImVec2(bx, bminy), ImVec2(bx + bw, bminy + fullH), IM_COL32(40, 40, 40, 230));
                dl->AddRectFilled(ImVec2(bx, bminy + fullH * (1.0f - frac)), ImVec2(bx + bw, bminy + fullH), col);
            }

            // Head marker.
            WarrrVec3 headPos{c.x, c.y + e.y, c.z};
            float hx, hy;
            if (g_mod_state.esp_head_dot && P(headPos, hx, hy)) {
                dl->AddCircleFilled(ImVec2(hx, hy), 4.0f * px, col, 16);
                dl->AddCircle(ImVec2(hx, hy), 7.0f * px, shadow, 16, 2.0f * px);
            }

            // Aim target highlight.
            if (bf.aim_active && bf.aim_target == i && P(headPos, hx, hy)) {
                dl->AddCircle(ImVec2(hx, hy), 18.0f * px, IM_COL32(255, 240, 90, 255), 24, 2.5f * px);
            }

            // Nametag + info.
            if (g_mod_state.esp_names || g_mod_state.esp_distance || g_mod_state.esp_info) {
                char l1[96] = {};
                char l2[128] = {};
                if (g_mod_state.esp_names) snprintf(l1, sizeof(l1), "%s", t.name);
                if (g_mod_state.esp_distance) {
                    char db[32]; snprintf(db, sizeof(db), "%s%.0fm", l1[0] ? "  " : "", t.distance);
                    strncat(l1, db, sizeof(l1) - strlen(l1) - 1);
                }
                if (g_mod_state.esp_info) snprintf(l2, sizeof(l2), "%s", t.info);
                WarrrVec3 anchor{c.x, c.y + e.y + 0.18f, c.z};
                float ax, ay;
                const bool haveAnchor = P(anchor, ax, ay);
                float persp = 7.0f / (t.distance > 1.0f ? t.distance : 1.0f);
                persp = std::max(0.55f, std::min(2.0f, persp));
                const float fsize = 24.0f * px * persp;
                float scale = 1.0f;
                if (g_fontSmall) {
                    float tw = 0.0f;
                    if (l1[0]) tw = std::max(tw, g_fontSmall->CalcTextSizeA(fsize, 10000.0f, 0.0f, l1).x);
                    if (l2[0]) tw = std::max(tw, g_fontSmall->CalcTextSizeA(fsize * 0.82f, 10000.0f, 0.0f, l2).x);
                    const float maxW = cellW * 0.45f;
                    if (tw > maxW) scale = maxW / tw;
                    const float fs1 = fsize * scale, fs2 = fsize * 0.82f * scale;
                    const ImVec2 ts1 = l1[0] ? g_fontSmall->CalcTextSizeA(fs1, 10000.0f, 0.0f, l1) : ImVec2(0,0);
                    const ImVec2 ts2 = l2[0] ? g_fontSmall->CalcTextSizeA(fs2, 10000.0f, 0.0f, l2) : ImVec2(0,0);
                    const float totalH = ts1.y + ts2.y;
                    float cx = haveAnchor ? ax : pC.x;
                    float cy = haveAnchor ? (ay - totalH * 0.5f) : (bminy - totalH - 4.0f);
                    if (cy < 4.0f) cy = bmaxy + 6.0f;
                    const float sh = std::max(px, 1.0f * persp);
                    if (l1[0]) {
                        draw_rot_text(dl, g_fontSmall, fs1, ImVec2(cx + sh, cy + sh + ts1.y * 0.5f), shadow, l1, 0.0f);
                        draw_rot_text(dl, g_fontSmall, fs1, ImVec2(cx, cy + ts1.y * 0.5f), col, l1, 0.0f);
                    }
                    if (l2[0]) {
                        const ImU32 infoColU = IM_COL32(220, 225, 235, 235);
                        float iy = cy + ts1.y + ts2.y * 0.5f;
                        draw_rot_text(dl, g_fontSmall, fs2, ImVec2(cx + sh, iy + sh), shadow, l2, 0.0f);
                        draw_rot_text(dl, g_fontSmall, fs2, ImVec2(cx, iy), infoColU, l2, 0.0f);
                    }
                }
            }
        }

        // Local HUD (real local health / team / K-D).
        if (g_mod_state.esp_local_hud) {
            char hud[128];
            snprintf(hud, sizeof(hud), "HP %.0f / %.0f   TEAM %d   K %d  D %d", bf.local_health,
                     bf.local_max_health, bf.local_team, bf.local_kills, bf.local_deaths);
            const ImVec2 hp{cellX + 34.0f * px, cellH - 44.0f * px};
            dl->AddRectFilled(ImVec2(hp.x - 10.0f, hp.y - 8.0f), ImVec2(hp.x + 360.0f * px, hp.y + 36.0f * px), IM_COL32(0, 0, 0, 150), 8.0f);
            const float frac = bf.local_max_health > 1.0f ? std::max(0.0f, std::min(1.0f, bf.local_health / bf.local_max_health)) : 0.0f;
            dl->AddRectFilled(ImVec2(hp.x, hp.y + 18.0f * px), ImVec2(hp.x + 310.0f * px, hp.y + 28.0f * px), IM_COL32(45, 45, 50, 230));
            dl->AddRectFilled(ImVec2(hp.x, hp.y + 18.0f * px), ImVec2(hp.x + 310.0f * px * frac, hp.y + 28.0f * px),
                              frac > 0.5f ? IM_COL32(90, 230, 130, 255) : IM_COL32(240, 90, 80, 255));
            if (g_fontSmall) draw_fit_text(dl, ImVec2(hp.x, hp.y), 360.0f * px, IM_COL32(240, 245, 255, 255), hud, g_fontSmall, 17.0f * px);
        }

    }

    // Minimal GREEN crosshair where the held gun will actually hit (muzzle
    // ray / silent-aim lock), with a thin green aim-FOV ring around it.
    // Independent of ESP so it works even with ESP off.
    if (g_mod_state.esp_crosshair && bf.gun_ray_valid) {
        float gx, gy;
        if (P(bf.gun_ray_point, gx, gy)) {
            const ImVec2 ctr(gx, gy);
            const ImU32 green = IM_COL32(70, 255, 140, 245);
            const ImU32 ring = IM_COL32(70, 255, 140, 95);
            const ImU32 shadow = IM_COL32(0, 0, 0, 190);
            if (g_mod_state.aimbot && g_mod_state.esp_fov_circle) {
                const float half = std::min(85.0f, g_mod_state.aim_fov) * 3.14159265f / 180.0f;
                float r = tanf(half) / std::max(vp.w * 0.5f, 0.01f) * cellW * 0.5f;
                r = std::min(r, cellW * 0.48f);
                if (r > 6.0f) dl->AddCircle(ctr, r, ring, 64, 1.6f * px);
            }
            const float gap = 6.0f * px, len = 13.0f * px;
            const ImVec2 a0(ctr.x - len, ctr.y), a1(ctr.x - gap, ctr.y);
            const ImVec2 b0(ctr.x + gap, ctr.y), b1(ctr.x + len, ctr.y);
            const ImVec2 c0(ctr.x, ctr.y - len), c1(ctr.x, ctr.y - gap);
            const ImVec2 d0(ctr.x, ctr.y + gap), d1(ctr.x, ctr.y + len);
            dl->AddLine(a0, a1, shadow, 4.0f * px); dl->AddLine(b0, b1, shadow, 4.0f * px);
            dl->AddLine(c0, c1, shadow, 4.0f * px); dl->AddLine(d0, d1, shadow, 4.0f * px);
            dl->AddLine(a0, a1, green, 1.8f * px); dl->AddLine(b0, b1, green, 1.8f * px);
            dl->AddLine(c0, c1, green, 1.8f * px); dl->AddLine(d0, d1, green, 1.8f * px);
            dl->AddCircleFilled(ctr, 2.0f * px, green, 12);
        }
    }

    // Spawner preview: right-hand ray + animated opening spiral on floor/object hit.
    if (g_mod_state.spawn_preview_enabled && bf.spawn_has_hit && g_mod_state.tab == 2) {
        const float* sc = g_mod_state.col_spawn;
        const ImU32 scol = col_from(sc, 255);
        const ImU32 scolFade = col_from(sc, 160);
        const ImU32 shadow = IM_COL32(0, 0, 0, 190);
        float fx, fy, hx, hy;
        const bool fromOK = P(bf.spawn_from, fx, fy);
        const bool hitOK = P(bf.spawn_hit, hx, hy);
        if (fromOK && hitOK) {
            // Ray / pointer line with animated travelling pulse.
            dl->AddLine(ImVec2(fx, fy), ImVec2(hx, hy), shadow, 6.0f * px);
            dl->AddLine(ImVec2(fx, fy), ImVec2(hx, hy), scolFade, 2.2f * px);
            const float pulse = fmodf((float)ImGui::GetTime() * 0.9f + 0.15f, 1.0f);
            const ImVec2 pp{fx + (hx - fx) * pulse, fy + (hy - fy) * pulse};
            dl->AddCircleFilled(pp, 6.0f * px, scol, 16);
            dl->AddCircleFilled(ImVec2(fx, fy), 5.0f * px, scol, 16);
        }
        if (hitOK) {
            const WarrrVec3 n = v_norm(bf.spawn_normal);
            WarrrVec3 t1 = v_norm(v_cross(n, {0.0f, 0.0f, 1.0f}));
            if (v_len(v_cross(n, {0.0f, 0.0f, 1.0f})) < 0.05f) t1 = v_norm(v_cross(n, {1.0f, 0.0f, 0.0f}));
            WarrrVec3 t2 = v_norm(v_cross(n, t1));
            const float ts = (float)ImGui::GetTime() * std::max(0.05f, g_mod_state.spawn_spin_speed);
            const float cyc = fmodf(ts * 0.65f, 1.0f);
            const float open = 1.0f - expf(-4.5f * cyc);
            const float rad = std::max(0.25f, g_mod_state.spawn_preview_scale) * (0.05f + 0.42f * open);
            if (g_mod_state.spawn_spiral) {
                const int N = 96;
                ImVec2 prev{};
                bool prevValid = false;
                for (int k = 0; k <= N; k++) {
                    const float u = (float)k / (float)N;
                    const float ang = u * 3.14159265f * 2.0f * 3.0f + ts * 1.7f;
                    const float rr = rad * (0.25f + 0.75f * u);
                    WarrrVec3 wp = v_add(bf.spawn_hit, v_add(v_mul(t1, cosf(ang) * rr), v_add(v_mul(t2, sinf(ang) * rr), v_mul(n, 0.018f))));
                    float ux, uy;
                    if (!P(wp, ux, uy)) { prevValid = false; continue; }
                    ImVec2 cur{ux, uy};
                    if (prevValid) {
                        const int al = (int)(80 + 175 * (0.35f + 0.65f * u));
                        dl->AddLine(prev, cur, IM_COL32(0, 0, 0, 150), 4.5f * px);
                        dl->AddLine(prev, cur, col_from(sc, al), 2.0f * px);
                    }
                    prev = cur; prevValid = true;
                }
                // Outer pulsing ring.
                const int NR = 48;
                ImVec2 rp{};
                bool rpv = false;
                const float rr = rad * (1.05f + 0.05f * sinf(ts * 4.0f));
                for (int k = 0; k <= NR; k++) {
                    const float ang = ((float)k / (float)NR) * 3.14159265f * 2.0f;
                    WarrrVec3 wp = v_add(bf.spawn_hit, v_add(v_mul(t1, cosf(ang) * rr), v_add(v_mul(t2, sinf(ang) * rr), v_mul(n, 0.012f))));
                    float ux, uy;
                    if (!P(wp, ux, uy)) { rpv = false; continue; }
                    ImVec2 cur{ux, uy};
                    if (rpv) {
                        dl->AddLine(rp, cur, IM_COL32(0, 0, 0, 150), 4.0f * px);
                        dl->AddLine(rp, cur, col_from(sc, 185), 1.8f * px);
                    }
                    rp = cur; rpv = true;
                }
                // Vertical pin + center cross.
                float tx, ty;
                if (P(v_add(bf.spawn_hit, v_mul(n, 0.22f + 0.04f * sinf(ts * 3.0f))), tx, ty)) {
                    dl->AddLine(ImVec2(hx, hy), ImVec2(tx, ty), shadow, 4.0f * px);
                    dl->AddLine(ImVec2(hx, hy), ImVec2(tx, ty), scol, 2.0f * px);
                    dl->AddCircleFilled(ImVec2(tx, ty), 4.0f * px, scol, 12);
                }
                dl->AddCircle(ImVec2(hx, hy), 12.0f * px, scol, 20, 2.0f * px);
                dl->AddLine(ImVec2(hx - 10.0f * px, hy), ImVec2(hx + 10.0f * px, hy), scol, 1.8f * px);
                dl->AddLine(ImVec2(hx, hy - 10.0f * px), ImVec2(hx, hy + 10.0f * px), scol, 1.8f * px);
            }
            if (g_fontSmall) {
                char label[96];
                int idx = std::max(0, std::min(g_mod_state.spawn_item, std::max(0, bf.item_count - 1)));
                const char* nm = bf.item_count > 0 ? bf.item_names[idx] : "item";
                snprintf(label, sizeof(label), "SPAWN: %s", nm);
                const ImVec2 ts = g_fontSmall->CalcTextSizeA(18.0f * px, 10000.0f, 0.0f, label);
                ImVec2 lp(hx - ts.x * 0.5f, hy - 42.0f * px);
                dl->AddRectFilled(ImVec2(lp.x - 5.0f, lp.y - 2.0f), ImVec2(lp.x + ts.x + 5.0f, lp.y + ts.y + 2.0f), IM_COL32(0, 0, 0, 170), 5.0f);
                draw_fit_text(dl, lp, ts.x + 4.0f, scol, label, g_fontSmall, 18.0f * px);
            }
        }
    }

    dl->PopClipRect();
}

void warrr_render_frame(XrTime predictedDisplayTime) {
    static uint32_t rf_calls = 0, rf_early = 0, rf_fence = 0;
    rf_calls++;
    if ((rf_calls % 720) == 0)
        warrr_log("render: calls=%u early=%u fence_timeouts=%u", rf_calls, rf_early, rf_fence);
    WarrrQuad& q = g_state.quad;
    if (!q.ready || !q.imguiReady) { rf_early++; return; }
    if (g_imguiContext) ImGui::SetCurrentContext(g_imguiContext);

    q.pose = compute_quad_pose(predictedDisplayTime);
    q.poseValid = true;

    uint32_t index = 0;
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(g_state.acquireSwapchainImage(q.swapchain, &acquire, &index)) || index >= q.imageCount) {
        rf_early++;
        return;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = 100000000;  // 100 ms
    if (XR_FAILED(g_state.waitSwapchainImage(q.swapchain, &wait))) {
        rf_early++;
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        g_state.releaseSwapchainImage(q.swapchain, &release);
        return;
    }

    // Pointer + input events (must be fed before NewFrame). Mouse coords are
    // relative to the atlas; the menu lives in cell 0 at (0,0), and its pixel
    // coords are used directly (actual height follows the panel content).

    static bool wasHit = false;
    static bool dragLatched = false;
    static bool prevTrigger = false;
    static float smoothX = 0.0f, smoothY = 0.0f;
    static float lastX = 0.0f, lastY = 0.0f;

    q.pointerHit = false;
    float rawX = 0.0f, rawY = 0.0f;
    XrPosef aim{};
    const bool menu_open = !g_mod_state.panel_minimized;
    if (menu_open && locate_space(g_state.actions.rightAimSpace, predictedDisplayTime, &aim)) {
        q.pointerHit = pointer_intersect(aim, q.pose, (float)kWarrrQuadWidth, (float)g_state.menu_tex_h, &rawX, &rawY);
    }
    bool triggerDown = false;
    float scrollY = 0.0f;
    warrr_get_pointer_inputs(&triggerDown, &scrollY);

    if (!menu_open) {
        wasHit = false;
        dragLatched = false;
        prevTrigger = triggerDown;
        q.pointerHit = false;
        g_ui_hover = false;
    } else {
        if (q.pointerHit) {
            if (!wasHit) {
                smoothX = rawX; smoothY = rawY;
                warrr_log("pointer enter raw=(%.0f,%.0f) aimPos=(%.2f,%.2f,%.2f) quadPos=(%.2f,%.2f,%.2f)",
                          rawX, rawY, aim.position.x, aim.position.y, aim.position.z,
                          q.pose.position.x, q.pose.position.y, q.pose.position.z);
            }
            else { smoothX = smoothX * 0.45f + rawX * 0.55f; smoothY = smoothY * 0.45f + rawY * 0.55f; }
            lastX = smoothX; lastY = smoothY;
            q.pointerX = smoothX; q.pointerY = smoothY;
        } else if (dragLatched) {
            q.pointerX = lastX; q.pointerY = lastY;
        }
        if (wasHit && !q.pointerHit) warrr_log("pointer leave");
        wasHit = q.pointerHit;

        if (triggerDown && !prevTrigger && q.pointerHit) dragLatched = true;
        if (!triggerDown) dragLatched = false;
        prevTrigger = triggerDown;
        g_ui_hover = q.pointerHit || dragLatched;
    }

    const bool mouseDown = dragLatched;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)q.width, (float)q.height);
    // Real frame delta -> ImGui::GetIO().Framerate counts the actual FPS.
    static long long last_frame_ns = 0;
    struct timespec fts;
    clock_gettime(CLOCK_MONOTONIC, &fts);
    const long long frame_ns = (long long)fts.tv_sec * 1000000000LL + fts.tv_nsec;
    float frame_dt = 1.0f / 72.0f;
    if (last_frame_ns > 0 && frame_ns > last_frame_ns)
        frame_dt = (float)(frame_ns - last_frame_ns) * 1e-9f;
    last_frame_ns = frame_ns;
    if (frame_dt < 0.001f) frame_dt = 0.001f;
    if (frame_dt > 0.25f) frame_dt = 0.25f;
    io.DeltaTime = frame_dt;
    if (g_ui_hover) io.AddMousePosEvent(q.pointerX, q.pointerY);
    else io.AddMousePosEvent(-100000.0f, -100000.0f);
    io.AddMouseButtonEvent(0, mouseDown);
    if (scrollY != 0.0f) io.AddMouseWheelEvent(0.0f, scrollY * 0.15f);

    ImGui_ImplVulkan_NewFrame();
    ImGui::NewFrame();
    draw_ui((float)kWarrrQuadWidth, (float)kWarrrQuadHeight);
    draw_esp_cell(0, (float)kWarrrQuadWidth, (float)kWarrrEspCellW, (float)kWarrrEspCellH);
    draw_esp_cell(1, (float)(kWarrrQuadWidth + kWarrrEspCellW), (float)kWarrrEspCellW, (float)kWarrrEspCellH);
    ImGui::Render();
    ImDrawData* drawData = ImGui::GetDrawData();

    VkDevice dev = g_state.vkDevice;
    VkFence fence = q.fences[index];
    if (vkWaitForFences(dev, 1, &fence, VK_TRUE, 1000000000ULL) != VK_SUCCESS) {
        rf_fence++;
        warrr_log("fence wait timeout on quad image %u", index);
        vkDestroyFence(dev, fence, nullptr);
        VkFenceCreateInfo rfci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        rfci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        q.fences[index] = VK_NULL_HANDLE;
        vkCreateFence(dev, &rfci, nullptr, &q.fences[index]);
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        g_state.releaseSwapchainImage(q.swapchain, &release);
        return;
    }
    vkResetFences(dev, 1, &fence);

    VkCommandBuffer cmd = q.commands[index];
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) {
        XrSwapchainImageReleaseInfo rel{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        g_state.releaseSwapchainImage(q.swapchain, &rel);
        return;
    }

    VkClearValue clear{};
    clear.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rp.renderPass = q.renderPass;
    rp.framebuffer = q.framebuffers[index];
    rp.renderArea.offset = {0, 0};
    rp.renderArea.extent = {q.width, q.height};
    rp.clearValueCount = 1;
    rp.pClearValues = &clear;
    vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
    ImGui_ImplVulkan_RenderDrawData(drawData, cmd);
    vkCmdEndRenderPass(cmd);
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) {
        XrSwapchainImageReleaseInfo rel{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        g_state.releaseSwapchainImage(q.swapchain, &rel);
        return;
    }

    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    if (vkQueueSubmit(g_state.vkQueue, 1, &submit, fence) == VK_SUCCESS) {
        vkWaitForFences(dev, 1, &fence, VK_TRUE, 1000000000ULL);
    } else {
        warrr_log("vkQueueSubmit failed for quad");
        vkDestroyFence(dev, fence, nullptr);
        VkFenceCreateInfo rfci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        rfci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        q.fences[index] = VK_NULL_HANDLE;
        vkCreateFence(dev, &rfci, nullptr, &q.fences[index]);
    }

    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    g_state.releaseSwapchainImage(q.swapchain, &release);
    q.imageReady = true;
    q.imageIndex = index;
}
