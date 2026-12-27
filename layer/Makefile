# THE WARRR 1.26 OpenXR explicit API layer + ImGui/Vulkan overlay
ifndef NDK_BIN
NDK_BIN := $(firstword $(wildcard \
    $(ANDROID_NDK_HOME)/toolchains/llvm/prebuilt/linux-x86_64/bin \
    $(HOME)/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin \
    $(HOME)/Documents/gilla/toolchain/android/ndk/toolchains/llvm/prebuilt/linux-x86_64/bin))
endif
CXX      := $(NDK_BIN)/aarch64-linux-android29-clang++

BUILD_DIR := build
TARGET    := $(BUILD_DIR)/libwarrr_layer.so
IMGUI_DIR := third_party/imgui
OXR_INC   := third_party/OpenXR-SDK/include

INCLUDES := -I$(IMGUI_DIR) -I$(IMGUI_DIR)/backends -I$(OXR_INC)
CXXFLAGS := -std=c++17 -O2 -fPIC -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter \
            -MMD -MP -DXR_NO_PROTOTYPES -DXR_USE_GRAPHICS_API_VULKAN $(INCLUDES)
LDFLAGS  := -shared -Wl,-z,max-page-size=16384 -Wl,-soname,libwarrr_layer.so \
            -static-libstdc++ -lvulkan -llog -ldl

SRCS := warrr_layer.cpp warrr_render.cpp warrr_log.cpp warrr_il2cpp.cpp warrr_cleanup.cpp
OBJS := $(SRCS:%.cpp=$(BUILD_DIR)/obj/%.o)
IMGUI_SRCS := $(IMGUI_DIR)/imgui.cpp $(IMGUI_DIR)/imgui_draw.cpp $(IMGUI_DIR)/imgui_tables.cpp \
              $(IMGUI_DIR)/imgui_widgets.cpp $(IMGUI_DIR)/backends/imgui_impl_vulkan.cpp
IMGUI_OBJS := $(patsubst $(IMGUI_DIR)/%.cpp,$(BUILD_DIR)/obj/imgui/%.o,$(IMGUI_SRCS))

all: $(TARGET)

$(TARGET): $(OBJS) $(IMGUI_OBJS) layer.json
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(OBJS) $(IMGUI_OBJS) -o $@ $(LDFLAGS)
	cp layer.json $(BUILD_DIR)/layer.json

$(BUILD_DIR)/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/imgui/%.o: $(IMGUI_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES -c $< -o $@

-include $(OBJS:.o=.d) $(IMGUI_OBJS:.o=.d)

clean:
	rm -rf $(BUILD_DIR)/obj $(TARGET)

.PHONY: all clean
