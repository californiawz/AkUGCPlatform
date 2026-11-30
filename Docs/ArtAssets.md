# Phase0 美术资源与灯光记录

本文件记录 Phase0 灰盒美术化阶段实际落盘的资源、参数与量化证据，供后续迭代与回归对照。
所有数值均为 2026-10-22 调优后的**现值**，可直接用于复现。

## 1. 外部贴图来源

| 资源 | 来源 | 许可 | 包内路径 |
| --- | --- | --- | --- |
| `mossy_cobblestone_*_2k` (diff / nor_gl / rough / ao) | Poly Haven — https://polyhaven.com/a/mossy_cobblestone | CC0 | `/Game/Art/Textures/Ground/T_MossyCobble_{D,N,R,AO}` |
| `dikhololo_night_2k.hdr` | Poly Haven — https://polyhaven.com/a/dikhololo_night | CC0 | 未导入包内，仅作为环境反射参考 |

原始文件保存在 `ArtSource/mossy_cobblestone/`（diff / nor_gl / rough / ao）与 `ArtSource/HDR/`，引入日期 2026-10-22。
导入后统一生成 2K 贴图，采样使用 World-Aligned UV（见下）而非网格 UV。

## 2. 材质（BPS 源在 `ArtSource/Materials/*.bps`）

三个材质均由 BPS 编译生成，状态 `bps-owned-clean`，引擎编译 `engineCompileSucceeded: true`。

### M_StoneGround（`/Game/Art/Materials/M_StoneGround`）

| 参数 | 值 |
| --- | --- |
| `WorldUVScale` | 0.004 |
| `Tint` | (0.34, 0.38, 0.33, 1.0) |
| `Desaturation` | 0.55 |
| `RoughnessBase` | 0.82 |
| `RoughnessVariation` | 0.3 |
| `SpecularScale` | 0.15 |
| `NormalStrength` | 1.0 |

关键设计：UV 用 `WorldPosition.rg * WorldUVScale`，因为 Phase0 地面由运行时 Prefab 生成的 2000×1000 单块网格构成，使用网格 UV 会把整张贴图拉伸成一条纹；世界投影保证石块尺寸与物体大小无关。`Tint` 偏冷灰绿 + 0.55 去饱和，用于压掉原贴图的暖褐色调，让暖光只在火光附近出现。

### M_StoneWall（`/Game/Art/Materials/M_StoneWall`）

与 `M_StoneGround` 同结构（世界投影 + 去饱和 + 石面粗糙度），用于墙体、基地、终点与塔。参数沿用上方默认值。

### M_EmissiveFire（`/Game/Art/Materials/M_EmissiveFire`）

| 参数 | 值 |
| --- | --- |
| `FireColor` | (1.0, 0.36, 0.10, 1.0) |
| `Intensity` | 2.2 |

输出 `emissiveColor = FireColor * Intensity`。用于敌方单位与刷怪点，提供「敌人在热区」的辨识度。

### Prefab → 材质映射

`Plugins/AkUGCAssetRuntime/Source/AkUGCAssetRuntime/Private/Entity/AkUGCRuntimeEntityActor.cpp:24` `ResolvePrefabMaterial`：

| Prefab | 材质 |
| --- | --- |
| `official.environment.ground` | `M_StoneGround` |
| `official.environment.wall` / `official.gameplay.base` / `official.gameplay.goal` / `official.tower.basic` | `M_StoneWall` |
| `official.unit.basic_enemy` / `official.gameplay.enemy_spawn` | `M_EmissiveFire` |
| 其它（含路径节点） | `nullptr`（保留引擎默认材质，避免与地面 z-fighting） |

加载失败时静默回退默认材质，美术层不会让场景失败。

## 3. Phase0 灯光与后期（`/Game/Maps/Phase0`）

所有灯光 actor 均以 `Art_` 前缀命名，`mobility = Movable`，`castShadows = true`。

