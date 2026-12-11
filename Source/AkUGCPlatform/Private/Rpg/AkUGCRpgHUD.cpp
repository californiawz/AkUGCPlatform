#include "Rpg/AkUGCRpgHUD.h"
#include "Rpg/AkUGCRpgNetSubsystem.h"
#include "Rpg/AkUGCRpgScreenSelect.h"
#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace AkUGCRpgHUDPrivate
{
    const FLinearColor Panel(0.02f, 0.03f, 0.05f, 0.78f);
    const FLinearColor Title(0.35f, 0.95f, 0.75f);
    const FLinearColor Body(0.92f, 0.92f, 0.92f);
    const FLinearColor Dim(0.65f, 0.7f, 0.75f);
    const FLinearColor Gold(1.0f, 0.82f, 0.4f);
    const FLinearColor Story(0.45f, 0.92f, 1.0f);

    /** Replaces author-written {variable} placeholders with the current scalar values; unknown ids read as 0. */
    FString Interpolate(const FString& Text, const TMap<FName, int32>& Variables)
    {
        FString Out;
        int32 Cursor = 0;
        FAkUGCRpgDocumentCodec::VisitPlaceholders(Text, [&](int32 Start, int32 Length, FName Id)
        {
            Out += Text.Mid(Cursor, Start - Cursor);
            Out += FString::Printf(TEXT("%d"), Variables.FindRef(Id));
            Cursor = Start + Length;
        });
        Out += Text.Mid(Cursor);
        return Out;
    }

    FLinearColor FactionColor(EAkUGCRpgFaction Faction)
    {
        switch (Faction)
        {
        case EAkUGCRpgFaction::Friendly: return FLinearColor(0.45f, 1.0f, 0.55f);
        case EAkUGCRpgFaction::Hostile: return FLinearColor(1.0f, 0.42f, 0.36f);
        default: return FLinearColor(1.0f, 0.88f, 0.55f);
        }
    }
}

void AAkUGCRpgHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    DialogHits.Reset();
    DrawnDialogId = NAME_None;
    Super::EndPlay(EndPlayReason);
}

