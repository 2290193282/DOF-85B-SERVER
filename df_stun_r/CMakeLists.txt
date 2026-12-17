cmake_minimum_required(VERSION 3.13)
if(WIN32)
    project(df_stun_native LANGUAGES CXX)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../platform" "${CMAKE_CURRENT_BINARY_DIR}/dnf-platform")
    add_executable(stun src/windows_main.cpp src/stun.cpp src/udp.cpp)
    target_link_libraries(stun PRIVATE dnf_platform)
    set_target_properties(stun PROPERTIES OUTPUT_NAME df_stun_r)
    return()
endif()
# Additive import: the existing game/channel/bridge builds are not included.
option(remake_verify "Use the original historical compiler toolchain" OFF)
get_filename_component(_rednf_project "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(REDNF_SHARED_ROOT "${_rednf_project}/rednf_shared/source" CACHE PATH "Imported common source root")
get_filename_component(REDNF_SHARED_ROOT "${REDNF_SHARED_ROOT}" ABSOLUTE)
set(REDNF_TOOLCHAINS_ROOT "${_rednf_project}/rednf_shared/toolchains" CACHE PATH "Historical toolchain root")
set(DF_TC_ROOT "${REDNF_TOOLCHAINS_ROOT}" CACHE PATH "Historical toolchain root")
set(REDNF_DEPENDENCY_BUILD "${_rednf_project}/build-rednf-import/dependencies" CACHE PATH "Common dependency build root")
if(NOT EXISTS "${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_helpers.cmake")
    message(FATAL_ERROR "Missing imported common sources: ${REDNF_SHARED_ROOT}")
endif()
if(remake_verify)
    set(DF_CC_VARIANT "c5" CACHE STRING "Historical compiler variant")
    set(CMAKE_TOOLCHAIN_FILE "${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_toolchain_44.cmake" CACHE FILEPATH "Original ABI toolchain")
endif()
project(Rednf_stun_Import NONE)
add_subdirectory(cmake service)
target_include_directories(stun PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../platform/include")
# Resolve the deliberately shared ABI headers, not the existing df_game_r tree.
target_include_directories(stun SYSTEM PRIVATE
    "${REDNF_SHARED_ROOT}/DNFServer/GameServer"
    "${REDNF_SHARED_ROOT}/DNFServer/GameServer/Game"
    "${REDNF_SHARED_ROOT}/DNFServer/ServerCommon")

