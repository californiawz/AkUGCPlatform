#include "Rpg/AkUGCRpgAnimationSet.h"

namespace
{
    struct FClipRule
    {
        /** Substring of the model path that selects this rule. */
        const TCHAR* Match;
        const TCHAR* Idle;
        const TCHAR* Walk;
        const TCHAR* Attack;
    };

    // Asset paths come from the content browser: /Game/Fab holds one single-clip character, the WoW sets hold the
    // locomotion and attack clips per creature family.
    const FClipRule Rules[] = {
        {
            TEXT("/Game/Fab/MedievalAssassinGirl"),
            TEXT("/Game/Fab/MedievalAssassinGirl/SK_MedievalAssassinGirl_Anim.SK_MedievalAssassinGirl_Anim"),
            TEXT("/Game/Fab/MedievalAssassinGirl/SK_MedievalAssassinGirl_Anim.SK_MedievalAssassinGirl_Anim"),
            TEXT("/Game/Fab/MedievalAssassinGirl/SK_MedievalAssassinGirl_Anim.SK_MedievalAssassinGirl_Anim"),
        },
        {
            TEXT("/Game/WoWAuthorized/Creatures/Gnoll"),
            TEXT("/Game/WoWAuthorized/Creatures/Gnoll/A_WoW_Gnoll_EmoteWork_V0.A_WoW_Gnoll_EmoteWork_V0"),
            TEXT("/Game/WoWAuthorized/Creatures/Gnoll/A_WoW_Gnoll_Run_V0.A_WoW_Gnoll_Run_V0"),
            TEXT("/Game/WoWAuthorized/Creatures/Gnoll/A_WoW_Gnoll_AttackUnarmed_V0.A_WoW_Gnoll_AttackUnarmed_V0"),
        },
        {
            TEXT("/Game/WoWAuthorized/Characters/HumanFemale"),
            TEXT("/Game/WoWAuthorized/Characters/HumanFemale/SK_WoW_HumanFemale_Anim.SK_WoW_HumanFemale_Anim"),
            TEXT("/Game/WoWAuthorized/Characters/HumanFemale/SK_WoW_HumanFemalehumanfemale_Walk__ID_4_variation_0__humanfemale.SK_WoW_HumanFemalehumanfemale_Walk__ID_4_variation_0__humanfemale"),
            TEXT("/Game/WoWAuthorized/Characters/HumanFemale/SK_WoW_HumanFemalehumanfemale_AttackUnarmed__ID_16_variation_0__humanfemale.SK_WoW_HumanFemalehumanfemale_AttackUnarmed__ID_16_variation_0__humanfemale"),
        },
    };
}

bool FAkUGCRpgAnimationSet::ResolveForModel(const FString& ModelPath, FAkUGCRpgAnimationSet& OutSet)
{
    OutSet = FAkUGCRpgAnimationSet();
    if (ModelPath.IsEmpty())
    {
        return false;
    }
    for (const FClipRule& Rule : Rules)
    {
        if (ModelPath.Contains(Rule.Match, ESearchCase::IgnoreCase))
        {
            OutSet.Idle = Rule.Idle;
            OutSet.Walk = Rule.Walk;
            OutSet.Attack = Rule.Attack;
            return OutSet.IsValid();
        }
    }
    return false;
}

const FString& FAkUGCRpgAnimationSet::ClipFor(bool bMoving) const
{
    return (bMoving && !Walk.IsEmpty()) ? Walk : Idle;
}
