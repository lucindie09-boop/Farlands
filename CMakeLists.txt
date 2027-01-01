cmake_minimum_required(VERSION 3.25)
project(Farlands LANGUAGES C CXX)

# GLFW's macOS backend is Objective-C; the other platforms never compile it.
if(APPLE)
    enable_language(OBJC)
endif()

# Match the original build's compiler flags exactly. The tree was always built at
# optimization level 2 with both DEBUG_ENABLED and NDEBUG; the benchmark baselines
# and the probe outputs assume that.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(FARLANDS_SANITIZER "" CACHE STRING "Extra build mode: asan, tsan, coverage or fuzz")
set(FARLANDS_CHUNK_SIZE "" CACHE STRING "Chunk edge length (default 32)")
if(FARLANDS_CHUNK_SIZE)
    add_compile_definitions(FARLANDS_CHUNK_SIZE=${FARLANDS_CHUNK_SIZE})
endif()
option(FARLANDS_BUILD_CLIENT "Build the Vulkan client and its probes" ON)
option(FARLANDS_BUILD_TESTS "Build the test suite" ON)
option(FARLANDS_BUILD_TOOLS "Build the small tools" ON)
option(FARLANDS_BUILD_FUZZ "Build the libFuzzer harnesses" OFF)
option(FARLANDS_WERROR "Treat compiler warnings as errors" OFF)
option(FARLANDS_FETCH_DEPS "Fetch GLFW and VulkanMemoryAllocator with CMake FetchContent" ON)

