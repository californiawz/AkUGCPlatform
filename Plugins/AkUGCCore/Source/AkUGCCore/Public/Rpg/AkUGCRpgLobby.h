#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgPackage.h"

/**
 * Lobby layer: the war3 "room" that exists before frame 0.
 *
 * In war3 a player never lands in a match directly. They land in a lobby: the host picks a map out of the maps
 * this machine has, seats are handed out in a fixed order, every seat has a team, guests must press ready, and the
 * match only starts when the host says so. Those are rules, not UI: who may move whose seat, what a map change
 * does to everybody's ready flag, what happens when the host leaves - all of it decides what the frame-0 command
 * list will be. So the whole lobby lives here as pure logic over plain structs, and the UE side only renders it
 * and forwards intents over RPCs.
 *
 * Everything the lobby produces (seat order, teams, chosen map and its content hash) is exactly what
 * FAkUGCRpgRoomRelay::Configure needs, which is why the launch result is the only way out of this class.
 */
namespace AkUGCRpgLobbyLimits
{
    /** Wire marker for a lobby snapshot; a peer that gets anything else stops instead of guessing. */
    inline constexpr const TCHAR* Format = TEXT("akugc.rpg.lobby");
    /**
     * Version 2 adds the host's map list to the snapshot so a guest can render the same list the host sees.
     * Version 1 snapshots stay readable (they simply carry no map list), which is why the codec checks a range.
     */
    inline constexpr int32 FormatVersion = 2;
    inline constexpr int32 MinReadableFormatVersion = 1;
    /** war3 maps top out at 12 seats; the relay and the session use the same ceiling. */
    inline constexpr int32 MinSeats = 1;
    inline constexpr int32 MaxSeats = AkUGCRpgNetLimits::MaxPlayers;
    /** Teams above 8 are indistinguishable in the lobby UI and buy nothing in the simulation. */
    inline constexpr int32 MinTeams = 1;
    inline constexpr int32 MaxTeams = 8;
    inline constexpr int32 MaxMapChoices = 128;
    inline constexpr int32 MaxChatCharacters = 200;
    inline constexpr int32 MaxChatLines = 64;
    /** A snapshot is the seat table plus the map list, and a full list of 128 packages is the worst case. */
    inline constexpr int32 MaxSnapshotBytes = 65536;
}

/** One row of the host's map list, built from the installed packages and ordered deterministically. */
struct AKUGCCORE_API FAkUGCRpgMapChoice
{
    FGuid PackageId;
    FString Title;
    FString Author;
    int32 Version = 1;
    /** How many seats this map authors; the lobby is resized to it when the host picks it. */
    int32 Seats = 1;
    /** Canonical document hash published by the package; the value peers compare before frame 0. */
    FString ContentHash;
};

/** One seat. `Player` empty means the seat is free; a closed seat can never be taken. */
struct AKUGCCORE_API FAkUGCRpgLobbySeat
{
    int32 Slot = 1;
    FName Player;
    int32 Team = 1;
    bool bReady = false;
    bool bClosed = false;
    bool bHost = false;

    bool IsOccupied() const { return !Player.IsNone(); }
};

/** Lobby notices, newest last, bounded by MaxChatLines-style ring semantics; the adapter turns them into lines. */
enum class EAkUGCRpgLobbyEventType : uint8
{
    PlayerJoined,
    PlayerLeft,
    MapSelected,
    SeatChanged,
    TeamChanged,
    ReadyChanged,
    Chat,
    MatchStarted,
    LobbyClosed
};

struct AKUGCCORE_API FAkUGCRpgLobbyEvent
{
    EAkUGCRpgLobbyEventType Type = EAkUGCRpgLobbyEventType::PlayerJoined;
    FName Player;
    int32 Slot = INDEX_NONE;
    FString Detail;
};

/** What a started lobby hands to the room: the exact seats the relay must be configured with. */
struct AKUGCCORE_API FAkUGCRpgLobbyLaunch
{
    FGuid PackageId;
    FString ContentHash;
    /** Seat order is application order on every peer, so this array is part of the contract. */
    TArray<FName> Players;
    TArray<int32> Teams;
};

/**
 * The lobby itself.
 *
 * One instance per host. Guests never own one: they receive snapshots and send intents, and the only authority
 * on membership, teams and readiness is this object on the host.
 */
class AKUGCCORE_API FAkUGCRpgLobby
{
public:
    /** Opens a lobby with the host already seated in slot 1. */
    bool Open(FName HostPlayer, int32 InSeatCount = 2, int32 InTeamCount = 2, FString* Error = nullptr);
    bool IsOpen() const { return bOpen; }
    bool IsClosed() const { return bClosed; }
    bool IsStarted() const { return bStarted; }
    /** Why the lobby closed, as the panel shows it; empty while the lobby is open. */
    const FString& GetClosedReason() const { return ClosedReason; }
    void Close(const FString& Reason);

