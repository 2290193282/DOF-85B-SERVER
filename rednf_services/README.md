# 其他旧版服务源码迁移

已将本机 `D:/BaiduNetdiskDownload/rednf-master` 的其他服务复制进本工程，原目录保留。国服编码入口已适配；**未部署、未完整编译服务 ELF，旧协议也未据此升级为新版国服协议**。

## 查找代码

| 目录 | 服务 | 来源（相对 remake/source） |
| --- | --- | --- |
| df_auction_r | 拍卖 | DNFServer/GameServer/ServerLab/Auction/AuctionServer |
| df_point_r | 点券 | 同拍卖源码，独立副本，保留 POINT_SERVER |
| df_coserver_r | 重复登录协调 | DNFServer/GameServer/COServer |
| df_dbmw_r | 数据中间层 | DNFServer/GameServer/DBMW |
| df_guild_r | 公会 | DNFServer/GameServer/Guild |
| df_manager_r | 管理 | DNFServer/GameServer/Manager |
| df_monitor_r | 监控 | DNFServer/GameServer/Monitor |
| df_statics_r | 统计 | DNFServer/GameServer/Statics |
| df_community_r | 社交 | Community |
| df_relay_r | 中继 | DNFServer/GameServer/Relay |
| df_stun_r | STUN | DNFServer/StunServer/stun_server |

另迁入 `df_gunnersvr_r`、`df_zergsvr_r`、`df_secagent_r`，保留原安全服务的 src/include 子树与运行程序名，不声称已纳入主服务构建。

每个主服务的 `src/` 保存专有源文件和头文件，`cmake/` 保存迁移后的原服务构建清单。公共源码和第三方源码只在 `../rednf_shared/source/` 保存一份，禁止链接现有 `df_game_r` 的类型头来替换旧 ABI。

`df_dbmw_r` 对应上游同源的 DBMW 程序；guild/mnt/stat 三用途可共用源码，不重复搬三份。是否采用多个运行文件名属于之后的部署配置，本次不处理。

## 国服编码

- 源码文件保持 UTF-8，不批量改 CP936，也不改原十六进制字符串常量。
- 迁入的公共 `CodePage::initCodePage`：client=GBK、script=GBK、database=UTF-8，与现有国服 game 的边界一致。
- 保留数据库内部 `utf8` 配置、GBK/UTF-8 转换函数、已有地区枚举和协议布局。不能全局把 UTF-8 替换成 GBK。
- 业务 XML 的国服选项为 `<option><charset type="chn"/></option>`，见 [配置片段](config/charset-cn.fragment.xml)。这是供合入真实 ServerXml 的片段，不能直接当完整配置启动；本次没有改线上 XML。
- 安全服务自有业务 XML 原来已用 GBK；第三方 XML 的 UTF-8 实现保持原样。

修改编码不等于客户端字段适配。各服务间文字和旧包布局仍需部署前按实际业务回归，不可直接替换线上程序。历史工具链选项只选择旧 ABI，不再意味着国服适配后与台服原二进制逐字节相同。

## 构建新增主服务

在 Linux 使用 CMake 3.18+、Ninja/Make 和具有 32 位开发库的 GCC/G++。默认现代模式使用 gnu++14 和旧 libstdc++ ABI；目标 Linux 的 glibc 版本应匹配实际运行环境。STUN 保留 64 位，其他主服务保留 32 位。

在项目根目录执行：

```sh
cmake -S rednf_services -B build-rednf-services -Dremake_verify=OFF -DDNF_JOBS=4
cmake --build build-rednf-services --target df_binaries
```

只配置个别服务可加 `-DDNF_SERVICES="community;relay;stun"`。不支持在本入口选择 game/channel/bridge；它们的现有构建清单没有更改。

auction/point/manager/dbmw 会先构建共享 MySQL/yaSSL，再配置服务，避免首次配置要求已有 libmysqlclient.a。源清单为 201 个 C、33 个 CPP；不构建无关 FreeType/GeoIP，不自动下载任何文件或启动服务。

产物位于 `build-rednf-services/services/modern/<服务>/df_<服务>_r`。

历史模式可选择 `-Dremake_verify=ON -DDF_TC_ROOT=/已准备的工具链根`；上游当前只有准备脚本，没有 c6root/c5root 等工具链本体。不要把缺失工具链理解为还原源码丢失，也不能拿顶层配置成功代替实际编译通过。建议现代、历史模式使用独立构建目录和 `REDNF_DEPENDENCY_BUILD`；不得并发写同一个依赖输出目录。

## 已执行验证

- 15,432 个导入文件逐个校验源与副本哈希；仅记录过的路径调整及 CodePage 适配允许差异。
- 新服务目录有 721 个 CPP、1,361 个 H；2,091 个业务源码/头文件通过严格 UTF-8 检查。
- 现有三个服务及原 Makefile/manifest/README 的 4,987 个文件哈希未变。
- 11 个主服务的 678 个编译源引用（含公共重复引用与兼容源）全部存在。生成的 libmysqlclient.a/trees.o 未作为现成文件伪造。
- relay 历史模式的过时手工对象路径已移除；29 个源文件及链接顺序未变，no-pie 仅用于现代模式。修改前副本和复核哈希保留。
- modern 全部、modern 非 SQL 组、verify 全部的顶层配置及依赖图通过；这不是子服务编译结果。
- 实际导入函数在 i386 独立单测中验证客户端/脚本 GBK、数据库 UTF-8 和中英文往返。

本机 WSL 当前只有 GCC 4.8.5，未在该 Linux 环境发现 CMake；Windows CMake 只用于路径和顶层生成检查。本次没有安装工具链、跑服务、连接数据库或改变虚拟机服务。

## 复核与追溯

Windows 文件/hash 检查：

```powershell
& .\tools\verify_rednf_import.ps1
cmake -P .\rednf_services\tests\audit_service_sources.cmake
```

Linux 编码单测（输出到独立测试目录，不是服务程序）：

```sh
g++ -m32 -std=gnu++11 -Irednf_shared/source/DNFServer/ServerCommon rednf_services/tests/codepage_cn_test.cpp -o /tmp/rednf-codepage-cn-test
/tmp/rednf-codepage-cn-test
```

清单及证据在 [工作记录](../work/rednf-service-source-import-20261015/)，包含 import_manifest、修改前副本、relocation_edits、protected_before/after、verification_receipt、service_source_paths.log、codepage_cn_test.log 和 build_config_audit。

