#pragma once

#include "CoreMinimal.h"

struct FAkUGCSceneDocument;

struct AKUGCASSETRUNTIME_API FAkUGCTowerDefensePathNode
{
    FGuid EntityId;
    int64 Order = 0;
    FVector Location = FVector::ZeroVector;
    /** 分路标识：同一 lane 的节点按 order 串成一条路线，不同 lane 互不干扰。 */
    FName Lane = NAME_None;
};

struct AKUGCASSETRUNTIME_API FAkUGCTowerDefensePath
{
    TArray<FAkUGCTowerDefensePathNode> Nodes;

    bool IsEmpty() const;
    int32 Num() const;
    const FAkUGCTowerDefensePathNode* GetNode(int32 Index) const;

    /** 取出指定 lane 的节点（保持原顺序）。Lane 为空时返回全部节点。 */
    TArray<FAkUGCTowerDefensePathNode> GetLaneNodes(FName Lane) const;
    /** 文档中出现过的全部 lane（按名字排序，保证确定性）。 */
    TArray<FName> GetLanes() const;
};

struct AKUGCASSETRUNTIME_API FAkUGCTowerDefensePathBuildResult
{
    bool bSucceeded = false;
    bool bPathPresent = false;
    FAkUGCTowerDefensePath Path;
    FString ErrorPath;
    FString ErrorMessage;
};

class AKUGCASSETRUNTIME_API FAkUGCTowerDefensePathBuilder
{
public:
    static FAkUGCTowerDefensePathBuildResult Build(
        const FAkUGCSceneDocument& Scene,
        bool bRequireUsablePath = false);
};