| Actor | 类型 | 强度 | 衰减/参数 | 位置 | 说明 |
| --- | --- | --- | --- | --- | --- |
| `Art_Moonlight` | DirectionalLight | 2.5 | 色 (0.055, 0.120, 0.392) 线性，旋转 (-52, -28, 0) | — | 冷蓝主基调 |
| `Art_FillLight` | DirectionalLight | 0.8 | 色 (0.014, 0.027, 0.107) 线性，旋转 (-18, 152, 0) | — | 反向补光，抬起暗部轮廓 |
| `Art_FirePit_01/02` | PointLight | 150 | atten 450，色 (1.0, 0.147, 0.014) | (80, ±420, 150) | 近端两处火光池 |
| `Art_FirePit_03/04` | PointLight | 150 | atten 450，同上 | (1420, ±420, 150) | 远端两处火光池 |
| `Art_Brazier_Center` | PointLight | 240 | atten 600 | (750, 0, 190) | 场地中心火盆 |
| `Art_Brazier_Base` | PointLight | 220 | atten 520，色 (1.0, 0.42, 0.14) | (1600, 0, 165) | 基地专属暖光，见下 |
| `Art_Fog` | ExponentialHeightFog | — | density 0.014，startDistance 200，色 (0.447, 0.638, 1.0)，volumetric off | — | 冷雾拉开纵深 |
| `Art_PostProcess` | PostProcessVolume | — | Bloom 0.15 / BloomThreshold 0.4 / ExposureBias -0.4 / MinBrightness 0.55 / MaxBrightness 1.0 / Method Manual | — | 限制高光溢出，压掉泛白 |

`Art_Brazier_Base` 是回归修复时新增的：基地坐落在场景最远端 x=1600，把火池强度从过曝值收小后它彻底脱离光照范围，屏幕上是纯黑方块（基地是战术目标，不可读本身就是视觉 bug）。给它单独一盏 220/520 的暖光后，基地 ROI 归因像素从 0/2418 恢复到 1331/2418。

### 亮度量化曲线（三轮口径一致，均由像素门禁同方法统计）

| 轮次 | 火光强度 | 全帧 `pix>250` 过曝像素 | 全帧平均亮度 |
| --- | --- | --- | --- |
| 初版 | 26000 | 162985 | 99 |
| 第二轮 | 900 | 3224 | 67 |
| 现值 | 150 / 240 / 220 | 269 | 45.7 |

基地 ROI 亮度（`official.gameplay.base` 投影矩形内 `channel_max` 均值）：

| 状态 | 均值 |
| --- | --- |
| 初版过曝 | 169.3 |
| 收光后（未补光） | 15.1 |
| 现值（补 `Art_Brazier_Base`） | 110.4 |

## 4. 视觉回归

- 自动化：`uw` 单人冒烟 `[AkUGCSoloSmoke] Passed Score=1400`
- HUD 截图：`hud_capture: true`
- 像素门禁：`Tools/Tests/scene_visual_gate.py` 全部通过（ground 129968/129973、base 1331/2418、tower.basic 2345/6512 与 766/7257），阈值 `count >= 24 且 count/eligible >= 0.04`

抓图实现见 `Plugins/AkUGCEditor/.../AkUGCSceneVisualEvidence.cpp:237 OnScreenshot`，使用 `FScreenshotRequest::RequestScreenshot` + `OnScreenshotCaptured`。

## 5. 已知差距（诚实记录）

- 地面/墙体仍是引擎基础几何体，没有自定义模型与道具（栈道、植被、桶、碎石）；
- HUD 是功能性暗色面板，未做参考视频的描边与图标风格化；
- 火光为单色点光，没有 flicker 动画与粒子；
- 远景缺少参考视频的建筑群与地形起伏。

以上属于后续阶段，不在 Phase0 灰盒美术化范围内。

## 6. 2026-11-27 夜景重构（对齐参考图）

### 材质（`ArtSource/Materials/*.bps`，均 `bps-owned-clean` + 引擎编译通过）

`/Game/Art/Textures/**` 在当前工程中不存在，若沿用旧贴图方案材质只能回退默认材质（灰白体块）。本轮改为**纯程序化、零贴图**：

| 材质 | 语义 | 关键参数 |
| --- | --- | --- |
| `M_StoneGround` | 暗夜草坪 | `GrassDark=(0.042,0.108,0.032)`、`GrassLight=(0.078,0.170,0.052)`、`PatchScale=0.0035`、`PatchContrast=0.65`、`Roughness=0.9`、`Specular=0.08`；用 `WorldPosition.x/y` 双向 `Sine` 乘积做有机斑驳 |
| `M_StoneWall` | 暖灰石墙 | `StoneBase=(0.128,0.116,0.098)`、`StoneWarm=(0.196,0.166,0.128)`、`PatchScale=0.008`、`Roughness=0.85`、`Specular=0.12`；`x/z` 双向 `Sine` |
| `M_EmissiveFire` | Unlit 火光 | `FireColor=(1.0,0.38,0.10)`、`Intensity=3.2`、`CoreColor=(1.0,0.82,0.42)`，`Mix=lerp(Bright,Core,0.35)` → `emissiveColor` |