void AAkUGCRpgHUD::DrawHUD()
{
    using namespace AkUGCRpgHUDPrivate;
    Super::DrawHUD();
    const auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Canvas || !Rpg || !Rpg->HasProject()) { return; }
    const FAkUGCRpgSnapshot S = Rpg->GetSnapshot();
    const FAkUGCRpgDocument& Doc = Rpg->GetDocument();
    // The connection hint is drawn first so no panel can cover it: a frozen picture needs an explanation on top.
    DrawLinkHint();
    DrawSpectatorPanel();
    UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
    const float W = Canvas->ClipX, H = Canvas->ClipY;
    // 相机 roll：血条与选框要跟着转，才能和"随相机旋转的拾取椭圆"保持一致。文字保持水平（可读性优先，
    // War3 里名字标签也不随镜头滚转），这是刻意的取舍。
    const double CameraRoll = GetOwningPlayerController() && GetOwningPlayerController()->PlayerCameraManager
        ? GetOwningPlayerController()->PlayerCameraManager->GetCameraRotation().Roll : 0.0;
    const bool bRolledView = FMath::Abs(CameraRoll) > 0.5;
    const float LineHeight = 20.0f;
    const auto TextWidth = [&](const FString& Text, float Scale)
    {
        float Width = 0.0f, Height = 0.0f;
        GetTextSize(Text, Width, Height, Font, Scale);
        return Width;
    };
    // Character-by-character wrapping keeps author-written CJK text inside its panel without a rich text widget.
    const auto WrapLine = [&](const FString& Text, const FLinearColor& Color, float MaxWidth, TArray<TPair<FString, FLinearColor>>& Out)
    {
        if (Text.IsEmpty() || TextWidth(Text, 1.0f) <= MaxWidth)
        {
            Out.Emplace(Text, Color);
            return;
        }
        FString Current;
        for (int32 Index = 0; Index < Text.Len(); ++Index)
        {
            const FString Candidate = Current + Text[Index];
            if (!Current.IsEmpty() && TextWidth(Candidate, 1.0f) > MaxWidth)
            {
                Out.Emplace(Current, Color);
                Current = Text.Mid(Index, 1);
            }
            else
            {
                Current = Candidate;
            }
        }
        if (!Current.IsEmpty()) { Out.Emplace(Current, Color); }
    };
    const auto Centered = [&](const FString& Text, float X, float Y, const FLinearColor& Color, float Scale)
    {
        DrawText(Text, Color, X - TextWidth(Text, Scale) * 0.5f, Y, Font, Scale);
    };
    const auto Bar = [&](float X, float Y, float Width, float Height, double Ratio, const FLinearColor& Color)
    {
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.65f), X, Y, Width, Height);
        DrawRect(Color, X + 1, Y + 1, FMath::Max(0.0f, (Width - 2) * static_cast<float>(FMath::Clamp(Ratio, 0.0, 1.0))), Height - 2);
    };
    const auto DisplayName = [](const auto& List, FName Id) -> FString
    {
        const auto* Found = List.FindByPredicate([Id](const auto& E) { return E.Id == Id; });
        return Found ? Found->DisplayName : Id.ToString();
    };
    // Authored dialogs are the only modal UI: the last visible one owns the panel, the shade and the clicks.
    const auto PaintDialogs = [&]()
    {
        DialogHits.Reset();
        DrawnDialogId = NAME_None;
        const FAkUGCRpgDialogState* Visible = nullptr;
        for (const auto& Candidate : S.Dialogs)
        {
            const bool bKnown = Doc.Dialogs.ContainsByPredicate([&Candidate](const auto& D) { return D.Id == Candidate.DialogId; });
            if (Candidate.bVisible && bKnown) { Visible = &Candidate; }
        }
        if (!Visible) { return; }
        const auto* DialogDef = Doc.Dialogs.FindByPredicate([Visible](const auto& D) { return D.Id == Visible->DialogId; });
        DrawnDialogId = Visible->DialogId;
        // Wrap before measuring so long author text never widens the panel past the screen.
        const float MaxWidth = FMath::Max(240.0f, FMath::Min(W * 0.55f, 660.0f));
        TArray<TPair<FString, FLinearColor>> Content;
        if (!DialogDef->DisplayName.IsEmpty()) { Content.Emplace(DialogDef->DisplayName, Title); }
        WrapLine(Rpg->DialogMessage(Visible->DialogId), Body, MaxWidth - 36.0f, Content);
        if (Content.IsEmpty()) { Content.Emplace(FString(TEXT(" ")), Body); }
        float ContentWidth = 0.0f;
        for (const auto& Line : Content) { ContentWidth = FMath::Max(ContentWidth, TextWidth(Line.Key, 1.05f)); }
        // A greyed button keeps its slot and size: only its colour changes and its click is rejected.
        TArray<TPair<FString, bool>> Buttons;
        float ButtonsWidth = 0.0f;
        for (const auto& ButtonState : Visible->Buttons)
        {
            const auto* ButtonDef = DialogDef->Buttons.FindByPredicate([&ButtonState](const auto& B) { return B.Id == ButtonState.ButtonId; });
            Buttons.Emplace(ButtonDef ? ButtonDef->Text : ButtonState.ButtonId.ToString(), ButtonState.bEnabled);
            ButtonsWidth += TextWidth(Buttons.Last().Key, 1.05f) + 34.0f;
        }
        if (Buttons.Num() > 1) { ButtonsWidth += (Buttons.Num() - 1) * 14.0f; }
        const float PanelW = FMath::Min(W - 40.0f, FMath::Max(ContentWidth, ButtonsWidth) + 40.0f);
        const float PanelH = Content.Num() * LineHeight + 22.0f + 44.0f;
        const float PanelX = (W - PanelW) * 0.5f, PanelY = FMath::Max(40.0f, (H - PanelH) * 0.5f);
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.55f), 0, 0, W, H);
        DrawRect(FLinearColor(0.03f, 0.05f, 0.08f, 0.94f), PanelX, PanelY, PanelW, PanelH);
        DrawRect(FLinearColor(0.35f, 0.75f, 0.95f, 0.85f), PanelX, PanelY, PanelW, 2.0f);
        float LineY = PanelY + 12.0f;
        for (const auto& Line : Content)
        {
            DrawText(Line.Key, Line.Value, PanelX + 18.0f, LineY, Font, 1.05f);
            LineY += LineHeight;
        }
        float ButtonX = PanelX + (PanelW - ButtonsWidth) * 0.5f;
        const float ButtonY = PanelY + PanelH - 34.0f;
        for (int32 Index = 0; Index < Visible->Buttons.Num() && Index < Buttons.Num(); ++Index)
        {
            const float ButtonW = TextWidth(Buttons[Index].Key, 1.05f) + 34.0f;
            const bool bEnabled = Buttons[Index].Value;
            DrawRect(FLinearColor(bEnabled ? 0.16f : 0.08f, bEnabled ? 0.32f : 0.1f, bEnabled ? 0.45f : 0.12f, 0.95f), ButtonX, ButtonY, ButtonW, 26.0f);
            Centered(Buttons[Index].Key, ButtonX + ButtonW * 0.5f, ButtonY + 5.0f, bEnabled ? FLinearColor(0.92f, 0.96f, 1.0f) : FLinearColor(0.45f, 0.48f, 0.5f), 1.05f);
            FAkUGCRpgDialogHit Hit;
            Hit.DialogId = Visible->DialogId;
            Hit.ButtonId = Visible->Buttons[Index].ButtonId;
            Hit.Rect = FBox2D(FVector2D(ButtonX, ButtonY), FVector2D(ButtonX + ButtonW, ButtonY + 26.0f));
            Hit.bEnabled = bEnabled;
            DialogHits.Add(Hit);
            ButtonX += ButtonW + 14.0f;
        }
    };

    // World labels are HUD text: the runtime font has CJK fallback and always faces the camera.
    if (APlayerController* PC = GetOwningPlayerController())
    {
        for (const auto& G : S.GroundItems)
        {
            FVector2D Screen;
            if (PC->ProjectWorldLocationToScreen(G.Location + FVector(0, 0, 70), Screen, true))
            {
                Centered(DisplayName(Doc.Items, G.ItemId), Screen.X, Screen.Y, Gold, 1.05f);
            }
        }
        // Nearer (lower on screen) units place first; overlapping tags move up until they are clear.
        TArray<TPair<const FAkUGCRpgUnitState*, FVector2D>> NameTags;
        for (const auto& U : S.Units)
        {
            FVector2D Screen;
            if (U.bAlive && PC->ProjectWorldLocationToScreen(U.Location + FVector(0, 0, 230), Screen, true)) { NameTags.Emplace(&U, Screen); }
        }
        NameTags.Sort([](const auto& A, const auto& B) { return A.Value.Y > B.Value.Y; });
        TArray<FBox2D> Placed;
        for (auto& Tag : NameTags)
        {
            const float HalfWidth = 48.0f;
            for (int32 Attempt = 0; Attempt < 8; ++Attempt)
            {
                const FBox2D Box(FVector2D(Tag.Value.X - HalfWidth, Tag.Value.Y - 20), FVector2D(Tag.Value.X + HalfWidth, Tag.Value.Y + 18));
                const bool bClear = !Placed.ContainsByPredicate([&Box](const FBox2D& Other) { return Other.Intersect(Box); });
                if (bClear) { Placed.Add(Box); break; }
                Tag.Value.Y -= 40.0f;
            }
        }
        for (const auto& Tag : NameTags)
        {
            const FAkUGCRpgUnitState& U = *Tag.Key;
            const FVector2D Screen = Tag.Value;
            const auto* Def = Doc.Units.FindByPredicate([&U](const auto& D) { return D.Id == U.UnitId; });
            const FLinearColor Color = FactionColor(Def ? Def->Faction : EAkUGCRpgFaction::Neutral);
            Centered(Def ? Def->DisplayName : U.Id.ToString(), Screen.X, Screen.Y - 18, Color, 1.1f);
            const auto RolledBar = [&](float OffsetY, float Width, float Thickness, double Ratio, const FLinearColor& Fill)
            {
                // A rolled camera needs the bar rotated with it; the fill is drawn as a shorter line on the same axis.
                const FVector2D Pivot(Screen.X, Screen.Y);
                const FVector2D Left = FAkUGCRpgScreenSelect::RotateAround(
                    FVector2D(Screen.X - Width * 0.5f, Screen.Y + OffsetY), Pivot, CameraRoll);
                const FVector2D Right = FAkUGCRpgScreenSelect::RotateAround(
                    FVector2D(Screen.X + Width * 0.5f, Screen.Y + OffsetY), Pivot, CameraRoll);
                DrawLine(Left.X, Left.Y, Right.X, Right.Y, FLinearColor(0.0f, 0.0f, 0.0f, 0.65f), Thickness);
                const double Clamped = FMath::Clamp(Ratio, 0.0, 1.0);
                if (Clamped <= 0.0) { return; }
                const FVector2D FillEnd = FAkUGCRpgScreenSelect::RotateAround(
                    FVector2D(Screen.X - Width * 0.5f + Width * Clamped, Screen.Y + OffsetY), Pivot, CameraRoll);
                DrawLine(Left.X, Left.Y, FillEnd.X, FillEnd.Y, Fill, Thickness * 0.8f);
            };
            if (bRolledView)
            {
                RolledBar(6.0f, 72.0f, 7.0f, U.MaximumHealth > 0 ? U.CurrentHealth / U.MaximumHealth : 0.0, Color);
                if (U.MaximumMana > 0)
                {
                    RolledBar(12.0f, 72.0f, 5.0f, U.Mana / U.MaximumMana, FLinearColor(0.35f, 0.55f, 1.0f));
                }
            }
            else
            {
                Bar(Screen.X - 36, Screen.Y + 2, 72, 7, U.MaximumHealth > 0 ? U.CurrentHealth / U.MaximumHealth : 0.0, Color);
                if (U.MaximumMana > 0) { Bar(Screen.X - 36, Screen.Y + 10, 72, 5, U.Mana / U.MaximumMana, FLinearColor(0.35f, 0.55f, 1.0f)); }
            }
            FString Buffs;
            for (const auto& B : U.Buffs) { Buffs += TEXT("【") + DisplayName(Doc.Buffs, B.BuffId) + TEXT("】"); }
            if (!Buffs.IsEmpty()) { Centered(Buffs, Screen.X, Screen.Y + 17, FLinearColor(0.75f, 0.85f, 1.0f), 0.95f); }
        }
    }

    // Top-left: what this work is, how to play, and its document state.
    TArray<TPair<FString, FLinearColor>> Lines;
    Lines.Emplace(TEXT("RPG 试玩 · ") + Doc.DisplayName, Title);
    Lines.Emplace(TEXT("左键：点地面移动 / 点 NPC 交互 / 点敌人攻击"), Body);
    Lines.Emplace(TEXT("I 交互附近 NPC   空格 攻击附近敌人   Enter 重新开始"), Body);
    Lines.Emplace(TEXT("1-4 施放技能   5-0 使用物品   WASD 平移   Q/E 旋转镜头"), Dim);
    Lines.Emplace(TEXT("F9 任务簿   有对话时面板为模态，点按钮推进剧情"), Dim);
    TArray<FName> Keys;
    S.Variables.GetKeys(Keys);
    Keys.Sort([](FName A, FName B) { return A.ToString() < B.ToString(); });
    FString Vars;
    for (int32 Index = 0; Index < Keys.Num() && Index < 12; ++Index)
    {
        Vars += FString::Printf(TEXT("%s %d   "), *Keys[Index].ToString(), S.Variables.FindRef(Keys[Index]));
        if (Index % 4 == 3) { Lines.Emplace(TEXT("变量  ") + Vars, Gold); Vars.Reset(); }
    }
    if (!Vars.IsEmpty()) { Lines.Emplace(TEXT("变量  ") + Vars, Gold); }
    FString Stash;
    for (const auto& P : S.Inventory) { if (P.Value > 0) { Stash += FString::Printf(TEXT("%s ×%d   "), *DisplayName(Doc.Items, P.Key), P.Value); } }
    if (!Stash.IsEmpty()) { Lines.Emplace(TEXT("仓库  ") + Stash, FLinearColor(0.55f, 1.0f, 0.6f)); }
    Lines.Emplace(FString::Printf(TEXT("击杀 %d   已执行动作 %d   游戏时间 %.1f 秒"), S.KillCount, S.ExecutedActions, S.ElapsedGameSeconds), Dim);
    float PanelWidth = 0.0f;
    for (const auto& Line : Lines) { PanelWidth = FMath::Max(PanelWidth, TextWidth(Line.Key, 1.0f)); }
    PanelWidth = FMath::Min(PanelWidth + 28.0f, W * 0.45f);
    DrawRect(Panel, 12, 12, PanelWidth, Lines.Num() * LineHeight + 16);
    for (int32 Index = 0; Index < Lines.Num(); ++Index)
    {
        DrawText(Lines[Index].Key, Lines[Index].Value, 26, 20 + Index * LineHeight, Font, Index == 0 ? 1.1f : 1.0f);
    }
    // The last three document messages, newest last and brightest.
    float StoryY = 32 + Lines.Num() * LineHeight;
    const int32 First = FMath::Max(0, S.Messages.Num() - 3);
    for (int32 Index = First; Index < S.Messages.Num(); ++Index)
    {
        const bool bNewest = Index == S.Messages.Num() - 1;
        const FString& Message = S.Messages[Index];
        DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f), 12, StoryY - 2, TextWidth(Message, 1.05f) + 28, LineHeight + 2);
        DrawText(Message, bNewest ? Story : Story * FLinearColor(0.75f, 0.75f, 0.75f, 1.0f), 26, StoryY, Font, 1.05f);
        StoryY += LineHeight + 4;
    }

    // Right side: the quest log, showing every accepted quest and its objective progress (F9 hides it).
    if (bShowQuestLog && !Doc.Quests.IsEmpty())
    {
        TArray<TPair<FString, FLinearColor>> QuestLines;
        for (const auto& QuestDef : Doc.Quests)
        {
            const auto* Progress = S.Quests.FindByPredicate([&QuestDef](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == QuestDef.Id; });
            if (!Progress || Progress->State == EAkUGCRpgQuestState::Inactive) { continue; }
            const TCHAR* Suffix = Progress->State == EAkUGCRpgQuestState::Active ? TEXT("（进行中）")
                : Progress->State == EAkUGCRpgQuestState::Complete ? TEXT("（已完成）") : TEXT("（已失败）");
            const FLinearColor TitleColor = Progress->State == EAkUGCRpgQuestState::Active ? Gold
                : Progress->State == EAkUGCRpgQuestState::Complete ? FLinearColor(0.45f, 1.0f, 0.6f) : FLinearColor(0.8f, 0.5f, 0.5f);
            QuestLines.Emplace(TEXT("任务：") + QuestDef.DisplayName + Suffix, TitleColor);
            if (!QuestDef.Description.IsEmpty()) { QuestLines.Emplace(QuestDef.Description, Dim); }
            for (int32 Slot = 0; Slot < QuestDef.Objectives.Num(); ++Slot)
            {
                const FAkUGCRpgObjectiveDefinition& Objective = QuestDef.Objectives[Slot];
                const int32 Done = Progress->Objectives.IsValidIndex(Slot) ? Progress->Objectives[Slot] : 0;
                const bool bFilled = Done >= Objective.Required;
                const FString Line = Objective.Required > 1
                    ? FString::Printf(TEXT("   %s  %d/%d"), *Objective.Text, Done, Objective.Required)
                    : FString::Printf(TEXT("   %s%s"), bFilled ? TEXT("√ ") : TEXT("· "), *Objective.Text);
                QuestLines.Emplace(Line, bFilled ? FLinearColor(0.45f, 0.9f, 0.55f) : Body);
            }
        }
        if (!QuestLines.IsEmpty())
        {
            // Wrap to the panel limit first so long descriptions and objective texts stay inside the box.
            const float MaxQuestWidth = FMath::Max(220.0f, W * 0.35f);
            TArray<TPair<FString, FLinearColor>> WrappedLines;
            for (const auto& Line : QuestLines) { WrapLine(Line.Key, Line.Value, MaxQuestWidth - 28.0f, WrappedLines); }
            float QuestWidth = 0.0f;
            for (const auto& Line : WrappedLines) { QuestWidth = FMath::Max(QuestWidth, TextWidth(Line.Key, 1.0f)); }
            QuestWidth = FMath::Min(QuestWidth + 28.0f, MaxQuestWidth);
            const float QuestX = W - QuestWidth - 12.0f;
            DrawRect(Panel, QuestX, 12, QuestWidth, WrappedLines.Num() * LineHeight + 16);
            for (int32 Index = 0; Index < WrappedLines.Num(); ++Index)
            {
                DrawText(WrappedLines[Index].Key, WrappedLines[Index].Value, QuestX + 14, 20 + Index * LineHeight, Font, 1.0f);
            }
        }
    }

    // Bottom centre: the controlled hero's bars, abilities and items, plus the last command result.
    const FName PlayerId = Rpg->GetPlayerEntityId();
    const auto* Hero = S.Units.FindByPredicate([&](const auto& U) { return U.Id == PlayerId; });
    const auto* HeroDef = Hero ? Doc.Units.FindByPredicate([&](const auto& D) { return D.Id == Hero->UnitId; }) : nullptr;
    const float BarWidth = FMath::Min(720.0f, W - 40.0f), X0 = (W - BarWidth) * 0.5f, Y0 = H - 96.0f;    if (!Rpg->GetLastStatus().IsEmpty()) { Centered(Rpg->GetLastStatus(), W * 0.5f, Y0 - 26, Body, 1.05f); }
    DrawAuthoredUi(S, Doc);
    // War3 输入层的可见部分：选择框、以及一行随时可读的操作提示（塔防控制器没有这两个状态）。
    if (const auto* RpgController = Cast<AAkUGCRpgPlayerController>(GetOwningPlayerController()))
    {
        const FBox2D Box = RpgController->GetSelectionBox();
        if (Box.bIsValid)
        {
            const FLinearColor Select(0.45f, 0.95f, 0.5f, 0.9f);
            // 框选的矩形和拾取椭圆用同一套旋转：相机滚转时，画出来的框就是真正生效的框。
            const FVector2D BoxPivot((Box.Min.X + Box.Max.X) * 0.5f, (Box.Min.Y + Box.Max.Y) * 0.5f);
            const auto Corner = [&](const FVector2D& Point)
            {
                return FAkUGCRpgScreenSelect::RotateAround(Point, BoxPivot, CameraRoll);
            };
            const FVector2D Corners[4] = { Corner(Box.Min), Corner(FVector2D(Box.Max.X, Box.Min.Y)),
                Corner(Box.Max), Corner(FVector2D(Box.Min.X, Box.Max.Y)) };
            for (int32 Index = 0; Index < 4; ++Index)
            {
                const FVector2D& From = Corners[Index];
                const FVector2D& To = Corners[(Index + 1) % 4];
                DrawLine(From.X, From.Y, To.X, To.Y, Select, 1.0f);
            }
            // 框里会被选中的单位在拖动时就点亮：Warcraft 的框选是"先看见，再松手"。
            const FVector2D Viewport(W, H);
            const FVector2D Start(Box.Min.X, Box.Min.Y);
            const FVector2D End(Box.Max.X, Box.Max.Y);
            int32 Candidates = 0;
            for (const FAkUGCRpgUnitState& Unit : S.Units)
            {
                if (!Unit.bAlive) { continue; }
                const FAkUGCRpgUnitDefinition* Def = Doc.Units.FindByPredicate([&Unit](const FAkUGCRpgUnitDefinition& D)
                {
                    return D.Id == Unit.UnitId;
                });
                if (!Def || Def->Faction != EAkUGCRpgFaction::Friendly) { continue; }
                FVector2D Screen;
                const APlayerController* BoxOwner = GetOwningPlayerController();
                if (!BoxOwner || !BoxOwner->ProjectWorldLocationToScreen(Unit.Location, Screen, false)
                    || !FAkUGCRpgScreenSelect::IsInsideBox(Screen, Start, End, Viewport)) { continue; }
                // 被地形或建筑挡住的单位不点亮：框选结果与 HUD 提示必须一致，否则玩家会以为能选中。
                {
                    const FVector Focus = RpgController->GetOverviewFocus();
                    if (FAkUGCRpgScreenSelect::IsGroundOccluded(Doc, FVector2D(Focus.X, Focus.Y),
                        FVector2D(Unit.Location.X, Unit.Location.Y)))
                    {
                        continue;
                    }
                }
                ++Candidates;
                const FLinearColor Mark(0.55f, 1.0f, 0.6f, 0.95f);
                DrawLine(Screen.X - 16.0f, Screen.Y - 2.0f, Screen.X - 6.0f, Screen.Y - 2.0f, Mark, 2.0f);
                DrawLine(Screen.X + 6.0f, Screen.Y - 2.0f, Screen.X + 16.0f, Screen.Y - 2.0f, Mark, 2.0f);
                DrawLine(Screen.X, Screen.Y - 18.0f, Screen.X, Screen.Y + 6.0f, Mark, 2.0f);
            }
            DrawText(FString::Printf(TEXT("框选：%d 个单位"), Candidates), Select, Box.Min.X + 6.0f,
                FMath::Max(20.0f, Box.Min.Y - 18.0f), Font, 1.0f);
        }
        // 选中与编队：War3 玩家不看这两行就不知道自己在下令给谁。
        const FAkUGCRpgSelection& Selection = RpgController->GetSelection();
        const FName PrimaryId = Selection.GetPrimary();
        const FAkUGCRpgUnitState* Primary = S.Units.FindByPredicate([PrimaryId](const FAkUGCRpgUnitState& U)
        {
            return U.Id == PrimaryId;
        });
        const FAkUGCRpgUnitDefinition* PrimaryDef = Primary
            ? Doc.Units.FindByPredicate([Primary](const FAkUGCRpgUnitDefinition& D)
            {
                return D.Id == Primary->UnitId;
            })
            : nullptr;
        FString SelectionText = PrimaryDef
            ? (Selection.Count() > 1
                ? FString::Printf(TEXT("选中 %d：%s 等"), Selection.Count(), *PrimaryDef->DisplayName)
                : FString::Printf(TEXT("选中：%s"), *PrimaryDef->DisplayName))
            : FString(TEXT("选中：无"));
        FString GroupsText = TEXT("编队");
        for (int32 Slot = 0; Slot < AkUGCRpgSelectionLimits::GroupSlots; ++Slot)
        {
            const int32 Count = Selection.GetGroupCount(Slot);
            if (Count > 0)
            {
                GroupsText += FString::Printf(TEXT("  %d=%d"), Slot + 1, Count);
            }
        }
        DrawText(SelectionText, FLinearColor(0.86f, 0.9f, 0.98f), 18.0f, H - 64.0f, Font, 1.05f);
        DrawText(GroupsText, FLinearColor(0.62f, 0.68f, 0.78f), 18.0f, H - 44.0f, Font, 1.0f);
        const bool bArmed = RpgController->IsAttackingMove();
        // 英雄不再自动索敌：这行提示就是玩家唯一会被告知这件事的地方，所以写在最显眼的位置。
        // 滚转开着的时候必须说明，否则玩家会以为画面歪了是 bug。
        FString RollNote;
        if (const auto* BaseCamera = Cast<AAkUGCPlayerController>(RpgController))
        {
            if (BaseCamera->IsCameraRollEnabled() || FMath::Abs(CameraRoll) > 0.5)
            {
                RollNote = FString::Printf(TEXT("   ·   滚转 %.0f°（L 关闭，, . 微调）"), CameraRoll);
            }
        }
        const FString Hint = FString::Printf(
            TEXT("右键 移动/攻击（英雄不会自动开打）   ·   左键 选择/框选，双击选同类   ·   Ctrl+数字 存编队，数字 呼出   ·   "
                 "A 攻击移动%s   ·   空格 回英雄   ·   滚轮 缩放   ·   中键 左右 调滚转 / 上下 平移   ·   Shift+中键 拖拽 平移%s"),
            bArmed ? TEXT("（已就绪，点向区域）") : TEXT(""), *RollNote);
        DrawText(Hint, bArmed ? FLinearColor(0.98f, 0.86f, 0.36f) : FLinearColor(0.72f, 0.76f, 0.84f), 18.0f,
            H - 24.0f, Font, 1.0f);
    }
    if (!Hero || !HeroDef) { DrawDebugOverlay(S, Doc); PaintDialogs(); return; }
    DrawRect(Panel, X0, Y0, BarWidth, 84);
    DrawText(HeroDef->DisplayName + (Hero->bAlive ? FString() : FString(TEXT("（已倒下）"))), FactionColor(HeroDef->Faction), X0 + 14, Y0 + 8, Font, 1.1f);
    const float StatX = X0 + 14 + FMath::Max(90.0f, TextWidth(HeroDef->DisplayName, 1.1f) + 16);
    DrawText(TEXT("生命"), Body, StatX, Y0 + 9, Font);
    Bar(StatX + 34, Y0 + 11, 150, 12, Hero->MaximumHealth > 0 ? Hero->CurrentHealth / Hero->MaximumHealth : 0.0, FLinearColor(0.85f, 0.2f, 0.2f));
    DrawText(FString::Printf(TEXT("%.0f/%.0f"), Hero->CurrentHealth, Hero->MaximumHealth), Body, StatX + 190, Y0 + 9, Font);
    float AttackX = StatX + 270;
    if (Hero->MaximumMana > 0)
    {
        DrawText(TEXT("法力"), Body, StatX + 270, Y0 + 9, Font);
        Bar(StatX + 304, Y0 + 11, 110, 12, Hero->Mana / Hero->MaximumMana, FLinearColor(0.3f, 0.5f, 1.0f));
        DrawText(FString::Printf(TEXT("%.0f/%.0f"), Hero->Mana, Hero->MaximumMana), Body, StatX + 420, Y0 + 9, Font);
        AttackX = StatX + 500;
    }
    DrawText(FString::Printf(TEXT("攻击 %.0f"), Rpg->GetEffectiveAttackDamage(PlayerId)), Gold, AttackX, Y0 + 9, Font);
    // Money, when the map counts it: a convention on one variable name, so the HUD stays document-driven.
    if (const int32* Money = S.Variables.Find(FName(AkUGCRpgLimits::CurrencyVariable)))
    {
        DrawText(FString::Printf(TEXT("金币 %d"), *Money), Gold, AttackX + 92, Y0 + 9, Font);
    }
    // Level and experience sit on the ability row: they move between fights, not during one.
    float RowX = X0 + 14.0f;
    const float RowY = Y0 + 34.0f;
    const FString LevelText = FString::Printf(TEXT("Lv.%d"), Hero->Level);
    DrawText(LevelText, FLinearColor(0.98f, 0.86f, 0.36f), RowX, RowY, Font, 1.1f);
    RowX += TextWidth(LevelText, 1.1f) + 10.0f;
    if (HeroDef->MaxLevel > 1 && HeroDef->LevelExperience > 0.0)
    {
        const bool bMaxed = Hero->Level >= HeroDef->MaxLevel;
        const double Needed = HeroDef->LevelExperience * FMath::Max(1, Hero->Level);
        Bar(RowX, RowY + 2, 104, 10, bMaxed ? 1.0 : (Needed > 0.0 ? Hero->Experience / Needed : 0.0),
            FLinearColor(0.42f, 0.78f, 0.34f));
        const FString ExperienceText = bMaxed
            ? FString(TEXT("满级"))
            : FString::Printf(TEXT("%.0f/%.0f"), Hero->Experience, Needed);
        DrawText(ExperienceText, Body, RowX + 112, RowY, Font);
        RowX += 112 + TextWidth(ExperienceText, 1.0f) + 14.0f;
    }
    FString Abilities = HeroDef->Abilities.IsEmpty() ? FString(TEXT("技能  无")) : FString(TEXT("技能"));
    for (int32 Slot = 0; Slot < HeroDef->Abilities.Num(); ++Slot)
    {
        const FName Ability = HeroDef->Abilities[Slot];
        const double Cooldown = Hero->AbilityCooldowns.FindRef(Ability);
        Abilities += FString::Printf(TEXT("   [%d] %s %s"), Slot + 1, *DisplayName(Doc.Abilities, Ability),
            Cooldown > 0.0 ? *FString::Printf(TEXT("%.1f秒"), Cooldown) : TEXT("就绪"));
    }
    DrawText(Abilities, FLinearColor(0.6f, 0.82f, 1.0f), RowX, RowY, Font);
    FString Items = HeroDef->InventorySlots > 0 ? FString(TEXT("物品")) : FString(TEXT("物品  无物品栏"));
    for (int32 Slot = 0; Slot < HeroDef->InventorySlots; ++Slot)
    {
        const FString Name = Hero->Items.IsValidIndex(Slot) ? DisplayName(Doc.Items, Hero->Items[Slot]) : FString(TEXT("空"));
        Items += FString::Printf(TEXT("   [%d] %s"), (Slot + 5) % 10, *Name);
    }
    DrawText(Items, Gold, X0 + 14, Y0 + 58, Font);
    DrawDebugOverlay(S, Doc);
    PaintDialogs();
}

