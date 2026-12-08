#pragma once

#include "CoreMinimal.h"
#include "Document/AkUGCDocument.h"

class FAkUGCPrefabRegistry;
class UWorld;

/** 玩家建造塔位的只读视图（HUD 标注与测试使用）。 */
struct FAkUGCPlayerBuildSlotView
{
    int32 Index = INDEX_NONE;
    FVector Location = FVector::ZeroVector;
    bool bOccupied = false;
};

/**
 * 灰谷隘口（/Game/Maps/TD_GreyValley）：单路蛇形、6 塔位、3 波。
 * 设计坐标 1 单位 = 7 cm；设计 x 映射世界 Y，设计 y 映射世界 -X（相机 yaw 0 俯视时左右一致）。
 * 塔位 allowedTowerTag = tower.player：Bot 不会自动占用，由玩家在准备阶段按 1-6 建造/拆除。
 */
namespace AkUGCGreyValley
{
    inline constexpr int32 SlotCount = 6;
    inline constexpr int32 TowerCost = 100;
    inline constexpr int32 InitialResources = 500;
    inline constexpr double TowerAttackRange = 900.0;
    /** 玩家塔单发伤害（官方 Basic Tower 默认 25，本图按吞吐量上调）。 */
    inline constexpr double TowerAttackDamage = 40.0;
    inline const TCHAR* MapPackage = TEXT("/Game/Maps/TD_GreyValley");

    bool IsGreyValleyMap(const UWorld* World);
    /** 玩家手动建塔的地图（灰谷隘口或兽族城堡）。 */
    bool IsPlayerBuildMap(const UWorld* World);

    /** 构造灰谷隘口完整文档（路径、基地、终点、出生点、6 塔位、三波参数）。 */
    bool BuildDocument(const FAkUGCPrefabRegistry& Registry, FAkUGCProjectDocument& OutDocument, FString* OutError = nullptr);

    /** 文档中玩家可建造的塔位（按 akugc.slot.N 排序）；无玩家塔位时为空。 */
    TArray<FAkUGCPlayerBuildSlotView> GetPlayerBuildSlots(const FAkUGCProjectDocument& Document);

    /**
     * 在塔位 SlotIndex（0 起）建造或拆除玩家塔：空位扣 100 资源建塔（射程 900），已建则拆除并全额返还。
     * 只修改文档，调用方负责重新准备预览。
     */
    bool TogglePlayerTower(FAkUGCProjectDocument& Document, int32 SlotIndex, const FAkUGCPrefabRegistry& Registry,
        bool& bOutBuilt, FString* OutError = nullptr);

    /** 同上，但显式指定造价 / 射程 / 伤害（兽族城堡等地图使用各自数值）。 */
    bool TogglePlayerTower(FAkUGCProjectDocument& Document, int32 SlotIndex, const FAkUGCPrefabRegistry& Registry,
        bool& bOutBuilt, int32 Cost, double Range, double Damage, FString* OutError = nullptr);
}
