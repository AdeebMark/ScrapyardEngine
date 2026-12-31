# Twisted Metal (BCUS98106) — PPU boot harness.
#
# Wires the lifter output to ps3recomp's generic first-boot harness: load the
# EBOOT image -> register the lifted functions + HLE NID handlers -> dispatch
# the entry OPD -> run real game code until it hits an unlifted function, an
# unimplemented import or an lv2 syscall, each logged so the next thing to
# implement is obvious.
#
# Toolchain: clang-cl (the loader uses __builtin_bswap and weak symbols MSVC
# lacks; clang-cl keeps the MSVC ABI so it links the prebuilt runtime .lib).
#   cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
#   cmake --build build
#   ./build/twistedmetal input/EBOOT.ELF
#
# Linux (GCC or Clang): the runtime is built here from PS3RECOMP_DIR, together
# with its dependencies (SDL2, Threads, glslang when Vulkan is on).
#   cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-linux
#
# Without any game data: -DTM_BUILD_GAME=OFF -DTM_BUILD_SMOKE=ON builds
# twistedmetal_smoke, this repo's harness booting ps3recomp's smoke title.
#   ./build-linux/twistedmetal_smoke build-linux/smoke/smoke.elf   -> [smoke] PASS
cmake_minimum_required(VERSION 3.20)
project(twistedmetal CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_C_STANDARD 17)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp/tools")      # a download and the public repository have it inside
    set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ps3recomp" CACHE PATH "ps3recomp repo root")