运行时绑定路径沿用 `AkUGCRuntimeEntityActor.cpp::ResolvePrefabMaterial()` 的硬编码，不需改 C++。

### 灯光（`Content/Maps/Phase0.umap`）

| Actor | 现值 |
| --- | --- |
| `Art_Sunlight`（Directional） | Intensity `1.15`，颜色 `(0.50,0.54,0.44)` |
| `Art_FillLight`（Directional） | Intensity `0.22`，颜色 `(0.48,0.52,0.44)` |
| `Art_SkyLight` | Intensity `0.42`，颜色 `(0.20,0.24,0.34)` |
| `Art_Fog`（ExponentialHeightFog） | Density `0.006`、HeightFalloff `0.22`、Inscattering `(0.030,0.048,0.070)`、StartDistance `600` |
| `Art_PostProcess` | AE 锁定 `Min=Max=0.18`、`ExposureCompensation=-0.45`、Bloom `0.9`、Vignette `0.45`、Saturation `(1.0,1.06,0.96)`、Gain `(1.0,1.03,1.05)` |
| `Art_FirePool_*`（8 盏 PointLight，新增） | Intensity `820`、半径 `1150`、`FalloffExponent=2.4`、色 `(1.0,0.42,0.12)`、Movable、关闭阴影 |

火光池位置绑定场景语义锚点：`VillageNW_Well(-5200,7400)`、`VillageNW_Inn(-1600,7400)`、`VillageNW_House(-5600,5200)`、`VillageSE_Forge(-1000,-6000)`、`VillageSE_House(2200,-6400)`、`Base_Core(8200,0)`、`Base_Market(9200,-3600)`、`RoadMid_West(-2600,120)`，Z `300`。

### 量化验收（编辑视口抓图，1600×623）

| 状态 | 平均亮度 | p50 | p95 | RGB 均值 |
| --- | --- | --- | --- | --- |
| 改前（白天） | 145.7 | 150 | 210 | 155/148/92 |
| 夜景首版（欠曝） | 19.6 | 12 | 37 | 15/19/37 |
| 现值 | 34.0 | 22 | 96 | 36/36/14 |
| 参考图（截图 ROI） | 42.0 | 34 | 97 | 42/43/29 |

高光分布（p95）已与参考图对齐；中间调与蓝通道仍略低于参考图，后续可在 PIE（含后期体积实际生效）里再校正一轮。

复现脚本：`Saved/AIAgent/scripts/tune_night{,2..8}.ts`（`uw.script.run` + `level-lib`）。

---

## Phase0 布景重建 v2（2026-11-27，按参考 TD 竖屏截图全量重排）

上方「灯光/量化验收」为早期夜景版本；v1（高台 + KayKit 色块房）已被本节 v2 取代。备份：`Saved/LevelBackup/Phase0_before_rebuild2_20261127_205331.umap`。

### 布局（全部 `StaticMeshActor`，标签前缀 `TD_`，相机朝 +Y 俯视）

| 组 | 内容 | 关键参数 |
| --- | --- | --- |
| 地面 | `TD_World` 平面（`MI_Meadow`）+ `TD_Lawn` 圆柱（`MI_Lawn`） | 草原 scale 900；村庄草盘 r=7500，顶面 z=5 |
| 外圈 TD 环路 | `TD_Ring0..` 40 段（`MI_Sand`） | R=7000，宽 900；与河流相交处换 `TD_Bridge*`（K2_bridge） |
| 内环/广场/放射路 | `TD_InRing*` R=2900 宽 420；`TD_Plaza` r=1100；`TD_Radial{25,90,150,210,270,330}` 宽 400 | 6 条放射路连外圈 |
| 河流 | `TD_River0..5`（`MI_RiverBlue2`）+ `TD_Bank*` | 画面左侧 S 形，宽 1200 |
| 村庄 | `TD_BellTower`、`TD_Inn`、`TD_Blacksmith`、`TD_Stable`、`TD_House0..17`、`TD_Well` | Village 套件 scale 3.6–4.6；屋顶 ≈80% `RoofTiles_Red`、其余青色 |
| 农田/牧场 | `TD_Farm0..5`（farm_wheat/plot）；`TD_PadFence*` 圆形木栅 + `TD_PadShed` | 农田在河边、牧场在前景中部（对应参考图围栏圈） |
| 防御塔位 | `TD_Tower0..2`（K2_watchtower） | 外圈路前沿三个塔位 |
| 外围 | `TD_Fence*` 前半圈木栅、`TD_Mill`+`TD_MillBlades`、`TD_Massif*` 白色岩体 + `TD_Moss*` | 风车在前景路外；岩体在右下角 |
| 植被 | `TD_TreeOut*` 300 棵外围林带、`TD_TreeIn*` 34 棵、`TD_Dress*` 160 草丛/花、`TD_RiverDec*` | 叶色三档 `MI_Leaf`/`MI_LeafDeep`/`MI_LeafGold`（约 12–20% 金黄） |

