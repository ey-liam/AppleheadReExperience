cmake_minimum_required(VERSION 3.25)
project(AppleheadReExperience LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(APPLEHEAD_PUBLIC_RELEASE "Stamp public release version instead of local alpha" OFF)

if (NOT REXSDK_DIR)
  set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk")
endif ()
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
rexglue_project(AppleheadReExperience OUTPUT_DIR generated/default)

add_subdirectory(native_x_renderer EXCLUDE_FROM_ALL)
set(RL_ACH_RETROACHIEVEMENTS OFF CACHE BOOL "" FORCE)
set(RL_ACH_SAMPLES OFF CACHE BOOL "" FORCE)
set(RL_ACH_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/recomp-achievements/sdk recomp-achievements EXCLUDE_FROM_ALL)
if (WIN32)
  if (TARGET Diligent-Win32Platform)
    target_include_directories(Diligent-Win32Platform PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nxr_atl_compat")
  endif ()
  if (TARGET Diligent-ShaderTools)
    target_include_directories(Diligent-ShaderTools PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nxr_atl_compat")
  endif ()
endif ()

set(APPLEHEADREEXPERIENCE_HOST_SOURCES
  src/AppleheadReExperience_hooks.cpp
  src/applehead_overlays.cpp
  src/auto_updater.cpp
  src/game_copy_validator.cpp
  src/kinect_nui_bridge.cpp
  src/kinect_v2_backend.cpp
  src/launcher_hub.cpp
  src/mod_manager.cpp
  src/native_x_renderer_applehead.cpp
  src/native_x_renderer_profile.cpp
  src/recomp_achievements_bridge.cpp
  src/runtime_prereqs.cpp
  src/shape360_menu_mod.cpp
  src/webcam_tracker.cpp
)

add_library(AppleheadReExperience_common OBJECT ${APPLEHEADREEXPERIENCE_HOST_SOURCES})
rexglue_setup_host_library(AppleheadReExperience_common)
target_include_directories(AppleheadReExperience_common PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/onnxruntime")
target_link_libraries(AppleheadReExperience_common PRIVATE native_x_renderer::native_x_renderer rl_achievements)
if (APPLEHEAD_PUBLIC_RELEASE)
  target_compile_definitions(AppleheadReExperience_common PRIVATE APPLEHEAD_PUBLIC_RELEASE=1)
endif ()

if (WIN32)
  add_executable(AppleheadReExperience WIN32 src/main.cpp resources/applehead.rc)
else ()
  add_executable(AppleheadReExperience src/main.cpp)
endif ()

if (APPLEHEAD_PUBLIC_RELEASE)
  target_compile_definitions(AppleheadReExperience PRIVATE APPLEHEAD_PUBLIC_RELEASE=1)
endif ()

set_target_properties(AppleheadReExperience PROPERTIES OUTPUT_NAME "Applehead Re-Experience")

rexglue_setup_target(AppleheadReExperience)
native_x_renderer_copy_runtime(AppleheadReExperience)
if (WIN32)
  target_link_libraries(AppleheadReExperience PRIVATE AppleheadReExperience_common native_x_renderer::native_x_renderer rl_achievements ole32 shell32 winhttp advapi32)
elseif (APPLE)
  target_link_libraries(AppleheadReExperience PRIVATE AppleheadReExperience_common native_x_renderer::native_x_renderer rl_achievements "-framework CoreFoundation")
else ()
  target_link_libraries(AppleheadReExperience PRIVATE AppleheadReExperience_common native_x_renderer::native_x_renderer rl_achievements dl pthread)
endif ()

add_custom_command(TARGET AppleheadReExperience POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:AppleheadReExperience>/docs"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/LEEME-MODS.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/docs/LEEME-TEXTURAS.txt"
    "$<TARGET_FILE_DIR:AppleheadReExperience>/docs/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/recomplauncher.json"
    "$<TARGET_FILE_DIR:AppleheadReExperience>/recomplauncher.json"
)
