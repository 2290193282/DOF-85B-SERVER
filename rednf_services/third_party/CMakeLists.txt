# Source lists and archive order originate in remake/source/cmake/third_party.
# This migration only needs MySQL Connector/C and yaSSL; it has no network,
# FreeType, GeoIP, installation or server-starting steps.
cmake_minimum_required(VERSION 3.18)
project(RednfServiceDependencies NONE)

get_filename_component(REDNF_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(REDNF_SHARED_ROOT "${REDNF_PROJECT_ROOT}/rednf_shared/source" CACHE PATH "Migrated shared source tree")
set(REDNF_DEPENDENCY_BUILD "${CMAKE_BINARY_DIR}/dependencies" CACHE PATH "Shared dependency output tree")
set(DF_TC_ROOT "${REDNF_PROJECT_ROOT}/rednf_shared/toolchains" CACHE PATH "Prepared historical toolchain root")
option(remake_verify "Use historical GCC 4.x compiler and headers" OFF)
foreach(_path REDNF_SHARED_ROOT REDNF_DEPENDENCY_BUILD DF_TC_ROOT)
    get_filename_component(${_path} "${${_path}}" ABSOLUTE)
endforeach()

set(DNF_MYSQL "${REDNF_SHARED_ROOT}/Library3rd/MySQL")
set(DNF_YASSL "${DNF_MYSQL}/extlib/yassl")
if(NOT EXISTS "${DNF_MYSQL}/include/mysql.h")
    message(FATAL_ERROR "Missing local MySQL source: ${DNF_MYSQL}")
endif()
find_program(DNF_HOST_AR NAMES ar)
if(NOT DNF_HOST_AR)
    message(FATAL_ERROR "Host ar is required to build the dependency archives")
endif()

if(remake_verify)
    set(DNF_C6 "${DF_TC_ROOT}/c6root")
    set(DNF_CC "${DNF_C6}/usr/bin/gcc")
    set(DNF_CXX "${DNF_C6}/usr/bin/g++")
    foreach(_compiler DNF_CC DNF_CXX)
        if(NOT EXISTS "${${_compiler}}")
            message(FATAL_ERROR "Missing historical compiler: ${${_compiler}}. Prepare DF_TC_ROOT locally first.")
        endif()
    endforeach()
    set(DNF_COMPILER_ENV "${CMAKE_COMMAND}" -E env
        "GCC_EXEC_PREFIX=${DNF_C6}/usr/libexec/gcc/"
        "LD_LIBRARY_PATH=${DNF_C6}/usr/lib64:${DNF_C6}/usr/lib")
    set(DNF_HEADER_FLAGS -nostdinc
        -isystem "${DNF_C6}/usr/lib/gcc/x86_64-redhat-linux/4.4.7/include"
        -isystem "${DNF_C6}/usr/lib/gcc/x86_64-redhat-linux/4.4.7/include-fixed"
        -isystem "${DNF_C6}/usr/include")
else()
    find_program(DNF_CC NAMES gcc)
    find_program(DNF_CXX NAMES g++)
    if(NOT DNF_CC OR NOT DNF_CXX)
        message(FATAL_ERROR "Modern dependency builds require host gcc and g++ with 32-bit headers/libraries")
    endif()
    set(DNF_COMPILER_ENV "")
    set(DNF_HEADER_FLAGS "")
endif()

set(MC_OUT "${REDNF_DEPENDENCY_BUILD}/manager/mysqlclient")
set(MC_LIBMYSQL client.c errmsg.c get_password.c libmysql.c my_time.c net_serv.c pack.c password.c)
set(MC_MYSYS
    array.c charset-def.c charset.c checksum.c default.c default_modify.c errors.c hash.c list.c md5.c
    mf_brkhant.c mf_cache.c mf_dirname.c mf_fn_ext.c mf_format.c mf_getdate.c mf_iocache.c mf_iocache2.c
    mf_keycache.c my_safehash.c mf_keycaches.c mf_loadpath.c mf_pack.c mf_path.c mf_qsort.c mf_qsort2.c
    mf_radix.c mf_same.c mf_sort.c mf_soundex.c mf_strip.c mf_arr_appstr.c mf_tempdir.c mf_tempfile.c
    mf_unixpath.c mf_wcomp.c mf_wfile.c mulalloc.c my_access.c my_aes.c my_alarm.c my_alloc.c my_append.c
    my_bit.c my_bitmap.c my_chmod.c my_chsize.c my_clock.c my_compress.c my_conio.c my_copy.c my_create.c
    my_delete.c my_div.c my_error.c my_file.c my_fopen.c my_fstream.c my_gethostbyname.c my_gethwaddr.c
    my_getopt.c my_getsystime.c my_getwd.c my_init.c my_lib.c my_lock.c my_lockmem.c my_malloc.c my_messnc.c
    my_dup.c my_mkdir.c my_mmap.c my_net.c my_once.c my_open.c my_pread.c my_pthread.c my_quick.c my_read.c
    my_realloc.c my_redel.c my_rename.c my_seek.c my_sleep.c my_static.c my_symlink.c my_symlink2.c my_sync.c
    my_thr_init.c my_wincond.c my_winerr.c my_winfile.c my_windac.c my_winthread.c my_write.c ptr_cmp.c
    queues.c stacktrace.c rijndael.c safemalloc.c sha1.c string.c thr_alarm.c thr_lock.c thr_mutex.c
    thr_rwlock.c tree.c typelib.c my_vle.c base64.c my_memmem.c my_getpagesize.c lf_alloc-pin.c lf_dynarray.c
    lf_hash.c my_atomic.c my_getncpus.c my_rnd.c my_uuid.c wqueue.c waiting_threads.c my_port.c)
set(MC_STRINGS
    bchange.c bcmp.c bfill.c bmove512.c bmove_upp.c ctype-big5.c ctype-bin.c ctype-cp932.c ctype-czech.c
    ctype-euc_kr.c ctype-eucjpms.c ctype-extra.c ctype-gb2312.c ctype-gbk.c ctype-latin1.c ctype-mb.c
    ctype-simple.c ctype-sjis.c ctype-tis620.c ctype-uca.c ctype-ucs2.c ctype-ujis.c ctype-utf8.c
    ctype-win1250ch.c ctype.c decimal.c int2str.c is_prefix.c llstr.c longlong2str.c my_strtoll10.c
    my_vsnprintf.c r_strinstr.c str2int.c str_alloc.c strcend.c strend.c strfill.c strmake.c strmov.c
    strnmov.c strtol.c strtoll.c strtoul.c strtoull.c strxmov.c strxnmov.c xml.c dtoa.c my_strchr.c
    strcont.c strinstr.c strnlen.c strappend.c)
set(MC_VIO vio.c viosocket.c viossl.c viosslfactories.c)
set(MC_ZLIB adler32.c compress.c crc32.c deflate.c gzio.c infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)
set(MC_DBUG dbug.c)

set(MC_SRCS "")
foreach(_group LIBMYSQL MYSYS STRINGS VIO ZLIB DBUG)
    if(_group STREQUAL "ZLIB")
        set(_source_dir "${DNF_MYSQL}/extlib/zlib")
    elseif(_group STREQUAL "DBUG")
        set(_source_dir "${DNF_MYSQL}/extlib/dbug")
    else()
        string(TOLOWER "${_group}" _subdirectory)
        set(_source_dir "${DNF_MYSQL}/${_subdirectory}")
    endif()
    foreach(_file IN LISTS MC_${_group})
        list(APPEND MC_SRCS "${_source_dir}/${_file}")
    endforeach()
endforeach()

set(MC_FLAGS -m32 -O2 -fPIC -DNDEBUG -DDBUG_OFF -DHAVE_YASSL -DYASSL_PURE_C -DHAVE_OPENSSL
    ${DNF_HEADER_FLAGS}
    "-I${DNF_MYSQL}/include" "-I${DNF_MYSQL}/mysys" "-I${DNF_MYSQL}/strings"
    "-I${DNF_YASSL}/include" "-I${DNF_YASSL}/taocrypt/include"
    "-I${DNF_YASSL}/taocrypt/mySTL" "-I${DNF_MYSQL}/extlib/zlib")
if(NOT remake_verify)
    # Connector/C predates the GCC 10 change to -fno-common and modern default C standards.
    list(APPEND MC_FLAGS -std=gnu89 -fcommon)
endif()

set(YS_OUT "${REDNF_DEPENDENCY_BUILD}/manager/yassl")
set(YS_TAOCRYPT aes aestables algebra arc4 asn coding des dh dsa file hash integer md2 md4 md5 misc
    random ripemd rsa sha block_instnt)
set(YS_CORE buffer cert_wrapper crypto_wrapper handshake lock log socket_wrapper ssl timer
    yassl_error yassl_imp yassl_int)
set(YS_FLAGS -m32 -O3 -fPIC -DNDEBUG -std=gnu++98 -DHAVE_CONFIG_H -DYASSL_PREFIX -D_LIB
    -DHAVE_YASSL -DYASSL_PURE_C -DHAVE_OPENSSL ${DNF_HEADER_FLAGS}
    "-I${DNF_YASSL}/include" "-I${DNF_YASSL}/taocrypt/include" "-I${DNF_YASSL}/taocrypt/mySTL")
if(NOT remake_verify)
    list(APPEND YS_FLAGS -D_GLIBCXX_USE_CXX11_ABI=0)
endif()

# Refresh the shared signature on every build, including when two previously
# configured projects share an output tree and alternate modern/verify builds.
# copy_if_different keeps same-profile incremental builds inexpensive.
set(_profile_signature "${CMAKE_CURRENT_BINARY_DIR}/dependency-build-signature.txt")
set(_signature "${REDNF_DEPENDENCY_BUILD}/dependency-build-signature.txt")
file(GENERATE OUTPUT "${_profile_signature}" CONTENT
    "verify=${remake_verify}\ncc=${DNF_CC}\ncxx=${DNF_CXX}\nmc=${MC_FLAGS}\nys=${YS_FLAGS}\n")
add_custom_target(dependency_profile_signature
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${REDNF_DEPENDENCY_BUILD}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_profile_signature}" "${_signature}"
    BYPRODUCTS "${_signature}"
    DEPENDS "${_profile_signature}"
    VERBATIM)