else()
    set(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ps3recomp" CACHE PATH "ps3recomp repo root")
endif()
if(WIN32)
    set(PS3RECOMP_RUNTIME_LIB "${PS3RECOMP_DIR}/build/ps3recomp_runtime.lib"
        CACHE FILEPATH "prebuilt runtime library")
else()
    add_subdirectory("${PS3RECOMP_DIR}" ps3recomp EXCLUDE_FROM_ALL)
endif()

# Scrapyard Engine: which release the lift came from. US (BCUS98106, upstream's)
# or UK (BCES01400). Must match the --region given to tools/post_lift.py.
# UK sets TM_TITLE to BCES01400 below; the UK lift is renamed to the US
# function names, so it keeps the US by-address hooks, with the literals
# remapped through src/region.h.
set(TM_REGION "US" CACHE STRING "Game release: US or UK")
set_property(CACHE TM_REGION PROPERTY STRINGS US UK)

option(TM_BUILD_GAME  "Build the game executable (needs the lift in TM_RECOMP_DIR)" ON)
option(TM_BUILD_SMOKE "Build twistedmetal_smoke: this harness on ps3recomp's smoke title" OFF)
# src/gen/spu_jobs.c registers the 15 JobQueue job binaries, which are dumped
# at run time and lifted separately from the 11 SPU images in the ELF. OFF
# links the images without them.
option(TM_LINK_SPU_JOBS "Link src/gen/spu_jobs.c (needs the lifted JobQueue jobs)" ON)
option(TM_RATE_PROBE "Measuring build: counts the places of tools/dev/rate_probe.py" OFF)
set(TM_RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp" CACHE PATH
    "lifted ppu_recomp.h and its chunks")
# Extra compile options for the lifted chunks only (e.g. -O1 to keep GCC's
# memory down on 40 MB translation units). Empty: the build type's own.
set(TM_RECOMP_COMPILE_OPTIONS "" CACHE STRING "extra options for the lifted chunks")
# AVX2-class CPUs (2013+): movbe for the big-endian loads and stores, FMA and
# the vector forms in ppu_vmx.h. "" for a plain x86-64 build.
if(WIN32)
    set(TM_PPU_ISA "/arch:AVX2" CACHE STRING "ISA for the lifted PPU chunks")
endif()
# Title the lift comes from. The by-address hooks in src/hle_extra.cpp and
# tools/post_lift.py are only valid for BCUS98106, and for BCES01400 once
# post_lift.py --region uk has renamed its lift to the BCUS98106 names.
set(TM_TITLE "BCUS98106" CACHE STRING "title id of the lifted EBOOT")
if(TM_REGION STREQUAL "UK")
    set(TM_TITLE "BCES01400" CACHE STRING "title id of the lifted EBOOT" FORCE)
elseif(NOT TM_REGION STREQUAL "US")
    message(FATAL_ERROR "TM_REGION must be US or UK, not '${TM_REGION}'")
endif()

# PPU boot scaffold, compiled per game against the lifter's ppu_recomp.h.
set(TM_SCAFFOLD_SOURCES
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"        # vm + ELF loader + run
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"           # NID -> handler dispatch
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"        # boot-critical CRT
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"            # cellFs VFS
)

file(GLOB LIB_INC_DIRS LIST_DIRECTORIES true "${PS3RECOMP_DIR}/libs/*")

# Include paths, runtime and platform libraries shared by the game and the smoke
# target. recomp_dir is where that target's ppu_recomp.h lives.
function(tm_configure_target tgt recomp_dir)
    if(WIN32)
        target_include_directories(${tgt} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src/compat"    # <dirent.h>/<unistd.h> Win shims
            "${recomp_dir}"                             # ppu_recomp.h
            "${PS3RECOMP_DIR}/runtime/ppu"
            "${PS3RECOMP_DIR}/runtime/spu"
            "${PS3RECOMP_DIR}/include"
            ${LIB_INC_DIRS}
        )
        target_link_libraries(${tgt} PRIVATE "${PS3RECOMP_RUNTIME_LIB}")
        target_link_libraries(${tgt} PRIVATE
            ws2_32 bcrypt powrprof xinput ole32 d3d12 dxgi dxguid d3dcompiler
            windowscodecs   # PNG decoder for the window icon
            mfplat mfuuid)   # Media Foundation H.264 decoder (system component)
        # Every guest call is a host call, so recompiled call chains nest deeply.
        # Reserve 256 MB for the main thread; spawned threads get theirs in
        # sys_ppu_thread_create.
        target_link_options(${tgt} PRIVATE /STACK:268435456 /MAP:${tgt}.map)
        # NVIDIA DLSS, when tools/get_dlss.py has fetched its SDK (the runtime names nvsdk_ngx_d.lib itself).
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/dlss/lib/nvsdk_ngx_d.lib")
            target_link_directories(${tgt} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk/dlss/lib")
            target_link_libraries(${tgt} PRIVATE advapi32 user32 shell32)
        endif()
    else()
        # No Win32 shims here: they would shadow <dirent.h>/<unistd.h>. The main
        # guest thread's 256 MB stack is set up in boot_main.cpp instead.
        target_include_directories(${tgt} PRIVATE
            "${recomp_dir}"
            "${PS3RECOMP_DIR}/runtime/ppu"
            "${PS3RECOMP_DIR}/runtime/spu"
            "${PS3RECOMP_DIR}/runtime/memory"
            "${PS3RECOMP_DIR}/runtime/syscalls"
            "${PS3RECOMP_DIR}/runtime/platform"
            "${PS3RECOMP_DIR}/include"
            ${LIB_INC_DIRS}
        )
        target_sources(${tgt} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src/tm_gstacks.cpp")  # TM_GSTACKS guest stack sampler
        find_package(Threads REQUIRED)
        target_link_libraries(${tgt} PRIVATE ps3recomp_runtime Threads::Threads ${CMAKE_DL_LIBS})
        target_compile_options(${tgt} PRIVATE -fno-strict-aliasing)
        set_target_properties(${tgt} PROPERTIES LINKER_LANGUAGE CXX)
    endif()
endfunction()

if(TM_BUILD_GAME)
    # Lifted game code (12 chunks, ~460 MB) + the generated HLE NID table.
    file(GLOB RECOMP_SOURCES "${TM_RECOMP_DIR}/*.cpp")
    file(GLOB GEN_SOURCES    "src/gen/*.cpp" "src/gen/*.c")
    # Lifted SPU images, one directory per image, plus the workload registry that
    # maps each guest image's fingerprint to its lifted entry point.
    file(GLOB_RECURSE SPU_SOURCES "src/spu_gen/*.c")
    # spu_jobs.c registers the SPU jobs lifted under src/spu_gen and cannot link
    # without them. A first boot does not need them.
    if(NOT SPU_SOURCES OR NOT TM_LINK_SPU_JOBS)
        list(FILTER GEN_SOURCES EXCLUDE REGEX "/spu_jobs\\.c$")
        message(STATUS "twistedmetal: spu_jobs.c left out (no lifted SPU code, or TM_LINK_SPU_JOBS=OFF)")
    else()
        # spu_jobs.c names only fifteen of the jobs BCUS98106 runs (it runs at
        # least 29 plus the audio mixer's policy module), so every title,
        # BCUS98106 included, registers the
        # jobs it has lifted, one src/spu_gen/job_<fingerprint> directory each,
        # the way spu_jobs.c does: by fingerprint, image ids from 13. A SPURS
        # policy module (pm_<fingerprint>) runs at LS 0xA00, so it is lifted
        # there and registered by its 0xA00 entry, after the jobs.
        list(FILTER GEN_SOURCES EXCLUDE REGEX "/spu_jobs\\.c$")
        file(GLOB TM_JOB_DIRS LIST_DIRECTORIES true "src/spu_gen/job_*")
        file(GLOB TM_PM_DIRS  LIST_DIRECTORIES true "src/spu_gen/pm_*")
        list(SORT TM_JOB_DIRS)
        list(SORT TM_PM_DIRS)
        set(TM_JOB_DECLS "")
        set(TM_JOB_REGS "")
        set(TM_JOB_ID 13)
        foreach(dir IN LISTS TM_JOB_DIRS TM_PM_DIRS)
            get_filename_component(job "${dir}" NAME)      # job_<fp> or pm_<fp>
            string(REGEX REPLACE "^[a-z]+_" "" fp "${job}")
            set(entry 00000000)
            if(job MATCHES "^pm_")
                set(entry 00000A00)
            endif()
            string(APPEND TM_JOB_DECLS
                "extern void ${job}_spu_func_${entry}(spu_context*); "
                "extern void ${job}_spu_recomp_register(void);\n")
            string(APPEND TM_JOB_REGS
                "    spu_begin_image(${TM_JOB_ID}); ${job}_spu_recomp_register();\n"
                "    spu_workload_register_img(0x${fp}ULL, ${job}_spu_func_${entry}, ${TM_JOB_ID}, \"${job}\");\n")
            math(EXPR TM_JOB_ID "${TM_JOB_ID} + 1")
        endforeach()
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/tm_spu_jobs.c" CONTENT
"/* Generated by CMakeLists.txt from src/spu_gen/job_* -- see src/gen/spu_jobs.c. */
#include \"spu_workload.h\"
extern void spu_begin_image(int image_id);
@TM_JOB_DECLS@__attribute__((constructor(200))) static void tm_spu_jobs_register(void)
{
@TM_JOB_REGS@    spu_begin_image(0);
}
")
        list(APPEND GEN_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/tm_spu_jobs.c")
        list(LENGTH TM_JOB_DIRS TM_JOB_COUNT)
        list(LENGTH TM_PM_DIRS TM_PM_COUNT)
        message(STATUS "twistedmetal: ${TM_JOB_COUNT} lifted SPU job(s) and ${TM_PM_COUNT} policy module(s) registered for ${TM_TITLE}")
    endif()

    # libplum asks the player's router for an open port (PCP, NAT-PMP, UPnP; MPL-2.0, docs/licenses/libplum.txt); fetched once, unchanged. Without it: the other ways only.
    option(TM_PLUM "Ask the router for a port" ON)
    if(TM_PLUM AND WIN32)
        set(TM_PLUM_DIR "${CMAKE_CURRENT_BINARY_DIR}/plum-src")
        if(NOT EXISTS "${TM_PLUM_DIR}/libplum-0.6.0/CMakeLists.txt")
            file(DOWNLOAD "https://github.com/paullouisageneau/libplum/archive/refs/tags/v0.6.0.tar.gz" "${TM_PLUM_DIR}/plum.tar.gz" STATUS TM_PLUM_GOT TLS_VERIFY ON INACTIVITY_TIMEOUT 30)
            file(SHA256 "${TM_PLUM_DIR}/plum.tar.gz" TM_PLUM_SUM)
            if(TM_PLUM_SUM STREQUAL "f8b2290f94b5b38ab26f5b07cb8204eb3af218adbf434a9f0a227e90d80a320c")
                file(ARCHIVE_EXTRACT INPUT "${TM_PLUM_DIR}/plum.tar.gz" DESTINATION "${TM_PLUM_DIR}")
            else()
                message(WARNING "twistedmetal: libplum could not be fetched (${TM_PLUM_GOT}): routers are not asked for a port")
            endif()
        endif()
        file(GLOB TM_PLUM_SOURCES "${TM_PLUM_DIR}/libplum-0.6.0/src/*.c")
        if(TM_PLUM_SOURCES)
            add_library(tm_plum STATIC EXCLUDE_FROM_ALL ${TM_PLUM_SOURCES})
            target_include_directories(tm_plum PUBLIC "${TM_PLUM_DIR}/libplum-0.6.0/include" PRIVATE "${TM_PLUM_DIR}/libplum-0.6.0/include/plum" "${TM_PLUM_DIR}/libplum-0.6.0/src")
            target_compile_definitions(tm_plum PRIVATE PLUM_STATIC WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS RELEASE=1)
            target_link_libraries(tm_plum PUBLIC ws2_32 iphlpapi bcrypt)
        endif()
    endif()

    # Opus packs the voices (BSD licence, docs/licenses/Opus.txt); fetched once from its own page. Without it: no voice chat.
    option(TM_OPUS "Voice chat" ON)
    if(TM_OPUS AND WIN32)
        set(TM_OPUS_DIR "${CMAKE_CURRENT_BINARY_DIR}/opus-src")
        if(NOT EXISTS "${TM_OPUS_DIR}/opus-1.5.2/CMakeLists.txt")
            file(DOWNLOAD "https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz" "${TM_OPUS_DIR}/opus.tar.gz" STATUS TM_OPUS_GOT TLS_VERIFY ON INACTIVITY_TIMEOUT 30)
            file(SHA256 "${TM_OPUS_DIR}/opus.tar.gz" TM_OPUS_SUM)
            if(TM_OPUS_SUM STREQUAL "65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1")
                file(ARCHIVE_EXTRACT INPUT "${TM_OPUS_DIR}/opus.tar.gz" DESTINATION "${TM_OPUS_DIR}")
            else()
                message(WARNING "twistedmetal: Opus could not be fetched (${TM_OPUS_GOT}): built without voice chat")
            endif()
        endif()
        if(EXISTS "${TM_OPUS_DIR}/opus-1.5.2/CMakeLists.txt")
            set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
            set(OPUS_DISABLE_INTRINSICS ON CACHE BOOL "" FORCE)      # its SSE4 files need switches clang-cl is not given; voices need little
            set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
            set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
            add_subdirectory("${TM_OPUS_DIR}/opus-1.5.2" "${CMAKE_CURRENT_BINARY_DIR}/opus" EXCLUDE_FROM_ALL)
        endif()
    endif()

    # Direct3D 12 on Vulkan for the renderer (src/vk12, docs/vulkan.md), when tools/get_vulkan.py has fetched the headers and glslang. A library of its
    # own: its headers must not meet ps3recomp's. Without it: DirectX only.
    set(TM_VK "${CMAKE_CURRENT_SOURCE_DIR}/sdk/vulkan")
    if(WIN32 AND EXISTS "${TM_VK}/Lib/glslang.lib")
        add_library(vk12 STATIC src/vk12/vk12_shader.cpp src/vk12/vk12_device.cpp src/vk12/vk12_list.cpp src/vk12/vk12_swap.cpp src/vk12/vk12_upscale.cpp)
        target_include_directories(vk12 PRIVATE "${TM_VK}/Include")
        # The Vulkan side of DLSS, FSR and XeSS, each when tools/get_dlss.py has fetched it; rsx_upscale_engine.h is the runtime's.
        target_include_directories(vk12 PRIVATE "${PS3RECOMP_DIR}/libs/video")
        target_include_directories(vk12 SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk/dlss/include" "${CMAKE_CURRENT_SOURCE_DIR}/sdk/fsr/upscalers/include" "${CMAKE_CURRENT_SOURCE_DIR}/sdk/fsr/api/include" "${CMAKE_CURRENT_SOURCE_DIR}/sdk/xess/include")
        target_compile_definitions(vk12 PRIVATE _CRT_SECURE_NO_WARNINGS)
        # A header that comes later is no reason to compile again for ninja (__has_include); a changed switch is.
        foreach(f dlss/include/nvsdk_ngx_vk.h fsr/api/include/vk/ffx_api_vk.h xess/include/xess/xess_vk.h)
            if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/${f}")
                get_filename_component(n "${f}" NAME_WE)
                target_compile_definitions(vk12 PRIVATE HAVE_${n})
            endif()
        endforeach()
        target_compile_options(vk12 PRIVATE /EHsc -Wno-dangling-else -Wno-misleading-indentation -Wno-logical-op-parentheses)
        target_link_libraries(vk12 INTERFACE "${TM_VK}/Lib/glslang.lib" "${TM_VK}/Lib/glslang-default-resource-limits.lib" "${TM_VK}/Lib/SPIRV-Tools-opt.lib" "${TM_VK}/Lib/SPIRV-Tools.lib")
    endif()

    # The engine without the game code, which is a DLL made on the player's PC (src/code_link.h, tools/make_kit.py).
    option(TM_ENGINE_ONLY "The engine alone, for the download" OFF)
    set(TM_ENGINE_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/boot_main.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/hle_extra.cpp"     # imports the runtime lacks
        "${CMAKE_CURRENT_SOURCE_DIR}/src/tm_inflate.cpp"    # host DEFLATE for the SPU decompressor
        "${CMAKE_CURRENT_SOURCE_DIR}/src/key_prompts.cpp"   # key names instead of PS3 buttons on the keyboard
        "${CMAKE_CURRENT_SOURCE_DIR}/src/menu_mouse.cpp"    # the mouse in the menus
        "${CMAKE_CURRENT_SOURCE_DIR}/src/game_options.cpp"  # volumes, subtitles, radar
        "${CMAKE_CURRENT_SOURCE_DIR}/src/free_roam.cpp"     # SINGLE PLAYER > FREE ROAM
        "${CMAKE_CURRENT_SOURCE_DIR}/src/match_cars.cpp"    # which vehicles a match may have, what opponents drive
        "${CMAKE_CURRENT_SOURCE_DIR}/src/main_menu.cpp"     # EXIT, quick online play, the server's state
        "${CMAKE_CURRENT_SOURCE_DIR}/src/online_go.cpp"     # into a room by itself, results of online matches
        "${CMAKE_CURRENT_SOURCE_DIR}/src/online_people.cpp" # places and pings of the others, TM_PING
        "${CMAKE_CURRENT_SOURCE_DIR}/src/net/players_net.cpp"   # the players' network: the server, UDP, rooms
        "${CMAKE_CURRENT_SOURCE_DIR}/src/net/ways.cpp"          # the ways from player to player
        "${CMAKE_CURRENT_SOURCE_DIR}/src/net/crypt.cpp"         # their keys
        "${CMAKE_CURRENT_SOURCE_DIR}/src/net/title_sockets.cpp" # the title's sockets on it
        "${CMAKE_CURRENT_SOURCE_DIR}/src/online.cpp"        # other players' vehicles at any frame rate
        "${CMAKE_CURRENT_SOURCE_DIR}/src/arena.cpp"         # designs of the Arena Designer
        "${CMAKE_CURRENT_SOURCE_DIR}/src/arena_map.cpp"     # objects, pick-ups and start places of a map
        "${CMAKE_CURRENT_SOURCE_DIR}/src/cheats.cpp"         # cheats for the players of this PC
        "${CMAKE_CURRENT_SOURCE_DIR}/src/records.cpp"         # results on this PC instead of the online ranking
        "${CMAKE_CURRENT_SOURCE_DIR}/src/hud.cpp"            # the parts of the HUD, src/hud_parts.h
        "${CMAKE_CURRENT_SOURCE_DIR}/src/crosshair.cpp"      # a crosshair of the player's own
        "${CMAKE_CURRENT_SOURCE_DIR}/src/editor.cpp"         # My Arena: the map editor in the game (F12)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/camera.cpp"         # photo mode, a replay's camera
        "${CMAKE_CURRENT_SOURCE_DIR}/src/wide_view.cpp"      # wide windows, field of view
        "${CMAKE_CURRENT_SOURCE_DIR}/src/replay.cpp"         # the last match as a film, shown after it
        "${CMAKE_CURRENT_SOURCE_DIR}/src/replay_film.cpp"    # its file
        "${CMAKE_CURRENT_SOURCE_DIR}/src/replay_world.cpp"   # the last match played again in the title itself
        "${CMAKE_CURRENT_SOURCE_DIR}/src/replay_file.cpp"    # and the file it is kept in
        "${CMAKE_CURRENT_SOURCE_DIR}/src/read_ahead.cpp"     # sound streams read ahead
        "${CMAKE_CURRENT_SOURCE_DIR}/src/sound_mix.c"        # the sound mix on several threads
        "${CMAKE_CURRENT_SOURCE_DIR}/src/lzms.cpp"           # reads its packing without Windows
        "${CMAKE_CURRENT_SOURCE_DIR}/src/tex_pages.cpp"     # the pager of detailed textures
        "${CMAKE_CURRENT_SOURCE_DIR}/src/mods.cpp"          # mods: other files and numbers
        "${CMAKE_CURRENT_SOURCE_DIR}/src/dlc.cpp"           # the extra content on the disc
        "${CMAKE_CURRENT_SOURCE_DIR}/src/our_cars.cpp"      # vehicles of our own
        "${CMAKE_CURRENT_SOURCE_DIR}/src/our_weapons.cpp"   # and their weapons
        "${CMAKE_CURRENT_SOURCE_DIR}/src/our_sounds.cpp"    # and what these say
        "${CMAKE_CURRENT_SOURCE_DIR}/src/sweep.cpp"         # many things come into the physics at once
        "${CMAKE_CURRENT_SOURCE_DIR}/src/bench.cpp"         # the benchmark: three recorded matches, measured
        "${CMAKE_CURRENT_SOURCE_DIR}/src/trophies.cpp"      # the title's trophies: message, who gets none
        "${CMAKE_CURRENT_SOURCE_DIR}/src/perf_panel.cpp"    # the performance display (F10)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/game_menu.cpp"     # the settings menu in the game (F1)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/text_entry.cpp"    # the console's keyboard: names, chat
        "${CMAKE_CURRENT_SOURCE_DIR}/src/chat.cpp"          # text chat with a key, in a match too
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ranked.cpp"        # online matches count for the trophies of ranked ones
        "${CMAKE_CURRENT_SOURCE_DIR}/src/voice.cpp"         # voice chat, with Opus
        "${CMAKE_CURRENT_SOURCE_DIR}/src/settings_file.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer.cpp"      # TM_RENDERER: DirectX or Vulkan
        "${CMAKE_CURRENT_SOURCE_DIR}/src/rate_fix.cpp"      # the 60 mode with the pace of 30
        "${CMAKE_CURRENT_SOURCE_DIR}/src/rate_calypso.cpp"  # more places of the same kind (see there)
        "${CMAKE_CURRENT_SOURCE_DIR}/src/draw_distance.cpp" # objects stay visible further away
        "${CMAKE_CURRENT_SOURCE_DIR}/src/high_perf.cpp"     # high performance mode
        "${CMAKE_CURRENT_SOURCE_DIR}/src/game_shaders.cpp"  # TM_PREPARE: every shader made before play
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window_icon.cpp"   # window icon from the player's own game files
        "${CMAKE_CURRENT_SOURCE_DIR}/src/vdec_mf.cpp"       # H.264 for cellVdec, on the Media Foundation MFT
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ac3_dec.cpp"       # AC-3 decoder: the sound of the story videos
        "${CMAKE_CURRENT_SOURCE_DIR}/src/vdec_hle.cpp"      # the cellVdec*Ex entry points the title actually calls
        $<$<BOOL:${TM_RATE_PROBE}>:${CMAKE_CURRENT_SOURCE_DIR}/src/rate_probe.cpp>   # measuring only, tools/dev/rate_probe.py
        ${TM_SCAFFOLD_SOURCES}
    )
    if(TM_ENGINE_ONLY)
        list(FILTER GEN_SOURCES EXCLUDE REGEX "/tm_spu_jobs\\.c$")
        set(RECOMP_SOURCES "")
        set(SPU_SOURCES "")
        add_library(engine_objects OBJECT ${TM_ENGINE_SOURCES} ${GEN_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/src/code_link.cpp")
        tm_configure_target(engine_objects "${TM_RECOMP_DIR}")
        target_compile_definitions(engine_objects PRIVATE TM_ENGINE_ONLY=1 TM_TITLE_${TM_TITLE}=1 TM_US_ADDRESS_HOOKS=1)
        if(TARGET opus)
            target_link_libraries(engine_objects PRIVATE opus)
            target_compile_definitions(engine_objects PRIVATE TM_HAVE_OPUS=1)
        endif()
        if(TARGET tm_plum)
            target_link_libraries(engine_objects PRIVATE tm_plum)
            target_compile_definitions(engine_objects PRIVATE TM_HAVE_PLUM=1)
        endif()
        target_compile_options(engine_objects PRIVATE "-Dfunction_table=(*tm_code_functions)" "-Dfunction_table_count=(*tm_code_function_count)")
        find_program(TM_NM llvm-nm REQUIRED)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/engine_objects.txt" CONTENT "$<JOIN:$<TARGET_OBJECTS:engine_objects>,\n>\n${PS3RECOMP_RUNTIME_LIB}\n")
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/engine_link.c"
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/kit_link.py" engine "${CMAKE_CURRENT_BINARY_DIR}/engine_link.c" "${CMAKE_CURRENT_BINARY_DIR}/engine_objects.txt" "${TM_NM}"
            DEPENDS engine_objects $<TARGET_OBJECTS:engine_objects> "${PS3RECOMP_RUNTIME_LIB}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/kit_link.py" VERBATIM)
        set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/engine_link.c" PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src")
        add_executable(twistedmetal $<TARGET_OBJECTS:engine_objects> "${CMAKE_CURRENT_BINARY_DIR}/engine_link.c")
        set_target_properties(twistedmetal PROPERTIES LINKER_LANGUAGE CXX)
    else()
        add_executable(twistedmetal ${TM_ENGINE_SOURCES} ${GEN_SOURCES} ${SPU_SOURCES} ${RECOMP_SOURCES})
    endif()
    tm_configure_target(twistedmetal "${TM_RECOMP_DIR}")
    if(TARGET opus)
        target_link_libraries(twistedmetal PRIVATE opus)
        target_compile_definitions(twistedmetal PRIVATE TM_HAVE_OPUS=1)
    endif()
    if(TARGET tm_plum)
        target_link_libraries(twistedmetal PRIVATE tm_plum)
        target_compile_definitions(twistedmetal PRIVATE TM_HAVE_PLUM=1)
    endif()
    if(TARGET vk12)
        target_link_libraries(twistedmetal PRIVATE vk12)
        set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/renderer.cpp" PROPERTIES COMPILE_DEFINITIONS TM_HAVE_VULKAN=1)
    endif()
    # The list of pipelines the game asks for (hashes and render states, nothing of the game: tools/shader_list.py).
    set(TM_SHADER_LIST "${CMAKE_CURRENT_SOURCE_DIR}/data/shaders.spl")
    if(WIN32 AND EXISTS "${TM_SHADER_LIST}")
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shader_list.rc" CONTENT "SHADER_LIST RCDATA \"@TM_SHADER_LIST@\"\n" @ONLY)
        target_sources(twistedmetal PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/shader_list.rc")
        set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/shader_list.rc" PROPERTIES OBJECT_DEPENDS "${TM_SHADER_LIST}")
    endif()
    # The benchmark's recordings (movements and shots of matches of ours, nothing of the game: src/bench.cpp).
    set(TM_BENCH_RC "")
    foreach(n 1 2 3)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/data/bench/${n}.syreplay")
            string(APPEND TM_BENCH_RC "BENCH_${n} RCDATA \"${CMAKE_CURRENT_SOURCE_DIR}/data/bench/${n}.syreplay\"\n")
            list(APPEND TM_BENCH_FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/bench/${n}.syreplay")
        endif()
    endforeach()
    if(WIN32 AND TM_BENCH_RC)
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bench.rc" CONTENT "${TM_BENCH_RC}" @ONLY)
        target_sources(twistedmetal PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/bench.rc")
        set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/bench.rc" PROPERTIES OBJECT_DEPENDS "${TM_BENCH_FILES}")
    endif()
    # The exe's icon, made here from the player's own files (game art: it stays in
    # the build directory). No files or no Python: no icon.
    option(TM_EXE_ICON "Give the exe an icon from the game files in input/" ON)
    if(WIN32 AND TM_EXE_ICON AND NOT TM_ENGINE_ONLY)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        set(TM_ICON_DIR "${CMAKE_CURRENT_BINARY_DIR}/exe_icon")
        set(TM_ICON_RESULT "Python not found")
        if(Python3_Interpreter_FOUND)
            execute_process(
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_exe_icon.py"
                        "${CMAKE_CURRENT_SOURCE_DIR}/input" "${TM_ICON_DIR}"
                RESULT_VARIABLE TM_ICON_RESULT ERROR_VARIABLE TM_ICON_ERROR)
        endif()
        if(TM_ICON_RESULT EQUAL 0)
            target_sources(twistedmetal PRIVATE "${TM_ICON_DIR}/game.rc")
            set_source_files_properties("${TM_ICON_DIR}/game.rc" PROPERTIES
                OBJECT_DEPENDS "${TM_ICON_DIR}/game.ico")
        else()
            message(STATUS "twistedmetal: no exe icon (${TM_ICON_RESULT} ${TM_ICON_ERROR})")
        endif()
    endif()
    target_compile_definitions(twistedmetal PRIVATE TM_TITLE_${TM_TITLE}=1)
    if(TM_TITLE STREQUAL "BCUS98106" OR TM_TITLE STREQUAL "BCES01400")
        target_compile_definitions(twistedmetal PRIVATE TM_US_ADDRESS_HOOKS=1)
    else()
        target_compile_definitions(twistedmetal PRIVATE TM_US_ADDRESS_HOOKS=0)
    endif()
    # Generated code: warnings bury what matters, and a PPC fmadd must not be
    # fused or split differently from what the lifter wrote. Also for clang-cl
    # (MSVC is true there): this used to be NOT MSVC only, so the Windows build
    # never got TM_PPU_ISA and ran the scalar VMX forms and fma() as a call.
    # Profile-guided build of the lifted chunks. GEN = an exe that records which code runs
    # (slow); AUTO = use build/pgo/ppu.profdata when it is there. The profile describes the
    # game's code: it stays on this PC. Steps: tools/dev/README.md.
    set(TM_PGO "AUTO" CACHE STRING "AUTO, GEN or OFF")
    set(TM_PGO_DATA "${CMAKE_CURRENT_BINARY_DIR}/pgo/ppu.profdata")
    set(TM_PGO_FLAGS "")
    if(TM_PGO STREQUAL "GEN")
        set(TM_PGO_FLAGS "-fprofile-generate")
        execute_process(COMMAND "${CMAKE_CXX_COMPILER}" --print-resource-dir
                        OUTPUT_VARIABLE TM_CLANG_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
        target_sources(twistedmetal PRIVATE src/pgo_dump.cpp)
        if(EXISTS "${TM_CLANG_DIR}/lib/windows/clang_rt.profile-x86_64.lib")
            target_link_libraries(twistedmetal PRIVATE "${TM_CLANG_DIR}/lib/windows/clang_rt.profile-x86_64.lib")
        else()      # made on Linux: tools/dev/linux/libs.sh has put it on the linker's path
            target_link_libraries(twistedmetal PRIVATE clang_rt.profile-x86_64.lib)
        endif()
    elseif(TM_PGO STREQUAL "AUTO" AND EXISTS "${TM_PGO_DATA}")
        set(TM_PGO_FLAGS "-fprofile-use=${TM_PGO_DATA}")
        set(TM_PGO_QUIET "-Wno-profile-instr-out-of-date;-Wno-profile-instr-unprofiled")
        set_source_files_properties(${RECOMP_SOURCES} ${SPU_SOURCES} PROPERTIES OBJECT_DEPENDS "${TM_PGO_DATA}")
    endif()
    message(STATUS "twistedmetal: profile-guided build: ${TM_PGO} ${TM_PGO_FLAGS}")
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w;${TM_PGO_FLAGS};-DPPU_NO_STORE_WATCH=1;-ffp-contract=off;${TM_PPU_ISA};${TM_RECOMP_COMPILE_OPTIONS}")
    if(MSVC)
        # clang-cl links the prebuilt runtime .lib, which drops the runtime's
        # PUBLIC -msse4.1: the lifted SPU sources, which compile spu_helpers.h's
        # static inlines themselves, took the scalar shufb, local-store and float
        # helpers. No contraction: with FMA in the ISA, clang would fuse an SPU
        # fm + fa the lifter kept apart.
        set(TM_SPU_ISA "/arch:AVX2" CACHE STRING
            "ISA for the lifted SPU sources (-msse4.1 = the runtime's own minimum)")
        # TM_SPU_AVX512: 32 vector registers and the AVX-512 forms of the SPU
        # helpers (Zen 4/5, recent Intel server parts). The exe then only runs
        # on such a CPU, so tools/dev/build_game.bat turns it on per PC.
        option(TM_SPU_AVX512 "Lifted SPU code for AVX-512 VL+VBMI CPUs" OFF)
        if(TM_SPU_AVX512)
            set(TM_SPU_FLAGS "/arch:AVX512;-mavx512vbmi;-mprefer-vector-width=256")
        else()
            set(TM_SPU_FLAGS "${TM_SPU_ISA}")
        endif()
        # -frounding-math: SPU floats run with the host rounding toward zero; without it
        # clang works out float operations on constants at build time, rounding to nearest.
        # TM_SPU_FAST: the lifted SPU code assumes SPU_FLOAT_RZ=1 (always set by
        # the runtime unless =0) and has no local-store diagnostics gate. OFF for
        # SPU_FLOAT_RZ=0, SPU_LS_WATCH, SPU_SMC_WATCH, SPU_LS_LOWREAD.
        option(TM_SPU_FAST "Lifted SPU code without the float-mode test and LS diagnostics" ON)
        if(TM_SPU_FAST)
            list(APPEND TM_SPU_FLAGS "-DSPU_RZ_ALWAYS=1" "-DSPU_LS_NODIAG=1")
        endif()
        option(TM_SPF_RECORD "Record block inputs for tools/dev/spu_fastloop_test.py --replay" OFF)
        if(TM_SPF_RECORD)
            list(APPEND TM_SPU_FLAGS "-DSPF_RECORD=1")
        endif()
        set_source_files_properties(${SPU_SOURCES} PROPERTIES
            COMPILE_OPTIONS "${TM_SPU_FLAGS};${TM_PGO_FLAGS};${TM_PGO_QUIET};-ffp-contract=off;-frounding-math")
    endif()
endif()

if(TM_BUILD_SMOKE)
    # ps3recomp's smoke title: a hand-written program in the lifter's ABI that
    # checks the loader, the NID bridge, lv2, a guest thread, the frame clock,
    # the RSX backend and sys_process_exit. Generated here rather than taken
    # from ps3recomp's own build, which only makes it on UNIX.
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(TM_SMOKE_GEN "${CMAKE_CURRENT_BINARY_DIR}/smoke")
    add_custom_command(
        OUTPUT "${TM_SMOKE_GEN}/smoke.elf" "${TM_SMOKE_GEN}/ppu_recomp.h"
        COMMAND "${Python3_EXECUTABLE}" "${PS3RECOMP_DIR}/tools/make_smoke_elf.py"
                --out "${TM_SMOKE_GEN}/smoke.elf" --header "${TM_SMOKE_GEN}/ppu_recomp.h"
        DEPENDS "${PS3RECOMP_DIR}/tools/make_smoke_elf.py" "${PS3RECOMP_DIR}/tools/ppu_lifter.py"
        COMMENT "Generating the smoke title's image and ppu_recomp.h")
    add_custom_command(
        OUTPUT "${TM_SMOKE_GEN}/ppu_hle_nids.cpp"
        COMMAND "${Python3_EXECUTABLE}" "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                --out "${TM_SMOKE_GEN}/ppu_hle_nids.cpp" --all
        DEPENDS "${PS3RECOMP_DIR}/tools/gen_hle_nids.py" "${PS3RECOMP_DIR}/tools/nid_database.py"
        COMMENT "Generating the HLE NID -> handler table")

    add_executable(twistedmetal_smoke
        "${CMAKE_CURRENT_SOURCE_DIR}/src/boot_main.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/smoke_stubs.cpp"   # the tm_* hooks, empty
        ${TM_SCAFFOLD_SOURCES}
        "${PS3RECOMP_DIR}/runtime/ppu/tests/smoke/smoke_recomp.c"
        "${TM_SMOKE_GEN}/ppu_hle_nids.cpp"
        "${TM_SMOKE_GEN}/ppu_recomp.h"
    )
    tm_configure_target(twistedmetal_smoke "${TM_SMOKE_GEN}")
endif()

if(TM_BUILD_GAME AND TM_REGION STREQUAL "UK")
    target_compile_definitions(twistedmetal PRIVATE TM_REGION_UK=1)
    if(TM_ENGINE_ONLY)
        target_compile_definitions(engine_objects PRIVATE TM_REGION_UK=1)
    endif()
endif()
