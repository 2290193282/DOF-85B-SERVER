#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd -W)
case_root="${DNF_SDK_BUILD_ROOT:-$root/work/native-all-services-20261015}"
source_dir="$case_root/cxx-source"
build_dir="$case_root/build-cxx-sysv-short"
prefix="$case_root/cxx-sysv"
tool="$case_root/toolchain/mingw32/bin"
mkdir -p "$case_root/build-tools"
if [ ! -f "$case_root/build-tools/make.exe" ]; then
    echo 'Missing verified MSYS make.exe in build-tools; native mingw32-make is incompatible with this configure build.' >&2
    exit 1
fi
export PATH="$(cygpath -u "$case_root/build-tools"):$(cygpath -u "$tool"):$PATH"
export SHELL='C:/PROGRA~1/Git/bin/bash.exe'
export MAKE="$(cygpath -u "$case_root/build-tools/make.exe")"
export CC="$tool/gcc.exe" CXX="$tool/g++.exe" AR="$tool/ar.exe" RANLIB="$tool/ranlib.exe" NM="$tool/nm.exe" STRIP="$tool/strip.exe"
export CFLAGS='-O2 -mabi=sysv -D_USE_32BIT_TIME_T=1'
export CXXFLAGS='-O2 -std=gnu++11 -mabi=sysv -nostdinc++ -D_USE_32BIT_TIME_T=1 -Wno-deprecated-declarations'
mkdir -p "$build_dir" "$prefix"
# Prepare the work copy before configure/thread probing so a fresh work tree
# receives gthr-default.h as well as the Linux i386 stream ABI patches.
python "$root/native/game-dependencies/runtime/patch_runtime.py" "$source_dir"
cd "$build_dir"
if [ ! -f Makefile ]; then
    bash "$source_dir/libstdc++-v3/configure" --srcdir="$source_dir/libstdc++-v3" \
        --build=x86_64-pc-msys --host=i686-w64-mingw32 --target=i686-w64-mingw32 \
        --prefix="$prefix" --disable-multilib --disable-nls --disable-libstdcxx-pch \
        --enable-threads=posix --disable-symvers --enable-shared --enable-static \
        --disable-dependency-tracking
elif [ ! -f config.h ]; then
    bash ./config.status
fi
printf '#include "gthr.h"\n#ifndef __GTHREADS_CXX0X\n#error missing C++ threads\n#endif\nint main(){__gthread_mutex_t m;__GTHREAD_MUTEX_INIT_FUNCTION(&m);return __gthread_mutex_lock(&m)||__gthread_mutex_unlock(&m);}\n' > thread_probe.cpp
"$CXX" -std=gnu++11 -mabi=sysv -nostdinc++ -I"$source_dir/libgcc" -DSUPPORTS_WEAK -DGTHREAD_USE_WEAK -D_GTHREAD_USE_MUTEX_TIMEDLOCK=1 thread_probe.cpp -o thread_probe.exe
./thread_probe.exe
python "$root/native/game-dependencies/runtime/patch_runtime.py" "$source_dir" --build "$build_dir"
for directory in include libsupc++ src/c++98 src/c++11; do
    "$MAKE" -C "$directory" -j8 MAKE="$MAKE" SHELL="$SHELL" CXXFLAGS="$CXXFLAGS" all
done
"$MAKE" -C src -j8 MAKE="$MAKE" SHELL="$SHELL" CXXFLAGS="$CXXFLAGS" libstdc++.la
"$MAKE" -C include MAKE="$MAKE" SHELL="$SHELL" CXXFLAGS="$CXXFLAGS" install
"$MAKE" -C libsupc++ MAKE="$MAKE" SHELL="$SHELL" CXXFLAGS="$CXXFLAGS" install
"$MAKE" -C src MAKE="$MAKE" SHELL="$SHELL" CXXFLAGS="$CXXFLAGS" install-toolexeclibLTLIBRARIES