file(GLOB_RECURSE _headers CONFIGURE_DEPENDS "${DNF_MYSQL}/*.h" "${DNF_MYSQL}/*.hpp")

set(MC_OBJS "")
foreach(_src IN LISTS MC_SRCS)
    if(NOT EXISTS "${_src}")
        message(FATAL_ERROR "Missing local dependency source: ${_src}")
    endif()
    get_filename_component(_base "${_src}" NAME_WE)
    set(_obj "${MC_OUT}/${_base}.o")
    add_custom_command(OUTPUT "${_obj}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${MC_OUT}"
        COMMAND ${DNF_COMPILER_ENV} "${DNF_CC}" ${MC_FLAGS} -c "${_src}" -o "${_obj}"
        DEPENDS "${_src}" "${_signature}" ${_headers}
        COMMENT "CC mysqlclient/${_base}.c" VERBATIM)
    list(APPEND MC_OBJS "${_obj}")
endforeach()
set(MC_OBJS_ORDERED ${MC_OBJS})
list(SORT MC_OBJS_ORDERED)
add_custom_command(OUTPUT "${MC_OUT}/libmysqlclient.a"
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${MC_OUT}/libmysqlclient.a"
    COMMAND "${DNF_HOST_AR}" rcs "${MC_OUT}/libmysqlclient.a" ${MC_OBJS_ORDERED}
    DEPENDS ${MC_OBJS} COMMENT "AR libmysqlclient.a" VERBATIM)