### 新增材质实例（仅新增，`/Game/TD/Art3/Mats/`）

`MI_Lawn`、`MI_Meadow`、`MI_Sand`、`MI_Plaza`、`MI_Bank`、`MI_Cliff`、`MI_RiverBlue2`（父 `M_TD_Kit2`，参数 `Tint/Mottle/Brightness`）；`MI_Leaf`、`MI_LeafDeep`、`MI_LeafGold`、`MI_RockLight`、`MI_RiverBlue`（父 `FBXLegacyPhongSurfaceMaterial`，参数 `DiffuseColor`）。`MI_River` 已不再使用。

### 灯光 / 后处理现值

`Art_Sunlight` 8.0、旋转 (-33, 120)、色 (1.0,0.86,0.66)；`Art_FillLight` 强度 0 且隐藏（修复「多个定向光源争用前向着色」警告）；`Art_PostProcess`：Manual 曝光、Bias `-0.5`、Saturation W `0.86`、Gain `(1,1,0.96)`、Contrast `1.06`。

量色（1600×623 视口，ROI 中部）：mean 137 / p50 132 / p95 204 / sat 140 / RGB 127-146-78；参考图 128 / 128 / 218 / 130 / 118-136-78。

### 踩坑（v2 新增）

1. **`MaterialEditingLibrary.SetMaterialInstance*ParameterValue` 对 `DuplicateAsset` 出来的 MI 会追加重复参数条目**，渲染取第一条（旧值），所以「改了颜色没变化」。修复：直接改 `mi.VectorParameterValues` / `ScalarParameterValues` 数组，先去重再 `Set`，见 `Saved/AIAgent/scripts/rb10_fixmi.ts`。
2. `FBXLegacyPhongSurfaceMaterial` 子实例的 `DiffuseColor` 对亮度极敏感：>0.3 的绿会过曝成荧光绿，林叶建议 G ≤ 0.35。
3. 两盏定向光都参与前向着色会出警告且发灰，补光需关闭/隐藏。
4. `K2_SetActorLocation` 不可用（移动只能删 + 重 spawn）；`K2_SetActorRotation` 可用。
5. `AutoExposureMethod`：0=Histogram、1=Basic、2=Manual；`FVector4` 必须用 `X/Y/Z/W` 赋值。

复现脚本：`Saved/AIAgent/scripts/rb1_base.ts` → `rb2_props.ts` → `rb4_village.ts` → `rb5_polish.ts` → `rb6_cliff.ts` → `rb9_river.ts` → `rb11_tone.ts` → `rb13_pp.ts`。

### v2.1 「干净画风」收敛（2026-11-28）

- 减量：删除 `TD_Dress*`(160)、`TD_RiverDec*`(32)、`TD_Moss*`(18)、`TD_PadHay`、`TD_Massif*`/`TD_Cliff*`，外围树 300→120、内部树 34→12。
- 去噪：所有 `M_TD_Kit2` 子实例 `Mottle=0`；草地 `MI_Lawn (0.25,0.36,0.14)`、`MI_Meadow (0.16,0.24,0.10)`，树叶降饱和（`MI_Leaf (0.10,0.22,0.06)`）、河 `(0.10,0.22,0.32)`。
- 光：Sun 5.0 暖白 (1,0.95,0.86)、SkyLight 3.2、雾 0.0009/start 9000；PP 饱和 0.80、对比 0.96、Bloom 0.15、无暗角、Bias -0.3。
- 备份：`Saved/LevelBackup/Phase0_before_clean_20261128_120604.umap`；脚本 `rb14_clean.ts`、`rb15_nomassif.ts`、`rb16_lawn.ts`。

## Phase0 v3：自制风格化模型套件（2026-11-28）

