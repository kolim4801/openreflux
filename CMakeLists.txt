cmake_minimum_required(VERSION 3.20)
project(openreflux LANGUAGES C)

set(RFX_ARCH "x86_64" CACHE STRING "OpenReflux target architecture")
set_property(CACHE RFX_ARCH PROPERTY STRINGS x86_64 aarch64 win64 macos_arm64)
set(RFX_BUILD_MODE "Debug" CACHE STRING "OpenReflux build mode")
set_property(CACHE RFX_BUILD_MODE PROPERTY STRINGS Debug Release)

if(RFX_ARCH STREQUAL "aarch64")
    set(default_backend KMSDRM)
elseif(RFX_ARCH MATCHES "^(x86_64|win64|macos_arm64)$")
    set(default_backend SDL3)
else()
    message(FATAL_ERROR "RFX_ARCH must be x86_64, aarch64, win64, or macos_arm64")
endif()
if(NOT RFX_BUILD_MODE MATCHES "^(Debug|Release)$")
    message(FATAL_ERROR "RFX_BUILD_MODE must be Debug or Release")
endif()
set(PLATFORM_BACKEND "${default_backend}" CACHE STRING "OpenReflux host backend")
set_property(CACHE PLATFORM_BACKEND PROPERTY STRINGS SDL3 KMSDRM)
if(NOT PLATFORM_BACKEND MATCHES "^(SDL3|KMSDRM)$")
    message(FATAL_ERROR "PLATFORM_BACKEND must be SDL3 or KMSDRM")
endif()

if(PLATFORM_BACKEND STREQUAL "SDL3")
    if(WIN32)
        if(NOT RFX_WIN64_DEPS)
            set(RFX_WIN64_DEPS "$ENV{RFX_WIN64_DEPS}" CACHE PATH "Win64 dependency root" FORCE)
        endif()
        if(NOT RFX_WIN64_DEPS)
            message(FATAL_ERROR "Set -DRFX_WIN64_DEPS=/path/to/deps or the RFX_WIN64_DEPS environment variable")
        endif()
        set(platform_includes "${RFX_WIN64_DEPS}/SDL3-3.4.22/x86_64-w64-mingw32/include"
                              "${RFX_WIN64_DEPS}/ffmpeg-win64/include")
        set(platform_libraries "${RFX_WIN64_DEPS}/SDL3-3.4.22/x86_64-w64-mingw32/lib/libSDL3.dll.a"
                               "${RFX_WIN64_DEPS}/ffmpeg-win64/lib/libavcodec.dll.a"
                               "${RFX_WIN64_DEPS}/ffmpeg-win64/lib/libavutil.dll.a"
                               z opengl32 ws2_32 bcrypt m pthread)
        set(platform_png_definition RFX_NO_PNG=1)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
        pkg_check_modules(AVCODEC REQUIRED IMPORTED_TARGET libavcodec libavutil)
        pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
        pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
        set(platform_libraries PkgConfig::SDL3 PkgConfig::AVCODEC PkgConfig::PNG PkgConfig::ZLIB)
        set(platform_png_definition RFX_HAVE_PNG=1)
        if(APPLE)
            list(APPEND platform_libraries "-framework OpenGL" m pthread)
        else()
            pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
            pkg_check_modules(GLESV2 REQUIRED IMPORTED_TARGET glesv2)
            list(APPEND platform_libraries PkgConfig::EGL PkgConfig::GLESV2 m pthread dl)
        endif()
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
    pkg_check_modules(GBM REQUIRED IMPORTED_TARGET gbm)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
    pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)
    pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
    pkg_check_modules(GLESV2 REQUIRED IMPORTED_TARGET glesv2)
    pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
    list(APPEND platform_libraries PkgConfig::DRM PkgConfig::GBM PkgConfig::SDL2
         PkgConfig::ALSA PkgConfig::EGL PkgConfig::GLESV2 PkgConfig::ZLIB m pthread dl)
endif()

enable_testing()
add_compile_options(-std=c23 -Wall -Wextra -Werror)
if(APPLE)
    add_compile_definitions(_DARWIN_C_SOURCE=1)
else()
    add_compile_definitions(_POSIX_C_SOURCE=200809L)
endif()

