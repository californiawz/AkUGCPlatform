#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgLobby.h"

/**
 * Read-only view model for the lobby panel.
 *
 * The panel itself is Slate (UE side), but "which buttons does this seat offer, and are they enabled" is a rule,
 * not a drawing decision: a guest may not close a seat, a started lobby may not switch maps, an empty seat has
 * nothing to un-ready. Keeping that here means the panel only maps action kinds to widgets, and the whole
 * interaction surface can be asserted without an engine.
 *
 * Nothing in here mutates the lobby. `Build` reads one snapshot of rules and returns what the panel should offer;
 * a click comes back as `Op` + `Arg`, which is exactly the text FAkUGCRpgNetSubsystem::HostLobbyIntent eats, so
 * the panel never owns a second copy of the verbs.
 */
enum class EAkUGCRpgLobbyActionKind : uint8
{
    SelectMap,
    Sit,
    Ready,
    Unready,
    TeamUp,
    TeamDown,
    CloseSeat,
    ReopenSeat,
    Start,
    Shuffle,
    Leave,
    Refresh,
    Say
};

/** One clickable control. `Op`/`Arg` are the lobby verb pair; `Kind` is what the panel draws it as. */
struct AKUGCCORE_API FAkUGCRpgLobbyAction
{
    EAkUGCRpgLobbyActionKind Kind = EAkUGCRpgLobbyActionKind::Refresh;
    FString Op;
    FString Arg;
    bool bEnabled = true;

    bool Is(EAkUGCRpgLobbyActionKind InKind) const { return Kind == InKind; }
};

/** One seat of the roster, with the controls this viewer may use on it. */
struct AKUGCCORE_API FAkUGCRpgLobbySeatRow
{
    int32 Slot = 1;
    FName Player;
    int32 Team = 1;
    bool bReady = false;
    bool bClosed = false;
    bool bHost = false;
    /** The viewer's own seat: the panel highlights it and it is the only row offering Ready/Team ops. */
    bool bSelf = false;
    bool bEmpty = true;
    TArray<FAkUGCRpgLobbyAction> Actions;

    const FAkUGCRpgLobbyAction* FindAction(EAkUGCRpgLobbyActionKind Kind) const;
};

/** One row of the map list. `Index` is 1-based and is what `map <n>` takes. */
struct AKUGCCORE_API FAkUGCRpgLobbyMapRow
{
    int32 Index = 1;
    FGuid PackageId;
    FString Title;
    FString Author;
    int32 Version = 1;
    int32 Seats = 0;
    FString ContentHash;
    bool bSelected = false;
    TArray<FAkUGCRpgLobbyAction> Actions;

    const FAkUGCRpgLobbyAction* FindAction(EAkUGCRpgLobbyActionKind Kind) const;
};

/** Everything the panel needs to draw one frame of the lobby. */
struct AKUGCCORE_API FAkUGCRpgLobbyView
{
    bool bOpen = false;
    bool bClosed = false;
    bool bStarted = false;
    /** True when the viewer hosts this lobby; a guest gets a read-only roster and no map selection. */
    bool bViewerIsHost = false;
    FName Viewer;
    FName Host;
    FString MapTitle;
    FString MapHash;
    FString ClosedReason;
    int32 SeatCount = 0;
    int32 TeamCount = 0;
    int32 PlayerCount = 0;
    int32 ReadyCount = 0;
    /** The first rule CanStart is unhappy about, empty when the lobby can start right now. */
    FString StartHint;
    bool bCanStart = false;
    /** Row-level commands that act on the lobby as a whole (shuffle, leave, refresh). */
    TArray<FAkUGCRpgLobbyAction> Toolbar;
    /** The start control, kept apart so the panel can pin it to the corner. */
    TArray<FAkUGCRpgLobbyAction> StartActions;
    TArray<FAkUGCRpgLobbySeatRow> Seats;
    TArray<FAkUGCRpgLobbyMapRow> Maps;
    TArray<FString> Chat;

    static bool Build(const FAkUGCRpgLobby& Lobby, FName Viewer, FAkUGCRpgLobbyView& Out, FString* Error = nullptr);

    const FAkUGCRpgLobbySeatRow* FindSeat(int32 Slot) const;
    const FAkUGCRpgLobbyMapRow* FindMap(int32 Index) const;
    const FAkUGCRpgLobbyAction* FindStartAction() const;
    /**
     * Canonical digest of the rows the panel draws - seats (slot, player, team, flags) plus the map list with its
     * selection marks plus the start button. Two machines rendering the same lobby produce the same string, which
     * is how a two-process test proves "both sides show the same panel" without shipping the widget across.
     * Viewer-specific facts (which row is yours, whether you are the host) are in the digest by design: the test
     * compares a host view against a host view and a guest view against a guest view.
     */
    FString RowsSignature() const;
};