add_custom_target(mysqlclient ALL DEPENDS "${MC_OUT}/libmysqlclient.a")

set(YS_OBJS "")
foreach(_group TAOCRYPT CORE)
    if(_group STREQUAL "TAOCRYPT")
        set(_source_dir "${DNF_YASSL}/taocrypt/src")
        set(_prefix taocrypt)
    else()
        set(_source_dir "${DNF_YASSL}/src")
        set(_prefix yassl)
    endif()
    foreach(_file IN LISTS YS_${_group})
        set(_src "${_source_dir}/${_file}.cpp")
        if(NOT EXISTS "${_src}")
            message(FATAL_ERROR "Missing local dependency source: ${_src}")
        endif()
        set(_obj "${YS_OUT}/obj/${_prefix}_${_file}.o")
        add_custom_command(OUTPUT "${_obj}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${YS_OUT}/obj"
            COMMAND ${DNF_COMPILER_ENV} "${DNF_CXX}" ${YS_FLAGS} -c "${_src}" -o "${_obj}"
            DEPENDS "${_src}" "${_signature}" ${_headers}
            COMMENT "CXX ${_prefix}_${_file}.o" VERBATIM)
        list(APPEND YS_OBJS "${_obj}")
    endforeach()
endforeach()
add_custom_command(OUTPUT "${YS_OUT}/libyassl.a"
    COMMAND "${CMAKE_COMMAND}" -E rm -f "${YS_OUT}/libyassl.a"
    COMMAND "${DNF_HOST_AR}" rcs "${YS_OUT}/libyassl.a" ${YS_OBJS}
    DEPENDS ${YS_OBJS} COMMENT "AR libyassl.a" VERBATIM)
add_custom_target(yassl ALL DEPENDS "${YS_OUT}/libyassl.a")
add_dependencies(mysqlclient dependency_profile_signature)
add_dependencies(yassl dependency_profile_signature)
add_custom_target(third_party ALL)
add_dependencies(third_party mysqlclient yassl)