function(farlands_enable_warnings target)
    if(MSVC)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(${target} PRIVATE /W4)
        if(FARLANDS_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
        if(FARLANDS_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

set(FARLANDS_BIN_DIR "${CMAKE_SOURCE_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${FARLANDS_BIN_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${FARLANDS_BIN_DIR}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/lib")
endforeach()

if(MSVC)
    # Keep MSVC's default static runtime (/MT) and /fp:precise.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()
# Drop CMake's per-config flags: one flag set is used for debug and release.
foreach(lang C CXX)
    foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set(CMAKE_${lang}_FLAGS_${cfg} "")
    endforeach()
endforeach()

if(FARLANDS_SANITIZER STREQUAL "fuzz")
    if(MSVC)
        message(FATAL_ERROR "the fuzz preset needs clang on Linux or macOS")
    endif()
    add_compile_options(-O1 -g -fno-omit-frame-pointer
        -fsanitize=fuzzer,address,undefined)
    add_compile_definitions(FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION)
    add_link_options(-fsanitize=fuzzer,address,undefined)
else()
    if(MSVC)
        add_compile_options(/O2 /DDEBUG_ENABLED /DNDEBUG /DNOMINMAX)
        add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/std:c++17>
                            $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
        add_link_options(/DEBUG:FULL)
    else()
        add_compile_options(-O2 -DDEBUG_ENABLED -DNDEBUG -pthread)
        add_link_options(-pthread)
    endif()
    if(FARLANDS_SANITIZER STREQUAL "asan")
        if(MSVC)
            message(FATAL_ERROR "the asan preset needs GCC or Clang")
        endif()
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1)
        add_link_options(-fsanitize=address,undefined)
    elseif(FARLANDS_SANITIZER STREQUAL "tsan")
        if(MSVC)
            message(FATAL_ERROR "the tsan preset needs GCC or Clang")
        endif()
        add_compile_options(-fsanitize=thread -g -O1)
        add_link_options(-fsanitize=thread)
    elseif(FARLANDS_SANITIZER STREQUAL "coverage")
        if(MSVC)
            message(FATAL_ERROR "the coverage preset needs GCC or Clang")
        endif()
        add_compile_options(--coverage -fprofile-update=atomic)
        add_link_options(--coverage)
    elseif(NOT FARLANDS_SANITIZER STREQUAL "")
        message(FATAL_ERROR "unknown FARLANDS_SANITIZER: ${FARLANDS_SANITIZER}")
    endif()
endif()

if(NOT FARLANDS_SANITIZER STREQUAL "fuzz")
set(FARLANDS_CORE_SOURCES
    "src/core/terrain_params.cpp"
    "src/worldgen/chunk_generator.cpp"
    "src/worldgen/chunk_generator_apron.cpp"
    "src/worldgen/chunk_generator_columns.cpp"
    "src/worldgen/chunk_generator_materials.cpp"
    "src/worldgen/chunk_generator_terrain.cpp"
    "src/worldgen/chunk_generator_lattice.cpp"
    "src/worldgen/chunk_generator_sampling.cpp"
    "src/worldgen/chunk_generator_sampling_setup.cpp"
    "src/worldgen/chunk_generator_cleanup.cpp"
    "src/worldgen/chunk_generator_climate.cpp"
    "src/worldgen/chunk_generator_dunes.cpp"
    "src/worldgen/biome_config.cpp"
    "src/worldgen/vegetation_config.cpp"
    "src/worldgen/vegetation_generator.cpp"
    "src/core/block_types.cpp"
    "src/core/block_table.cpp"
    "src/core/item_body_shape.cpp"
    "src/core/item_drop_life.cpp"
    "src/world/block_placement.cpp"
    "src/render/texture_pack_files.cpp"
    "src/ui/changelog.cpp"
    "src/ui/chat_command.cpp"
    "src/ui/icon_throw.cpp"
    "src/render/cloud_mesh.cpp"
    "src/render/cloud_layer_generation.cpp"
    "src/render/screen_effects.cpp"
    "src/core/mob_pace.cpp"
    "src/core/obj_model.cpp"
    "src/core/mob_rig.cpp"
    "src/core/block_types_shapes.cpp"
    "src/core/block_types_load.cpp"
    "src/core/block_types_families.cpp"
    "src/core/block_models.cpp"
    "src/core/block_types_defaults.cpp"
    "src/core/shape_resolver.cpp"
    "src/core/shape_resolver_rules.cpp"
    "src/core/inventory.cpp"
    "src/core/inventory_serialize.cpp"
    "src/core/save_names.cpp"
    "src/core/crafting.cpp"
    "src/core/campfire.cpp"
    "src/core/item_registry.cpp"
    "src/core/item_use.cpp"
    "src/core/item_pose_table.cpp"
    "src/core/loot_table.cpp"
    "src/core/mob_attributes.cpp"
    "src/core/mob_behavior_parse.cpp"
    "src/core/mob_behavior_fields.cpp"
    "src/core/mob_behavior_bindings.cpp"
    "src/core/mob_behavior_validate.cpp"
    "src/core/mob_behavior_load.cpp"
    "src/core/mob_behavior_policy.cpp"
    "src/core/mob_loop.cpp"
    "src/core/skin_pixel_math.cpp"
    "src/core/viewmodel_meshes.cpp"
    "src/core/viewmodel_math.cpp"
    "src/core/edit_map.cpp"
    "src/mesh/mesh_builder.cpp"
    "src/mesh/mesh_builder_faces.cpp"
    "src/mesh/mesh_builder_faces_aabb.cpp"
    "src/mesh/mesh_builder_greedy.cpp"
    "src/mesh/mesh_builder_solid.cpp"
    "src/mesh/mesh_builder_solid_faces.cpp"
    "src/mesh/mesh_builder_solid_emit.cpp"
    "src/mesh/mesh_builder_cross.cpp"
    "src/mesh/mesh_builder_model.cpp"
    "src/mesh/mesh_builder_fluid.cpp"
    "src/mesh/mesh_builder_helpers.cpp"
    "src/mesh/mesh_builder_greedy_vertical.cpp"
    "src/mesh/chunk_neighbor_accessor.cpp"
    "src/mesh/ambient_occlusion.cpp"
    "src/mesh/smooth_lighting.cpp"
    "src/lighting/block_light_region.cpp"
    "src/engine/collision_resolver.cpp"
    "src/engine/collision_resolver_turned.cpp"
    "src/engine/item_body_solver.cpp"
    "src/engine/item_pair_solver.cpp"
    "src/engine/player_damage.cpp"
    "src/engine/entity_push.cpp"
    "src/engine/sleep_policy.cpp"
    "src/engine/player_controller.cpp"
    "src/engine/player_controller_damage.cpp"
    "src/engine/player_controller_box.cpp"
    "src/engine/item_drops.cpp"
    "src/engine/item_drops_loot.cpp"
    "src/engine/item_drops_substep.cpp"
    "src/engine/mobs/mob_fight.cpp"
    "src/engine/mobs/mob_flee.cpp"
    "src/engine/mobs/mob_head.cpp"
    "src/engine/mobs/mob_loot_run.cpp"
    "src/engine/mobs/mob_paths.cpp"
    "src/engine/mobs/mob_route.cpp"
    "src/engine/mobs/mob_sim.cpp"
    "src/engine/mobs/mob_sim_clear.cpp"
    "src/engine/mobs/mob_sim_crowd.cpp"
    "src/engine/mobs/mob_sim_drive.cpp"
    "src/engine/mobs/mob_sim_spawn.cpp"
    "src/engine/mobs/mob_sim_summary.cpp"
    "src/engine/mobs/mob_spawn.cpp"
    "src/engine/mobs/mob_steer.cpp"
    "src/engine/mobs/mob_steer_stuck.cpp"
    "src/engine/mobs/mob_steer_swim.cpp"
    "src/engine/mobs/mob_swing.cpp"
    "src/engine/mobs/nav_trace.cpp"
    "src/engine/mobs/nav_trace_piles.cpp"
    "src/render/block_outline_mesh.cpp"
    "src/fluids/fluid_rules.cpp"
    "src/fluids/fluid_state_table.cpp"
    "src/fluids/chunk_fluid.cpp"
    "src/fluids/fluid_sim.cpp"
    "src/fluids/generated_water_wake.cpp"
    "src/pathfinding/nav_view.cpp"
    "src/pathfinding/pathfinder.cpp"
    "src/pathfinding/nav_field.cpp"
    "src/pathfinding/nav_field_service.cpp"
    "src/pathfinding/path_smoother.cpp"
    "src/pathfinding/path_service.cpp"
    "src/schematic/gzip_inflate.cpp"
    "src/schematic/nbt_reader.cpp"
    "src/schematic/schematic_reader.cpp"
    "src/schematic/schematic_reader_classic.cpp"
    "src/schematic/schematic_reader_palette.cpp"
    "src/schematic/minimal_json.cpp"
    "src/schematic/mc_palette.cpp"
    "src/schematic/mc_palette_classic_rows.cpp"
    "src/schematic/mc_palette_resolve.cpp"
    "src/schematic/paste_plan.cpp"
    "src/debug/system_stats_windows.cpp"
    "src/debug/system_stats_posix.cpp"
    "src/core/chunk_data.cpp"
    "src/core/terrain_cache_format.cpp"
    "src/core/terrain_cache_key.cpp"
    "src/core/terrain_cache_manifest.cpp"
    "src/core/terrain_cache_reader.cpp"
    "src/core/terrain_cache_writer.cpp"
    "src/lighting/light_propagator.cpp"
    "src/lighting/light_propagator_sky.cpp"
    "src/lighting/light_propagator_sky_install.cpp"
    "src/render/crosshair_shape.cpp"
    "src/ui/item_names.cpp"
    "src/mesh/mesh_manager.cpp"
    "src/mesh/mesh_manager_far.cpp"
    "src/mesh/mesh_manager_lifecycle.cpp"
    "src/mesh/mesh_manager_pending.cpp"
    "src/mesh/mesh_manager_rebuild.cpp"
    "src/mesh/mesh_manager_rebuild_queue.cpp"
    "src/mesh/mesh_manager_region_cull.cpp"
    "src/mesh/mesh_manager_region_spike.cpp"
    "src/mesh/mesh_manager_region_upload.cpp"
    "src/mesh/mesh_manager_upload.cpp"
    "src/mesh/mesh_manager_visibility.cpp"
    "src/mesh/mesh_manager_worker.cpp"
    "src/world/block_editor.cpp"
    "src/world/block_editor_paste.cpp"
    "src/world/block_editor_raycast.cpp"
    "src/world/chunk_world.cpp"
    "src/world/chunk_world_completion.cpp"
    "src/world/chunk_world_completion_dirty.cpp"
    "src/world/chunk_world_completion_install.cpp"
    "src/world/chunk_world_completion_light.cpp"
    "src/world/chunk_world_edits.cpp"
    "src/world/chunk_world_generate.cpp"
    "src/world/chunk_world_persistence.cpp"
    "src/world/chunk_world_water_wake.cpp"
    "src/world/install_profile.cpp"
    "src/world/terrain_cache.cpp"
    "src/world/terrain_cache_write.cpp"
    "src/world/world_session.cpp"
    "src/world/world_session_lod.cpp"
    "src/world/world_session_report.cpp"
    "src/world/worldgen_files.cpp"
    "src/world/world_updater.cpp"
    "src/world/world_updater_budgets.cpp"
    "src/world/world_updater_columns.cpp"
    "src/world/world_updater_generation.cpp"
    "src/world/world_updater_prefetch.cpp"
    "src/world/world_updater_streaming.cpp"
    "src/render/render_device_global.cpp"
)
add_library(farlands_core STATIC ${FARLANDS_CORE_SOURCES})
farlands_enable_warnings(farlands_core)
target_include_directories(farlands_core PUBLIC
    "${CMAKE_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)
if(WIN32)
    target_link_libraries(farlands_core PUBLIC dbghelp pdh dxgi psapi advapi32)
else()
    target_link_libraries(farlands_core PUBLIC pthread)
endif()

if(FARLANDS_BUILD_TESTS)
    file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tests/*.cpp")
    add_executable(run_tests ${TEST_SOURCES})
    farlands_enable_warnings(run_tests)
    target_include_directories(run_tests SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/tests")
    target_compile_definitions(run_tests PRIVATE DOCTEST_NO_MULTITHREADED)
    target_link_libraries(run_tests PRIVATE farlands_core)
    enable_testing()
    add_test(NAME run_tests COMMAND run_tests WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

if(FARLANDS_BUILD_TOOLS)
    add_executable(benchmark tools/benchmark.cpp)
    farlands_enable_warnings(benchmark)
    target_link_libraries(benchmark PRIVATE farlands_core)
    add_executable(schematic_report tools/schematic_report.cpp tools/schematic_report_format.cpp tools/schematic_report_palette.cpp)
    farlands_enable_warnings(schematic_report)
    target_link_libraries(schematic_report PRIVATE farlands_core)
    add_executable(path_cost tools/path_cost.cpp)
    farlands_enable_warnings(path_cost)
    target_link_libraries(path_cost PRIVATE farlands_core)
    add_executable(sched_window_check tools/sched_window_check.cpp)
    farlands_enable_warnings(sched_window_check)
    target_link_libraries(sched_window_check PRIVATE farlands_core)
    add_executable(save_dump tools/save_dump.cpp)
    farlands_enable_warnings(save_dump)
    target_include_directories(save_dump PRIVATE "${CMAKE_SOURCE_DIR}")
    add_executable(chunk_heightmap tools/chunk_heightmap.cpp)
    farlands_enable_warnings(chunk_heightmap)
    target_link_libraries(chunk_heightmap PRIVATE farlands_core)
endif()

if(FARLANDS_BUILD_CLIENT)
    set(_vk_sdk "$ENV{VULKAN_SDK}")
    if(WIN32 AND NOT _vk_sdk)
        file(GLOB _vk_roots LIST_DIRECTORIES true "C:/VulkanSDK/*")
        if(_vk_roots)
            list(SORT _vk_roots ORDER DESCENDING)
            list(GET _vk_roots 0 _vk_sdk)
        endif()
    endif()
    if(WIN32)
        set(_vk_inc_hints "${_vk_sdk}/Include" "${_vk_sdk}/Include/vma")
        set(_vk_lib_hints "${_vk_sdk}/Lib")
        set(_vk_bin_hints "${_vk_sdk}/Bin")
    else()
        set(_vk_inc_hints "${_vk_sdk}/include" "${_vk_sdk}/include/vma"
                          /opt/homebrew/include /usr/local/include)
        set(_vk_lib_hints "${_vk_sdk}/lib" "${_vk_sdk}/lib/x86_64-linux-gnu"
                          /opt/homebrew/lib /usr/local/lib)
        set(_vk_bin_hints "${_vk_sdk}/bin" /opt/homebrew/bin /usr/local/bin)
    endif()
    find_path(VULKAN_INCLUDE_DIR vulkan/vulkan.h
              HINTS ${_vk_inc_hints} /usr/include /usr/local/include)
    find_library(VULKAN_LIBRARY NAMES vulkan-1 vulkan
                 HINTS ${_vk_lib_hints} /usr/lib /usr/local/lib)
    find_program(GLSLC_EXECUTABLE NAMES glslc glslc.exe
                 HINTS "$ENV{GLSLC}" ${_vk_bin_hints})
    # VMA is a single header (include/vk_mem_alloc.h): fetching it is the whole
    # dependency, no build and no link. FARLANDS_FETCH_DEPS=OFF -- or a machine
    # without the other SDK pieces -- keeps the old find_path discovery, so an
    # offline or vendored tree still configures.
    set(_vma_fetched FALSE)
    if(FARLANDS_FETCH_DEPS AND VULKAN_INCLUDE_DIR AND VULKAN_LIBRARY AND GLSLC_EXECUTABLE)
        include(FetchContent)
        FetchContent_Declare(farlands_vma
            GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
            GIT_TAG v3.4.0
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(farlands_vma)
        set(VMA_INCLUDE_DIR "${farlands_vma_SOURCE_DIR}/include")
        set(_vma_fetched TRUE)
    endif()
    if(NOT _vma_fetched)
        find_path(VMA_INCLUDE_DIR vk_mem_alloc.h
                  HINTS ${_vk_inc_hints} /usr/include /usr/local/include)
    endif()
    set(_window "$ENV{VK_WINDOW}")
    if(NOT _window)
        set(_window glfw)
    endif()
    string(TOLOWER "${_window}" _window)
    if(_window STREQUAL "sdl")
        set(_sdl_dir "$ENV{SDL3_DIR}")
        if(WIN32 AND NOT _sdl_dir)
            set(_sdl_dir "C:/SDL3-devel-3.4.22-VC/SDL3-3.4.22")
        elseif(NOT WIN32 AND NOT _sdl_dir)
            set(_sdl_dir "/usr/local")
        endif()
        set(_sdl_inc "${_sdl_dir}/include")
        if(WIN32)
            set(_sdl_lib_dir "${_sdl_dir}/lib/x64")
        else()
            set(_sdl_lib_dir "${_sdl_dir}/lib")
        endif()
        find_library(SDL3_LIBRARY NAMES SDL3 HINTS "${_sdl_lib_dir}" "${_sdl_dir}/lib64")
        set(_have_window TRUE)
        if(NOT EXISTS "${_sdl_inc}/SDL3/SDL.h" OR NOT SDL3_LIBRARY)
            set(_have_window FALSE)
        endif()
    else()
        # FetchContent supplies the window library, so no local checkout is needed;
        # GLFW_DIR still wins when it is set, for a vendored or patched tree.
        set(_fetch_glfw FALSE)
        if(FARLANDS_FETCH_DEPS AND "$ENV{GLFW_DIR}" STREQUAL "")
            set(_fetch_glfw TRUE)
        endif()
        set(_have_window TRUE)
        if(NOT _fetch_glfw)
            set(_glfw_dir "$ENV{GLFW_DIR}")
            if(NOT _glfw_dir)
                if(WIN32)
                    set(_glfw_dir "C:/glfw-3.5.1")
                else()
                    set(_glfw_dir "/usr/local/glfw-3.5.1")
                endif()
            endif()
            if(NOT EXISTS "${_glfw_dir}/include/GLFW/glfw3.h" OR
               NOT EXISTS "${_glfw_dir}/src/init.c")
                set(_have_window FALSE)
            endif()
        endif()
    endif()
    set(_have_vk TRUE)
    if(NOT VULKAN_INCLUDE_DIR OR NOT VULKAN_LIBRARY OR NOT GLSLC_EXECUTABLE OR
       NOT VMA_INCLUDE_DIR OR NOT _have_window OR NOT (WIN32 OR UNIX))
        set(_have_vk FALSE)
        message(STATUS "vk: skipping client -- missing Vulkan SDK, glslc, VMA or GLFW/SDL3")
    endif()
    if(_have_vk)
        if(_window STREQUAL "sdl")
            add_library(glfw INTERFACE)
            target_include_directories(glfw INTERFACE "${_sdl_inc}")
            target_link_libraries(glfw INTERFACE "${SDL3_LIBRARY}")
            set(_window_backend "vk_window_sdl.cpp")
            set(_glfw_defs "")
            set(_window_libs "")
        else()
            if(_fetch_glfw)
                # Upstream's own CMake builds the window library for every
                # platform it supports -- including the Objective-C backend the
                # manual file list below never named.
                set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
                set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
                set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
                set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
                include(FetchContent)
                FetchContent_Declare(farlands_glfw
                    GIT_REPOSITORY https://github.com/glfw/glfw.git
                    GIT_TAG 3.4
                    GIT_SHALLOW TRUE)
                FetchContent_MakeAvailable(farlands_glfw)
                # glfw's vulkan.c includes <vulkan/vulkan.h>; the SDK's include
                # dir is a find_path result, not a package target.
                target_include_directories(glfw SYSTEM PUBLIC "${VULKAN_INCLUDE_DIR}")
                # The loader itself: the manual build reached it through
                # _window_libs, and the fetched target does not link it.
                set(_window_libs "${VULKAN_LIBRARY}")
            else()
            set(_glfw_common
                context.c egl_context.c osmesa_context.c init.c input.c monitor.c
                null_init.c null_joystick.c null_monitor.c null_window.c platform.c
                vulkan.c window.c)
            if(WIN32)
                set(_glfw_platform
                    win32_init.c win32_joystick.c win32_module.c win32_monitor.c
                    win32_thread.c win32_time.c win32_window.c wgl_context.c)
                set(_glfw_defs _GLFW_WIN32)
                set(_window_libs "${VULKAN_LIBRARY}" user32 gdi32 shell32)
            elseif(APPLE)
                set(_glfw_platform
                    cocoa_init.m cocoa_joystick.m cocoa_monitor.m cocoa_window.m
                    nsgl_context.m macos_time.c posix_module.c posix_thread.c)
                set(_glfw_defs _GLFW_COCOA)
                set(_window_libs "${VULKAN_LIBRARY}"
                    "-framework Cocoa" "-framework IOKit" "-framework QuartzCore")
            else()
                set(_glfw_platform
                    glx_context.c linux_joystick.c posix_module.c posix_poll.c
                    posix_thread.c posix_time.c x11_init.c x11_monitor.c x11_window.c
                    xkb_unicode.c)
                set(_glfw_defs _GLFW_X11)
                set(_window_libs "${VULKAN_LIBRARY}" dl m
                    X11 Xrandr Xinerama Xcursor Xi Xext)
            endif()
            set(_glfw_sources "")
            foreach(_name ${_glfw_common} ${_glfw_platform})
                list(APPEND _glfw_sources "${_glfw_dir}/src/${_name}")
            endforeach()
            add_library(glfw STATIC ${_glfw_sources})
            target_include_directories(glfw PUBLIC "${_glfw_dir}/include")
            target_compile_definitions(glfw PUBLIC ${_glfw_defs})
            endif()
            set(_window_backend "vk_window_glfw.cpp")
        endif()

        set(_shader_dir "${CMAKE_SOURCE_DIR}/build/vk")
        file(MAKE_DIRECTORY "${_shader_dir}")
        file(GLOB _shader_sources CONFIGURE_DEPENDS
             "${CMAKE_SOURCE_DIR}/src/client/render/shaders/*.vert"
             "${CMAKE_SOURCE_DIR}/src/client/render/shaders/*.frag"
             "${CMAKE_SOURCE_DIR}/src/client/render/shaders/*.comp")
        # Every shader's DEPENDS names the includes too: a .glslinc edit must
        # rebuild the SPIR-V that pulled it in, not leave stale binaries behind.
        file(GLOB _shader_includes CONFIGURE_DEPENDS
             "${CMAKE_SOURCE_DIR}/src/client/render/shaders/*.glslinc")
        set(_shader_outputs "")
        foreach(_shader ${_shader_sources})
            get_filename_component(_sname "${_shader}" NAME)
            set(_spv "${_shader_dir}/${_sname}.spv")
            add_custom_command(
                OUTPUT "${_spv}"
                COMMAND "${GLSLC_EXECUTABLE}" -O --target-env=vulkan1.1
                        -I "${CMAKE_SOURCE_DIR}/src/client/render/shaders"
                        -o "${_spv}" "${_shader}"
                DEPENDS "${_shader}" ${_shader_includes}
                VERBATIM)
            list(APPEND _shader_outputs "${_spv}")
        endforeach()
        if(EXISTS "${CMAKE_SOURCE_DIR}/src/client/render/shaders/hiz_depth.comp")
            set(_msaa_spv "${_shader_dir}/hiz_depth_msaa.spv")
            add_custom_command(
                OUTPUT "${_msaa_spv}"
                COMMAND "${GLSLC_EXECUTABLE}" -O --target-env=vulkan1.1 -DHIZ_MSAA
                        -I "${CMAKE_SOURCE_DIR}/src/client/render/shaders"
                        -o "${_msaa_spv}" "${CMAKE_SOURCE_DIR}/src/client/render/shaders/hiz_depth.comp"
                DEPENDS "${CMAKE_SOURCE_DIR}/src/client/render/shaders/hiz_depth.comp"
                        ${_shader_includes}
                VERBATIM)
            list(APPEND _shader_outputs "${_msaa_spv}")
        endif()
        add_custom_target(vk_shaders ALL DEPENDS ${_shader_outputs})

        # The client is layered: base (shared types and seams) <- ui (widgets and the
        # batch API) <- render (device passes) <- the rest (app orchestration, makers,
        # mobs, player, platform). Each lib links only the one below it, so a symbol can
        # never point up the stack; tools/check_client_layers.py keeps the includes to
        # the same shape. docs/archive/client-layers-plan.md has the reasoning.
        file(GLOB_RECURSE _client_base CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/client/base/*.cpp")
        file(GLOB_RECURSE _client_ui CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/client/ui/*.cpp")
        file(GLOB_RECURSE _client_render CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/client/render/*.cpp")
        file(GLOB_RECURSE _client_all CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/client/*.cpp")
        set(_client_sources "")
        foreach(_src ${_client_all})
            if(_src MATCHES "/src/client/(base|ui|render|probes)/" OR
               _src MATCHES "/src/client/platform/main\\.cpp$")
                continue()
            endif()
            if(_src MATCHES "/src/client/platform/vk_window_(glfw|sdl)\\.cpp$")
                if(NOT _src MATCHES "/${_window_backend}$")
                    continue()
                endif()
            endif()
            list(APPEND _client_sources "${_src}")
        endforeach()
        file(GLOB _world_sources CONFIGURE_DEPENDS
             "${CMAKE_SOURCE_DIR}/src/world/*.cpp"
             "${CMAKE_SOURCE_DIR}/src/mesh/*.cpp"
             "${CMAKE_SOURCE_DIR}/src/fluids/*.cpp")
        list(APPEND _world_sources
             "${CMAKE_SOURCE_DIR}/src/render/cloud_layer_generation.cpp")
        set(_core_abs "")
        foreach(_c ${FARLANDS_CORE_SOURCES})
            get_filename_component(_ca "${_c}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
            list(APPEND _core_abs "${_ca}")
        endforeach()
        set(_world_extra "")
        foreach(_w ${_world_sources})
            if(NOT _w IN_LIST _core_abs)
                list(APPEND _world_extra "${_w}")
            endif()
        endforeach()
        foreach(_layer base ui render)
            if(_layer STREQUAL "base")
                set(_layer_sources ${_client_base})
            elseif(_layer STREQUAL "ui")
                set(_layer_sources ${_client_ui})
            else()
                set(_layer_sources ${_client_render})
            endif()
            add_library(farlands_client_${_layer} STATIC ${_layer_sources})
            farlands_enable_warnings(farlands_client_${_layer})
            target_include_directories(farlands_client_${_layer} PUBLIC
                "${CMAKE_SOURCE_DIR}"
                "${CMAKE_SOURCE_DIR}/src"
            )
            target_include_directories(farlands_client_${_layer} SYSTEM PUBLIC
                "${VULKAN_INCLUDE_DIR}"
                "${VMA_INCLUDE_DIR}"
            )
        endforeach()
        add_library(farlands_client STATIC ${_client_sources} ${_world_extra})
        farlands_enable_warnings(farlands_client)
        target_include_directories(farlands_client PUBLIC
            "${CMAKE_SOURCE_DIR}"
            "${CMAKE_SOURCE_DIR}/src"
        )
        target_include_directories(farlands_client SYSTEM PUBLIC
            "${VULKAN_INCLUDE_DIR}"
            "${VMA_INCLUDE_DIR}"
        )
        target_link_libraries(farlands_client_base PUBLIC farlands_core)
        target_link_libraries(farlands_client_ui PUBLIC farlands_client_base)
        target_link_libraries(farlands_client_render PUBLIC farlands_client_ui)
        target_link_libraries(farlands_client PUBLIC farlands_client_render glfw farlands_core)
        if(_window_libs)
            target_link_libraries(farlands_client PUBLIC ${_window_libs})
        endif()
        add_dependencies(farlands_client_render vk_shaders)

        add_executable(vulkan_v1 src/client/platform/main.cpp)
        farlands_enable_warnings(vulkan_v1)
        target_link_libraries(vulkan_v1 PRIVATE farlands_client)
        add_executable(vulkan_v1_release src/client/platform/main.cpp)
        farlands_enable_warnings(vulkan_v1_release)
        target_link_libraries(vulkan_v1_release PRIVATE farlands_client)
        file(GLOB _probe_sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/client/probes/*.cpp")
        add_executable(v1_probes ${_probe_sources})
        farlands_enable_warnings(v1_probes)
        target_link_libraries(v1_probes PRIVATE farlands_client)
        add_executable(v1_probes_release ${_probe_sources})
        farlands_enable_warnings(v1_probes_release)
        target_link_libraries(v1_probes_release PRIVATE farlands_client)
    endif()
endif()

endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    foreach(_gate sizecheck funcsize portability enginefree rescheck docscheck reflow clientlayers)
        if(_gate STREQUAL "sizecheck")
            set(_script check_file_sizes.py)
        elseif(_gate STREQUAL "funcsize")
            set(_script check_function_lengths.py)
        elseif(_gate STREQUAL "portability")
            set(_script check_portability.py)
        elseif(_gate STREQUAL "enginefree")
            set(_script check_engine_free.py)
        elseif(_gate STREQUAL "rescheck")
            set(_script check_res_paths.py)
        elseif(_gate STREQUAL "docscheck")
            set(_script check_docs.py)
        elseif(_gate STREQUAL "clientlayers")
            set(_script check_client_layers.py)
        else()
            set(_script reflow_docs.py)
        endif()
        add_custom_target(${_gate}
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/${_script}"
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            VERBATIM)
    endforeach()
    add_custom_target(gates)
    add_dependencies(gates sizecheck funcsize portability enginefree rescheck docscheck clientlayers)
endif()

if(FARLANDS_BUILD_FUZZ)
    if(MSVC)
        message(FATAL_ERROR "fuzz targets need clang (Linux or macOS)")
    endif()
    set(_fuzz_common
        src/core/chunk_data.cpp
        src/core/block_types.cpp
        src/core/block_types_shapes.cpp
        src/core/block_types_load.cpp
        src/core/block_types_defaults.cpp
        src/core/edit_map.cpp
        src/core/save_names.cpp
        src/core/item_registry.cpp
        src/schematic/minimal_json.cpp
        src/lighting/block_light_region.cpp)
    function(farlands_fuzz_target name)
        add_executable(${name} ${ARGN})
        farlands_enable_warnings(${name})
        target_include_directories(${name} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    endfunction()
    farlands_fuzz_target(fuzz_palette tools/fuzz_palette.cpp ${_fuzz_common})
    set(_fuzz_edit
        src/core/chunk_data.cpp src/core/edit_map.cpp src/core/block_types.cpp
        src/core/block_types_shapes.cpp src/core/block_types_load.cpp
        src/core/block_types_defaults.cpp src/core/save_names.cpp
        src/core/item_registry.cpp src/schematic/minimal_json.cpp)
    farlands_fuzz_target(fuzz_chunk_load tools/fuzz_chunk_load.cpp ${_fuzz_edit})
    farlands_fuzz_target(fuzz_chunk_recovery tools/fuzz_chunk_recovery.cpp ${_fuzz_edit})
    farlands_fuzz_target(fuzz_light_propagation tools/fuzz_light_propagation.cpp ${_fuzz_common})
    set(_fuzz_mesh ${_fuzz_common}
        src/core/shape_resolver.cpp src/core/shape_resolver_rules.cpp
        src/mesh/mesh_builder.cpp src/mesh/mesh_builder_faces.cpp
        src/mesh/mesh_builder_faces_aabb.cpp src/mesh/mesh_builder_greedy.cpp
        src/mesh/mesh_builder_solid.cpp src/mesh/mesh_builder_solid_faces.cpp
        src/mesh/mesh_builder_solid_emit.cpp src/mesh/mesh_builder_cross.cpp
        src/mesh/mesh_builder_model.cpp
        src/mesh/mesh_builder_fluid.cpp src/mesh/mesh_builder_helpers.cpp
        src/mesh/mesh_builder_greedy_vertical.cpp
        src/mesh/chunk_neighbor_accessor.cpp
        src/mesh/ambient_occlusion.cpp src/mesh/smooth_lighting.cpp)
    farlands_fuzz_target(fuzz_mesh_builder tools/fuzz_mesh_builder.cpp ${_fuzz_mesh})
    farlands_fuzz_target(fuzz_gzip_inflate tools/fuzz_gzip_inflate.cpp src/schematic/gzip_inflate.cpp)
    farlands_fuzz_target(fuzz_nbt_reader tools/fuzz_nbt_reader.cpp src/schematic/nbt_reader.cpp)
endif()