- 生成器：`Tools/Editor/gen_stylized_kit.py`（纯 Python + numpy，可重跑），输出 OBJ 到 `Saved/ArtGen/StylizedKit/`，Z 轴朝上、单位厘米、按材质槽分组。
- 导入位置：`/Game/TD/Art4/Meshes/SM_SK_*`（共 17 个：House_A/B/C、BellTower、Tower、Windmill、Well、Bridge、Fence、FieldWheat/FieldGreen、Tree_A/B、Pine、Bush、Rock_A/B）。
- 材质：`/Game/TD/Art4/Mats/MI_SK_*`，共 16 个纯色实例，父材质 `M_TD_Kit2`，`Mottle=0`，按槽名（Wall/Roof/Wood/Stone/Window/Leaf…）自动绑定。
- 场景替换：`Saved/AIAgent/scripts/art4_swap.ts` 按旧网格名映射成新网格，位置和旋转不变，缩放按包围盒等比换算。共替换 236 个物体，旧 Kenney/KayKit/Quaternius 低模已全部撤出 Phase0。
- 导入踩坑：Interchange 的 OBJ 导入器遇到 `g` 分组会把一个模型拆成多个网格，没有 `vt` 时还会触发 `UVs.IsValidIndex` 断言。生成器已改成只写 `usemtl`，并输出平面投影 UV。
- 备份：`Saved/LevelBackup/Phase0_before_art4_20261128_130011.umap`。

## Phase0 v4：Medieval Village MegaKit 重建 + 光照破案（2026-11-30）