void AAkUGCRpgHUD::DrawAuthoredUi(const FAkUGCRpgSnapshot& Snapshot, const FAkUGCRpgDocument& Document)
{
    using namespace AkUGCRpgHUDPrivate;
    if (!Canvas || Document.Ui.IsEmpty()) { return; }
    UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
    const float LineHeight = 18.0f;
    const auto TextWidth = [&](const FString& Text)
    {
        float Width = 0.0f, Height = 0.0f;
        GetTextSize(Text, Width, Height, Font, 1.0f);
        return Width;
    };
    // The same character-by-character wrapping the built-in panels use, so CJK never overflows a rect.
    const auto PaintWrapped = [&](const FString& Text, const FLinearColor& Color, float X, float Y, float MaxWidth, float MaxHeight)
    {
        TArray<FString> Rows;
        if (TextWidth(Text) <= MaxWidth) { Rows.Add(Text); }
        else
        {
            FString Current;
            for (int32 Index = 0; Index < Text.Len(); ++Index)
            {
                const FString Candidate = Current + Text[Index];
                if (!Current.IsEmpty() && TextWidth(Candidate) > MaxWidth) { Rows.Add(Current); Current = Text.Mid(Index, 1); }
                else { Current = Candidate; }
            }
            if (!Current.IsEmpty()) { Rows.Add(Current); }
        }
        float RowY = Y;
        for (const FString& Row : Rows)
        {
            if (RowY + LineHeight > Y + MaxHeight) { break; }
            DrawText(Row, Color, X, RowY, Font, 1.0f);
            RowY += LineHeight;
        }
    };
    TArray<FAkUGCRpgUiPlacement> Placements;
    FAkUGCRpgUiLayout::ResolveInDrawOrder(Document, FVector2D(Canvas->ClipX, Canvas->ClipY), Placements);
    for (const FAkUGCRpgUiPlacement& Placement : Placements)
    {
        const FAkUGCRpgUiElement* Element = AkUGCRpgFindUiElement(Document, Placement.Id);
        if (!Element) { continue; }
        const FLinearColor Color = AkUGCRpgUiColorValue(Element->Color);
        const float X = static_cast<float>(Placement.Rect.X), Y = static_cast<float>(Placement.Rect.Y);
        const float Width = static_cast<float>(Placement.Rect.Width), Height = static_cast<float>(Placement.Rect.Height);
        if (Element->Kind == EAkUGCRpgUiElementKind::Panel)
        {
            DrawRect(FLinearColor(Color.R, Color.G, Color.B, 0.35f), X, Y, Width, Height);
            continue;
        }
        // Text and bars both start from the caption, so an empty caption leaves the bar its whole rect.
        const FString Caption = Interpolate(Element->Text, Snapshot.Variables);
        float BarTop = Y + 4.0f;
        if (Element->Kind == EAkUGCRpgUiElementKind::Bar)
        {
            if (!Caption.IsEmpty())
            {
                PaintWrapped(Caption, Color, X + 6.0f, BarTop, Width - 12.0f, Height);
                BarTop += LineHeight;
            }
            const double Max = Element->MaxValue > 0.0 ? Element->MaxValue : 100.0;
            const double Ratio = Snapshot.Variables.FindRef(Element->ValueVariable) / Max;
            const float BarHeight = FMath::Max(6.0f, Height - (BarTop - Y) - 4.0f);
            DrawRect(FLinearColor(0.0f, 0.0f, 0.0f, 0.65f), X + 6.0f, BarTop, Width - 12.0f, BarHeight);
            DrawRect(Color, X + 7.0f, BarTop + 1.0f,
                FMath::Max(0.0f, (Width - 14.0f) * static_cast<float>(FMath::Clamp(Ratio, 0.0, 1.0))), BarHeight - 2.0f);
            continue;
        }
        PaintWrapped(Caption, Color, X + 6.0f, BarTop, Width - 12.0f, Height);
    }
}

