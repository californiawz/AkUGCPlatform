# AkUGCPlatform

AkStudio 的 Unreal Engine UGC 创作与运行平台。

## 当前阶段

Phase 2：Phase 0 与 Phase 1 的 Win64 本机技术闭环已完成；Phase 1 真人及独立物理设备外部门禁延期，不记为通过。发布身份保护与恢复、输入预算、沙箱副作用配额、不可误报的自动化最终判定、Go + PostgreSQL Release Registry 不可变分发闭环、Creator Studio/Packaged Player 接入、云项目权限与项目管理、私人/公开作品页、P20.4 异步可信构建和内容寻址制品分发，P20.5 Dedicated Server 按显式 Release 固定会话已经接入并通过 Editor 自动化，P20.6 已提供发布成功率、崩溃率和加载时延的 Registry 聚合摘要，Player 与 Dedicated Server 会自动上报加载、结算和未完成对局；下一步考虑 Asset Pack 白名单试点。

首个垂直切片为“三波合作塔防”。首期只使用官方 Prefab，不开放玩家 C++、插件、任意 Blueprint、任意 UObject 反射或外部网络访问。

## 技术基线

- Unreal Engine 5.8.1：`E:/AkStudio/UnrealEngine`
- Creator：Win64 Editor
- Player：Win64，随后 Android
- Authority：Win64 Dedicated Server
- 脚本：Lua 5.3.4；玩家脚本必须使用独立沙箱
- 后端：Go + PostgreSQL；首个控制面切片见 `Docs/Phase2/ImplementationPlan.md`

## 目录

```text
Build/                  项目构建配置
Config/                 Unreal 项目配置
Docs/ADR/               架构决策记录
Docs/Phase0/            Phase 0 范围与验收
Plugins/AkUGCCore/          共享 ID、Document、Command、Prefab 与校验契约
Plugins/AkUGCAssetRuntime/  SceneDocument 到 Runtime Actor 的投影
Plugins/AkUGCEditor/        Creator Studio Desktop 编辑器入口
Source/AkUGCPlatform/       最小项目宿主模块
Services/ReleaseRegistry/   Go + PostgreSQL 发布控制面
```

## 生成项目文件

```powershell
E:/AkStudio/UnrealEngine/GenerateProjectFiles.bat -project="E:/AkStudio/AkUGCPlatform/AkUGCPlatform.uproject" -game -engine
```

## 编译 Editor

```powershell
E:/AkStudio/UnrealEngine/Engine/Build/BatchFiles/Build.bat AkUGCPlatformEditor Win64 Development "E:/AkStudio/AkUGCPlatform/AkUGCPlatform.uproject" -WaitMutex -FromMsBuild
```

## 构建预演

```powershell
E:/AkStudio/AkUGCPlatform/Build/Build_Win64.bat --list-steps
E:/AkStudio/AkUGCPlatform/Build/Build_Win64.bat --dry-run
```

## 不可破坏的原则

1. `UGC Project Document` 是 Portable 项目的唯一真源。
2. Desktop、App、AI 必须共用 Document、PrefabId、Command、Validator 和 Logic IR。
3. `.umap` 是预览或编译产物，不是 Portable 项目的唯一真源。
4. 平台业务 Lua 与玩家 UGC Lua 必须使用不同 VM 和权限边界。
5. 发布版本不可变，运行端只接受兼容且签名可信的 Release。
