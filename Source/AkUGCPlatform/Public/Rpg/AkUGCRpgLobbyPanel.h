#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgLobbyView.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class AAkUGCRpgPlayerController;
class SEditableTextBox;
class SScrollBox;
class STextBlock;
class SVerticalBox;

/**
 * The war3 room: map list on the left, seat table in the middle, chat and the start button along the bottom.
 *
 * Every rule it shows - who may close a seat, whether the lobby can start, which team a click moves a player to -
 * comes from FAkUGCRpgLobbyView. This widget only turns action kinds into buttons and pushes the resulting
 * `Op`/`Arg` pair back through the controller, so the panel cannot disagree with the lobby it is drawing.
 *
 * It refreshes by comparing the host's snapshot with the one it last rendered: the snapshot is the only input, so a
 * guest and a host repaint for the same reason.
 */
class AKUGCPLATFORM_API SAkUGCRpgLobbyPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SAkUGCRpgLobbyPanel) {}
        /** The controller that owns this panel; clicks route through it, nothing else is kept. */
        SLATE_ARGUMENT(TWeakObjectPtr<AAkUGCRpgPlayerController>, Owner)
        /** Called when the panel finishes closing itself, so the controller can restore its input mode. */
        SLATE_EVENT(FSimpleDelegate, OnCloseRequested)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
    AAkUGCRpgPlayerController* Player() const;
    /** Rebuilds the rows when the snapshot (or our own seat name) changed. */
    void Refresh();
    void RebuildRows();
    FReply Submit(const FAkUGCRpgLobbyAction& Action) const;
    FReply SendChat();
    FReply Close();
    FText TitleText() const;
    FText StatusText() const;
    FText HintText() const;
    FString ActionLabel(EAkUGCRpgLobbyActionKind Kind) const;

    TWeakObjectPtr<AAkUGCRpgPlayerController> Owner;
    FSimpleDelegate OnCloseRequested;

    FAkUGCRpgLobbyView View;
    /** Localised labels are built here, never in the core view model: the rules are language-free. */
    FString ChatDraft;

    /** Changes when the lobby changed, so the widget only rebuilds rows on real news. */
    FString RenderedKey;

    TSharedPtr<STextBlock> Title;
    TSharedPtr<STextBlock> Status;
    TSharedPtr<STextBlock> Hint;
    TSharedPtr<SVerticalBox> MapRows;
    TSharedPtr<SVerticalBox> SeatRows;
    TSharedPtr<SVerticalBox> ChatLines;
    TSharedPtr<SScrollBox> ChatScroll;
    TSharedPtr<SEditableTextBox> ChatInput;
    TSharedPtr<class SButton> ShuffleButton;
    TSharedPtr<class SButton> LeaveButton;
    TSharedPtr<class SButton> RefreshButton;
    TSharedPtr<class SButton> SayButton;
    TSharedPtr<class SButton> StartButton;
};
