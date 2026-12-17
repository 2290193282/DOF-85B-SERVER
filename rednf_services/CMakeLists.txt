# Build the migrated services without entering any existing game/channel/bridge
# project. Each service is configured independently because its historical
# compiler, flags and CMAKE_BINARY_DIR differ.
cmake_minimum_required(VERSION 3.18)
project(RednfAdditionalServices NONE)

include(ExternalProject)
include(ProcessorCount)

get_filename_component(REDNF_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(REDNF_SHARED_ROOT "${REDNF_PROJECT_ROOT}/rednf_shared/source" CACHE PATH
    "Shared source tree containing toolchain, Library3rd and business common code")
set(REDNF_DEPENDENCY_BUILD "${CMAKE_BINARY_DIR}/dependencies" CACHE PATH
    "Output tree for the shared MySQL/yaSSL archives")
set(DF_TC_ROOT "${REDNF_PROJECT_ROOT}/rednf_shared/toolchains" CACHE PATH
    "Prepared historical toolchains (required only for remake_verify=ON)")
foreach(_path REDNF_SHARED_ROOT REDNF_DEPENDENCY_BUILD DF_TC_ROOT)
    get_filename_component(${_path} "${${_path}}" ABSOLUTE)
endforeach()

option(remake_verify "Use the historical GCC 4.x verification toolchains" OFF)
option(DNF_ASAN "Enable service AddressSanitizer in the modern build" OFF)
set(DNF_JOBS "" CACHE STRING "Parallel jobs per service; empty chooses CPU count")
if(NOT DNF_JOBS)
    ProcessorCount(DNF_JOBS)
endif()
if(NOT DNF_JOBS MATCHES "^[1-9][0-9]*$")
    set(DNF_JOBS 1)
endif()

set(DNF_ALL_SERVICES stun relay auction point coserver dbmw guild manager monitor statics community)
set(DNF_SQL_SERVICES auction point dbmw manager)
set(DNF_SERVICES "" CACHE STRING "Semicolon-separated service names; empty builds all 11")
if(DNF_SERVICES)
    set(_selected_services ${DNF_SERVICES})
else()
    set(_selected_services ${DNF_ALL_SERVICES})
endif()
list(REMOVE_DUPLICATES _selected_services)
foreach(_service IN LISTS _selected_services)
    if(NOT _service IN_LIST DNF_ALL_SERVICES)
        message(FATAL_ERROR "Unknown DNF_SERVICES entry '${_service}'. Available: ${DNF_ALL_SERVICES}")
    endif()
    if(NOT EXISTS "${REDNF_PROJECT_ROOT}/df_${_service}_r/CMakeLists.txt")
        message(FATAL_ERROR "Missing migrated service wrapper: ${REDNF_PROJECT_ROOT}/df_${_service}_r/CMakeLists.txt")
    endif()
endforeach()
if(NOT EXISTS "${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_helpers.cmake")
    message(FATAL_ERROR "REDNF_SHARED_ROOT does not contain the migrated shared source tree: ${REDNF_SHARED_ROOT}")
endif()
if(remake_verify)
    set(_build_profile verify)
else()
    set(_build_profile modern)
endif()

# The dependency project is also configured at build time. A fresh top-level
# configure never needs to find libmysqlclient.a or run a compiler/download.
ExternalProject_Add(third_party
    SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/third_party"
    BINARY_DIR "${CMAKE_BINARY_DIR}/third_party/${_build_profile}"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_ARGS
        "-DREDNF_SHARED_ROOT:PATH=${REDNF_SHARED_ROOT}"
        "-DREDNF_DEPENDENCY_BUILD:PATH=${REDNF_DEPENDENCY_BUILD}"
        "-DDF_TC_ROOT:PATH=${DF_TC_ROOT}"
        "-Dremake_verify:BOOL=${remake_verify}"
        "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --parallel ${DNF_JOBS}
    INSTALL_COMMAND ""
    EXCLUDE_FROM_ALL TRUE
    BUILD_ALWAYS TRUE
    USES_TERMINAL_CONFIGURE TRUE
    USES_TERMINAL_BUILD TRUE)

foreach(_service IN LISTS _selected_services)
    set(_dependencies "")
    if(_service IN_LIST DNF_SQL_SERVICES)
        set(_dependencies third_party)
    endif()
    ExternalProject_Add(${_service}
        SOURCE_DIR "${REDNF_PROJECT_ROOT}/df_${_service}_r"
        BINARY_DIR "${CMAKE_BINARY_DIR}/services/${_build_profile}/${_service}"
        DOWNLOAD_COMMAND ""
        UPDATE_COMMAND ""
        PATCH_COMMAND ""
        CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E env "DNF_TC_ROOT=${DF_TC_ROOT}"
            "${CMAKE_COMMAND}" -S <SOURCE_DIR> -B <BINARY_DIR>
            -G "${CMAKE_GENERATOR}"
            "-DREDNF_SHARED_ROOT:PATH=${REDNF_SHARED_ROOT}"
            "-DREDNF_DEPENDENCY_BUILD:PATH=${REDNF_DEPENDENCY_BUILD}"
            "-DDF_TC_ROOT:PATH=${DF_TC_ROOT}"
            "-Dremake_verify:BOOL=${remake_verify}"
            "-DDNF_ASAN:BOOL=${DNF_ASAN}"
            "-DCMAKE_MAKE_PROGRAM:FILEPATH=${CMAKE_MAKE_PROGRAM}"
        BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --parallel ${DNF_JOBS}
        INSTALL_COMMAND ""
        BUILD_ALWAYS TRUE
        DEPENDS ${_dependencies}
        USES_TERMINAL_CONFIGURE TRUE
        USES_TERMINAL_BUILD TRUE)
endforeach()

add_custom_target(df_binaries DEPENDS ${_selected_services})
message(STATUS "Migrated services: ${_selected_services}")
message(STATUS "Build profile: ${_build_profile}; jobs per service: ${DNF_JOBS}")
message(STATUS "Shared source: ${REDNF_SHARED_ROOT}")
message(STATUS "Dependency outputs: ${REDNF_DEPENDENCY_BUILD}")
message(STATUS "Service build directories: ${CMAKE_BINARY_DIR}/services/${_build_profile}/<service>")
