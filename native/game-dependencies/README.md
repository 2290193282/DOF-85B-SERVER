# Game 原生 Windows 依赖

本目录提供 i386 Windows DLL、原始服务端 SDK 的 Windows ABI 适配层，以及 Linux 对照验证程序。DLL 已装入 `D:\BaiduNetdiskDownload\12\DNF12_运行环境\neople\df_game_r`。完整 Game EXE、Windows 安全服务生产端和客户端联调仍在移植中。

## 已补出的文件

| 文件 | 实现与验证 |
|---|---|
| `libnxencryption.dll` | 源码还原原库全部 5 个导出；Windows 实际 DLL 234,432 项检查通过，Linux 实际共享库与原库 1,296 项比较通过 |
| `libantisvrimport.dll`、`libtss_sdk.dll` | 原始服务端 SDK 的 Windows 适配层，解析全部 305 个导入；Game 实际 C++ 调用代码已完成初始化、添加客户端、加密、处理输入、删除客户端测试 |
| `vendor-tss-sdk.elf` | 原始 SDK 的完整未修改文件，SHA-256 固定校验；由 Windows 进程直接装载其 i386 代码，运行时无需 Linux、WSL 或虚拟机 |
| `libstdc++-6.dll` | 旧 GNU C++ SysV ABI 的原生 Windows 运行库，修复文件流对象布局、析构调用约定、异常及 `call_once` 重试 |
| `libgcc_s_dw2-1.dll`、`libwinpthread-1.dll` | 原生 Windows 异常展开与线程运行库 |
| `libgnurx-0.dll` | GNU regex 2.5.1 实现，正则捕获、忽略大小写、不匹配及错误表达式测试通过 |
| `GeoIP.dll`、`GeoIP/GeoIP.dat` | 官方 MaxMind Legacy C 1.6.12 及原服务端数据库；10 个地址结果与原 Linux 库一致。数据库属于旧版快照 |
| `libcrypto-3.dll`、`libssl-3.dll` | 官方 OpenSSL 3.5.9 源码构建，SHA、RSA 签名验签、本机 TLS 1.3 及证书拒绝测试通过 |
| `libmysql.dll`、`vcruntime140.dll` | 官方 x86 MySQL Connector/C 6.1.11 及本机 VS 可再发行运行库；初始化、超时设置、拒绝连接、关闭测试通过 |
| `zlib1.dll` | 项目已有 zlib 1.2.3 源码构建，64 KiB 往返及损坏数据拒绝通过 |

客户端 `TerSafe.dll` 没有用作服务端替代品。TSS 闭源算法仍来自原始 SDK；这部分交付是保留原算法的 Windows 适配，不代表闭源 SDK 已恢复成完整 C++ 源码。

## 在当前工作区复现

以下命令在源码根目录执行。默认复用本任务已经下载并留有校验记录的 i686 工具链、官方源码和构建工具，不安装系统组件、不连接远端。

```powershell
.\tools\build_game_dependencies.ps1
python .\tools\assemble_game_dependencies.py --environment 'D:\BaiduNetdiskDownload\12\DNF12_运行环境' --msvc-runtime 'D:\software\visual studio 2022\data\VC\Redist\MSVC\14.44.35112\x86\Microsoft.VC143.CRT'
python .\tools\verify_game_dependencies.py --environment 'D:\BaiduNetdiskDownload\12\DNF12_运行环境'
```

最后一条命令使用私有测试目录，PATH 只保留 Windows System32；11 组验证包含实际 Game 调用代码、原始 SDK 完整性拒绝、普通及 SysV 两种 ABI 的跨进程测试。测试 EXE、临时 TLS 私钥和伪造损坏的 SDK 均留在 `work/`，不进入运行环境。

本地 Linux 对照只在 WSL 构建环境执行：

```powershell
wsl -e bash tools/verify_game_dependencies_linux.sh
```

其作用是产生原 Linux 库的参考结果并验证 Linux 共享库；Windows 运行环境不调用该脚本。

重建 C++ 运行库或 OpenSSL 可加 `-RebuildRuntime` / `-RebuildOpenSSL`。这两个 Autoconf 构建使用临时 `R:` 映射缩短命令；脚本仅能移除自己创建的映射，普通 DLL 构建和运行环境使用实际路径。完整 GCC 工作副本、MSYS make 和完整匹配版本的 Perl 位于 `work/native-all-services-20261015`，缺少输入时脚本会明确报错。`tools/fetch_game_native_sources.py` 可重新下载固定版本的 GeoIP / OpenSSL 源码。

## 接入 Game 的约束

Game 和保留的 SDK 为 **i386**。TSS 相关 C++ 调用必须使用 `-mabi=sysv -nostdinc++ -mno-ms-bitfields -D_USE_32BIT_TIME_T=1`，并使用本次 C++ 头文件和运行库；新 MinGW 默认 C++ `thiscall` 不能直接调用原虚表。SDK 目录提供对应头文件和导入库，运行目录的 DLL 只供该 i386 Game 使用。

Game 的 `antibot_adapter.cpp` 已按平台选择 `.dll` / `.so`。现金编码的 Windows 分支使用有长度限制的 `dnf_nx_encode_cash_utf16`，先组合 UTF-16 代理项，再按原 Linux UTF-32 语义编码。Linux 分支保留原依赖接口。宽字符解码函数保留原库的调用栈相关行为；Game 已观察到的现金路径只用校验和与宽字符编码，不依赖该解码行为。

运行时工作目录必须是 `neople/df_game_r`。SDK 的 `/tmp` 数据映射到 `../shared/tmp`，日志映射到 `log/vendor-sdk`，安全服务目录映射到相邻 `df_*_r`。三个真实生产端数据快照作为初始数据保留，不自动覆盖变化后的生产数据。快照指向 `cfg/data1`，原环境仅有 `cfg/data`；打包脚本额外提供 334 个原数据文件的相同副本，保留原目录。

## 已验证范围与剩余工作

已验证 SysV / POSIX 共享内存的跨进程读写、删除后重建、进程退出清理；信号量原子操作和 `SEM_UNDO`；文件锁与第二个句柄调整文件大小；4,096 个套接字及高描述符的 scatter/gather IO。适配层只实现实际需要的 POSIX 子集：进程共享 pthread mutex/rwlock、`F_GETLK`、持锁转换和 ancillary socket messages 等未实现操作会返回错误。CPU 负载使用 Windows 实测繁忙核心估计，不能视作 Unix loadavg。

当前 SDK 测试使用真实服务端代码及真实配置，但尚未完成有效客户端上行包解密与游戏登录。MySQL 测试未连生产数据库；Game 的交易固定连接逻辑仍需适配 Windows 客户端头文件。Game 授权模块仍需接入 OpenSSL 3 的上下文 API 和 Windows OS 接口，不能通过删除授权检查来代替移植。

完整 Game EXE 和另外三个安全服务尚未生成可交付版本。整套服务一键启动仍会检查并提示缺失 EXE。本次补依赖没有修改或部署远端 Linux 程序。

构建来源、SHA-256、DLL 导入闭包见运行目录 `dependencies.manifest.json`；测试记录见 `work/native-all-services-20261015/packaged-dependency-test/results.json`。开发 SDK 包含 GeoIP / GNU regex 原始源码包、适配源码及许可证；GCC 运行库保留原 GPLv3 与 Runtime Library Exception，MySQL 保留原 COPYING，OpenSSL 保留 Apache 2.0 许可证。