    // --- map list (host side). A lobby without a map cannot start, which is war3's rule.
    /**
     * Turns installed packages into the map list. Seat counts come from the caller (`SeatsByPackage`, read from
     * each package's own document) because a package manifest does not carry them; a package that is missing from
     * the map is listed with zero seats, which the lobby reads as "keep the lobby's current size".
     */
    static bool BuildMapChoices(const TArray<FAkUGCRpgPackEntry>& Entries,
        const TMap<FGuid, int32>& SeatsByPackage, TArray<FAkUGCRpgMapChoice>& OutChoices, FString* Error = nullptr);
    bool SetMapChoices(const TArray<FAkUGCRpgMapChoice>& InChoices, FString* Error = nullptr);
    const TArray<FAkUGCRpgMapChoice>& GetMapChoices() const { return MapChoices; }
    /** Host only. Resizes the seat table to the map's author count and clears every ready flag. */
    bool SelectMap(FName Actor, const FGuid& PackageId, FString* Error = nullptr);
    bool HasMap() const { return Map.PackageId.IsValid(); }
    const FGuid& GetMapId() const { return Map.PackageId; }
    const FString& GetMapTitle() const { return Map.Title; }
    const FString& GetMapHash() const { return Map.ContentHash; }

    // --- membership
    /** Gives the player the lowest free open seat; a name already in the lobby is refused. */
    bool Join(FName Player, FString* Error = nullptr);
    /** Host leaving closes the lobby, exactly like war3: the room does not survive its host. */
    bool Leave(FName Actor, FString* Error = nullptr);
    /** Host may move anybody; a player may only move itself. Moving clears that player's ready flag. */
    bool SetSeat(FName Actor, FName Target, int32 Slot, FString* Error = nullptr);
    bool SetTeam(FName Actor, FName Target, int32 Team, FString* Error = nullptr);
    bool SetReady(FName Actor, bool bReady, FString* Error = nullptr);
    /** Host only. Closing an occupied seat removes its player, like war3's "close slot". */
    bool SetSeatClosed(FName Actor, int32 Slot, bool bClosed, FString* Error = nullptr);
    /** Host only. Round-robin over seat order, so the same lobby always produces the same teams. */
    bool RandomizeTeams(FName Actor, FString* Error = nullptr);

    int32 GetSeatCount() const { return Seats.Num(); }
    int32 GetTeamCount() const { return TeamCount; }
    int32 GetPlayerCount() const;
    FName GetHost() const { return Host; }
    const TArray<FAkUGCRpgLobbySeat>& GetSeats() const { return Seats; }
    const FAkUGCRpgLobbySeat* FindSeat(FName Player) const;
    const FAkUGCRpgLobbySeat* FindSeatBySlot(int32 Slot) const;
    bool IsHost(FName Player) const { return !Player.IsNone() && Player == Host; }

    // --- chat (war3 lobby chat, bounded so a spammer cannot grow the snapshot without limit)
    bool Chat(FName Actor, const FString& Text, FString* Error = nullptr);
    const TArray<FString>& GetChatLog() const { return ChatLog; }

    // --- launch
    /** Every rule that must hold before frame 0, in one place, with the first broken one as the message. */
    bool CanStart(FString* Error = nullptr) const;
    /** Host only. `bForce` skips the ready flags, never the map or the host requirement. */
    bool Start(FName Actor, bool bForce, FAkUGCRpgLobbyLaunch& OutLaunch, FString* Error = nullptr);

    // --- wire (host -> guest snapshot: seats, chosen map and the host's map list; guests never mutate it)
    bool Serialize(FString& OutJson, FString* Error = nullptr) const;
    static bool Deserialize(const FString& Json, FAkUGCRpgLobby& Out, FString* Error = nullptr);
    /**
     * Canonical, language-free digest of everything the wire carries: host, sizes, chosen map, seat table and the
     * map list. Two machines that show the same lobby produce the same string, which is what a two-process test
     * compares when it cannot compare objects across processes.
     */
    FString Signature() const;

    const TArray<FAkUGCRpgLobbyEvent>& GetEvents() const { return Events; }
    void ClearEvents() { Events.Reset(); }

private:
    FAkUGCRpgLobbySeat* FindSeatMutable(FName Player);
    FAkUGCRpgLobbySeat* FindSlotMutable(int32 Slot);
    bool RequireOpen(FString* Error) const;
    bool RequireHost(FName Actor, FString* Error) const;
    void AddEvent(EAkUGCRpgLobbyEventType Type, FName Player, int32 Slot, const FString& Detail);
    void Fail(FString* Error, const FString& Message) const;
    void ResizeSeats(int32 NewSeatCount);
    void ClearReadyFlags();

    TArray<FAkUGCRpgMapChoice> MapChoices;
    TArray<FAkUGCRpgLobbySeat> Seats;
    TArray<FAkUGCRpgLobbyEvent> Events;
    TArray<FString> ChatLog;
    FName Host;
    FAkUGCRpgMapChoice Map;
    FString ClosedReason;
    int32 TeamCount = 2;
    bool bOpen = false;
    bool bClosed = false;
    bool bStarted = false;
};
