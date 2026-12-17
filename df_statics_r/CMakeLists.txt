cmake_minimum_required(VERSION 3.13)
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
    set(DF_CC_VARIANT "c6446r" CACHE STRING "Historical compiler variant")
    set(CMAKE_TOOLCHAIN_FILE "${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_toolchain_44.cmake" CACHE FILEPATH "Original ABI toolchain")
endif()
project(Rednf_statics_Import NONE)
add_subdirectory(cmake service)
# Resolve the deliberately shared ABI headers, not the existing df_game_r tree.
target_include_directories(statics SYSTEM PRIVATE
    "${REDNF_SHARED_ROOT}/DNFServer/GameServer"
    "${REDNF_SHARED_ROOT}/DNFServer/GameServer/Game"
    "${REDNF_SHARED_ROOT}/DNFServer/ServerCommon")

