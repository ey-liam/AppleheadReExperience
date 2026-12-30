# AppleheadReExperience - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(AppleheadReExperience LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT REXSDK_DIR)
  set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk")
endif ()
add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
rexglue_project(AppleheadReExperience OUTPUT_DIR generated/default)

add_subdirectory(native_x_renderer EXCLUDE_FROM_ALL)
if (WIN32)
  if (TARGET Diligent-Win32Platform)
    target_include_directories(Diligent-Win32Platform PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nxr_atl_compat")
  endif ()
  if (TARGET Diligent-ShaderTools)
    target_include_directories(Diligent-ShaderTools PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nxr_atl_compat")
  endif ()
endif ()

# Host sources. src/main.cpp stays on the executable.
set(APPLEHEADREEXPERIENCE_HOST_SOURCES
  src/AppleheadReExperience_hooks.cpp
  src/kinect_nui_bridge.cpp
  src/native_x_renderer_applehead.cpp
  src/native_x_renderer_profile.cpp
)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(AppleheadReExperience_common OBJECT ${APPLEHEADREEXPERIENCE_HOST_SOURCES})
rexglue_setup_host_library(AppleheadReExperience_common)
target_link_libraries(AppleheadReExperience_common PRIVATE native_x_renderer::native_x_renderer)

if (WIN32)
  add_executable(AppleheadReExperience WIN32 src/main.cpp resources/applehead.rc)
else ()
  add_executable(AppleheadReExperience src/main.cpp)
endif ()

set_target_properties(AppleheadReExperience PROPERTIES OUTPUT_NAME "Applehead Re-Experience")

rexglue_setup_target(AppleheadReExperience)
native_x_renderer_copy_runtime(AppleheadReExperience)
if (WIN32)
  target_link_libraries(AppleheadReExperience PRIVATE AppleheadReExperience_common native_x_renderer::native_x_renderer ole32 shell32)
else ()
  target_link_libraries(AppleheadReExperience PRIVATE AppleheadReExperience_common native_x_renderer::native_x_renderer)
endif ()
