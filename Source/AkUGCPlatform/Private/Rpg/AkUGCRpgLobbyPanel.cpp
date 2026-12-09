#include "Rpg/AkUGCRpgLobbyPanel.h"
#include "Rpg/AkUGCRpgNetSubsystem.h"
#include "Rpg/AkUGCRpgPlayerController.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    /** Mirror of the palette the HUD already uses, so the panel looks like part of the same game. */
    const FLinearColor AkUGCRpgLobbyPanelBackdrop(0.035f, 0.030f, 0.045f, 0.94f);
    const FLinearColor AkUGCRpgLobbyPanelRow(0.09f, 0.08f, 0.11f, 0.95f);
    const FLinearColor AkUGCRpgLobbyPanelRowSelf(0.16f, 0.13f, 0.07f, 0.98f);
    const FLinearColor AkUGCRpgLobbyPanelText(FLinearColor(0.94f, 0.91f, 0.84f));
    const FLinearColor AkUGCRpgLobbyPanelDim(0.62f, 0.60f, 0.56f);
    const FLinearColor AkUGCRpgLobbyPanelGold(1.0f, 0.80f, 0.36f);

    FSlateFontInfo AkUGCRpgLobbyPanelFont(int32 Size, bool bBold = false)
    {
        return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
    }

    TSharedRef<STextBlock> AkUGCRpgLobbyPanelLabel(const FString& Text, int32 Size, const FLinearColor& Color,
        bool bBold = false)
    {
        return SNew(STextBlock)
            .Text(FText::FromString(Text))
            .Font(AkUGCRpgLobbyPanelFont(Size, bBold))
            .ColorAndOpacity(FSlateColor(Color));
    }
}

void SAkUGCRpgLobbyPanel::Construct(const FArguments& InArgs)
{
    Owner = InArgs._Owner;
    OnCloseRequested = InArgs._OnCloseRequested;

    ChildSlot
    [
        SNew(SBox)
        .WidthOverride(760.f)
        .HeightOverride(470.f)
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
            .BorderBackgroundColor(AkUGCRpgLobbyPanelBackdrop)
            .Padding(12.f)
            [
                SNew(SVerticalBox)

                // --- title + close
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SAssignNew(Title, STextBlock)
                        .Font(AkUGCRpgLobbyPanelFont(18, true))
                        .ColorAndOpacity(FSlateColor(AkUGCRpgLobbyPanelGold))
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton).OnClicked(this, &SAkUGCRpgLobbyPanel::Close)
                        [
                            AkUGCRpgLobbyPanelLabel(TEXT("关闭 (F8)"), 11, AkUGCRpgLobbyPanelDim)
                        ]
                    ]
                ]

                + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                [
                    SAssignNew(Status, STextBlock)
                    .Font(AkUGCRpgLobbyPanelFont(11))
                    .ColorAndOpacity(FSlateColor(AkUGCRpgLobbyPanelDim))
                    .AutoWrapText(true)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)
                [
                    SAssignNew(Hint, STextBlock)
                    .Font(AkUGCRpgLobbyPanelFont(11))
                    .ColorAndOpacity(FSlateColor(AkUGCRpgLobbyPanelGold))
                    .AutoWrapText(true)
                ]

                // --- map list (left) + seat table (right)
                + SVerticalBox::Slot().FillHeight(1.f)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(0.42f).Padding(0, 0, 6, 0)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            AkUGCRpgLobbyPanelLabel(TEXT("地图"), 12, AkUGCRpgLobbyPanelText, true)
                        ]
                        + SVerticalBox::Slot().FillHeight(1.f).Padding(0, 4, 0, 0)
                        [
                            SNew(SScrollBox)
                            + SScrollBox::Slot()
                            [
                                SAssignNew(MapRows, SVerticalBox)
                            ]
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(0.58f)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            AkUGCRpgLobbyPanelLabel(TEXT("座位"), 12, AkUGCRpgLobbyPanelText, true)
                        ]
                        + SVerticalBox::Slot().FillHeight(1.f).Padding(0, 4, 0, 0)
                        [
                            SNew(SScrollBox)
                            + SScrollBox::Slot()
                            [
                                SAssignNew(SeatRows, SVerticalBox)
                            ]
                        ]
                    ]
                ]

                // --- chat
                + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
                [
                    SNew(SBox).HeightOverride(104.f)
                    [
                        SNew(SBorder)
                        .BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
                        .BorderBackgroundColor(AkUGCRpgLobbyPanelRow)
                        .Padding(6.f)
                        [
                            SAssignNew(ChatScroll, SScrollBox)
                            + SScrollBox::Slot()
                            [
                                SAssignNew(ChatLines, SVerticalBox)
                            ]
                        ]
                    ]
                ]

                // --- footer: room verbs, chat, start
                + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [
                        SAssignNew(ShuffleButton, SButton)
                        .OnClicked_Lambda([this]() { return Submit(FAkUGCRpgLobbyAction{ EAkUGCRpgLobbyActionKind::Shuffle, TEXT("shuffle"), FString() }); })
                        [ AkUGCRpgLobbyPanelLabel(TEXT("打乱队伍"), 11, AkUGCRpgLobbyPanelText) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [
                        SAssignNew(LeaveButton, SButton)
                        .OnClicked_Lambda([this]() { return Submit(FAkUGCRpgLobbyAction{ EAkUGCRpgLobbyActionKind::Leave, TEXT("leave"), FString() }); })
                        [ AkUGCRpgLobbyPanelLabel(TEXT("离开"), 11, AkUGCRpgLobbyPanelText) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [
                        SAssignNew(RefreshButton, SButton)
                        .OnClicked_Lambda([this]() { RenderedKey.Reset(); Refresh(); return FReply::Handled(); })
                        [ AkUGCRpgLobbyPanelLabel(TEXT("刷新"), 11, AkUGCRpgLobbyPanelText) ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0).VAlign(VAlign_Center)
                    [
                        SAssignNew(ChatInput, SEditableTextBox)
                        .HintText(FText::FromString(TEXT("说点什么，回车发送")))
                        .Font(AkUGCRpgLobbyPanelFont(11))
                        .OnTextChanged_Lambda([this](const FText& Text) { ChatDraft = Text.ToString(); })
                        .OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type Commit)
                        {
                            if (Commit == ETextCommit::OnEnter) { SendChat(); }
                        })
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [
                        SAssignNew(SayButton, SButton)
                        .OnClicked(this, &SAkUGCRpgLobbyPanel::SendChat)
                        [ AkUGCRpgLobbyPanelLabel(TEXT("发送"), 11, AkUGCRpgLobbyPanelText) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SAssignNew(StartButton, SButton)
                        .OnClicked_Lambda([this]() { return Submit(FAkUGCRpgLobbyAction{ EAkUGCRpgLobbyActionKind::Start, TEXT("start"), FString() }); })
                        [ AkUGCRpgLobbyPanelLabel(TEXT("开始游戏"), 12, AkUGCRpgLobbyPanelGold, true) ]
                    ]
                ]
            ]
        ]
    ];

    Refresh();
}

