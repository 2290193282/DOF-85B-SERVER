# Imported source-only from rednf; reviewed local path relocation. See rednf_services/README.md.
cmake_minimum_required(VERSION 3.10)

# ============================================================
# df_relay_r  CMake 构建（取代 source/toolchain/build-relay.sh）
# 当前 29 个 TU 全部属于 C6 组；不再包含早期 c5/*.o 外部对象。
# 链接：宿主机 g++ -m32 -no-pie + 4.4.4/4.1.1 静态 libstdc++/libgcc
# 源顺序 = build 脚本链接顺序（UserPool、DNFRelayServer 在前，其余按基名排序）
# ============================================================
set(DF_CC_VARIANT "c6446r")
include(${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_toolchain_44.cmake)

# 同 statics/coserver：包装脚本（C6 组用 c6root 驱动，4.4.6 cc1plus 通过 -B 选择；
# -B 由下方 target_compile_options 提供）。
if(remake_verify)
    set(DF_CXX_WRAPPER ${CMAKE_BINARY_DIR}/df-cxx-wrap.sh)
    file(WRITE ${DF_CXX_WRAPPER}
        "#!/bin/sh\nexport LD_LIBRARY_PATH=\"${DF_C6ROOT}/usr/lib64:${DF_C6ROOT}/usr/lib\"\nexec \"${DF_C6ROOT}/usr/bin/g++\" \"$@\"\n")
    execute_process(COMMAND chmod +x ${DF_CXX_WRAPPER})
    set(ENV{LD_LIBRARY_PATH} "")
    set(CMAKE_CXX_COMPILER ${DF_CXX_WRAPPER})
endif()

project(relay CXX)

# [2026-09-14 修复] 原用**宿主 g++** 链接 ⇒ 产物打上宿主 glibc 2.39 的版本符号
#   （实测 `GLIBC_2.34/2.35`），而目标运行环境是 CentOS 7 / glibc 2.17
#   ⇒ 在容器里直接 `version 'GLIBC_2.34' not found` 跑不起来；
#   ORIG 的 df_relay_r 只要 GLIBC_2.4。
#   改用 game 同款「c6root 4.4.7 驱动 + --sysroot + 显式 crt」链接脚本
#   （dnf_game_link.sh 本身就是通用的 32 位 c6root 链接驱动，非 game 专属）。
if(remake_verify)
    set(CMAKE_CXX_LINK_EXECUTABLE
        "${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_game_link.sh <FLAGS> <CMAKE_CXX_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> <LINK_LIBRARIES>")
endif()

include(${REDNF_SHARED_ROOT}/toolchain/cmake/dnf_helpers.cmake)

set(SRC_ROOT ${REDNF_SHARED_ROOT})
set(RELAY    ${CMAKE_CURRENT_LIST_DIR}/../src)

# 2026-08-11 第二轮回归：A/B 试编译证实原版这 5 个 TU 的函数形态为
# 4.4.6-3 + gnu++0x（get_ms_tick/make_dir/setInfo/stopPending 等 C6 下 strict 全等，
# C5 4.1.2-52 为 DIFF），并入 C6 组编译。原 C5 预编译段移除。

set(_RELAY_LINK_FLAGS -m32)
if(NOT remake_verify)
    list(APPEND _RELAY_LINK_FLAGS -no-pie)
endif()

dnf_service(relay
    SOURCES
        ${RELAY}/UserPool.cpp
        ${RELAY}/DNFRelayServer.cpp
        ${RELAY}/Exception.cpp
        ${RELAY}/Globals.cpp
        ${RELAY}/Helper.cpp
        ${RELAY}/LinuxService.cpp
        ${RELAY}/PIDHelper.cpp
        ${RELAY}/Reactor.cpp
        ${RELAY}/RelayService.cpp
        ${RELAY}/TickLog.cpp
        ${RELAY}/Script.cpp
        ${RELAY}/ScriptData.cpp
        ${RELAY}/ScriptRawData.cpp
        ${RELAY}/Service.cpp
        ${RELAY}/SignalHandler.cpp
        ${RELAY}/Socket.cpp
        ${RELAY}/SocketSystem.cpp
        ${RELAY}/System.cpp
        ${RELAY}/TCPAcceptThread.cpp
        ${RELAY}/TCPHandler.cpp
        ${RELAY}/TCPThread.cpp
        ${RELAY}/TCPUser.cpp
        ${RELAY}/Thread.cpp
        ${RELAY}/ThreadLock.cpp
        ${RELAY}/Token.cpp
        ${RELAY}/UDPHandler.cpp
        ${RELAY}/UDPThread.cpp
        ${RELAY}/UDPUser.cpp
        ${RELAY}/User.cpp
    INCLUDES
        -I${RELAY}
    LIBS
        ${DF_C6ROOT}/usr/lib/gcc/x86_64-redhat-linux/4.4.4/32/libstdc++.a
        ${DF_C6ROOT}/usr/lib/gcc/x86_64-redhat-linux/4.4.4/32/libgcc_eh.a
        ${DF_C5R52I}/usr/lib/gcc/i386-redhat-linux/4.1.1/libstdc++.a
        ${DF_C5R52T}/usr/lib/gcc/x86_64-redhat-linux/4.1.1/32/libgcc.a
        ${DF_C5R52T}/usr/lib/gcc/x86_64-redhat-linux/4.1.1/32/libgcc_eh.a
        -lpthread -ldl -lm
    LINK_FLAGS
        ${_RELAY_LINK_FLAGS}
    SRC_OPTS
        ${RELAY}/TickLog.cpp|-mpreferred-stack-boundary=2
)

# C6 组：cc1plus 4.4.6-3（-B）+ gnu++0x + RELAY_USERPOOL_C6（仅作用于 C6 源文件）
if(remake_verify)
    target_compile_options(relay PRIVATE -B ${DF_CC1P446}/ -std=gnu++0x -DRELAY_USERPOOL_C6)
else()
    target_compile_options(relay PRIVATE -DRELAY_USERPOOL_C6)
endif()

# Migration: the ordered SOURCES list already matches the old relink order.
# Let CMake map object paths after relocation; don't guess an absolute path
# under CMAKE_BINARY_DIR for a target now defined in a nested source directory.

if(NOT remake_verify AND TARGET relay)
    get_target_property(_rednf_libs relay LINK_LIBRARIES)
    if(_rednf_libs)
        list(TRANSFORM _rednf_libs REPLACE "[^;]*zlib32/lib/libz\\.a" "-lz")
        set_property(TARGET relay PROPERTY LINK_LIBRARIES "${_rednf_libs}")
    endif()
endif()