素材：`C:\Users\easonwwang\Downloads\Medieval Village MegaKit[Standard]\`（Quaternius CC0，已全量导入 `/Game/Village`）。自制 kit 与旧 TD 低模已全部撤出 Phase0，当前约 3506 个 actor。

### 光照：SkyLight 环境光为 0 的根因与修法（关键）

- **判定实验**：把 `Art_Sunlight` 的 `SetIntensity(0.0)`，若整幅画面全黑（只剩天空穹顶），说明 SkyLight 贡献≈0，即它捕获到的是黑色。阴影死黑、对比过硬都源于此，不是太阳参数问题。
- **根因**：SkyLight 默认 Static（Mobility=0）不参与运行时捕获；`RecaptureSky()` 也从未调用，捕获缓冲一直是黑的。
- **最终方案（无警告）**：`SetMobility(2)`（Movable）→ `SetRealTimeCapture(false)` → `SetIntensity(1.1)` + `SetIndirectLightingIntensity(1.0)` + `SetMinOcclusion(0.0)` + `SkyDistanceThreshold=100` + `bCaptureEmissiveOnly=false` → **手动 `RecaptureSky()`**。
- **弃用 `SetRealTimeCapture(true)`**：确实能立刻提亮，但视口常驻红字「实时捕获的天空光至少需要一个 Atmosphere 或 IsSky 网格体」；`Art_SkyAtmosphere` 已删除且**不要恢复**（与 unlit `Art_SkyDome` 冲突并触发该警告）。
- `ExponentialHeightFogComponent` 的 `GetFogDensity/GetFogMaxOpacity` 等 getter 不存在（只有 setter）；`IsSky` 在 BPS 1.4 不支持。
- 高度雾在编辑器视口不生效（`ShowFlag.Fog 1` 也无效），不要用它调氛围；当前 `Art_Fog` 近似关闭（密度 1e-7 / MaxOpacity 0.18 / StartDistance 8000），远景通透不发灰。
- 当前定稿：SkyLight 1.1、Sun 6.0 暖白 (1.0,0.95,0.86)、`Art_PostProcess` 固定曝光 Min=Max=1.0。

### 地面斑块真因

`MI_Ground_Grass` 的 `TileSize`/`MacroSize` 过大 + `Flatness` 压平细节才会出现大块脏斑。定稿：`Tint(0.45,0.70,0.28)`、`MacroTint(0.96,1.04,0.90)`、`TileSize 900`、`MacroSize 9000`、`MacroAmount 0.16`、`Flatness 0.30`、`Roughness 0.95`，贴图 `T_Noise_Terrain`。改 MI 走 BPS：`uw.blueprint.bps-compiler { op:"compile", source_file_path:"Saved/AIAgent/bps/village/MI_Ground_Grass.bps", allow_overwrite:true }`（参数名是 `op`，不是 `action`）。

### 构图 / 撒点

- 相机 `(400,-8200,1150)` / pitch -7 / yaw 92 是消除地平线接缝的关键；远景林带 `MV_belt_*` 379 个（半径 7600–10800）把地平线完全包住；相机在环内不会变成贴脸树墙。
- 植被细节 `MV_det_*` 约 1862 个（grass 1200 / clover 171 / flower 422 / bush 60 / rock 7 / mushroom 2），避让基准 = 非 `MV_det_*` 的 actor 网格（CELL 700，3×3 邻域）。
- MegaKit 自然模块网格路径形如 `/Game/Village/.../Nature/<Name>/StaticMeshes/<Name>`。

### 本轮踩坑补充

- Puerts 里 **`UE.ComponentMobility` 类型不存在**，`SetMobility` 只能传数字（2 = Movable）。
- 全局 `GetWorld`、`comp.GetStaticMesh()`、`GetPathName()`、`K2_SetActorLocation`、`GetAllActorsOfClass`、`Modify`、`MarkRenderStateDirty`、PostProcessComponent 的 `c.Settings`、`NewObject(InstancedStaticMeshComponent, actor)` 均不可用。
- 可用：`(UE as any).StaticMesh.Load(...)`、`SetStaticMesh/SetMaterial/SetCastShadow`、`a.SetActorScale3D(new Vector(x,y,z))`、`GetComponentByClass`、`findActorByLabel`、`getAllLevelActors`、`setViewportCamera`、`saveCurrentLevel`、`spawnStaticMeshActor`、`deleteActor`、所有 `SetXxx` 型 setter。
- 保存时弹「无法从版本控制检出！（/Game/Maps/Phase0）」属正常，日志仍有 `SAVEPACKAGE ... Phase0.umap` 成功。

复现脚本：`Saved/AIAgent/scripts/v_sky_captured.ts` → `v_light_tune.ts` → `v_fog_min.ts`，探针 `v_probe_final.ts`。

### v4.1（道路可见化 + 地面去绿 + 减树）

- **地面改为土/砂砾**：`MI_Ground_Dirt`（父材质 `M_VillageWorldTex`）定稿 `BaseTex=MacroTex=T_Noise_Terrain`、`Tint(0.66,0.62,0.55)`、`MacroTint(0.74,0.70,0.63)`、`TileSize 800`、`MacroSize 22000`、`MacroAmount 0.05`、`Roughness 1.0`、`Flatness 0.0`。项目内没有真实泥土贴图，靠噪声 + 灰度 Tint 得到压实的浅褐土面。
- **地面"浅色方格补丁"真因（已用红色 Tint 验证）**：不是额外 actor，也不是贴图平铺。地面只有 `Plane|MI_Ground_Dirt` 两个（`MV_ground_1` 与隐藏的 `MV_ground_0`）；把地面 Tint 临时改纯红后，只有**道路之间的缝隙**变红，其余大面积灰褐全是 `Plane|MI_Road_Cobble` 的 24 块路面。所以"补丁感"是**土面与路面明度差过大**造成的。修法：把土面 Tint/MacroTint 拉到与石板接近的中灰褐 —— 不要再去改 TileSize 追这个假象（曾试 1900/3500/6000/12000，只会把土面变成碎石/沥青并让贴图重复放大）。
- **道路（八卦式出口）**：8 条辐条 `MV_spoke_0..7` 半径 12000、`scale(240, 10, 1)`（10 m 宽、yaw 0/45/…/315、z=8）；双环 `MV_ring_in_0..7`（半径 6200，`47,6,1`）与 `MV_ring_out_0..7`（半径 12500，`96,6,1`）；中心广场 `MV_plaza_1` `(0,0,11)` `scale(72,72,0.02)`。路面 `MI_Road_Cobble` 定稿 `T_UnevenBrick_BaseColor/Normal` + `Tint(0.62,0.62,0.66)` + `MacroTint(0.54,0.55,0.60)` + `TileSize 160` + `MacroSize 4200` + `MacroAmount 0.12` + `Roughness 0.95`。
- **减树**：`N_Bark_NormalTree` 等从 204 降到 173（百分位法，保留外圈林带完整、内圈抽稀）。
- 判读技巧：空中判读放射路网需要 ≥26° 俯角且高度 ≥3000（机位 `(0,-9000,3400) pitch -26 yaw 90`）；平视定稿机位仍是 `(400,-8200,1150) pitch -7 yaw 92`。`capture-viewport` 会带编辑器选中描边/gizmo，截图前先取消选中。