AAkUGCRpgPlayerController* SAkUGCRpgLobbyPanel::Player() const
{
    return Owner.Get();
}

void SAkUGCRpgLobbyPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
    SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
    // The snapshot is the only input, so repainting is "did the host say something new" - never a timer.
    Refresh();
}

FString SAkUGCRpgLobbyPanel::ActionLabel(EAkUGCRpgLobbyActionKind Kind) const
{
    switch (Kind)
    {
    case EAkUGCRpgLobbyActionKind::SelectMap: return TEXT("选择");
    case EAkUGCRpgLobbyActionKind::Sit: return TEXT("入座");
    case EAkUGCRpgLobbyActionKind::Ready: return TEXT("准备");
    case EAkUGCRpgLobbyActionKind::Unready: return TEXT("取消准备");
    case EAkUGCRpgLobbyActionKind::TeamUp: return TEXT("队伍+");
    case EAkUGCRpgLobbyActionKind::TeamDown: return TEXT("队伍-");
    case EAkUGCRpgLobbyActionKind::CloseSeat: return TEXT("关闭位");
    case EAkUGCRpgLobbyActionKind::ReopenSeat: return TEXT("打开位");
    case EAkUGCRpgLobbyActionKind::Start: return TEXT("开始游戏");
    case EAkUGCRpgLobbyActionKind::Shuffle: return TEXT("打乱队伍");
    case EAkUGCRpgLobbyActionKind::Leave: return TEXT("离开");
    case EAkUGCRpgLobbyActionKind::Refresh: return TEXT("刷新");
    case EAkUGCRpgLobbyActionKind::Say: return TEXT("发送");
    }
    return FString();
}

FText SAkUGCRpgLobbyPanel::TitleText() const
{
    if (View.Host.IsNone())
    {
        return FText::FromString(TEXT("房间大厅"));
    }
    return FText::FromString(FString::Printf(TEXT("房间大厅　房主 %s"), *View.Host.ToString()));
}

FText SAkUGCRpgLobbyPanel::StatusText() const
{
    const FString Map = View.MapTitle.IsEmpty() ? FString(TEXT("未选择地图")) : View.MapTitle;
    return FText::FromString(FString::Printf(TEXT("地图：%s　座位 %d　队伍 %d　玩家 %d　就绪 %d"),
        *Map, View.SeatCount, View.TeamCount, View.PlayerCount, View.ReadyCount));
}

