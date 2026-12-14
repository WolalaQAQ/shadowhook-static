cmake_minimum_required(VERSION 3.22)
project(shadowhook_static LANGUAGES C ASM)

option(SHADOWHOOK_STATIC_NO_LINKER_MONITOR
    "Skip sh_linker_init/sh_task_init (static builds have no libshadowhook_nothing.so)" ON)
option(SHADOWHOOK_STATIC_NO_ELF_GAP
    "Disable ELF-gap island fallback; allocate islands only via owned anonymous mappings" OFF)
option(SHADOWHOOK_STATIC_SCAN_MAPS_FOR_ISLAND
    "Scan /proc/self/maps free gaps within [range_low, range_high] when allocating bounded trampoline pages" ON)
option(SHADOWHOOK_STATIC_TRY_HOOK_WITHOUT_ISLAND
    "Define SH_CONFIG_TRY_HOOK_WITHOUT_ISLAND" OFF)
option(SHADOWHOOK_STATIC_TRY_WITH_EXIT
    "Define SH_CONFIG_TRY_WITH_EXIT=1" OFF)
option(SHADOWHOOK_STATIC_DETECT_HOOK_LOOP
    "Enable SH_CONFIG_DETECT_HOOK_LOOP (OFF defines SH_CONFIG_DETECT_HOOK_LOOP=0)" ON)
option(SHADOWHOOK_STATIC_HIDDEN_VISIBILITY
    "Compile ShadowHook objects with -fvisibility=hidden" ON)
set(SHADOWHOOK_STATIC_OPT_FLAG "-Os" CACHE STRING
    "Optimization flag for ShadowHook C sources (e.g. -Os or -O2)")
set(SHADOWHOOK_STATIC_EXTRA_DEFINITIONS "" CACHE STRING
    "Additional preprocessor definitions for shadowhook_obj")

set(SH_CPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cpp")

if(ANDROID_ABI STREQUAL "armeabi-v7a" OR CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
    set(SH_ARCH_DIR "${SH_CPP_DIR}/arch/arm")
else()
    set(SH_ARCH_DIR "${SH_CPP_DIR}/arch/arm64")
endif()

file(GLOB SH_SOURCES CONFIGURE_DEPENDS
    "${SH_CPP_DIR}/*.c"
    "${SH_ARCH_DIR}/*.c"
    "${SH_ARCH_DIR}/*.S"
    "${SH_CPP_DIR}/common/*.c"
    "${SH_CPP_DIR}/third_party/*/*.c"
)
# Static native integrators do not expose ShadowHook's Java API / JNI_OnLoad.
list(FILTER SH_SOURCES EXCLUDE REGEX ".*/sh_jni\\.c$")

# Built as an OBJECT library first so consumers whose constructors call
# shadowhook_init() can list $<TARGET_OBJECTS:shadowhook_obj> ahead of their
# own objects to ensure sh_errno_ctor runs first in .init_array.
add_library(shadowhook_obj OBJECT ${SH_SOURCES})
set_target_properties(shadowhook_obj PROPERTIES
    C_STANDARD 11
    POSITION_INDEPENDENT_CODE ON
)
target_include_directories(shadowhook_obj
    PRIVATE
        "${SH_CPP_DIR}"
        "${SH_ARCH_DIR}"
        "${SH_CPP_DIR}/common"
        "${SH_CPP_DIR}/third_party/bsd"
        "${SH_CPP_DIR}/third_party/lss"
        "${SH_CPP_DIR}/third_party/xdl"
    PUBLIC
        "${SH_CPP_DIR}/include"
)

set(SH_DEFS "")
if(SHADOWHOOK_STATIC_NO_LINKER_MONITOR)
    list(APPEND SH_DEFS SHADOWHOOK_STATIC_NO_LINKER_MONITOR)
endif()
if(SHADOWHOOK_STATIC_NO_ELF_GAP)
    list(APPEND SH_DEFS SHADOWHOOK_STATIC_NO_ELF_GAP)
endif()
if(SHADOWHOOK_STATIC_SCAN_MAPS_FOR_ISLAND)
    list(APPEND SH_DEFS SHADOWHOOK_STATIC_SCAN_MAPS_FOR_ISLAND)
endif()
if(SHADOWHOOK_STATIC_TRY_HOOK_WITHOUT_ISLAND)
    list(APPEND SH_DEFS SH_CONFIG_TRY_HOOK_WITHOUT_ISLAND)
endif()
if(SHADOWHOOK_STATIC_TRY_WITH_EXIT)
    list(APPEND SH_DEFS SH_CONFIG_TRY_WITH_EXIT=1)
endif()
if(NOT SHADOWHOOK_STATIC_DETECT_HOOK_LOOP)
    list(APPEND SH_DEFS SH_CONFIG_DETECT_HOOK_LOOP=0)
endif()
if(SHADOWHOOK_STATIC_EXTRA_DEFINITIONS)
    list(APPEND SH_DEFS ${SHADOWHOOK_STATIC_EXTRA_DEFINITIONS})
endif()
target_compile_definitions(shadowhook_obj PRIVATE ${SH_DEFS})

set(SH_FLAGS ${SHADOWHOOK_STATIC_OPT_FLAG} -fPIC -ffunction-sections -fdata-sections -w)
if(SHADOWHOOK_STATIC_HIDDEN_VISIBILITY)
    list(APPEND SH_FLAGS -fvisibility=hidden)
endif()
target_compile_options(shadowhook_obj PRIVATE ${SH_FLAGS})

add_library(shadowhook_static STATIC $<TARGET_OBJECTS:shadowhook_obj>)
target_include_directories(shadowhook_static PUBLIC "${SH_CPP_DIR}/include")

add_library(shadowhook_xdl_headers INTERFACE)
target_include_directories(shadowhook_xdl_headers INTERFACE "${SH_CPP_DIR}/third_party/xdl")

add_library(shadowhook::obj ALIAS shadowhook_obj)
add_library(shadowhook::static ALIAS shadowhook_static)
add_library(shadowhook::xdl_headers ALIAS shadowhook_xdl_headers)