set(generated_dir "${CMAKE_BINARY_DIR}/generated")
file(GLOB shader_assets CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.comp"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.glsl"
)
set(embed_assets ${shader_assets})
file(GLOB shader_includes CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.glsl")
set(pvp_page "${CMAKE_CURRENT_SOURCE_DIR}/web_pvp/femme_ctrl.html")
if(EXISTS "${pvp_page}")
    list(APPEND embed_assets "${pvp_page}")
endif()

if(embed_assets)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(embed_script "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.py")
    foreach(asset IN LISTS embed_assets)
        get_filename_component(asset_name "${asset}" NAME)
        string(MAKE_C_IDENTIFIER "rfx_${asset_name}" symbol)
        set(header "${generated_dir}/${symbol}.h")
        if(header IN_LIST embedded_headers)
            message(FATAL_ERROR "Embedded asset header name collision for ${asset}")
        endif()
        add_custom_command(
            OUTPUT "${header}"
            COMMAND "${Python3_EXECUTABLE}" "${embed_script}" "${asset}" "${header}" "${symbol}"
            DEPENDS "${asset}" "${embed_script}" ${shader_includes}
            VERBATIM
        )
        list(APPEND embedded_headers "${header}")
    endforeach()
    add_custom_target(openreflux_embedded ALL DEPENDS ${embedded_headers})
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src_ada/openreflux.ads")
    find_program(GPRBUILD NAMES gprbuild REQUIRED)
    string(TOLOWER "${RFX_BUILD_MODE}" ada_mode)
    set(ada_build_dir "${CMAKE_CURRENT_SOURCE_DIR}/build/${RFX_ARCH}/${ada_mode}")
    set(ada_library "${ada_build_dir}/lib/libopenreflux_core.a")

    execute_process(
        COMMAND "${CMAKE_C_COMPILER}" -print-file-name=adalib
        COMMAND_ERROR_IS_FATAL ANY
        OUTPUT_VARIABLE ada_runtime_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT EXISTS "${ada_runtime_dir}/libgnat.a")
        message(FATAL_ERROR "GNAT runtime archive missing from ${ada_runtime_dir}")
    endif()

    if(RFX_BUILD_MODE STREQUAL "Release")
        if(RFX_ARCH STREQUAL "win64")
            find_program(RFX_NM NAMES x86_64-w64-mingw32-nm nm REQUIRED)
        elseif(APPLE)
            find_program(RFX_NM NAMES nm REQUIRED)
        else()
            find_program(RFX_NM NAMES "${RFX_ARCH}-linux-gnu-nm" nm REQUIRED)
        endif()
        set(check_release_symbols
            COMMAND "${CMAKE_COMMAND}"
                "-DNM=${RFX_NM}" "-DOBJECT_DIR=${ada_build_dir}/obj"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_ada_symbols.cmake"
        )
    endif()

    add_custom_target(openreflux_ada ALL
        COMMAND "${GPRBUILD}" -p -P openreflux.gpr "-XARCH=${RFX_ARCH}" "-XMODE=${ada_mode}"
        ${check_release_symbols}
        BYPRODUCTS "${ada_library}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        VERBATIM
    )
endif()

set(runtime_sources)
foreach(source IN ITEMS
    src_c/main_host.c src_c/platform_mmap.c src_c/input_evdev.c
    src_c/audio_alsa.c src_c/video_v4l2_amvdec.c src_c/display_kms_gbm.c
    src_c/render_gles3.c src_c/net_ws_pvp.c src_c/etc2_decode.c)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        list(APPEND runtime_sources "${source}")
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src_c/main_host.c")
    add_executable(openreflux ${runtime_sources})
    if(PLATFORM_BACKEND STREQUAL "SDL3")
        target_compile_definitions(openreflux PRIVATE RFX_HAVE_AVCODEC=1 ${platform_png_definition})
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src_c/net_ws_pvp.c")
        target_compile_definitions(openreflux PRIVATE RFX_HAVE_PVP_NET=1)
    endif()
    target_include_directories(openreflux PRIVATE include "${generated_dir}" ${platform_includes})
    target_compile_definitions(openreflux PRIVATE "RFX_BACKEND_${PLATFORM_BACKEND}=1")
    if(WIN32)
        target_compile_options(openreflux PRIVATE
            "$<$<STREQUAL:${RFX_BUILD_MODE},Debug>:-O0;-g>"
            "$<$<STREQUAL:${RFX_BUILD_MODE},Release>:-O3;-fno-math-errno;-fno-trapping-math;-ffunction-sections>"
        )
    else()
        target_compile_options(openreflux PRIVATE
            "$<$<STREQUAL:${RFX_BUILD_MODE},Debug>:-O0;-g>"
            "$<$<STREQUAL:${RFX_BUILD_MODE},Release>:-O3;-fno-math-errno;-fno-trapping-math;-ffunction-sections;-fdata-sections>"
        )
    endif()
    if(RFX_ARCH STREQUAL "aarch64" AND RFX_BUILD_MODE STREQUAL "Release")
        target_compile_options(openreflux PRIVATE -mtune=cortex-a35)
    endif()

    if(APPLE)
        target_link_options(openreflux PRIVATE "$<$<STREQUAL:${RFX_BUILD_MODE},Release>:-Wl,-dead_strip>")
    else()
        target_link_options(openreflux PRIVATE "$<$<STREQUAL:${RFX_BUILD_MODE},Release>:-Wl,--gc-sections;-s>")
    endif()

    if(TARGET openreflux_embedded)
        add_dependencies(openreflux openreflux_embedded)
    endif()
    if(TARGET openreflux_ada)
        add_dependencies(openreflux openreflux_ada)
        target_link_libraries(openreflux PRIVATE "${ada_library}" "${ada_runtime_dir}/libgnat.a")
    endif()
    target_link_libraries(openreflux PRIVATE ${platform_libraries})
endif()

foreach(test_name IN ITEMS test_abi_layout test_gate4_restroom_persistence test_femme_anim_parity test_v2_features test_profile_transfer test_parity_full)
    if(NOT WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test_name}.c" AND TARGET openreflux_ada)
        add_executable(${test_name} "tests/${test_name}.c")
        target_include_directories(${test_name} PRIVATE include)
        add_dependencies(${test_name} openreflux_ada)
        target_link_libraries(${test_name} PRIVATE "${ada_library}" "${ada_runtime_dir}/libgnat.a" m pthread ${CMAKE_DL_LIBS})
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND (test_name STREQUAL "test_abi_layout"
           OR test_name STREQUAL "test_v2_features" OR test_name STREQUAL "test_profile_transfer" OR test_name STREQUAL "test_parity_full"))
            target_link_options(${test_name} PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
        endif()
        if(test_name STREQUAL "test_gate4_restroom_persistence" OR test_name STREQUAL "test_femme_anim_parity"
           OR test_name STREQUAL "test_v2_features" OR test_name STREQUAL "test_profile_transfer" OR test_name STREQUAL "test_parity_full")
            target_sources(${test_name} PRIVATE src_c/platform_mmap.c)
            target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src_c")
        endif()
        add_test(NAME ${test_name} COMMAND ${test_name})
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_gate5_pvp_audit.py")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME test_gate5_pvp_audit
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_gate5_pvp_audit.py")
    set_tests_properties(test_gate5_pvp_audit PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    if(TARGET openreflux)
        set_tests_properties(test_gate5_pvp_audit PROPERTIES ENVIRONMENT "OPENREFLUX_BIN=$<TARGET_FILE:openreflux>")
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/reflux_sim.gpr" AND NOT CMAKE_CROSSCOMPILING)
    find_program(GPRBUILD NAMES gprbuild REQUIRED)
    add_custom_target(reflux_sim ALL
        COMMAND "${GPRBUILD}" -p -P tools/reflux_sim.gpr
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        VERBATIM)
    if(TARGET openreflux_ada)
        add_dependencies(reflux_sim openreflux_ada)
    endif()
    add_test(NAME reflux_sim COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/build/sim/bin/reflux_sim")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_femme_chooser.gpr" AND NOT CMAKE_CROSSCOMPILING)
    find_program(GPRBUILD NAMES gprbuild REQUIRED)
    add_custom_target(test_femme_chooser ALL
        COMMAND "${GPRBUILD}" -p -P tests/test_femme_chooser.gpr
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        VERBATIM)
    if(TARGET openreflux_ada)
        add_dependencies(test_femme_chooser openreflux_ada)
    endif()
    if(TARGET reflux_sim)
        add_dependencies(test_femme_chooser reflux_sim)
    endif()
    add_test(NAME test_femme_chooser COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/build/femme_test/bin/test_femme_chooser_ada")
endif()
