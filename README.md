# DNF 150513 服务端源码工程（Linux / Windows）

本仓库为 **DNF 150513**全套服务端源码与双平台构建工程，覆盖全部 **17 个服务程序**、跨平台兼容层、原生 Windows 依赖构建以及数据库部署工具。

> **版本与协议边界（150513）**
>
> - **目标版本**：严格面向 **150513** 客户端、对应85B NKPI 格式 `Script.pvf`、数据库表结构与运行时状态机.
> - **核心数值布局**（唯一定义见 [`df_game_r/common/config.h`](df_game_r/common/config.h)）：
>   - 角色等级上限：`85`（`kCharacterLevelMaximum = 85`）
>   - 职业总数：`13`（含黑暗武士、缔造者、女鬼剑 `at_swordman`、守护者 `knight`）
>   - 装备品级：`7` 档（含传说 `kEquipmentRarityLegendary = 6`）
>   - 装备槽位：`30` 类（原生包含槽位 `10` 武器装扮 `kEquipmentTypeWeaponAvatar = 10`）
>   - 背包与时装：主背包 `352` 格（主包 `289` + 徽章/宝石扩展 `63`），时装栏 `105` 基础 + `105` 扩展（最高 `210` 格），宠物栏 `242` 格，仓库 `152` 格
> - **区域与字符编码**（见 [`df_game_r/common/config/pvf_region_profile.cpp`](df_game_r/common/config/pvf_region_profile.cpp) 与 [`df_game_r/common/types/code_page.cpp`](df_game_r/common/types/code_page.cpp)）：
>   - 固定配置 `pvf_profile = chn`、`etc_parameter_nation_code = 1`
>   - 客户端与 PVF 脚本编码固定 `GBK`（CP936），数据库内部编码固定 `UTF-8`
> - **单版本协议枚举**：客户端 CMD / NOTI 编号直接使用 [`df_game_r/infra/network/packet/PacketEnum.h`](df_game_r/infra/network/packet/PacketEnum.h)，不引入双协议分支或编号映射层。

---

## 目录

