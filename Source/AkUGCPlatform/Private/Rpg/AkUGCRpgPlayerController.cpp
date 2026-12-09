#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgHUD.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"

void AAkUGCRpgPlayerController::SetupInputComponent()
{
    // Reuse camera update but not tower building / room / start bindings.
    APlayerController::SetupInputComponent();
    if (!InputComponent) { return; }
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AAkUGCRpgPlayerController::ClickWorld);
    InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AAkUGCRpgPlayerController::InteractNearest);
    InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AAkUGCRpgPlayerController::AttackNearest);
    InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AAkUGCRpgPlayerController::RpgRestart);
    InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot1);
    InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot2);
    InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot3);
    InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot4);
    InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot1);
    InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot2);
    InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot3);
    InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot4);
    InputComponent->BindKey(EKeys::Nine, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot5);
    InputComponent->BindKey(EKeys::Zero, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot6);
    InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AAkUGCRpgPlayerController::ToggleQuestLog);
    InputComponent->BindKey(EKeys::F10, IE_Pressed, this, &AAkUGCRpgPlayerController::ToggleDebugView);
}

void AAkUGCRpgPlayerController::ToggleQuestLog()
{
    if (auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD())) { Hud->ToggleQuestLog(); }
}

void AAkUGCRpgPlayerController::ToggleDebugView()
{
    if (auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD())) { Hud->ToggleDebugView(); }
}

void AAkUGCRpgPlayerController::RpgDebug(int32 Enabled)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        Rpg->SetDebugTraceEnabled(Enabled != 0);
        UE_LOG(LogTemp, Log, TEXT("RPG trigger debugger tracing %s."), Rpg->IsDebugTraceEnabled() ? TEXT("on") : TEXT("off"));
    }
}

void AAkUGCRpgPlayerController::RpgDebugClear()
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>()) { Rpg->ClearDebugTrace(); }
}

void AAkUGCRpgPlayerController::RpgClickDialog(const FString& DialogId, const FString& ButtonId)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        FString Error;
        Rpg->ClickDialogButton(FName(*DialogId), FName(*ButtonId), Error);
    }
}

FName AAkUGCRpgPlayerController::UnitUnderCursor() const
{
    // A unit under the cursor becomes the explicit target; otherwise the runtime picks one.
    const auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    FHitResult Hit;
    return Rpg && GetHitResultUnderCursor(ECC_Visibility, true, Hit) ? Rpg->GetEntityForActor(Hit.GetActor()) : NAME_None;
}

void AAkUGCRpgPlayerController::RpgCast(int32 Slot)
{
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    FString Error;
    Rpg->CastAbilitySlot(Rpg->GetPlayerEntityId(), Slot - 1, UnitUnderCursor(), Error);
}

void AAkUGCRpgPlayerController::RpgUseItem(int32 Slot)
{
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    FString Error;
    Rpg->UseItemSlot(Rpg->GetPlayerEntityId(), Slot - 1, UnitUnderCursor(), Error);
}

void AAkUGCRpgPlayerController::ClickWorld()
{
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    // A visible authored dialog is modal: the click either presses one of its buttons or is swallowed.
    const auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD());
    if (Hud && !Hud->GetDrawnDialogId().IsNone())
    {
        float MouseX = 0.0f, MouseY = 0.0f;
        if (GetMousePosition(MouseX, MouseY))
        {
            const FAkUGCRpgDialogHit* Button = Hud->HitDialogButton(FVector2D(MouseX, MouseY));
            if (Button && Button->bEnabled)
            {
                FString Error;
                Rpg->ClickDialogButton(Button->DialogId, Button->ButtonId, Error);
            }
        }
        return;
    }
    FHitResult Hit;
    if (!GetHitResultUnderCursor(ECC_Visibility, true, Hit)) { return; }
    FString Error;
    const FName Target = Rpg->GetEntityForActor(Hit.GetActor());
    if (Target.IsNone()) { Rpg->MovePlayerTo(Hit.Location, Error); return; }
    const auto S = Rpg->GetSnapshot();
    const auto* Unit = S.Units.FindByPredicate([&](const auto& U) { return U.Id == Target; });
    const auto* Def = Unit ? Rpg->GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Unit->UnitId; }) : nullptr;
    const auto* Prop = Def ? nullptr : Rpg->GetDocument().Doodads.FindByPredicate([&](const auto& D) { return D.Id == Target; });
    if (Def && Def->Faction == EAkUGCRpgFaction::Hostile) { Rpg->Attack(Rpg->GetPlayerEntityId(), Target, Error); }
    else if (Prop) { Rpg->Attack(Rpg->GetPlayerEntityId(), Target, Error); }
    else { Rpg->Interact(Rpg->GetPlayerEntityId(), Target, Error); }
}