FText SAkUGCRpgLobbyPanel::HintText() const
{
    if (View.bClosed)
    {
        return FText::FromString(FString::Printf(TEXT("房间已关闭：%s"), *View.ClosedReason));
    }
    if (View.bStarted)
    {
        return FText::FromString(TEXT("对局已经开始"));
    }
    if (View.bCanStart)
    {
        return FText::FromString(View.bViewerIsHost ? TEXT("全部就绪，可以开始") : TEXT("全部就绪，等待房主开始"));
    }
    return FText::FromString(FString::Printf(TEXT("开始条件：%s"), *View.StartHint));
}

void SAkUGCRpgLobbyPanel::Refresh()
{
    UAkUGCRpgNetSubsystem* Net = Player() && Player()->GetWorld()
        ? Player()->GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>()
        : nullptr;

    const FString Key = (Net && Net->IsActive())
        ? FString::Printf(TEXT("%s|%s"), *Net->GetLobbySnapshot(), *Net->GetLocalLobbyName().ToString())
        : FString(TEXT("no-room"));
    if (Key == RenderedKey)
    {
        return;
    }
    RenderedKey = Key;

    FString Error;
    View = FAkUGCRpgLobbyView();
    bool bBuilt = false;
    if (Net && Net->IsActive())
    {
        bBuilt = FAkUGCRpgLobbyView::Build(Net->GetActiveLobby(), Net->GetLocalLobbyName(), View, &Error);
    }
    else
    {
        Error = TEXT("没有房间：先用 RpgLobby open 开一间");
    }

    if (Title.IsValid())
    {
        Title->SetText(TitleText());
    }
    if (Status.IsValid())
    {
        Status->SetText(bBuilt ? StatusText() : FText::FromString(Error));
    }
    if (Hint.IsValid())
    {
        Hint->SetText(bBuilt ? HintText() : FText::FromString(FString()));
    }

    auto ToolbarAction = [this](EAkUGCRpgLobbyActionKind Kind) -> const FAkUGCRpgLobbyAction*
    {
        return View.Toolbar.FindByPredicate([Kind](const FAkUGCRpgLobbyAction& Action) { return Action.Kind == Kind; });
    };
    const FAkUGCRpgLobbyAction* Shuffle = ToolbarAction(EAkUGCRpgLobbyActionKind::Shuffle);
    const FAkUGCRpgLobbyAction* Leave = ToolbarAction(EAkUGCRpgLobbyActionKind::Leave);
    const FAkUGCRpgLobbyAction* Say = ToolbarAction(EAkUGCRpgLobbyActionKind::Say);
    const FAkUGCRpgLobbyAction* Start = View.FindStartAction();
    if (ShuffleButton.IsValid()) { ShuffleButton->SetEnabled(bBuilt && Shuffle && Shuffle->bEnabled); }
    if (LeaveButton.IsValid()) { LeaveButton->SetEnabled(bBuilt && Leave && Leave->bEnabled); }
    if (RefreshButton.IsValid()) { RefreshButton->SetEnabled(Net != nullptr); }
    if (SayButton.IsValid()) { SayButton->SetEnabled(bBuilt && Say && Say->bEnabled); }
    if (StartButton.IsValid()) { StartButton->SetEnabled(bBuilt && Start && Start->bEnabled); }
    if (ChatInput.IsValid()) { ChatInput->SetEnabled(bBuilt && Say && Say->bEnabled); }

    RebuildRows();
}

