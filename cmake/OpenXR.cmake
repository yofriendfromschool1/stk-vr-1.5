# OpenXR (Khronos) loader + headers for the optional VR module (src/vr).
# Used when -DUSE_OPENXR=ON. Order of preference:
#   1. an installed OpenXR package (find_package(OpenXR CONFIG))
#   2. Khronos OpenXR-SDK fetched with FetchContent and built as a static
#      loader (desktop). Android uses the official Khronos AAR through
#      Gradle/prefab instead (see android/build.gradle) and never gets here.
if(TARGET OpenXR::openxr_loader)
    return()
endif()

find_package(OpenXR CONFIG QUIET)
if(TARGET OpenXR::openxr_loader)
    message(STATUS "OpenXR: using system package")
    return()
endif()

include(FetchContent)
set(OPENXR_SDK_TAG "release-1.1.49" CACHE STRING "OpenXR-SDK git tag to fetch")
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_API_LAYERS OFF CACHE BOOL "" FORCE)
set(BUILD_CONFORMANCE_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_WITH_SYSTEM_JSONCPP OFF CACHE BOOL "" FORCE)
set(DYNAMIC_LOADER OFF CACHE BOOL "" FORCE)
FetchContent_Declare(OpenXR
    GIT_REPOSITORY https://github.com/KhronosGroup/OpenXR-SDK.git
    GIT_TAG        ${OPENXR_SDK_TAG}
    GIT_SHALLOW    TRUE)
message(STATUS "OpenXR: fetching Khronos OpenXR-SDK ${OPENXR_SDK_TAG}")
FetchContent_MakeAvailable(OpenXR)
if(NOT TARGET OpenXR::openxr_loader)
    message(FATAL_ERROR "USE_OPENXR=ON but OpenXR::openxr_loader is unavailable")
endif()