void AAkUGCRpgHUD::DrawLinkHint()
{
    using namespace AkUGCRpgHUDPrivate;
    if (!Canvas || !GEngine) { return; }
    const auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net) { return; }
    const FAkUGCRpgClientLink& Link = Net->GetLink();
    if (!Link.ShouldShowHint()) { return; }
    const bool bRejoining = Link.IsRejoining();
    const bool bKicked = Link.NeedsRejoin();
    const bool bSpectating = Link.IsSpectating();
    const FString Line = bSpectating
        ? FString::Printf(TEXT("观战中：%s　（仍接收画面，不再参与对局）"), *Link.GetReason())
        : bRejoining
        ? FString::Printf(TEXT("正在重新加入…　已重放 %d/%d 帧"), Net->GetRejoinAppliedFrames(),
            Net->GetRejoinTotalFrames())
        : bKicked
        ? FString::Printf(TEXT("已断开：%s　按 R 重新加入（按座位名 + 重连票据校验）"), *Link.GetReason())
        : FString::Printf(TEXT("正在等待主机…　%s　已等 %.1f 秒"), *Link.GetReason(), Link.GetSecondsSinceFrame());
    UFont* Font = GEngine->GetSmallFont();
    const float W = Canvas->ClipX;
    float TextWidth = 0.0f, TextHeight = 0.0f;
    GetTextSize(Line, TextWidth, TextHeight, Font, 1.15f);
    const float BoxWidth = FMath::Min(W - 40.0f, TextWidth + 36.0f);
    const float X = (W - BoxWidth) * 0.5f;
    const float Y = 96.0f;
    const FLinearColor Back = bKicked ? FLinearColor(0.32f, 0.03f, 0.03f, 0.85f)
        : (bSpectating ? FLinearColor(0.05f, 0.12f, 0.20f, 0.85f) : FLinearColor(0.10f, 0.08f, 0.02f, 0.85f));
    const FLinearColor Tint = bKicked ? FLinearColor(1.0f, 0.78f, 0.72f)
        : (bSpectating ? FLinearColor(0.72f, 0.86f, 1.0f) : FLinearColor(1.0f, 0.86f, 0.45f));
    DrawRect(Back, X, Y, BoxWidth, TextHeight + 16.0f);
    DrawText(Line, Tint, X + 18.0f, Y + 8.0f, Font, 1.15f);
}

