#include "Rpg/AkUGCRpgNetTicket.h"
#include "Misc/Crc.h"

void FAkUGCRpgSeatTicketBook::Reset()
{
    Tickets.Reset();
    NextSeq = 1;
    Issued = 0;
    Rejected = 0;
}

FString FAkUGCRpgSeatTicketBook::Issue(FName Player, int32 ConnectionId)
{
    if (Player.IsNone())
    {
        return FString();
    }
    FTicket Ticket;
    Ticket.Player = Player;
    Ticket.ConnectionId = ConnectionId;
    Ticket.Seq = NextSeq++;
    // Deterministic on purpose: the same room and the same seat order produce the same tickets, which is what makes
    // an acceptance run reproducible. It is a proof of "this is the player the host seated", not a secret.
    Ticket.Token = FString::Printf(TEXT("%08x-%04x-%d"), static_cast<uint32>(FCrc::StrCrc32(*Player.ToString())),
        static_cast<uint32>(Ticket.Seq), FMath::Max(0, ConnectionId));
    Tickets.RemoveAll([Player](const FTicket& Existing) { return Existing.Player == Player; });
    while (Tickets.Num() >= AkUGCRpgTicketLimits::MaxTickets)
    {
        Tickets.RemoveAt(0);
    }
    Tickets.Add(Ticket);
    ++Issued;
    return Ticket.Token;
}

bool FAkUGCRpgSeatTicketBook::Verify(FName Player, const FString& Token, FString* Error) const
{
    const FTicket* Ticket = Tickets.FindByPredicate([Player](const FTicket& Candidate)
    {
        return Candidate.Player == Player;
    });
    if (!Ticket)
    {
        ++Rejected;
        if (Error)
        {
            *Error = FString::Printf(TEXT("'%s' holds no rejoin ticket"), *Player.ToString());
        }
        return false;
    }
    if (Token.IsEmpty())
    {
        ++Rejected;
        if (Error)
        {
            *Error = FString::Printf(TEXT("no rejoin ticket was offered for '%s'"), *Player.ToString());
        }
        return false;
    }
    if (!Ticket->Token.Equals(Token, ESearchCase::IgnoreCase))
    {
        ++Rejected;
        if (Error)
        {
            *Error = FString::Printf(TEXT("rejoin ticket for '%s' does not match the seat"), *Player.ToString());
        }
        return false;
    }
    return true;
}

void FAkUGCRpgSeatTicketBook::Revoke(FName Player)
{
    Tickets.RemoveAll([Player](const FTicket& Ticket) { return Ticket.Player == Player; });
}

bool FAkUGCRpgSeatTicketBook::HasTicket(FName Player) const
{
    return Tickets.ContainsByPredicate([Player](const FTicket& Ticket) { return Ticket.Player == Player; });
}

FString FAkUGCRpgSeatTicketBook::ViewTicket(FName Player) const
{
    const FTicket* Ticket = Tickets.FindByPredicate([Player](const FTicket& Candidate)
    {
        return Candidate.Player == Player;
    });
    return Ticket ? Ticket->Token : FString();
}
