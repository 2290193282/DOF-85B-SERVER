#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd -W)
case_root="${DNF_SDK_BUILD_ROOT:-$root/work/native-all-services-20261015}"
tool="$case_root/toolchain/mingw32/bin"
export PATH="$(cygpath -u "$case_root/dependencies/full-perl/usr/bin"):$(cygpath -u "$case_root/build-tools"):$(cygpath -u "$tool"):$PATH"
export CC="$tool/gcc.exe" AR="$tool/ar.exe" RANLIB="$tool/ranlib.exe"
export PERL5LIB="$(cygpath -u "$case_root/dependencies/full-perl/usr/lib/perl5/core_perl"):$(cygpath -u "$case_root/dependencies/full-perl/usr/share/perl5/core_perl")"
source_dir="$case_root/dependencies/openssl-3.5.9.tar.gz.source/openssl-3.5.9"
build_dir="$case_root/build-openssl"
mkdir -p "$build_dir"
cd "$build_dir"
if [ ! -f Makefile ] || [ "${DNF_OPENSSL_CLEAN:-0}" = 1 ]; then
    perl "$source_dir/Configure" mingw no-asm no-tests shared \
        --prefix="$case_root/openssl32" --openssldir="$case_root/openssl32/ssl" \
        -O2 -D_USE_32BIT_TIME_T=1
fi
if [ "${DNF_OPENSSL_CLEAN:-0}" = 1 ]; then make clean; fi
make -j6
make install_sw
