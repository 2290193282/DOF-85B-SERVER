# Windows 原生服务构建

目前已移植并实测 **Channel、Bridge、STUN**。现有 17 个服务程序中，其他 14 个尚未完成 Windows 原生移植；不能据此启动整套 Windows 游戏服。

本次最终工作范围按用户最新要求收敛到本机 Windows。远端仅用于读取目录、启动顺序及运行资源，没有上传、覆盖或重启远端程序。

## 构建三个已移植的程序

需要 Windows x64、Visual Studio 2022 C++、CMake 3.20+，以及同架构 OpenSSL/zlib、MySQL Connector/C。生产 Bridge 需要启用真实 MySQL 实现。

在项目根目录执行本机已验证的命令：

```powershell
.\tools\build_native_windows.ps1 `
  -OpenSslRoot 'C:\Users\JIANGYINGHUI\miniconda3\Library' `
  -MySqlRoot 'D:\lib\mysql\mysql-8.0.43-winx64' `
  -BuildDirectory '.\build-native-windows'
```

也可直接配置：

```powershell
cmake -S native -B build-native-windows -G 'Visual Studio 17 2022' -A x64 `
  -DOPENSSL_ROOT_DIR=C:/Users/JIANGYINGHUI/miniconda3/Library `
  -DZLIB_ROOT=C:/Users/JIANGYINGHUI/miniconda3/Library `
  -DDFBRIDGE_WITH_MYSQL=ON `
  -DMYSQL_INCLUDE_DIR=D:/lib/mysql/mysql-8.0.43-winx64/include `
  -DMYSQL_CLIENT_LIBRARY=D:/lib/mysql/mysql-8.0.43-winx64/lib/libmysql.lib
cmake --build build-native-windows --config Release --parallel 4
ctest --test-dir build-native-windows -C Release --output-on-failure
```

测试程序需要相应 DLL 可由其目录或 PATH 找到；构建脚本会为 CTest 设置依赖目录。运行环境装配器会将依赖复制到服务自己的目录，优先选择与编译器配套的 MSVC 运行库。

## 业务源码与平台层

- `platform/include/dnf/platform/network.hpp`：Linux socket/poll 与 Windows Winsock/WSAPoll；保留指针宽度的 Socket，统一非阻塞错误码。
- `platform/include/dnf/platform/windows_service.hpp`：原生后台启动、就绪握手、实例文件锁、停止事件、PID 校验和清理。
- `platform/include/dnf/platform/filesystem.hpp`：目录创建与文件替换；Windows 发布脚本不再先删除目标文件。
- Channel、Bridge 共用原有协议、脚本、AES/zlib 和业务状态机。生产 Bridge 保留真实 MySQL 查询，兼容 MySQL 5.x/8.x 的 reconnect 参数类型。
- STUN 共用原有 UDP 处理与包结构，Windows 单独提供进程入口；修复满长度二进制报文接收时的尾部越界写入。

Linux 原构建入口保留。Windows 程序不加载 Linux `.so`；待移植服务也没有用改扩展名或空实现冒充 EXE。

## 验证边界

已有 4 项 CTest 和 Windows 实际网络测试。网络测试使用明确命名的 `dfbridge_service_fixture.exe` 提供测试数据，覆盖分片收包、AES/zlib、Bridge UDP 到 Channel TCP 转发、脚本版本更新、重复启动、停止、重启及 STUN 满长度报文。

`dfbridge_service_fixture.exe` 是测试专用程序，不进入运行环境；生产 `df_bridge_r.exe` 仍需要实际的 `d_channel` 数据库。没有把数据库联调、整套服务启动或游戏登录标记为通过。

验证记录在 `../work/dual-platform-20261015/`，包含 `windows-unit-tests.xml`、`windows-runtime-smoke.json` 和 `packaged-windows-runtime-smoke.json`。

## 待移植范围

Game、Auction、Point、COServer、DBMW、Guild、Manager、Monitor、Statics、Community、Relay、GunnerSvr、ZergSvr、SecAgent。

这些源码仍涉及 POSIX 线程、epoll、进程与信号、固定 i386 对象布局、GNU 汇编符号以及部分 ELF 动态库边界。特别是 Game 的固定类尺寸、虚表/STL 布局和 `libnxencryption.so` 等入口，不能通过关闭断言或切换到 MSVC x64 来保证兼容。

运行 `python tools/audit_native_portability.py --output work/dual-platform-20261015/native-portability-inventory.json` 可生成带源码位置的清单。该扫描包含条件编译分支，只用于定位工作量，不替代实际构建与运行验证。
