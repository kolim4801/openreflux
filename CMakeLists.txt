cmake_minimum_required(VERSION 3.20)
project(openreflux LANGUAGES C)

set(RFX_ARCH "x86_64" CACHE STRING "OpenReflux target architecture")
set_property(CACHE RFX_ARCH PROPERTY STRINGS x86_64 aarch64)
set(RFX_BUILD_MODE "Debug" CACHE STRING "OpenReflux build mode")
set_property(CACHE RFX_BUILD_MODE PROPERTY STRINGS Debug Release)

if(RFX_ARCH STREQUAL "aarch64")
    set(default_backend KMSDRM)
elseif(RFX_ARCH STREQUAL "x86_64")
    set(default_backend SDL3)
else()
    message(FATAL_ERROR "RFX_ARCH must be x86_64 or aarch64")
endif()
if(NOT RFX_BUILD_MODE MATCHES "^(Debug|Release)$")
    message(FATAL_ERROR "RFX_BUILD_MODE must be Debug or Release")
endif()
set(PLATFORM_BACKEND "${default_backend}" CACHE STRING "OpenReflux host backend")
set_property(CACHE PLATFORM_BACKEND PROPERTY STRINGS SDL3 KMSDRM)
if(NOT PLATFORM_BACKEND MATCHES "^(SDL3|KMSDRM)$")
    message(FATAL_ERROR "PLATFORM_BACKEND must be SDL3 or KMSDRM")
endif()

find_package(PkgConfig REQUIRED)

if(PLATFORM_BACKEND STREQUAL "SDL3")
    pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
    set(platform_libraries PkgConfig::SDL3)
    pkg_check_modules(AVCODEC REQUIRED IMPORTED_TARGET libavcodec libavutil)
    pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
    list(APPEND platform_libraries PkgConfig::AVCODEC PkgConfig::PNG)
else()
    pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
    pkg_check_modules(GBM REQUIRED IMPORTED_TARGET gbm)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
    list(APPEND platform_libraries PkgConfig::DRM PkgConfig::GBM PkgConfig::SDL2)
endif()
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)
pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
pkg_check_modules(GLESV2 REQUIRED IMPORTED_TARGET glesv2)
pkg_check_modules(ZLIB REQUIRED IMPORTED_TARGET zlib)
list(APPEND platform_libraries PkgConfig::ALSA PkgConfig::EGL PkgConfig::GLESV2 PkgConfig::ZLIB m pthread dl)

enable_testing()
add_compile_options(-std=c23 -Wall -Wextra -Werror)
add_compile_definitions(_POSIX_C_SOURCE=200809L)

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
        find_program(RFX_NM NAMES "${RFX_ARCH}-linux-gnu-nm" nm REQUIRED)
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
    src_c/render_gles3.c src_c/net_ws_pvp.c)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        list(APPEND runtime_sources "${source}")
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src_c/main_host.c")
    add_executable(openreflux ${runtime_sources})
    if(PLATFORM_BACKEND STREQUAL "SDL3")
        target_compile_definitions(openreflux PRIVATE RFX_HAVE_AVCODEC=1)
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src_c/net_ws_pvp.c")
        target_compile_definitions(openreflux PRIVATE RFX_HAVE_PVP_NET=1)
    endif()
    target_include_directories(openreflux PRIVATE include "${generated_dir}")
    target_compile_definitions(openreflux PRIVATE "RFX_BACKEND_${PLATFORM_BACKEND}=1")
    target_compile_options(openreflux PRIVATE
        "$<$<STREQUAL:${RFX_BUILD_MODE},Debug>:-O0;-g>"
        "$<$<STREQUAL:${RFX_BUILD_MODE},Release>:-Os;-ffunction-sections;-fdata-sections>"
    )

    target_link_options(openreflux PRIVATE
        "$<$<STREQUAL:${RFX_BUILD_MODE},Release>:-Wl,--gc-sections;-s>"
    )

    if(TARGET openreflux_embedded)
        add_dependencies(openreflux openreflux_embedded)
    endif()
    if(TARGET openreflux_ada)
        add_dependencies(openreflux openreflux_ada)
        target_link_libraries(openreflux PRIVATE "${ada_library}" "${ada_runtime_dir}/libgnat.a")
    endif()
    target_link_libraries(openreflux PRIVATE ${platform_libraries})
endif()

foreach(test_name IN ITEMS test_abi_layout test_gate4_restroom_persistence)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test_name}.c" AND TARGET openreflux_ada)
        add_executable(${test_name} "tests/${test_name}.c")
        target_include_directories(${test_name} PRIVATE include)
        add_dependencies(${test_name} openreflux_ada)
        target_link_libraries(${test_name} PRIVATE "${ada_library}" "${ada_runtime_dir}/libgnat.a" m pthread dl)
        if(test_name STREQUAL "test_abi_layout")
            target_link_options(test_abi_layout PRIVATE -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
        elseif(test_name STREQUAL "test_gate4_restroom_persistence")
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
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/reflux_sim.gpr" AND NOT CMAKE_CROSSCOMPILING)
    find_program(GPRBUILD NAMES gprbuild REQUIRED)
    add_custom_target(reflux_sim ALL
        COMMAND "${GPRBUILD}" -p -P tools/reflux_sim.gpr
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        VERBATIM)
    add_test(NAME reflux_sim COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/build/sim/bin/reflux_sim")
endif()
