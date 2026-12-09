#pragma once

#include "CoreMinimal.h"

namespace AkUGCRpgTicketLimits
{
    /** One ticket per seat; the room's own seat ceiling is smaller than this, so it never bites. */
    inline constexpr int32 MaxTickets = 32;
}

/**
 * Rejoin tickets: proof that the player asking for a seat back is the player who had it.
 *
 * A seat name is self-reported - anybody can join a room calling themselves "guest". That is fine while the room is
 * running, because a seat is handed out once. It is not fine for a rejoin, which hands back a seat that is already
 * occupied by somebody's units. So the host issues a ticket when it seats a player, the player keeps it, and a rejoin
 * only succeeds if the ticket matches the one the host still holds for that seat.
 *
 * The ticket is derived from the seat name and a per-room counter rather than generated randomly, so a failing run is
 * replayable: same room, same seats, same tickets.
 */
class AKUGCCORE_API FAkUGCRpgSeatTicketBook
{
public:
    void Reset();

    /** Issues (or re-issues) the ticket for a seat. The connection id is recorded for diagnostics only. */
    FString Issue(FName Player, int32 ConnectionId);
    /**
     * True when `Token` is the ticket this seat currently holds. A different connection is *expected* here - that is
     * what a reconnect is - so the connection id is not part of the check.
     */
    bool Verify(FName Player, const FString& Token, FString* Error = nullptr) const;
    void Revoke(FName Player);
    bool HasTicket(FName Player) const;
    int32 Num() const { return Tickets.Num(); }
    /** The token this seat holds, empty when it has none. Only for logs and tests; never sent to a guest. */
    FString ViewTicket(FName Player) const;
    int32 GetIssued() const { return Issued; }
    int32 GetRejected() const { return Rejected; }

private:
    struct FTicket
    {
        FName Player;
        FString Token;
        int32 ConnectionId = INDEX_NONE;
        int32 Seq = 0;
    };
    TArray<FTicket> Tickets;
    int32 NextSeq = 1;
    mutable int32 Issued = 0;
    mutable int32 Rejected = 0;
};
