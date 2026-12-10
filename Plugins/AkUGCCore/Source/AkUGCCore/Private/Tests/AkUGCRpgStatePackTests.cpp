#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgNetRoom.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Rpg/AkUGCRpgStatePack.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
    /** Loads and starts the example map, which is the only document the tests can rely on. */
    bool StartExample(FAkUGCRpgRuntime& Runtime, FString& OutError)
    {
        const FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
        return Runtime.Load(Document, &OutError) && Runtime.Start(&OutError);
    }

    /** Runs one frame with a move order from the host slot and an idle guest, then checks it ran. */
    bool RunMoveFrame(FAkUGCRpgLockstepSession& Session, FAkUGCRpgRuntime& Runtime, const TArray<FName>& Players,
        FVector Destination, FString& OutError)
    {
        FAkUGCRpgNetCommand Move;
        Move.Frame = Session.GetFrame();
        Move.Player = Players[0];
        Move.Type = EAkUGCRpgNetCommandType::OrderMove;
        Move.Actor = FName(TEXT("hero"));
        Move.Location = Destination;
        if (!Session.SubmitCommand(Move, &OutError))
        {
            return false;
        }
        FAkUGCRpgNetCommand Idle;
        Idle.Frame = Session.GetFrame();
        Idle.Player = Players[1];
        Idle.Type = EAkUGCRpgNetCommandType::NoOp;
        if (!Session.SubmitCommand(Idle, &OutError))
        {
            return false;
        }
        return Session.Advance(Runtime, &OutError);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgStatePackRoundTripTest,"AkUGC.Core.Rpg.StatePackRoundTrip",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgStatePackRoundTripTest::RunTest(const FString& Parameters)
{
    FString Error;
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The example loads and starts"), StartExample(Runtime, Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    if (!TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error)))
    {
        AddError(Error);
        return false;
    }
    // A few frames of real movement, so the packed state is not the start-of-match snapshot.
    for (int32 Frame = 0; Frame < 6; ++Frame)
    {
        if (!TestTrue(TEXT("The frame runs"), RunMoveFrame(Session, Runtime, Players, FVector(760.0, -60.0, 0.0), Error)))
        {
            AddError(Error);
            return false;
        }
    }
    const FString HostHash = FAkUGCRpgStateHasher::Hash(Runtime);
    TestEqual(TEXT("The host hash is a sha-256 digest"), HostHash.Len(), 64);

    // Codec round trip: the state that comes back must be the same world, to the last bit that the hash sees.
    TArray<uint8> Bytes;
    if (!TestTrue(TEXT("The state encodes"), FAkUGCRpgStateCodec::Encode(Runtime.GetSnapshot(), Bytes, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("...into a non-empty payload"), Bytes.Num() > 0);
    FAkUGCRpgSnapshot Decoded;
    if (!TestTrue(TEXT("...and decodes"), FAkUGCRpgStateCodec::Decode(Bytes, Decoded, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgRuntime Adopter;
    if (!TestTrue(TEXT("A second runtime loads the same map"), StartExample(Adopter, Error))
        || !TestTrue(TEXT("...and adopts the decoded state"), Adopter.ImportState(Decoded, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("The adopted world hashes exactly like the host's"), FAkUGCRpgStateHasher::Hash(Adopter), HostHash);

    // The random stream is part of that: the next roll must match, not just the fields the hash prints.
    FAkUGCRpgSnapshot Sender = Runtime.GetSnapshot();
    FAkUGCRpgSnapshot Receiver = Adopter.GetSnapshot();
    TestEqual(TEXT("The next roll matches"), Receiver.Random.FRand(), Sender.Random.FRand());

    // Wire envelope: the same payload inside the JSON both processes exchange.
    FAkUGCRpgStatePack Pack;
    Pack.Frame = Session.GetFrame() - 1;
    Pack.Hash = HostHash;
    Pack.State = Bytes;
    FString Json;
    if (!TestTrue(TEXT("The pack serialises"), FAkUGCRpgStatePack::Serialize(Pack, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The pack stays inside its byte budget"), Json.Len() < AkUGCRpgStateLimits::MaxStateCharacters);
    FAkUGCRpgStatePack Restored;
    if (!TestTrue(TEXT("The pack deserialises"), FAkUGCRpgStatePack::Deserialize(Json, Restored, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("The frame survives the envelope"), Restored.Frame, Pack.Frame);
    TestEqual(TEXT("The hash survives the envelope"), Restored.Hash, HostHash);
    FAkUGCRpgSnapshot FromWire;
    if (!TestTrue(TEXT("The wire payload decodes"), FAkUGCRpgStateCodec::Decode(Restored.State, FromWire, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgRuntime WireAdopter;
    if (!TestTrue(TEXT("The third runtime loads the map"), StartExample(WireAdopter, Error))
        || !TestTrue(TEXT("...and adopts the wire state"), WireAdopter.ImportState(FromWire, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("A state that crossed the wire hashes like the host's"), FAkUGCRpgStateHasher::Hash(WireAdopter),
        HostHash);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgStateAdoptionTest,"AkUGC.Core.Rpg.StateAdoption",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgStateAdoptionTest::RunTest(const FString& Parameters)
{
    FString Error;
    FAkUGCRpgRuntime Host;
    if (!TestTrue(TEXT("The host loads the map"), StartExample(Host, Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession HostSession;
    if (!TestTrue(TEXT("The host session configures"), HostSession.Configure(Players, 50, &Error)))
    {
        AddError(Error);
        return false;
    }
    for (int32 Frame = 0; Frame < 5; ++Frame)
    {
        if (!TestTrue(TEXT("The host frame runs"), RunMoveFrame(HostSession, Host, Players, FVector(700.0, 40.0, 0.0), Error)))
        {
            AddError(Error);
            return false;
        }
    }
    const int32 AdoptedFrame = HostSession.GetFrame() - 1;

    // The host builds the pack the way the relay does: state of the frame that just finished, plus its hash.
    FAkUGCRpgStatePack Pack;
    Pack.Frame = AdoptedFrame;
    Pack.Hash = HostSession.GetFrameHash();
    if (!TestTrue(TEXT("The host state encodes"), FAkUGCRpgStateCodec::Encode(Host.GetSnapshot(), Pack.State, &Error)))
    {
        AddError(Error);
        return false;
    }

    // The late peer: it never saw frame 0, it just loads the map and takes the host's world.
    FAkUGCRpgRuntime Guest;
    if (!TestTrue(TEXT("The guest loads the map"), StartExample(Guest, Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgRoomClient Client;
    if (!TestTrue(TEXT("The guest client configures"), Client.Configure(Players, Players[1], 50, &Error)))
    {
        AddError(Error);
        return false;
    }
    const FString GuestHashBefore = FAkUGCRpgStateHasher::Hash(Guest);

    // A pack whose hash does not match must be refused *and* leave the guest's world untouched.
    FAkUGCRpgStatePack Tampered = Pack;
    Tampered.Hash = FString::ChrN(64, TEXT('0'));
    TestFalse(TEXT("A pack that hashes differently is refused"), Client.AdoptState(Tampered, Guest, &Error));
    TestEqual(TEXT("...and the refused pack changed nothing"), FAkUGCRpgStateHasher::Hash(Guest), GuestHashBefore);
    TestEqual(TEXT("...and the clock did not move"), Client.GetFrame(), 0);

    if (!TestTrue(TEXT("The real pack is adopted"), Client.AdoptState(Pack, Guest, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("The adopted world hashes like the host's"), FAkUGCRpgStateHasher::Hash(Guest), Pack.Hash);
    TestEqual(TEXT("The clock jumps past the adopted frame"), Client.GetFrame(), AdoptedFrame + 1);

    // ...and it keeps up afterwards: the next frames must land on the same hashes as the host's, with no replay.
    for (int32 Frame = 0; Frame < 3; ++Frame)
    {
        const int32 FrameNumber = HostSession.GetFrame();
        FAkUGCRpgNetCommand Move;
        Move.Frame = FrameNumber;
        Move.Player = Players[0];
        Move.Type = EAkUGCRpgNetCommandType::OrderMove;
        Move.Actor = FName(TEXT("hero"));
        Move.Location = FVector(640.0, 90.0, 0.0);
        TestTrue(TEXT("The host submits its order"), HostSession.SubmitCommand(Move, &Error));
        FAkUGCRpgNetCommand Idle;
        Idle.Frame = FrameNumber;
        Idle.Player = Players[1];
        Idle.Type = EAkUGCRpgNetCommandType::NoOp;
        TestTrue(TEXT("The host fills the guest slot"), HostSession.SubmitCommand(Idle, &Error));
        if (!TestTrue(TEXT("The host frame advances"), HostSession.Advance(Host, &Error)))
        {
            AddError(Error);
            return false;
        }

        // The guest receives the same broadcast the relay would send.
        FAkUGCRpgRoomFrame Broadcast;
        Broadcast.Frame = FrameNumber;
        for (const FAkUGCRpgNetCommand& Command : { Move, Idle })
        {
            FString CommandJson;
            if (!TestTrue(TEXT("The command serialises"), FAkUGCRpgNetCommandCodec::Serialize(Command, CommandJson, &Error)))
            {
                AddError(Error);
                return false;
            }
            Broadcast.Commands.Add(CommandJson);
        }
        TestTrue(TEXT("The guest receives the broadcast"), Client.ReceiveFrame(Broadcast, &Error));
        TArray<FAkUGCRpgRoomApplyReport> Reports;
        if (!TestTrue(TEXT("The guest applies it"), Client.ApplyReady(Guest, Reports, &Error)))
        {
            AddError(Error);
            return false;
        }
        if (!TestEqual(TEXT("One report per applied frame"), Reports.Num(), 1))
        {
            return false;
        }
        TestEqual(TEXT("The guest hash follows the host's"), Reports[0].Hash, HostSession.GetFrameHash());
    }
    return true;
}

#endif
