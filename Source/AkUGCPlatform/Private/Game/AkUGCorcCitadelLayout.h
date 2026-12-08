#pragma once

#include "CoreMinimal.h"
#include "Document/AkUGCDocument.h"

class FAkUGCPrefabRegistry;
class UWorld;

/**
 * 兽族城堡塔防（/Game/Maps/TD_OrcCitadel）：War3 经典塔防布局。
 * 中央是防守的兽族城堡（基地），四条路从东南西北四个方向同时涌入，在城堡外壁汇聚。
 *
 * 坐标（厘米）：世界原点即城堡中心，战场300x300米。
 *   四条 lane（north/south/east/west）各有自己的 path_node，靠 lane 属性区分；
 *   敌人出生点带同样的 lane 值，运行时按 lane 取各自路线。
 *   每条路从外围（距中心120米）向中心推进到27米处的城堡外墙，共3个节点。
 *
 * 塔位：沿城堡外墙四周布置 8 个玩家塔位，形成环形火力圈——这是 War3 塔防「守中心」的核心手感。
 */
namespace AkUGCorcCitadel
{
    inline constexpr int32 SlotCount = 8;
    inline constexpr int32 TowerCost = 100;
    inline constexpr int32 InitialResources = 800;
    /** 地图线性尺度扩大3倍；移速/射程同时缩放以保持已验收的波次时序。 */
    inline constexpr double WorldScale = 3.0;
    inline constexpr double TowerAttackRange = 1100.0 * WorldScale;
    inline constexpr double TowerAttackDamage = 45.0;
    inline constexpr double TowerSlotRadius = 1500.0 * WorldScale;
    /** 城堡外墙半径：敌人推进到该距离即视为攻到城堡。 */
    inline constexpr double CitadelRadius = 900.0 * WorldScale;
    /** 出生点距中心距离。 */
    inline constexpr double SpawnRadius = 4000.0 * WorldScale;
    inline const TCHAR* MapPackage = TEXT("/Game/Maps/TD_OrcCitadel");

    bool IsOrcCitadelMap(const UWorld* World);

    bool BuildDocument(const FAkUGCPrefabRegistry& Registry, FAkUGCProjectDocument& OutDocument, FString* OutError = nullptr);

    /** 四条 lane 的名字（有序）：north / east / south / west。 */
    TArray<FName> GetLaneNames();
}