void AAkUGCRpgHUD::CycleSpectatorFollow()
{
    SpectatorFollow = FAkUGCRpgSpectatorPanel::NextFollow(SpectatorFollow);
}

void AAkUGCRpgHUD::DrawSpectatorPanel()
{
    using namespace AkUGCRpgHUDPrivate;
    if (!Canvas || !GEngine) { return; }
    const auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    const auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Net || !Rpg || !Net->GetLink().IsSpectating()) { return; }
    const FAkUGCRpgSpectatorSummary Summary = FAkUGCRpgSpectatorPanel::Build(Rpg->GetSnapshot(),
        Rpg->GetDocument(), Net->GetCommittedFrame(), SpectatorFollow);
    UFont* Font = GEngine->GetSmallFont();
    FString Camera = TEXT("质心");
    if (const auto* PC = Cast<AAkUGCRpgPlayerController>(PlayerOwner))
    {
        Camera = PC->DescribeSpectatorCamera();
    }
    const FString Line = FAkUGCRpgSpectatorPanel::Describe(Summary) + TEXT("　[") + Camera + TEXT("　T 跟随 M 模式]");
    float Width = 0.0f, Height = 0.0f;
    GetTextSize(Line, Width, Height, Font, 1.05f);
    const FLinearColor Back(0.05f, 0.10f, 0.18f, 0.85f);
    DrawRect(Back, 20.0f, 20.0f, Width + 24.0f, Height + 14.0f);
    DrawText(Line, FLinearColor(0.78f, 0.88f, 1.0f), 32.0f, 26.0f, Font, 1.05f);
}

