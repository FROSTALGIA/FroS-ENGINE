cmake_minimum_required(VERSION 3.21)
project(FroSEngine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------
# Глобальные определения и флаги — ДО всех FetchContent,
# чтобы ZLIB/Diligent/Jolt/miniaudio видели одинаковые макросы.
# ---------------------------------------------------------------
add_compile_definitions(
    GLM_FORCE_DEPTH_ZERO_TO_ONE
    NOMINMAX
)

if(MSVC)
    add_compile_options(/utf-8)
    # Отключаем warnings-as-errors для ВСЕХ целей (в т.ч. ZLIB/Jolt/Diligent).
    # У ZLIB в wingdi.h есть C4865, который иначе становится C2220.
    add_compile_options(/WX-)
endif()

include(FetchContent)

# 0. EnTT - Entity Component System
FetchContent_Declare(
    EnTT
    URL https://github.com/skypjack/entt/archive/refs/tags/v3.16.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(EnTT)

# 1. GLFW
FetchContent_Declare(glfw URL https://github.com/glfw/glfw/releases/download/3.5.1/glfw-3.5.1.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

# 2. GLM
FetchContent_Declare(glm URL https://github.com/g-truc/glm/releases/download/1.0.3/glm-1.0.3.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(glm)

# 3. ImGui — ТОЛЬКО файлы ImGui без файлов движка
FetchContent_Declare(imgui URL https://github.com/ocornut/imgui/archive/refs/tags/v1.90.9-docking.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(imgui)
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_lib PUBLIC glfw)

# 4. ImGuizmo
FetchContent_Declare(imguizmo URL https://github.com/CedricGuillemet/ImGuizmo/archive/refs/heads/master.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
include_directories(${imgui_SOURCE_DIR})
FetchContent_MakeAvailable(imguizmo)
set_target_properties(imguizmo PROPERTIES CXX_EXCLUDE_FROM_ALL TRUE)

# 5. Stb / TinyGLTF
FetchContent_Declare(stb URL https://github.com/nothings/stb/archive/refs/heads/master.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(stb)
FetchContent_Declare(tinygltf URL https://github.com/syoyo/tinygltf/archive/refs/tags/v3.1.0.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(tinygltf)

# LZ4 — качаем архивом с github.com (raw.githubusercontent.com часто недоступен)
FetchContent_Declare(
    lz4src
    URL https://github.com/lz4/lz4/archive/refs/tags/v1.10.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(lz4src)

set(LZ4_DIR "${lz4src_SOURCE_DIR}/lib")
add_library(lz4 STATIC "${LZ4_DIR}/lz4.c")
target_include_directories(lz4 PUBLIC "${LZ4_DIR}")

# 5.5 Jolt Physics
FetchContent_Declare(
    JoltPhysics
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
    SOURCE_DIR     _deps/JoltPhysics
    SOURCE_SUBDIR  Build
)
set(JPH_BUILD_TESTS        OFF CACHE BOOL "" FORCE)
set(JPH_BUILD_SAMPLES      OFF CACHE BOOL "" FORCE)
set(JPH_OBJECT_LAYER_BITS  16  CACHE STRING "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(JoltPhysics)

# 6. Diligent
FetchContent_Declare(DiligentEngine URL https://github.com/DiligentGraphics/DiligentEngine/releases/download/v2.5.6/DiligentEngine_v2.5.6.zip DOWNLOAD_EXTRACT_TIMESTAMP TRUE SOURCE_DIR _deps/DiligentEngine)
set(DILIGENT_NO_OPENGL             ON  CACHE BOOL "" FORCE)
set(DILIGENT_NO_DIRECT3D12         ON  CACHE BOOL "" FORCE)
set(DILIGENT_NO_DIRECT3D11         OFF CACHE BOOL "" FORCE)
set(DILIGENT_NO_WEBGPU             ON  CACHE BOOL "" FORCE)
set(DILIGENT_NO_VULKAN             ON  CACHE BOOL "" FORCE)
set(DILIGENT_BUILD_SAMPLES         OFF CACHE BOOL "" FORCE)
set(DILIGENT_BUILD_TESTS           OFF CACHE BOOL "" FORCE)
set(DILIGENT_BUILD_ADVANCED_SAMPLES OFF CACHE BOOL "" FORCE)
set(DILIGENT_NO_ARCHIVER           ON  CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(DiligentEngine)

# 7. Структура папок движка
set(ENGINE_ROOT  "${CMAKE_SOURCE_DIR}")
set(OUT_EDITOR   "${ENGINE_ROOT}/Editor")
set(OUT_CORE     "${ENGINE_ROOT}/CORE")
set(OUT_RESOURCE "${ENGINE_ROOT}/Resource")
set(OUT_PROJECT  "${ENGINE_ROOT}/Project")
set(OUT_GAMESDK  "${ENGINE_ROOT}/GameSDK")

file(MAKE_DIRECTORY ${OUT_EDITOR} ${OUT_CORE} ${OUT_RESOURCE} ${OUT_PROJECT} ${OUT_GAMESDK})
file(MAKE_DIRECTORY ${OUT_RESOURCE}/shaders ${OUT_EDITOR}/shaders)

# 8. Сборка движка
file(GLOB_RECURSE ENGINE_SRC CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")
list(FILTER ENGINE_SRC EXCLUDE REGEX "src/main\\.cpp$")

# --- Общий список include-путей для ядра ---
set(FROS_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/external
    ${LZ4_DIR}
    ${stb_SOURCE_DIR}
    ${tinygltf_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}/_deps/JoltPhysics
    ${CMAKE_BINARY_DIR}/_deps/DiligentEngine/DiligentCore
    ${CMAKE_BINARY_DIR}/_deps/DiligentEngine/DiligentCore/Graphics/GraphicsEngineD3D11/interface
    ${CMAKE_BINARY_DIR}/_deps/DiligentEngine/DiligentCore/Graphics/GraphicsEngine/interface
    ${CMAKE_BINARY_DIR}/_deps/DiligentEngine/DiligentCore/Common/interface
    ${CMAKE_BINARY_DIR}/_deps/DiligentEngine/DiligentTools
)

add_library(FroSECore STATIC ${ENGINE_SRC})
# Keep Debug and Release static libraries in separate directories.
# Otherwise an incremental configuration switch can reuse a .lib built
# with a different MSVC STL iterator-debug/CRT configuration.
set_target_properties(FroSECore PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${OUT_CORE}/$<CONFIG>"
)

target_include_directories(FroSECore PUBLIC ${FROS_INCLUDE_DIRS})

# .NET 10 Native Hosting
file(GLOB DOTNET_HOST_PACK_DIRS LIST_DIRECTORIES true
    "$ENV{ProgramFiles}/dotnet/packs/Microsoft.NETCore.App.Host.win-x64/10.0.*/runtimes/win-x64/native"
)

if(NOT DOTNET_HOST_PACK_DIRS)
    message(FATAL_ERROR ".NET 10 Native Hosting pack not found!")
endif()

list(SORT DOTNET_HOST_PACK_DIRS COMPARE NATURAL ORDER DESCENDING)
list(GET DOTNET_HOST_PACK_DIRS 0 DOTNET_HOST_DIR)

if(NOT EXISTS "${DOTNET_HOST_DIR}/nethost.lib")
    message(FATAL_ERROR "nethost.lib not found!")
endif()

target_include_directories(FroSECore PRIVATE
    "${DOTNET_HOST_DIR}"
)

target_link_libraries(FroSECore PRIVATE
    "${DOTNET_HOST_DIR}/nethost.lib"
)

message(STATUS ".NET Native Hosting: ${DOTNET_HOST_DIR}")

# Paths for embedded .NET ScriptCore
file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" FROS_SOURCE_DIR_CMAKE)

target_compile_definitions(FroSECore PRIVATE
    FROS_SOURCE_DIR="${FROS_SOURCE_DIR_CMAKE}"
    FROS_BUILD_CONFIG="$<CONFIG>"
)

target_link_libraries(FroSECore PUBLIC
    EnTT::EnTT
    glfw
    glm::glm
    imgui_lib
    imguizmo::imguizmo
    lz4
    Jolt
    Diligent-GraphicsEngineD3D11-shared
    Diligent-Imgui
)

add_executable(FroSEngine src/main.cpp)

set_target_properties(FroSEngine PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY         "${OUT_EDITOR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${OUT_EDITOR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${OUT_EDITOR}"
)

# На всякий случай — дублируем include-пути и на сам exe (страховка)
target_include_directories(FroSEngine PRIVATE ${FROS_INCLUDE_DIRS})

target_link_libraries(FroSEngine PRIVATE FroSECore)

if(MSVC)
    target_link_options(FroSEngine PRIVATE "/SUBSYSTEM:WINDOWS" "/ENTRY:mainCRTStartup")
endif()

add_custom_command(TARGET FroSEngine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/shaders
        ${OUT_EDITOR}/shaders
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/shaders
        ${OUT_RESOURCE}/shaders
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:Diligent-GraphicsEngineD3D11-shared>
        $<TARGET_FILE_DIR:FroSEngine>
)