- [1. 仓库结构与服务总览](#1-仓库结构与服务总览)
- [2. Linux 编译教程](#2-linux-编译教程)
  - [2.1 系统与 32 位基础依赖](#21-系统与-32-位基础依赖)
  - [2.2 准备 GCC 4.9、Boost 1.48 与 32 位动态库](#22-准备-gcc-49boost-148-与-32-位动态库)
  - [2.3 编译游戏主服 `df_game_r`](#23-编译游戏主服-df_game_r)
  - [2.4 编译 `df_bridge_r` 与 `df_channel_r`](#24-编译-df_bridge_r-与-df_channel_r)
  - [2.5 编译 11 个辅助服务（`rednf_services`）](#25-编译-11-个辅助服务rednf_services)
  - [2.6 安全服务加密库（`secsvr`）](#26-安全服务加密库secsvr)
- [3. Windows 编译教程](#3-windows-编译教程)
  - [3.1 工具链与第三方依赖准备](#31-工具链与第三方依赖准备)
  - [3.2 编译原生 x64 服务（Channel / Bridge / STUN）](#32-编译原生-x64-服务channel--bridge--stun)
  - [3.3 构建 i386 SysV C++ 运行库、OpenSSL 与 Game 依赖 DLL](#33-构建-i386-sysv-c-运行库openssl-与-game-依赖-dll)
  - [3.4 编译 10 个辅助服务与 3 个安全服务（i686 MinGW）](#34-编译-10-个辅助服务与-3-个安全服务i686-mingw)
  - [3.5 编译游戏主服 `df_game_r.exe`（i686 MinGW）](#35-编译游戏主服-df_game_rexei686-mingw)
  - [3.6 编译数据库与环境管理工具 `DatabaseSetup.exe`](#36-编译数据库与环境管理工具-databasesetupexe)
- [4. 环境搭建教程](#4-环境搭建教程)
  - [4.1 服务端运行目录规划](#41-服务端运行目录规划)
  - [4.2 数据库环境搭建（MySQL）](#42-数据库环境搭建mysql)
  - [4.3 150513 核心资源与服务配置](#43-150513-核心资源与服务配置)
  - [4.4 运行时动态库部署](#44-运行时动态库部署)
  - [4.5 服务启动顺序、启停命令与调试](#45-服务启动顺序启停命令与调试)
- [5. 常见问题排查](#5-常见问题排查)
- [6. 开发规范与仓库文档索引](#6-开发规范与仓库文档索引)

---

## 1. 仓库结构与服务总览

### 1.1 全部 17 个服务程序矩阵

| 分类 | 目录 | 程序名 | 职责 | MySQL 依赖 | Linux 构建入口（ABI） | Windows 构建入口（ABI） |
|---|---|---|---|---|---|---|
| 核心 | `df_game_r/` | `df_game_r` | 游戏逻辑主服（2,700 个 `.cpp`） | 是 | 根目录 [`Makefile`](Makefile)（i386） | [`native/game/CMakeLists.txt`](native/game/CMakeLists.txt)（i686 MinGW + SysV） |
| 核心 | `df_bridge_r/` | `df_bridge_r` | 频道桥接、`d_channel` 热更与转发 | 是（`d_channel`） | [`df_bridge_r/Makefile`](df_bridge_r/Makefile) / CMake（i386/x64） | [`native/CMakeLists.txt`](native/CMakeLists.txt)（MSVC x64） |
| 核心 | `df_channel_r/` | `df_channel_r` | 频道列表与消息 17/18 下发 | 否 | [`df_channel_r/Makefile`](df_channel_r/Makefile) / CMake（i386/x64） | [`native/CMakeLists.txt`](native/CMakeLists.txt)（MSVC x64） |
| 辅助 | `df_stun_r/` | `df_stun_r` | P2P NAT 穿透（STUN） | 否 | [`rednf_services/`](rednf_services/CMakeLists.txt) / [`native/`](native/CMakeLists.txt)（x86_64） | [`native/CMakeLists.txt`](native/CMakeLists.txt)（MSVC x64） |
| 辅助 | `df_relay_r/` | `df_relay_r` | P2P 流量中继 | 否 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_auction_r/` | `df_auction_r` | 金币拍卖行 | 是 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_point_r/` | `df_point_r` | 点券拍卖行（`POINT_SERVER`） | 是 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_coserver_r/` | `df_coserver_r` | 重复登录协调 | 否 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_dbmw_r/` | `df_dbmw_r` | 数据中间层（guild / mnt / stat 共用） | 是 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_guild_r/` | `df_guild_r` | 公会服务 | 否（经 DBMW） | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_manager_r/` | `df_manager_r` | 区服管理服务 | 是 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_monitor_r/` | `df_monitor_r` | 监控与登录心跳服务 | 否（经 DBMW） | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_statics_r/` | `df_statics_r` | 数据统计服务 | 否（经 DBMW） | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 辅助 | `df_community_r/` | `df_community_r` | 社交/好友服务 | 否 | [`rednf_services/`](rednf_services/CMakeLists.txt)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 安全 | `df_gunnersvr_r/` | `gunnersvr` | 反作弊安全服务 | 是 | 见 [`rednf_shared/secsvr/`](rednf_shared/secsvr/UPSTREAM_README.md)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 安全 | `df_zergsvr_r/` | `zergsvr` | 反作弊安全服务 | 是 | 见 [`rednf_shared/secsvr/`](rednf_shared/secsvr/UPSTREAM_README.md)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |
| 安全 | `df_secagent_r/` | `secagent` | 反作弊安全代理 | 是 | 见 [`rednf_shared/secsvr/`](rednf_shared/secsvr/UPSTREAM_README.md)（i386） | [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt)（i686 MinGW） |

### 1.2 支撑目录与游戏主服模块划分

| 路径 | 职责说明 |
|---|---|
| `platform/` | 跨平台封装层：`include/dnf/platform/`（网络、文件、Windows 服务托管）、`legacy/windows/`（POSIX/epoll/SysV IPC/dlfcn/MySQL 兼容层）、`third_party/wepoll/`。 |
| `native/` | Windows 原生构建总控：`CMakeLists.txt`（Channel/Bridge/STUN）、`legacy/`（10 辅助 + 3 安全）、`game/`（Game 主服）、`game-dependencies/`（i386 DLL 与 TSS 适配层）、`database-setup/`（.NET 9 数据库与环境部署器）。 |
| `rednf_services/` | Linux 下 11 个辅助服务的统一 CMake 入口、共享 `libmysqlclient.a`/`libyassl.a` 构建以及编码片段 [`config/charset-cn.fragment.xml`](rednf_services/config/charset-cn.fragment.xml)。 |
| `rednf_shared/` | 11 辅助服务与 3 安全服务的共享源码、内置 Boost 1.48 头文件、MySQL 源码、`secsvr/tencrypt_new` 加密库及历史工具链引导脚本 [`toolchains/bootstrap.sh`](rednf_shared/toolchains/bootstrap.sh)。 |
| `Makefile` / `manifest_{A,B,C}.mk` | `df_game_r` 的 Linux 构建规则与 2,700 个正式翻译单元所有权清单（新增 `.cpp` 必须登记且只能归属单一清单）。 |
| `df_game_r/entry/` & `core/` & `runtime/` | `main`、配置加载、进程生命周期、日志、定时器、主循环与优雅停机。 |
| `df_game_r/common/` | 150513 全局配置常量（`config.h`）、`CodePage`、`PvfRegionProfile` 与共享管理器 ABI。 |
| `df_game_r/infra/` | 网络封包与 `PacketEnum.h`、加密算法、安全策略、动态库 ABI 适配（`antibot_adapter.cpp`）。 |
| `df_game_r/old_data/` | PVF/RDAR 导入器（`PVF/`）、MySQL/DBTask 持久化（`db/`）、登录（`Login/`）、频道代理（`channel/`）。 |
| `df_game_r/old_game/` | 玩家会话（`player/`）、世界城镇（`world/`）、背包/装备/拍卖/邮件（`economy/`）、任务/技能（`progression/`）、组队/公会（`social/`）、副本（`dungeon/`）、PvP（`pvp/`）、活动（`activity/`）、时装/宠物（`appearance/`）、GM（`gm/`）。 |

---

## 2. Linux 编译教程

### 2.1 系统与 32 位基础依赖

构建机可使用 64 位 Linux（x86_64），但绝大多数服务输出为 **ELF32 i386**（仅 `df_stun_r` 为 64 位），因此必须具备完整的 32 位编译与链接库。**不可通过去掉 `-m32` 或把 64 位 `.so` 软链接为 32 位库名绕过 ABI 检查。**

**CentOS 6 / 7（推荐生产匹配环境，CentOS 6 需配置可信 Vault 镜像）**：

```bash
yum groupinstall -y "Development Tools"
yum install -y \
  git make cmake3 autoconf automake libtool tar xz bzip2 patch gdb python3 \
  glibc-devel.i686 libgcc.i686 libstdc++.i686 libstdc++-devel.i686 \
  zlib-devel.i686 openssl-devel.i686 mysql-devel.i686 \
  GeoIP.i686 GeoIP-devel.i686
```

**Ubuntu / Debian（现代路线快速开发/测试，建议 20.04 / 22.04 / 24.04）**：

```bash
sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install -y \
  build-essential gcc-multilib g++-multilib cmake ninja-build git gdb python3 \
  zlib1g-dev:i386 libssl-dev:i386 libgeoip-dev:i386 default-libmysqlclient-dev
```

> **注意**：在现代 Ubuntu/Debian 上使用宿主高版本 GCC 编译出的服务会依赖宿主高版本 `glibc`（例如 `GLIBC_2.34+`），无法直接拷贝到 CentOS 6/7 运行；若目标机为 CentOS 6/7，请使用同代系统构建或启用历史工具链模式（`-Dremake_verify=ON`）。

---

### 2.2 准备 GCC 4.9、Boost 1.48 与 32 位动态库

`df_game_r` 的固定 ABI 为 **GCC/G++ 4.9.x + GNU C++11 + Boost 1.48.0 + ELF32 `libmysqlclient.so.18`**。

#### 1) 安装并验证 GCC 4.9（推荐路径 `/opt/gcc-4.9`）

```bash
# 若已安装先检查版本
/opt/gcc-4.9/bin/g++ --version

# 若未安装，从经过校验的 gcc-4.9.4.tar.xz 源码构建
tar xf gcc-4.9.4.tar.xz
cd gcc-4.9.4
./contrib/download_prerequisites
mkdir build && cd build
../configure \
  --prefix=/opt/gcc-4.9 \
  --enable-languages=c,c++ \
  --enable-multilib \
  --disable-bootstrap
make -j$(nproc)
make install
```

验证 32 位 C++11 输出：

```bash
cat >/tmp/check_gcc49.cpp <<'EOF'
#include <iostream>
int main() { std::cout << sizeof(void*) << "\n"; }
EOF
/opt/gcc-4.9/bin/g++ -m32 -std=gnu++11 /tmp/check_gcc49.cpp -o /tmp/check_gcc49
/tmp/check_gcc49       # 必须输出 4
file /tmp/check_gcc49  # 必须显示 ELF 32-bit
```

#### 2) 准备 Boost 1.48.0

根目录 [`Makefile`](Makefile) 默认引用 `/opt/boost_1_48_0`。本仓库已内置完整的 Boost 1.48.0 头文件（`rednf_shared/source/Library3rd/Boost/Include`），二选一即可：

```bash
# 方式 A：直接软链仓库内置的 Boost 1.48 头文件（最快捷）
sudo ln -sfn "$(pwd)/rednf_shared/source/Library3rd/Boost/Include" /opt/boost_1_48_0

# 方式 B：解压官方源码包到 /opt/boost_1_48_0
# cd /opt && tar xf boost_1_48_0.tar.bz2

# 验证版本必须为 1_48
grep BOOST_LIB_VERSION /opt/boost_1_48_0/boost/version.hpp
```

> 不要随意替换为新版 Boost，否则会改变对象内存布局。

#### 3) 准备 32 位 MySQL 5.5 客户端库包

将同批次、匹配 ABI 的 3 个 ELF32 库统一放置到 `/home/neople/game/lib/mysql32/`：

```text
/home/neople/game/lib/mysql32/
├── libmysqlclient.so.18
├── libssl.so.1.0.0
└── libcrypto.so.1.0.0
```

校验位数与 SONAME：

```bash
file -L /home/neople/game/lib/mysql32/libmysqlclient.so.18 \
        /home/neople/game/lib/mysql32/libssl.so.1.0.0 \
        /home/neople/game/lib/mysql32/libcrypto.so.1.0.0
readelf -d /home/neople/game/lib/mysql32/libmysqlclient.so.18 | grep SONAME
```

三者均必须为 `ELF 32-bit`、`Intel 80386`，且 MySQL 客户端 SONAME 为 `libmysqlclient.so.18`。

#### 4) 准备 32 位 `libnxencryption.so`

可直接从现有运行环境拷贝 `/home/neople/game/libnxencryption.so`，也可用本仓库 [`native/game-dependencies/`](native/game-dependencies/CMakeLists.txt) 源码构建：

```bash
cmake -S native/game-dependencies -B build-linux-nx \
  -DCMAKE_C_COMPILER=/opt/gcc-4.9/bin/gcc \
  -DCMAKE_CXX_COMPILER=/opt/gcc-4.9/bin/g++ \
  -DCMAKE_C_FLAGS="-m32" \
  -DCMAKE_CXX_FLAGS="-m32" \
  -DCMAKE_ASM_FLAGS="-m32" \
  -DCMAKE_SHARED_LINKER_FLAGS="-m32"
cmake --build build-linux-nx --target nxencryption
file build-linux-nx/libnxencryption.so
sudo mkdir -p /home/neople/game
sudo cp build-linux-nx/libnxencryption.so /home/neople/game/
```

---

### 2.3 编译游戏主服 `df_game_r`

在仓库根目录执行：

```bash
export PATH=/opt/gcc-4.9/bin:$PATH
export MYSQLCLIENT_LIB_DIR=/home/neople/game/lib/mysql32
export LD_LIBRARY_PATH=/opt/gcc-4.9/lib:/home/neople/game:/home/neople/game/lib:/home/neople/game/lib/mysql32:/usr/lib:/lib:$LD_LIBRARY_PATH

# 1. 清理旧产物（首次或全量发布构建建议执行）
make clean

# 2. 编译 manifest_A / B / C 中全部 2,700 个翻译单元并生成对象响应文件
make -j$(nproc) restored_objects
make build/df_game_r.objects.rsp
```

#### 链接生成诊断版与发行版

- **方式 A：独立仓库直接链接（不依赖外部 `tools/` 审计脚本）**

  ```bash
  MYSQL_DIR=/home/neople/game/lib/mysql32

  /opt/gcc-4.9/bin/g++ -m32 \
    -Wl,-rpath,/home/neople/game/lib/mysql32:/opt/lampp/lib \
    -Wl,-rpath,"$MYSQL_DIR" \
    -o build/df_game_r \
    @build/df_game_r.objects.rsp \
    "$MYSQL_DIR/libmysqlclient.so.18" \
    "$MYSQL_DIR/libssl.so.1.0.0" \
    "$MYSQL_DIR/libcrypto.so.1.0.0" \
    -Wl,-rpath-link,"$MYSQL_DIR" \
    -L/home/neople/game -L/home/neople/game/lib -L/opt/lampp/lib -L/usr/lib -L/lib \
    -ldl -lpthread -lrt -lz -l:libGeoIP.so.1 -lnxencryption

  # 从同一成功链接产物剥离调试符号得到发行版
  cp build/df_game_r build/df_game_r.release
  strip --strip-debug --strip-unneeded build/df_game_r.release
  ```

- **方式 B：若工作区附带完整 CI `tools/` 门禁脚本**（`tools/audit_*.py` 与 `tools/find_mysqlclient_elf32.sh`）

  ```bash
  make audit_static
  make -j$(nproc) link_probe
  make release
  ```

#### 常用开发期命令与产物验收

```bash
# 查看 2,700 个 .o 的实时编译进度
watch -n 2 'pgrep -af "make|g\+\+"; find df_game_r -name "*.o" 2>/dev/null | wc -l'

# 开发期快速错误探针（提交发布前仍需完整干净构建）
make -k -j$(nproc) CXXFLAGS='-m32 -O0 -g0 -pipe -std=gnu++11 -w' restored_objects

# 验收产物：确认 ELF32 i386、无缺失依赖、无 wrong ELF class
file build/df_game_r build/df_game_r.release
readelf -h build/df_game_r | grep -E 'Class|Machine'
readelf -d build/df_game_r | grep NEEDED
ldd build/df_game_r
```

---

### 2.4 编译 `df_bridge_r` 与 `df_channel_r`

#### 方式 A：GCC 4.9 目标环境（32 位，推荐用于 CentOS 6/7 部署）

```bash
# 1) 编译 df_bridge_r（启用 MySQL 生产支持，头文件可直接复用仓库内 mysql55_abi）
cd df_bridge_r
make clean
make -j$(nproc) test
make production \
  MYSQL_CPPFLAGS="-I$(pwd)/../df_game_r/third_party/mysql55_abi" \
  MYSQL_LDFLAGS="-m32 -L/home/neople/game/lib/mysql32 -Wl,-rpath,/home/neople/game/lib/mysql32"
file build-gcc49/df_bridge_r
ldd build-gcc49/df_bridge_r

# 2) 编译 df_channel_r（需要 32 位 libcrypto 与 libz）
cd ../df_channel_r
make clean all \
  LDFLAGS="-m32 -L/home/neople/game/lib/mysql32 -Wl,-rpath,/home/neople/game/lib/mysql32"
./channel_core_test
file df_channel_r
ldd df_channel_r
```

#### 方式 B：现代 Linux CMake 构建（Ubuntu / Debian 等）

```bash
# 编译 df_bridge_r（开启真实 MySQL 仓库）
cmake -S df_bridge_r -B build-linux-bridge \
  -DCMAKE_BUILD_TYPE=Release \
  -DDFBRIDGE_WITH_MYSQL=ON
cmake --build build-linux-bridge -j$(nproc)
ctest --test-dir build-linux-bridge --output-on-failure

# 编译 df_channel_r
cmake -S df_channel_r -B build-linux-channel -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux-channel -j$(nproc)
ctest --test-dir build-linux-channel --output-on-failure
```

---

### 2.5 编译 11 个辅助服务（`rednf_services`）

涵盖：`stun`、`relay`、`auction`、`point`、`coserver`、`dbmw`、`guild`、`manager`、`monitor`、`statics`、`community`。除 `df_stun_r` 为 64 位外，其余 10 个服务均为 32 位 ELF。`auction / point / dbmw / manager` 会自动先构建共享的 `libmysqlclient.a` 与 `libyassl.a`。

#### 现代路线（默认，`-Dremake_verify=OFF`）

使用宿主 GCC/G++（`-std=gnu++14 -D_GLIBCXX_USE_CXX11_ABI=0`）并内联 `/dev/shm` 与 `__xstat` 兼容层，不依赖 `LD_PRELOAD`：

```bash
# 一次构建全部 11 个辅助服务
cmake -S rednf_services -B build-rednf-services \
  -Dremake_verify=OFF \
  -DDNF_JOBS=$(nproc)
cmake --build build-rednf-services --target df_binaries

# 仅构建指定服务（分号分隔）
cmake -S rednf_services -B build-rednf-services \
  -Dremake_verify=OFF \
  -DDNF_SERVICES="community;relay;stun" \
  -DDNF_JOBS=$(nproc)
cmake --build build-rednf-services --target df_binaries
```

- 产物路径：`build-rednf-services/services/modern/<服务名>/df_<服务名>_r`
- 排查内存越界时可额外传入 `-DDNF_ASAN=ON`
- GBK / UTF-8 编码单测：

  ```bash
  g++ -m32 -std=gnu++11 \
    -Irednf_shared/source/DNFServer/ServerCommon \
    rednf_services/tests/codepage_cn_test.cpp -o /tmp/rednf-codepage-cn-test
  /tmp/rednf-codepage-cn-test
  ```

#### 历史工具链路线（`-Dremake_verify=ON`，用于 CentOS 6/7 低版本 glibc 兼容）

```bash
# 1) 引导准备 CentOS 6/5 i386 sysroot 与 GCC 4.4.x 工具链（需 rpm2cpio、cpio、curl）
bash rednf_shared/toolchains/bootstrap.sh
# 可指定国内镜像：DNF_MIRROR=https://mirrors.aliyun.com/centos-vault bash rednf_shared/toolchains/bootstrap.sh

# 2) 使用独立构建目录进行历史模式编译（禁止与现代模式共用同一目录）
cmake -S rednf_services -B build-rednf-verify \
  -Dremake_verify=ON \
  -DDF_TC_ROOT="$(pwd)/rednf_shared/toolchains" \
  -DDNF_JOBS=$(nproc)
cmake --build build-rednf-verify --target df_binaries
```

- 产物路径：`build-rednf-verify/services/verify/<服务名>/df_<服务名>_r`

---

### 2.6 安全服务加密库（`secsvr`）

3 个安全服务（`df_gunnersvr_r`、`df_zergsvr_r`、`df_secagent_r`）尚未接入 `rednf_services` 的 11 服务 CMake 入口。在 Linux 下可先编译其共享的 32 位加密静态库 `libtencrypt_new.a`：

```bash
cd rednf_shared/secsvr/tencrypt_new
make clean && make
```

三个安全服务的源码筛选与头文件包含关系可参考 [`rednf_shared/secsvr/UPSTREAM_README.md`](rednf_shared/secsvr/UPSTREAM_README.md) 与 [`native/legacy/security.cmake`](native/legacy/security.cmake)。

---

## 3. Windows 编译教程

本工程通过 [`platform/`](platform/CMakeLists.txt) 与 [`native/`](native/CMakeLists.txt) 实现了 **全套 17 个服务的 Windows 原生编译方案**（运行时无需 Linux、WSL 或虚拟机）。按架构分为两条编译线：

- **MSVC x64 原生线**：`df_channel_r.exe`、`df_bridge_r.exe`、`df_stun_r.exe`
- **i686 MinGW-w64（32 位）+ SysV C++ 运行库线**：`df_game_r.exe`、10 个辅助服务、3 个安全服务及全部 i386 依赖 DLL

### 3.1 工具链与第三方依赖准备

| 工具 / 依赖 | 版本与架构要求 | 用途 |
|---|---|---|
| **Visual Studio 2022** | 含“使用 C++ 的桌面开发”工作负载（x64 + x86 CRT） | 编译 Channel/Bridge/STUN，提供 `vcruntime140.dll` |
| **CMake + Ninja** | CMake 3.20+、Ninja 1.10+ | 统一配置与并行编译 |
| **i686 MinGW-w64** | **32 位 i686**（Dwarf-2 异常 + POSIX 线程） | 编译 Game、10 辅助服务、3 安全服务及 i386 DLL |
| **Git Bash / MSYS make / Perl / Python 3** | MSYS `make.exe`（不可用 `mingw32-make`）+ 完整 Perl | 构建 SysV `libstdc++-6.dll` 与 i386 OpenSSL 3 |
| **x64 OpenSSL + zlib + MySQL Connector/C** | 64 位（如 OpenSSL 3、MySQL 8.0 winx64） | 供 MSVC x64 编译 `df_channel_r` / `df_bridge_r` |
| **x86 MySQL Connector/C 6.1.11 SDK** | 官方 **32 位 x86**（含 `include/mysql.h`、`lib/libmysql.lib`、`lib/libmysql.dll`） | 供 Game、Auction、Point、DBMW、Manager 及安全服务链接 |
| **i386 OpenSSL 3.5.9 源码** | 官方源码包，用脚本编出 i386 版 | 供 Game 授权与加密模块链接 |
| **MaxMind GeoIP Legacy C 1.6.12 源码** | 官方 C 源码 | 编译 `GeoIP.dll` |
| **GNU regex 2.5.1 源码** | 官方 `regex.c` 源码目录 | 编译 `libgnurx-0.dll` |
| **GCC 对应版本 `libstdc++-v3` 源码** | 与 i686 MinGW-w64 同版本 | 配合 [`patch_runtime.py`](native/game-dependencies/runtime/patch_runtime.py) 构建 SysV ABI `libstdc++-6.dll` |
| **（可选）.NET 9 SDK** | Windows x64 | 仅在需要重新编译 [`DatabaseSetup.exe`](native/database-setup/DatabaseSetup.csproj) 时需要（仓库内已有预构建成品） |

---

### 3.2 编译原生 x64 服务（Channel / Bridge / STUN）

在 PowerShell 中于仓库根目录执行（将依赖路径替换为本机实际目录）：

```powershell
cmake -S native -B build-win-native -G "Visual Studio 17 2022" -A x64 `
  -DDNF_SERVICES="channel;bridge;stun" `
  -DOPENSSL_ROOT_DIR="C:/deps/openssl-x64" `
  -DZLIB_ROOT="C:/deps/zlib-x64" `
  -DDFBRIDGE_WITH_MYSQL=ON `
  -DMYSQL_INCLUDE_DIR="C:/deps/mysql-8.0-winx64/include" `
  -DMYSQL_CLIENT_LIBRARY="C:/deps/mysql-8.0-winx64/lib/libmysql.lib"

cmake --build build-win-native --config Release --parallel

# 运行单元测试（需确保 OpenSSL / zlib / libmysql.dll 所在目录在 PATH 中）
$env:PATH = "C:\deps\openssl-x64\bin;C:\deps\zlib-x64\bin;C:\deps\mysql-8.0-winx64\lib;$env:PATH"
ctest --test-dir build-win-native -C Release --output-on-failure
```

**输出产物**：
- `build-win-native/df_channel_r/Release/df_channel_r.exe`
- `build-win-native/df_bridge_r/Release/df_bridge_r.exe`
- `build-win-native/df_stun_r/Release/df_stun_r.exe`

> `dfbridge_service_fixture.exe` 为测试专用桩程序，仅用于回归测试，不要复制到生产运行目录。

---

### 3.3 构建 i386 SysV C++ 运行库、OpenSSL 与 Game 依赖 DLL

32 位 `df_game_r.exe` 及原始反作弊 SDK 强依赖 Linux i386 的 **SysV C++ ABI**（`-mabi=sysv`、cdecl 构造/析构、`fstream` 布局与 32 位 `time_t`），新 MinGW 默认的 `thiscall` ABI 无法兼容。

#### 第 1 步：构建 SysV ABI `libstdc++-6.dll`

准备一个工作目录（例如 `C:/dnf-sdk-work`），放入：
- `toolchain/mingw32/bin/`（i686 MinGW-w64 工具链）
- `build-tools/make.exe`（MSYS make）
- `cxx-source/`（对应版本 GCC 源码，含 `libstdc++-v3/` 与 `libgcc/`）

在 **Git Bash** 中执行：

```bash
export DNF_SDK_BUILD_ROOT="C:/dnf-sdk-work"
bash native/game-dependencies/runtime/build_runtime.sh
```

成功后将在 `C:/dnf-sdk-work/cxx-sysv/` 生成 `bin/libstdc++-6.dll`、`include/c++/<ver>/` 与 `lib/`。

#### 第 2 步：构建 i386 OpenSSL 3.5.9

将 OpenSSL 3.5.9 源码解压至 `C:/dnf-sdk-work/dependencies/openssl-3.5.9.tar.gz.source/openssl-3.5.9` 并准备好完整 Perl（`C:/dnf-sdk-work/dependencies/full-perl`），在 **Git Bash** 中执行：

```bash
export DNF_SDK_BUILD_ROOT="C:/dnf-sdk-work"
bash native/game-dependencies/runtime/build_crypto.sh
```

成功后在 `C:/dnf-sdk-work/openssl32/` 生成 `include/`、`lib/libssl.dll.a`、`lib/libcrypto.dll.a`、`bin/libssl-3.dll` 与 `bin/libcrypto-3.dll`。

#### 第 3 步：构建 Game 依赖 DLL（[`native/game-dependencies/`](native/game-dependencies/CMakeLists.txt)）

在 PowerShell 中使用 i686 MinGW-w64 配置并编译：

```powershell
$MINGW32 = "C:/dnf-sdk-work/toolchain/mingw32/bin"
$env:PATH = "$MINGW32;$env:PATH"

cmake -S native/game-dependencies -B build-win-deps -G Ninja `
  -DCMAKE_C_COMPILER="$MINGW32/gcc.exe" `
  -DCMAKE_CXX_COMPILER="$MINGW32/g++.exe" `
  -DCMAKE_ASM_COMPILER="$MINGW32/gcc.exe" `
  -DCMAKE_BUILD_TYPE=Release `
  -DDNF_LEGACY_CXX_RUNTIME="C:/dnf-sdk-work/cxx-sysv" `
  -DDNF_GEOIP_SOURCE="C:/deps/geoip-api-c-1.6.12" `
  -DDNF_GNURX_SOURCE="C:/deps/mingw-libgnurx-2.5.1" `
  -DDNF_MYSQL_SOURCE="C:/deps/mysql-connector-c-6.1.11-win32" `
  -DDNF_BUILD_TSS_ADAPTER=ON `
  -DDNF_TSS_ELF_SOURCE="C:/deps/vendor-tss-sdk.elf"

cmake --build build-win-deps --parallel
```

> 若无需构建原始 TSS 反作弊 SDK 适配层，可将 `-DDNF_BUILD_TSS_ADAPTER=OFF` 并省略 `-DDNF_TSS_ELF_SOURCE`。zlib 默认自动使用本仓库自带的 `rednf_shared/source/Library3rd/MySQL/extlib/zlib`。

**输出产物**（位于 `build-win-deps/`）：
- `libnxencryption.dll` + `libnxencryption.dll.a`
- `GeoIP.dll` + `libGeoIP.dll.a`
- `libgnurx-0.dll` + `libgnurx-0.dll.a`
- `zlib1.dll` + `libzlib1.dll.a`
- 开启 TSS 适配时额外输出：`libantisvrimport.dll`、`libtss_sdk.dll`、`vendor-tss-sdk.elf` 及配套运行库副本

---

### 3.4 编译 10 个辅助服务与 3 个安全服务（i686 MinGW）

通过 [`native/legacy/CMakeLists.txt`](native/legacy/CMakeLists.txt) 一次性编译其余 13 个 32 位服务及兼容层测试程序：

```powershell
$MINGW32 = "C:/dnf-sdk-work/toolchain/mingw32/bin"
$env:PATH = "$MINGW32;$env:PATH"

cmake -S native/legacy -B build-win-legacy -G Ninja `
  -DCMAKE_C_COMPILER="$MINGW32/gcc.exe" `
  -DCMAKE_CXX_COMPILER="$MINGW32/g++.exe" `
  -DDNF_SERVICES="auction;point;coserver;dbmw;guild;manager;monitor;statics;community;relay;gunnersvr;zergsvr;secagent" `
  -DDNF_WINDOWS_MYSQL_ROOT="C:/deps/mysql-connector-c-6.1.11-win32" `
  -DDNF_LEGACY_CXX_RUNTIME="C:/dnf-sdk-work/cxx-sysv"

cmake --build build-win-legacy --parallel
```

**输出产物**（位于 `build-win-legacy/bin/`）：
- 辅助服务：`df_auction_r.exe`、`df_point_r.exe`、`df_coserver_r.exe`、`df_dbmw_r.exe`、`df_guild_r.exe`、`df_manager_r.exe`、`df_monitor_r.exe`、`df_statics_r.exe`、`df_community_r.exe`、`df_relay_r.exe`
- 安全服务：`gunnersvr.exe`、`zergsvr.exe`、`secagent.exe`
- 兼容层测试：`build-win-legacy/dnf_legacy_platform_test.exe`、`build-win-legacy/dnf_legacy_ipc_test.exe`

---

### 3.5 编译游戏主服 `df_game_r.exe`（i686 MinGW）

通过 [`native/game/CMakeLists.txt`](native/game/CMakeLists.txt) 自动加载 `manifest_A.mk`、`manifest_B.mk`、`manifest_C.mk` 的全部 2,700 个源码单元，并开启预编译头 `legacy_prelude.hpp` 加速编译：

```powershell
$MINGW32 = "C:/dnf-sdk-work/toolchain/mingw32/bin"
$env:PATH = "$MINGW32;$env:PATH"

cmake -S native/game -B build-win-game -G Ninja `
  -DCMAKE_C_COMPILER="$MINGW32/gcc.exe" `
  -DCMAKE_CXX_COMPILER="$MINGW32/g++.exe" `
  -DDNF_LEGACY_CXX_RUNTIME="C:/dnf-sdk-work/cxx-sysv" `
  -DDNF_WINDOWS_MYSQL_ROOT="C:/deps/mysql-connector-c-6.1.11-win32" `
  -DDNF_GAME_DEPENDENCIES="$((Resolve-Path build-win-deps).Path -replace '\\','/')" `
  -DDNF_OPENSSL_ROOT="C:/dnf-sdk-work/openssl32"

cmake --build build-win-game --parallel
```

**输出产物**：`build-win-game/bin/df_game_r.exe`

---

### 3.6 编译数据库与环境管理工具 `DatabaseSetup.exe`

仓库内 `native/database-setup/publish/DatabaseSetup.exe` 已提供预构建成品。如需修改源码后重新发布单文件自包含 EXE（需 .NET 9 SDK）：

```powershell
dotnet publish native/database-setup/DatabaseSetup.csproj `
  -c Release -r win-x64 --self-contained true `
  -o native/database-setup/publish
```

---

## 4. 环境搭建教程

### 4.1 服务端运行目录规划

所有服务均按**当前工作目录的相对路径**读取 `./cfg/`、`./pid/`、`./log/` 等资源，**启动前必须先 `cd` 到对应服务目录**。

#### Linux 标准运行目录（`/home/neople/`）

```text
/home/neople/
├── bridge/
│   ├── df_bridge_r
│   ├── cfg/
│   │   ├── bridge.cfg
│   │   └── channel_info.etc          # 150513 权威频道脚本
│   ├── pid/
│   └── log/
├── channel/
│   ├── df_channel_r
│   ├── cfg/channel.cfg
│   ├── channel_info/
│   │   ├── channel_info.etc
│   │   └── version
│   ├── pid/
│   └── log/
├── game/
│   ├── df_game_r                     # 编译产物（发行版或诊断版）
│   ├── Script.pvf                    # 150513 NKPI Script.pvf
│   ├── publickey.pem                 # 与客户端匹配的 RSA 公钥
│   ├── libnxencryption.so            # ELF32 加密库
│   ├── libantisvrimport.so           # （按需）ELF32 反作弊插件
│   ├── lib/
│   │   └── mysql32/
│   │       ├── libmysqlclient.so.18
│   │       ├── libssl.so.1.0.0
│   │       └── libcrypto.so.1.0.0
│   ├── cfg/
│   │   └── cain11.cfg                # 游戏频道实例配置（如 cain11 / siroco11）
│   ├── pid/
│   └── log/
├── stun/                             # df_stun_r
├── relay/                            # df_relay_r
├── coserver/                         # df_coserver_r
├── dbmw_guild/                       # df_dbmw_r（公会库代理）
├── dbmw_mnt/                         # df_dbmw_r（监控库代理）
├── dbmw_stat/                        # df_dbmw_r（统计库代理）
├── guild/                            # df_guild_r
├── manager/                          # df_manager_r
├── monitor/                          # df_monitor_r
├── statics/                          # df_statics_r
├── auction/                          # df_auction_r
├── point/                            # df_point_r
├── community/                        # df_community_r
└── secsvr/
    ├── gunnersvr/                    # gunnersvr + XML 配置
    ├── zergsvr/                      # zergsvr + XML 配置
    └── secagent/                     # secagent + XML 配置
```

#### Windows 原生运行目录（`<环境根目录>/neople/`）

Windows 下结构与 Linux 对应，各服务目录放入各自 `.exe`、配套 DLL 与 `cfg/pid/log`，其中游戏主服目录（如 `neople/df_game_r/`）还需准备：

```text
<环境根目录>/
├── neople/
│   ├── df_bridge_r/                  # df_bridge_r.exe + x64 DLL + cfg/
│   ├── df_channel_r/                 # df_channel_r.exe + x64 DLL + cfg/ + channel_info/
│   ├── df_stun_r/                    # df_stun_r.exe
│   ├── df_game_r/                    # df_game_r.exe + i386 DLL + Script.pvf + publickey.pem + GeoIP/GeoIP.dat + cfg/data1/
│   ├── df_auction_r/ ... df_relay_r/ # 各辅助服务 .exe + i386 运行库 + cfg/
│   ├── df_gunnersvr_r/ df_zergsvr_r/ df_secagent_r/  # 安全服务 .exe + i386 运行库
│   ├── shared/tmp/                   # TSS SDK 映射的临时数据目录
│   └── sec/                          # 安全运行时目录
└── database/                         # （如使用 DatabaseSetup.exe）内置 MySQL 与 package.json
```

---

### 4.2 数据库环境搭建（MySQL）

#### 核心数据库清单与通用规范

1. **MySQL 服务端版本**：支持 MySQL 5.5 / 5.7 / 8.0。使用 MySQL 8.0 时，服务端账号必须采用 **`mysql_native_password`** 认证插件，否则旧版 MySQL 客户端库（5.5 / 6.1）无法认证。
2. **服务端关键参数**（`my.cnf` / `my.ini`）：

   ```ini
   [mysqld]
   port = 3306
   bind-address = 127.0.0.1
   character-set-server = utf8mb4
   collation-server = utf8mb4_general_ci
   sql-mode = NO_ENGINE_SUBSTITUTION
   max_connections = 512
   max_allowed_packet = 64M
   innodb_buffer_pool_size = 128M
   local_infile = OFF
   ```

3. **必须就绪的核心业务库**（需导入匹配的 **150513** 表结构与参考数据）：
   - 全局与频道库：`d_taiwan`（含关键路由表 `db_connect`）、`d_channel`（Bridge 专用，含 `ch_script_version`、`ch_gc_info`、`ch_dungeon_data`、`ch_dungeon_list`、`ch_server_data`）、`d_guild`、`d_taiwan_secu`、`d_technical_report`
   - 大区业务库（以 1 区 `cain` 为例，依 `d_taiwan.db_connect` 配置）：`taiwan_cain`、`taiwan_cain_2nd`、`taiwan_cain_auction_cera`、`taiwan_cain_auction_gold`、`taiwan_cain_log`、`taiwan_cain_web`、`taiwan_billing`、`taiwan_login`、`taiwan_prod`、`taiwan_game_event`、`taiwan_se_event`

#### 方式 A：Linux 手动配置 MySQL

```sql
-- 创建服务账号（示例用户名 game，请替换为强密码）
CREATE USER 'game'@'127.0.0.1' IDENTIFIED WITH mysql_native_password BY '<your_password>';
CREATE USER 'game'@'localhost' IDENTIFIED WITH mysql_native_password BY '<your_password>';
GRANT ALL PRIVILEGES ON `d_%`.* TO 'game'@'127.0.0.1';
GRANT ALL PRIVILEGES ON `d_%`.* TO 'game'@'localhost';
GRANT ALL PRIVILEGES ON `taiwan_%`.* TO 'game'@'127.0.0.1';
GRANT ALL PRIVILEGES ON `taiwan_%`.* TO 'game'@'localhost';
FLUSH PRIVILEGES;
```

导入全部 150513 SQL 后，务必更新 `d_taiwan.db_connect` 表中的 `db_ip`、`db_port`、`db_userid` 与 `db_passwd`：

> **密码加密说明**：`df_game_r` 的 `master_db_pwd` 与 `d_taiwan.db_connect.db_passwd` 使用固定密钥的 TEA 算法保存为 48 位小写十六进制字符串（实现见 [`df_game_r/core/config/env/environment.cpp`](df_game_r/core/config/env/environment.cpp) 与 [`native/database-setup/Program.cs`](native/database-setup/Program.cs)）。`df_bridge_r` 的 `db_pwd` 则按配置文件原样连接（生产环境注意文件权限保护）。

#### 方式 B：Windows 使用 `DatabaseSetup.exe` 一键搭建

若使用带 `package.json`、`mysql/` 与 `payload/{schema,reference-data}.sql.gz` 的 Windows 数据库包，可直接通过 `DatabaseSetup.exe` 全自动初始化（自动创建本地私有 MySQL 实例、DPAPI 保护凭据、导入表结构、创建 `dnf12win` 账号、TEA 加密回写 `d_taiwan.db_connect` 以及自动更新 `neople/` 下所有 `.cfg/.ini/.xml/.conf`）：

```powershell
# 首次安装并导入全部表结构与基础数据（按提示设置 8 位以上 root 密码）
.\DatabaseSetup.exe --action install --root "D:\DNF150513"

# 日常启停、状态查询、校验与重配
.\DatabaseSetup.exe --action start     --root "D:\DNF150513"
.\DatabaseSetup.exe --action status    --root "D:\DNF150513"
.\DatabaseSetup.exe --action verify    --root "D:\DNF150513"
.\DatabaseSetup.exe --action configure --root "D:\DNF150513"
.\DatabaseSetup.exe --action check     --root "D:\DNF150513"
.\DatabaseSetup.exe --action stop      --root "D:\DNF150513"

# 若同目录部署了 Web 管理面板（默认监听 127.0.0.1:8788）
.\DatabaseSetup.exe --action portal-start  --root "D:\DNF150513"
.\DatabaseSetup.exe --action portal-status --root "D:\DNF150513"
.\DatabaseSetup.exe --action portal-stop   --root "D:\DNF150513"
```

---

### 4.3 150513 核心资源与服务配置

#### 1) 关键静态资源

- **PVF**：将匹配的 150513 `Script.pvf`（NKPI 归档）放入 `df_game_r` 工作目录。
- **RSA 公钥**：将与客户端匹配的 `publickey.pem` 放入 `df_game_r` 工作目录。
- **GeoIP 数据库**：Linux 下放置在 `/usr/share/GeoIP/GeoIP.dat`（或 `/usr/local/share/GeoIP/GeoIP.dat`）；Windows 下放置在 `df_game_r/GeoIP/GeoIP.dat`。
- **频道表**：在 `bridge/cfg/channel_info.etc` 与 `channel/channel_info/channel_info.etc` 放置 150513 对应频道脚本，并在 `channel/channel_info/version` 写入初始版本号。

#### 2) `df_bridge_r` 配置示例（`./cfg/bridge.cfg`）

```ini
[server]
max_client = 1000
this_ip = 192.168.200.131
this_tcp_port = 7000
this_udp_port = 7000

[DB]
db_ip = 127.0.0.1
db_port = 3306
db_name = d_channel
db_id = game
db_pwd = <your_db_password>
```

> Bridge 校验频道分类闭包：类型 `3`（交易）仅允许引用 `[none]`；类型 `23`（Raid）仅允许引用含真实副本索引的 `[raid]`；类型 `19`（Zombie）、`20`（Tournament）、`22`（公共频道）均支持；类型 `21` 为无效哨兵将被拒绝。

#### 3) `df_channel_r` 配置示例（`./cfg/channel.cfg`）

原版 `[server]` 七个键均为必填项：

```ini
[server]
id = 1
max_client = 1000
this_ip = 192.168.200.131
this_tcp_port = 7100
this_udp_port = 7100
bridge_ip = 127.0.0.1
bridge_port = 7000
```

#### 4) `df_game_r` 频道实例配置关键项（`./cfg/cain11.cfg`）

以下为核心必填与 150513 专属字段（完整字段列表见 [`df_game_r/core/config/env/environment.cpp`](df_game_r/core/config/env/environment.cpp)）：

```ini
// 150513 区域与编码配置（必填）
pvf_profile = chn
client_encoding = GBK
script_encoding = GBK
database_encoding = UTF-8
etc_parameter_nation_code = 1

// 主数据库连接（密码为 48 位 TEA 密文）
master_db_ip = 127.0.0.1
master_db_port = 3306
master_db_acc = game
master_db_pwd = <48_hex_tea_encrypted_password>
master_db_name = d_taiwan

// 频道标识与监听端口
gc_no = 1011
server_group = 1
channel_no = 11
channel_name = cain11
channel_type = 1
ip = 192.168.200.131
tcp_port = 10011
udp_port = 10011
max_user_num = 1000

// 关联服务地址
udp_ip_of_channel = 127.0.0.1
udp_port_of_channel = 7000
tcp_port_of_channel = 7000
udp_ip_of_monitor = 127.0.0.1
udp_port_of_monitor = 30303
tcp_port_of_monitor = 30303
udp_ip_of_guild = 127.0.0.1
udp_port_of_guild = 30403
tcp_port_of_guild = 30403
udp_ip_of_statistic = 127.0.0.1
udp_port_of_statistic = 30503
udp_ip_of_doublecheck = 127.0.0.1
udp_port_of_doublecheck = 30603
community_server_ip = 127.0.0.1
community_server_port = 31100
auction_server_ip = 127.0.0.1
auction_server_port = 30701
cera_auction_server_ip = 127.0.0.1
cera_auction_server_port = 30801
relay_ip = 192.168.200.131
relay_tcp_port = 7200
relay_udp_port = 7200
stun_ip = 192.168.200.131
stun_port = 2311

// 脚本与公钥
scriptpacks = enable
validate_script = enable
garena_publickey = publickey.pem
```

#### 5) 辅助服务编码 XML 片段

对于 `rednf_services` 中的辅助服务，请将 [`rednf_services/config/charset-cn.fragment.xml`](rednf_services/config/charset-cn.fragment.xml) 的编码项合并到各服务对应的 `ServerXml` 中（不要直接把片段文件当完整配置启动）：

```xml
<option>
  <charset type="chn" />
</option>
```

---

### 4.4 运行时动态库部署

#### Linux 运行环境变量

```bash
export MYSQLCLIENT_LIB_DIR=/home/neople/game/lib/mysql32
export LD_LIBRARY_PATH=/opt/gcc-4.9/lib:/home/neople/game:/home/neople/game/lib:/home/neople/game/lib/mysql32:/usr/lib:/lib:$LD_LIBRARY_PATH
```

> 切勿将 `/usr/lib64` 放在 32 位库路径之前。

Linux `df_game_r` 运行时直接链接与按需 `dlopen` 边界：
- **直接链接**：`libmysqlclient.so.18`、`libssl.so.1.0.0`、`libcrypto.so.1.0.0`、`libGeoIP.so.1`、`libnxencryption.so`、`libz.so`、`libdl.so`、`libpthread.so`、`librt.so`
- **按需动态加载**（放于 `/home/neople/game/` 及其 `lib/`）：`libantisvrimport.so`、`libdp2.so`、`libdp2pre.so`、`lib/libdp2game.so`

#### Windows 各服务目录配套 DLL 清单

将对应架构的 DLL 复制到各自 `.exe` 同级目录（隔离部署，不依赖全局 `PATH` 混放 32/64 位 DLL）：

| 服务组 | 架构 | 必需 DLL 与附加文件 |
|---|---|---|
| `df_channel_r.exe` | x64 | x64 OpenSSL `libcrypto-*.dll`、x64 `zlib1.dll`、x64 MSVC 运行库 |
| `df_bridge_r.exe` | x64 | x64 `libmysql.dll`、x64 OpenSSL（若 `libmysql.dll` 依赖）、x64 MSVC 运行库 |
| `df_stun_r.exe` | x64 | x64 MSVC 运行库 |
| `df_game_r.exe` | **i386** | `libnxencryption.dll`、`GeoIP.dll`（+ `GeoIP/GeoIP.dat`）、`libgnurx-0.dll`、`zlib1.dll`、`libssl-3.dll`、`libcrypto-3.dll`、`libmysql.dll`（x86 6.1.11）、x86 `vcruntime140.dll`、SysV `libstdc++-6.dll`、`libgcc_s_dw2-1.dll`、`libwinpthread-1.dll`；若启用 TSS 反作弊，还需 `libantisvrimport.dll`、`libtss_sdk.dll`、`vendor-tss-sdk.elf` 及 `cfg/data1/`、`../shared/tmp/` |
| `df_auction_r` / `df_point_r` / `df_dbmw_r` / `df_manager_r` / 安全三件套 | **i386** | x86 `libmysql.dll`、x86 `vcruntime140.dll`、SysV `libstdc++-6.dll`、`libgcc_s_dw2-1.dll`、`libwinpthread-1.dll` |
| `df_coserver_r` / `df_guild_r` / `df_monitor_r` / `df_statics_r` / `df_community_r` / `df_relay_r` | **i386** | SysV `libstdc++-6.dll`、`libgcc_s_dw2-1.dll`、`libwinpthread-1.dll` |

---

### 4.5 服务启动顺序、启停命令与调试

#### 推荐启动拓扑与顺序

```mermaid
flowchart LR
    DB["1. MySQL 数据库"] --> B["2. STUN / Relay / Bridge"]
    B --> C["3. Channel（等 Bridge 7000 就绪）"]
    DB --> D["4. DBMW (guild/mnt/stat)"]
    D --> M["5. Manager / Monitor / Statics"]
    M --> S["6. COServer / Guild / Community / Auction / Point"]
    S --> SEC["7. 安全服务（按需：gunnersvr / zergsvr / secagent）"]
    C --> G["8. df_game_r 游戏频道实例"]
    SEC --> G
```

#### 通用启停命令（Linux & Windows 一致）

Windows 平台层（[`platform/legacy/windows/main.cpp`](platform/legacy/windows/main.cpp) 与 [`windows_service.hpp`](platform/include/dnf/platform/windows_service.hpp)）完整复刻了原版 `<实例名> <start|stop|run|test>` 命令行契约、实例文件锁与 PID 校验：

```bash
# 示例（先 cd 到各服务自身目录；Windows 将 ./df_xxx_r 替换为 .\df_xxx_r.exe）

# 1. Bridge（先测试配置，再后台启动；等待 TCP 7000 监听后再启 Channel）
cd /home/neople/bridge
./df_bridge_r bridge test
./df_bridge_r bridge start

# 2. Channel
cd /home/neople/channel
./df_channel_r channel start

# 3. 其余辅助服务（以实际 cfg 文件名作为实例名；df_stun_r 固定监听 UDP 2311-2313，直接传 start/stop）
cd /home/neople/stun      && ./df_stun_r start
cd /home/neople/relay     && ./df_relay_r relay_200 start
cd /home/neople/dbmw_guild && ./df_dbmw_r dbmw_gld_cain start
cd /home/neople/dbmw_mnt   && ./df_dbmw_r dbmw_mnt_cain start
cd /home/neople/dbmw_stat  && ./df_dbmw_r dbmw_stat_cain start
cd /home/neople/manager   && ./df_manager_r manager start
cd /home/neople/monitor   && ./df_monitor_r mnt_cain start
cd /home/neople/statics   && ./df_statics_r stat_cain start
cd /home/neople/coserver  && ./df_coserver_r coserver start
cd /home/neople/guild     && ./df_guild_r gld_cain start
cd /home/neople/community && ./df_community_r community start
cd /home/neople/auction   && ./df_auction_r auction_cain start
cd /home/neople/point     && ./df_point_r point_cain start

# 4. 游戏主服（首次验收推荐前台启动观察完整日志，稳定后再用 start）
cd /home/neople/game
./df_game_r cain11 nofork   # Linux 前台调试（Windows 使用 run）
./df_game_r cain11 start    # 后台启动
./df_game_r cain11 stop     # 优雅停服（等待用户登出与 DB 队列落盘）
```

> 安全服务在 Windows 下停止使用 `--windows-stop` 参数（如 `.\gunnersvr.exe --windows-stop`）。

#### Linux GDB 崩溃排查

请使用产生 core 时完全相同的**未剥离版** `df_game_r`（`build/df_game_r`）和动态库：

```bash
cd /home/neople/game
ulimit -c unlimited
gdb -q ./df_game_r
```

```gdb
set pagination off
set print pretty on
set args cain11 nofork
run

# 崩溃后导出完整现场
set logging file /tmp/df_game_r_gdb.log
set logging overwrite on
set logging on
thread apply all bt full
info registers
x/16i $pc-16
x/32wx $sp
set logging off
```

---

## 5. 常见问题排查

| 平台 | 错误现象 | 原因与处理 |
|---|---|---|
| Linux | `wrong ELF class: ELFCLASS64` | 链接或运行时误载了 64 位库。用 `file -L` 与 `ldd` 检查依赖，确保 `LD_LIBRARY_PATH` 中 32 位库路径排在 `/usr/lib64` 之前。 |
| Linux | `libmysqlclient.so.18: cannot open` | 未部署 32 位 `libmysqlclient.so.18` 或未设置 `LD_LIBRARY_PATH` / rpath；确认同目录存在 ELF32 `libssl.so.1.0.0` 与 `libcrypto.so.1.0.0`。 |
| Linux | `cannot find -l:libGeoIP.so.1` | 缺少 32 位 GeoIP 开发库，安装 `GeoIP.i686` / `GeoIP-devel.i686`（或 `libgeoip-dev:i386`）。 |
| Linux | `GLIBCXX_* not found` | 运行时加载了系统旧版 `libstdc++.so.6` 而非 GCC 4.9 的 32 位库；将 `/opt/gcc-4.9/lib` 置于 `LD_LIBRARY_PATH` 最前。 |
| Linux | `version 'GLIBC_2.34' not found` | 在高版本发行版（现代模式）编译的程序直接复制到 CentOS 6/7 运行；请在目标同代系统构建或改用 `-Dremake_verify=ON`。 |
| Windows | CMake 报错 `requires native i686 MinGW-w64` | 误用了 64 位 MinGW 或 MSVC 配置 `native/game` / `native/legacy`；请确认编译器为 32 位 i686 MinGW-w64（`sizeof(void*) == 4`）。 |
| Windows | `df_game_r.exe` 启动崩溃或 TSS 虚表调用异常 | 混用了普通 MinGW 的 `libstdc++-6.dll`（默认 `thiscall`）；必须使用经 [`build_runtime.sh`](native/game-dependencies/runtime/build_runtime.sh) 构建的 SysV ABI 运行库。 |
| Windows | `build_runtime.sh` 报错 `mingw32-make is incompatible` | `libstdc++-v3` 的 Autoconf 构建必须使用 MSYS `make.exe`，不能用 `mingw32-make.exe`。 |
| 通用 | MySQL 连接报 `Authentication plugin 'caching_sha2_password' cannot be loaded` | MySQL 8.0 默认加密认证插件与旧版客户端不兼容；将服务账号改为 `IDENTIFIED WITH mysql_native_password`。 |
| 通用 | 物品名/频道名乱码或 `PvfRegionProfile` 初始化失败 | 确认 `df_game_r` 配置包含 `pvf_profile = chn`、`client_encoding = GBK`、`script_encoding = GBK`、`database_encoding = UTF-8`，辅助服务 XML 含 `<option><charset type="chn"/></option>`。 |
| 通用 | 重复启动被拒或 `PID file belongs to a live process` | 进程已运行或上次异常退出残留锁定；先执行 `stop` 正常停服，确认进程已退出后再清理陈旧 `.pid` 文件。 |
| 通用 | 内网/本地测试环境授权校验说明 | 内网私有 IPv4（`127.0.0.1`、`10.x`、`172.16-31.x`、`192.168.x` 等）自动免在线激活；若服务器绑定公网 IPv4，需配置正式授权凭据（见 [`build_policy.h`](df_game_r/infra/security/license/build_policy.h)）。 |

---

## 6. 开发规范与仓库文档索引

### 6.1 核心开发约束

1. **严格维持 150513 单版本边界**：新增功能直接归属原业务 owner，不创建平行副本或双版本协议分支；`df_game_r` 新增 `.cpp` 必须同步登记到 `manifest_A.mk`、`manifest_B.mk` 或 `manifest_C.mk` 且不能重复 provider。
2. **保护固定 ABI 布局**：现有还原函数保留 `IDA_EA` / `IDA_NAME` / `DEMANGLED` 标注；不得随意更改 `config.h` 常量、升级 Boost 版本或关闭 `static_assert` 布局检查。
3. **Fail-Closed 原则**：PVF 解析失败、数据库异常、配置缺失或状态不完整时直接失败拒绝，不伪造默认物品、角色或奖励数据。
4. **双平台同步验收**：修改共享业务逻辑后，Linux 侧至少完成编译链接与 `ldd/file` 检查，Windows 侧至少通过 `ctest` 及兼容层单测。

### 6.2 仓库内部文档与关键源码索引

| 主题 | 路径 |
|---|---|
| 150513 核心配置常量（等级/职业/装备/背包） | [`df_game_r/common/config.h`](df_game_r/common/config.h) |
| 150513 客户端 CMD / NOTI 协议枚举 | [`df_game_r/infra/network/packet/PacketEnum.h`](df_game_r/infra/network/packet/PacketEnum.h) |
| MySQL 5.5.27 客户端 ABI 头文件说明 | [`df_game_r/third_party/mysql55_abi/README.md`](df_game_r/third_party/mysql55_abi/README.md) |
| `df_bridge_r` 协议、配置与数据库契约 | [`df_bridge_r/README.md`](df_bridge_r/README.md) |
| `df_channel_r` 协议、频道脚本与热更机制 | [`df_channel_r/README.md`](df_channel_r/README.md) |
| Windows 原生服务构建说明（Channel/Bridge/STUN） | [`native/README.md`](native/README.md) |
| Windows Game 依赖 DLL 与 TSS 适配层说明 | [`native/game-dependencies/README.md`](native/game-dependencies/README.md) |
| Linux 11 个辅助服务构建与编码说明 | [`rednf_services/README.md`](rednf_services/README.md) |
| Linux 现代路线（`remake_verify=OFF`）技术细则 | [`rednf_shared/provenance/docs_df_modern_route.md`](rednf_shared/provenance/docs_df_modern_route.md) |
| Linux 历史 GCC 4.x 工具链引导说明 | [`rednf_shared/toolchains/README.md`](rednf_shared/toolchains/README.md) |
| 安全服务（`secsvr` 三件套）上游还原说明 | [`rednf_shared/secsvr/UPSTREAM_README.md`](rednf_shared/secsvr/UPSTREAM_README.md) |
