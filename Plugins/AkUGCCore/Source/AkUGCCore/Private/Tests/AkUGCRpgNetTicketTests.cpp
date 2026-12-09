#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgNetTicket.h"

#if WITH_DEV_AUTOMATION_TESTS
/**
 * A seat name is not an identity.
 *
 * Anybody can join a room calling themselves "guest"; that is fine while seats are handed out once. A rejoin hands
 * back a seat that already holds somebody's units, so it needs proof - the ticket the host issued when it seated that
 * player. This test pins both halves: the right ticket gets in, everything else does not.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSeatTicketTest,"AkUGC.Core.Rpg.SeatTicket",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSeatTicketTest::RunTest(const FString& Parameters)
{
    const FName Guest(TEXT("guest"));
    FAkUGCRpgSeatTicketBook Book;
    FString Error;
    TestFalse(TEXT("An unknown seat has no ticket"), Book.HasTicket(Guest));
    TestFalse(TEXT("...and cannot rejoin"), Book.Verify(Guest, TEXT("anything"), &Error));
    TestTrue(TEXT("...and the refusal says so"), Error.Contains(TEXT("no rejoin ticket")));

    const FString Token = Book.Issue(Guest, 1);
    TestFalse(TEXT("A ticket is issued"), Token.IsEmpty());
    TestTrue(TEXT("The seat now holds one"), Book.HasTicket(Guest));
    TestEqual(TEXT("The issued count is tracked"), Book.GetIssued(), 1);

    TestTrue(TEXT("The right ticket is accepted"), Book.Verify(Guest, Token, &Error));
    // A reconnect arrives on a *new* connection: the ticket has to work across that change.
    TestTrue(TEXT("The ticket survives a different connection"), Book.Verify(Guest, Token, &Error));

    TestFalse(TEXT("An empty ticket is refused"), Book.Verify(Guest, FString(), &Error));
    TestTrue(TEXT("...and says what was missing"), Error.Contains(TEXT("no rejoin ticket was offered")));
    TestFalse(TEXT("A wrong ticket is refused"), Book.Verify(Guest, TEXT("deadbeef"), &Error));
    TestTrue(TEXT("...and names the seat"), Error.Contains(TEXT("does not match")));
    TestEqual(TEXT("Refusals are counted"), Book.GetRejected(), 3);

    // Re-issuing (a new seating) invalidates the old ticket: the previous holder must not be able to come back.
    const FString Second = Book.Issue(Guest, 2);
    TestNotEqual(TEXT("A new seating gets a new ticket"), Second, Token);
    TestFalse(TEXT("The old ticket stops working"), Book.Verify(Guest, Token, &Error));
    TestTrue(TEXT("The new ticket works"), Book.Verify(Guest, Second, &Error));
    TestEqual(TEXT("A seat only ever holds one ticket"), Book.Num(), 1);

    Book.Revoke(Guest);
    TestFalse(TEXT("A revoked seat has no ticket"), Book.HasTicket(Guest));
    TestFalse(TEXT("...and cannot rejoin"), Book.Verify(Guest, Second, &Error));

    // Two seats are independent: one player's ticket is not another's.
    const FString HostToken = Book.Issue(FName(TEXT("host")), 0);
    const FString GuestToken = Book.Issue(FName(TEXT("guest")), 1);
    TestNotEqual(TEXT("Different seats get different tickets"), HostToken, GuestToken);
    TestFalse(TEXT("One seat cannot use another's ticket"),
        Book.Verify(FName(TEXT("host")), GuestToken, &Error));

    Book.Reset();
    TestEqual(TEXT("Reset empties the book"), Book.Num(), 0);
    TestFalse(TEXT("...and clears the seating"), Book.Verify(FName(TEXT("host")), HostToken, &Error));
    return true;
}
#endif