void SAkUGCRpgLobbyPanel::RebuildRows()
{
    if (MapRows.IsValid())
    {
        MapRows->ClearChildren();
        for (const FAkUGCRpgLobbyMapRow& Row : View.Maps)
        {
            const FAkUGCRpgLobbyAction* Pick = Row.FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
            const FString Caption = FString::Printf(TEXT("%s%s　%d 人"), Row.bSelected ? TEXT("★ ") : TEXT(""),
                *Row.Title, Row.Seats);
            MapRows->AddSlot().AutoHeight().Padding(0, 1)
            [
                SNew(SButton)
                .IsEnabled(Pick && Pick->bEnabled)
                .OnClicked_Lambda([this, Row]()
                {
                    const FAkUGCRpgLobbyAction* Action = Row.FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
                    return Action ? Submit(*Action) : FReply::Handled();
                })
                .HAlign(HAlign_Fill)
                [
                    SNew(SBox).Padding(4.f, 3.f)
                    [
                        AkUGCRpgLobbyPanelLabel(Caption, 11,
                            Row.bSelected ? AkUGCRpgLobbyPanelGold : AkUGCRpgLobbyPanelText)
                    ]
                ]
            ];
        }
        if (View.Maps.Num() == 0)
        {
            MapRows->AddSlot().AutoHeight().Padding(2, 3)
            [
                AkUGCRpgLobbyPanelLabel(TEXT("没有可选的包（RpgPack 里还没有地图）"), 11, AkUGCRpgLobbyPanelDim)
            ];
        }
    }

    if (SeatRows.IsValid())
    {
        SeatRows->ClearChildren();
        for (const FAkUGCRpgLobbySeatRow& Row : View.Seats)
        {
            FString State;
            if (Row.bClosed)
            {
                State = TEXT("已关闭");
            }
            else if (Row.bEmpty)
            {
                State = TEXT("空位");
            }
            else if (Row.bReady)
            {
                State = TEXT("已就绪");
            }
            else
            {
                State = TEXT("未就绪");
            }
            const FString Name = Row.bEmpty ? FString(TEXT("—")) : Row.Player.ToString();

            TSharedRef<SHorizontalBox> Actions = SNew(SHorizontalBox);
            for (const FAkUGCRpgLobbyAction& Action : Row.Actions)
            {
                Actions->AddSlot().AutoWidth().Padding(2, 0, 0, 0)
                [
                    SNew(SButton)
                    .IsEnabled(Action.bEnabled)
                    .OnClicked_Lambda([this, Action]() { return Submit(Action); })
                    [
                        AkUGCRpgLobbyPanelLabel(ActionLabel(Action.Kind), 10,
                            Action.bEnabled ? AkUGCRpgLobbyPanelText : AkUGCRpgLobbyPanelDim)
                    ]
                ];
            }

            SeatRows->AddSlot().AutoHeight().Padding(0, 1)
            [
                SNew(SBorder)
                .BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
                .BorderBackgroundColor(Row.bSelf ? AkUGCRpgLobbyPanelRowSelf : AkUGCRpgLobbyPanelRow)
                .Padding(5.f, 3.f)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(SBox).WidthOverride(22.f)
                        [
                            AkUGCRpgLobbyPanelLabel(FString::Printf(TEXT("%d"), Row.Slot), 11,
                                AkUGCRpgLobbyPanelDim, true)
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        AkUGCRpgLobbyPanelLabel(Name + (Row.bHost ? TEXT("（房主）") : TEXT("")), 11,
                            Row.bEmpty ? AkUGCRpgLobbyPanelDim : AkUGCRpgLobbyPanelText, Row.bSelf)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(4, 0).VAlign(VAlign_Center)
                    [
                        AkUGCRpgLobbyPanelLabel(FString::Printf(TEXT("队伍 %d"), Row.Team), 10,
                            AkUGCRpgLobbyPanelDim)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(4, 0).VAlign(VAlign_Center)
                    [
                        SNew(SBox).WidthOverride(52.f)
                        [
                            AkUGCRpgLobbyPanelLabel(State, 10,
                                Row.bReady || Row.bSelf ? AkUGCRpgLobbyPanelGold : AkUGCRpgLobbyPanelDim)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        Actions
                    ]
                ]
            ];
        }
        if (View.Seats.Num() == 0)
        {
            SeatRows->AddSlot().AutoHeight().Padding(2, 3)
            [
                AkUGCRpgLobbyPanelLabel(TEXT("没有座位：房间还没打开"), 11, AkUGCRpgLobbyPanelDim)
            ];
        }
    }

    if (ChatLines.IsValid())
    {
        ChatLines->ClearChildren();
        for (const FString& Line : View.Chat)
        {
            ChatLines->AddSlot().AutoHeight().Padding(0, 1)
            [
                AkUGCRpgLobbyPanelLabel(Line, 10, AkUGCRpgLobbyPanelText)
            ];
        }
        if (ChatScroll.IsValid() && View.Chat.Num() > 0)
        {
            ChatScroll->ScrollToEnd();
        }
    }
}

FReply SAkUGCRpgLobbyPanel::Submit(const FAkUGCRpgLobbyAction& Action) const
{
    if (AAkUGCRpgPlayerController* PC = Player())
    {
        PC->SubmitLobbyOp(Action.Op, Action.Arg);
        // A local click must repaint from the answer, not from the click: the host may have refused it.
        if (SAkUGCRpgLobbyPanel* Mutable = const_cast<SAkUGCRpgLobbyPanel*>(this))
        {
            Mutable->RenderedKey.Reset();
            Mutable->Refresh();
        }
    }
    return FReply::Handled();
}

FReply SAkUGCRpgLobbyPanel::SendChat()
{
    const FString Text = ChatDraft.TrimStartAndEnd();
    if (!Text.IsEmpty() && ChatInput.IsValid())
    {
        if (AAkUGCRpgPlayerController* PC = Player())
        {
            PC->SubmitLobbyOp(TEXT("say"), Text);
        }
        ChatDraft.Reset();
        ChatInput->SetText(FText::GetEmpty());
        RenderedKey.Reset();
        Refresh();
    }
    return FReply::Handled();
}

FReply SAkUGCRpgLobbyPanel::Close()
{
    OnCloseRequested.ExecuteIfBound();
    return FReply::Handled();
}