void AAkUGCRpgHUD::DrawDebugOverlay(const FAkUGCRpgSnapshot& Snapshot, const FAkUGCRpgDocument& Document)
{
    using namespace AkUGCRpgHUDPrivate;
    if (!bShowDebugView || !Canvas) { return; }
    const auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg) { return; }
    UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
    const float LineHeight = 18.0f;
    const auto TextWidth = [&](const FString& Text, float Scale)
    {
        float Width = 0.0f, Height = 0.0f;
        GetTextSize(Text, Width, Height, Font, Scale);
        return Width;
    };
    // The newest Shown actions, newest first; the overlay is a live tail, not a scrollable history.
    const int32 Shown = 8;
    const int32 Total = Snapshot.DebugTrace.Num();
    const int32 Count = FMath::Min(Shown, Total);
    TArray<TPair<FString, FLinearColor>> Lines;
    const bool bTracing = Rpg->IsDebugTraceEnabled();
    Lines.Emplace(FString::Printf(TEXT("%s    动作 %d"), bTracing ? TEXT("记录中") : TEXT("已暂停记录"),
        Snapshot.ExecutedActions), bTracing ? FLinearColor(0.45f, 1.0f, 0.55f) : Dim);
    if (Count == 0)
    {
        Lines.Emplace(TEXT("暂无轨迹；控制台执行 RpgDebug 1 开始记录"), Dim);
    }
    for (int32 Index = Total - 1; Index >= Total - Count; --Index)
    {
        const FAkUGCRpgDebugStep& Step = Snapshot.DebugTrace[Index];
        const FAkUGCRpgTriggerDefinition* Trigger = Document.Triggers.FindByPredicate(
            [&Step](const FAkUGCRpgTriggerDefinition& T) { return T.Id == Step.TriggerId; });
        const FString Name = Trigger && !Trigger->DisplayName.IsEmpty() ? Trigger->DisplayName : Step.TriggerId.ToString();
        Lines.Emplace(FString::Printf(TEXT("%s  %s"), *Name, *Rpg->DescribeDebugStep(Step)), Body);
    }
    if (Count > 0)
    {
        // Watch values belong to the action at the tail: what the next action would see.
        const FAkUGCRpgDebugStep& Last = Snapshot.DebugTrace.Last();
        Lines.Emplace(TEXT("观察变量（本次动作执行前）"), Gold);
        if (Last.Watch.IsEmpty()) { Lines.Emplace(TEXT("   无标量变量"), Dim); }
        for (const FAkUGCRpgWatchValue& Watch : Last.Watch)
        {
            Lines.Emplace(FString::Printf(TEXT("   %s = %d"), *Watch.Id.ToString(), Watch.Value), Story);
        }
    }
    float PanelWidth = 300.0f;
    for (const auto& Line : Lines) { PanelWidth = FMath::Max(PanelWidth, TextWidth(Line.Key, 1.0f) + 28.0f); }
    PanelWidth = FMath::Min(PanelWidth, Canvas->ClipX * 0.5f);
    const float X0 = 12.0f, Y0 = 120.0f;
    DrawRect(Panel, X0, Y0, PanelWidth, Lines.Num() * LineHeight + 30);
    DrawText(TEXT("触发器调试器  F10 关闭"), Title, X0 + 14, Y0 + 10, Font, 1.05f);
    for (int32 Index = 0; Index < Lines.Num(); ++Index)
    {
        DrawText(Lines[Index].Key, Lines[Index].Value, X0 + 14, Y0 + 30 + Index * LineHeight, Font, 1.0f);
    }
}

const FAkUGCRpgDialogHit* AAkUGCRpgHUD::HitDialogButton(const FVector2D& Screen) const
{
    for (const auto& Hit : DialogHits)
    {
        if (Hit.Rect.bIsValid && Hit.Rect.IsInside(Screen)) { return &Hit; }
    }
    return nullptr;
}