void AAkUGCRpgPlayerController::RpgInteract(const FString& TargetId)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    { FString Error; Rpg->Interact(Rpg->GetPlayerEntityId(), FName(*TargetId), Error); }
}
void AAkUGCRpgPlayerController::RpgAttack(const FString& TargetId)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    { FString Error; Rpg->Attack(Rpg->GetPlayerEntityId(), FName(*TargetId), Error); }
}
void AAkUGCRpgPlayerController::RpgMove(float X, float Y)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    { FString Error; Rpg->MovePlayerTo(FVector(X,Y,0),Error); }
}
void AAkUGCRpgPlayerController::RpgRestart()
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        FString Json, Error;
        if (FAkUGCRpgDocumentCodec::ToJson(Rpg->GetDocument(),Json,&Error) && Rpg->LoadProjectJson(Json,Error))
        { Rpg->StartProject(Error); }
    }
}
void AAkUGCRpgPlayerController::InteractNearest()
{
    auto* Rpg=GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>(); if (!Rpg) { return; }
    const auto S=Rpg->GetSnapshot(); const FName PlayerId=Rpg->GetPlayerEntityId();
    const auto* Hero=S.Units.FindByPredicate([&](const auto& U){return U.Id==PlayerId;}); if(!Hero){return;}
    double Best=600*600; FName Target;
    for(const auto& U:S.Units)
    {
        const auto* D=Rpg->GetDocument().Units.FindByPredicate([&](const auto& Def){return Def.Id==U.UnitId;});
        const double Dist=FVector::DistSquared2D(Hero->Location,U.Location);
        if(U.bAlive&&D&&D->Faction==EAkUGCRpgFaction::Neutral&&Dist<=Best){Best=Dist;Target=U.Id;}
    }
    if(!Target.IsNone()){RpgInteract(Target.ToString());}
}
void AAkUGCRpgPlayerController::AttackNearest()
{
    auto* Rpg=GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>(); if (!Rpg) { return; }
    const auto S=Rpg->GetSnapshot(); const FName PlayerId=Rpg->GetPlayerEntityId();
    const auto* Hero=S.Units.FindByPredicate([&](const auto& U){return U.Id==PlayerId;}); if(!Hero){return;}
    const auto* HeroDef=Rpg->GetDocument().Units.FindByPredicate([&](const auto& D){return D.Id==Hero->UnitId;}); if(!HeroDef){return;}
    double Best=HeroDef->AttackRange*HeroDef->AttackRange; FName Target;
    for(const auto& U:S.Units)
    {
        const auto* D=Rpg->GetDocument().Units.FindByPredicate([&](const auto& Def){return Def.Id==U.UnitId;});
        const double Dist=FVector::DistSquared2D(Hero->Location,U.Location);
        if(U.bAlive&&D&&D->Faction==EAkUGCRpgFaction::Hostile&&Dist<=Best){Best=Dist;Target=U.Id;}
    }
    // Nothing hostile in reach: chop the nearest destructible prop instead (wood/ore gathering).
    if(Target.IsNone())
    {
        for(const auto& Prop:Rpg->GetDocument().Doodads)
        {
            const double Dist=FVector::DistSquared2D(Hero->Location,Prop.Location);
            if(Prop.Health<=0||Dist>Best){continue;}
            const auto* PropState=S.Doodads.FindByPredicate([&](const auto& D){return D.Id==Prop.Id;});
            if(PropState&&PropState->bDestroyed){continue;}
            Best=Dist;Target=Prop.Id;
        }
    }
    if(!Target.IsNone()){RpgAttack(Target.ToString());}
}
