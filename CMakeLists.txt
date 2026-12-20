cmake_minimum_required(VERSION 3.16)
project(MineCraftCpp C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/utf-8 /W3)
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

option(MCPP_STUB_VULKAN "Build a stub Vulkan loader for compile-only testing" OFF)

# ---------------- Vulkan ----------------
find_package(Vulkan QUIET)
if(Vulkan_FOUND)
    set(MCPP_VK_INCLUDES ${Vulkan_INCLUDE_DIRS})
    set(MCPP_VK_LIBS ${Vulkan_LIBRARIES})
else()
    set(VULKAN_HEADERS_DIR "" CACHE PATH "Path to Vulkan-Headers 'include' directory")
    find_library(VULKAN_LIBRARY NAMES vulkan-1 vulkan libvulkan.so.1)
    if(NOT VULKAN_HEADERS_DIR AND NOT VULKAN_LIBRARY)
        message(FATAL_ERROR
            "Vulkan SDK not found. Install the LunarG Vulkan SDK (Windows) or libvulkan-dev (Linux), "
            "or pass -DVULKAN_HEADERS_DIR=<path to Vulkan-Headers>/include")
    endif()
    set(MCPP_VK_INCLUDES ${VULKAN_HEADERS_DIR})
    if(VULKAN_LIBRARY)
        set(MCPP_VK_LIBS ${VULKAN_LIBRARY})
    endif()
endif()

if(MCPP_STUB_VULKAN AND NOT WIN32 AND NOT Vulkan_FOUND AND NOT VULKAN_LIBRARY)
    # Minimal loader stub so the project links on machines without the loader
    # (compile/runtime testing of headless mode only). The client bootstraps
    # everything through vkGetInstanceProcAddr; the extra link-only stubs cover
    # every entry point the one-shot upload path calls directly.
    file(WRITE ${CMAKE_BINARY_DIR}/stub_vulkan.c "
#include <stdint.h>
void* vkGetInstanceProcAddr(void* a, const char* b) { (void)a; (void)b; return 0; }
void* vkGetDeviceProcAddr(void* a, const char* b) { (void)a; (void)b; return 0; }
void* vkAllocateCommandBuffers(void* a, const void* b, void* c) { (void)a;(void)b;(void)c; return 0; }
void* vkFreeCommandBuffers(void* a, void* b, unsigned c, void* d) { (void)a;(void)b;(void)c;(void)d; return 0; }
void* vkQueueSubmit(void* a, unsigned b, const void* c, void* d) { (void)a;(void)b;(void)c;(void)d; return 0; }
void* vkCreateFence(void* a, const void* b, const void* c, void** d) { (void)a;(void)b;(void)c;(void)d; return 0; }
void* vkDestroyFence(void* a, void* b, const void* c) { (void)a;(void)b;(void)c; return 0; }
void* vkWaitForFences(void* a, unsigned b, void* c, unsigned d, unsigned long long e) { (void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
void* vkDestroyBuffer(void* a, void* b, const void* c) { (void)a;(void)b;(void)c; return 0; }
void* vkFreeMemory(void* a, void* b, const void* c) { (void)a;(void)b;(void)c; return 0; }
")
    add_library(vulkan_stub SHARED ${CMAKE_BINARY_DIR}/stub_vulkan.c)
    set(MCPP_VK_LIBS vulkan_stub)
endif()

# ---------------- Shaders ----------------
set(MCPP_SHADER_DIR ${CMAKE_SOURCE_DIR}/assets/shaders)
set(MCPP_SHADER_SRC
    ${MCPP_SHADER_DIR}/chunk.vert
    ${MCPP_SHADER_DIR}/chunk.frag
    ${MCPP_SHADER_DIR}/ui.vert
    ${MCPP_SHADER_DIR}/ui.frag)
set(MCPP_SHADER_SPIRV
    ${MCPP_SHADER_DIR}/chunk.vert.spv
    ${MCPP_SHADER_DIR}/chunk.frag.spv
    ${MCPP_SHADER_DIR}/ui.vert.spv
    ${MCPP_SHADER_DIR}/ui.frag.spv)

find_program(MCPP_GLSLANG NAMES glslangValidator glslang
    HINTS ENV VULKAN_SDK
    PATHS ${Vulkan_GLSLANG_VALIDATOR_EXECUTABLE} ENV VULKAN_SDK/bin)

if(MCPP_GLSLANG)
    foreach(src ${MCPP_SHADER_SRC})
        get_filename_component(out ${src} NAME)
        set(out ${MCPP_SHADER_DIR}/${out}.spv)
        add_custom_command(
            OUTPUT ${out}
            COMMAND ${MCPP_GLSLANG} -V --target-env vulkan1.0 ${src} -o ${out}
            DEPENDS ${src}
            COMMENT "SPIR-V ${out}")
    endforeach()
    add_custom_target(shaders ALL DEPENDS ${MCPP_SHADER_SPIRV})
else()
    # No glslang available: fall back to the committed .spv binaries
    # (works on any OS; Windows users installing the full SDK get a recompile)
    foreach(out ${MCPP_SHADER_SPIRV})
        if(NOT EXISTS ${out})
            message(FATAL_ERROR "Missing precompiled shader ${out} and no glslangValidator found. "
                "Install glslang-tools or the Vulkan SDK.")
        endif()
    endforeach()
    message(STATUS "Using committed precompiled shaders")
endif()

# ---------------- Sources ----------------
set(MCPP_SOURCES
    src/main.cpp
    src/core/log.cpp
    src/core/json.cpp
    src/core/zip.cpp
    src/core/util.cpp
    src/net/socket.cpp
    src/net/zlib.cpp
    src/net/mcclient.cpp
    src/world/blocks.cpp
    src/world/entities.cpp
    src/world/world.cpp
    src/physics/player.cpp
    src/render/atlas.cpp
    src/render/mesher.cpp
    src/render/vkcontext.cpp
    src/render/renderer.cpp
    src/ui/ui.cpp
    src/ui/hud.cpp
    src/app/game.cpp
    third_party/puff.c)

if(WIN32)
    list(APPEND MCPP_SOURCES src/platform/window_win32.cpp)
else()
    find_package(X11 REQUIRED)
    list(APPEND MCPP_SOURCES src/platform/window_x11.cpp)
endif()

add_executable(minecraft-cpp ${MCPP_SOURCES} ${MCPP_SHADER_SPIRV})
target_include_directories(minecraft-cpp PRIVATE src third_party ${MCPP_VK_INCLUDES})
target_link_libraries(minecraft-cpp PRIVATE ${MCPP_VK_LIBS})
if(NOT WIN32)
    target_include_directories(minecraft-cpp PRIVATE ${X11_INCLUDE_DIR})
    target_link_libraries(minecraft-cpp PRIVATE ${X11_LIBRARIES})
endif()
if(WIN32)
    target_link_libraries(minecraft-cpp PRIVATE user32 gdi32 shell32)
endif()

add_custom_command(TARGET minecraft-cpp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:minecraft-cpp>/assets
    COMMENT "Copy assets next to the executable")
