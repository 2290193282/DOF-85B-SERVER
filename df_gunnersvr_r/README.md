# df_gunnersvr_r 源码

2026-10-15 从 rednf-master/remake/secsvr/source/gunnersvr 复制的独立安全服务源码，保留原 src/include 子树。文件夹遵循 df_*_r 命名；原运行程序名仍是 gunnersvr，此次未改运行路径或部署程序。

依赖源码保存在 [rednf_shared/secsvr](../rednf_shared/secsvr/)，上游状态见 [原说明](../rednf_shared/secsvr/UPSTREAM_README.md)。本服务未接入新建的 11 服务 CMake 入口；未验证全量编译或与国服业务服务的运行兼容性。业务 XML 原来已采用 GBK，不改 TDR 字段、加密或第三方 UTF-8 XML 处理。

