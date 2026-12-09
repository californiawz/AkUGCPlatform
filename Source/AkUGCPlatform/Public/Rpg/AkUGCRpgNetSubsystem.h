#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgNetRoom.h"
#include "AkUGCRpgNetSubsystem.generated.h"

class AAkUGCRpgPlayerController;
class UAkUGCRpgWorldSubsystem;

/** Which side of a lockstep room this machine plays, or None for plain standalone. */
UENUM()
enum class EAkUGCRpgRoomRole : uint8
{
    None,
    Host,
    Guest
};

/**
 * Room transport adapter.
 *
 * The protocol lives in AkUGCCore (FAkUGCRpgRoomRelay / FAkUGCRpgRoomClient) and is asserted by automation
 * tests without an engine; this class is the thin UE seam: it owns the relay or the client, pumps the local
 * player's one-command-per-frame input into it, broadcasts committed frames to the guests over PlayerController
 * RPCs, and hands the clock to the room so the world subsystem stops advancing the simulation on its own.
 *
 * Standalone play never touches this: the role only becomes Host or Guest when the command line names it, so the
 * single-player path (and every existing regression) keeps driving the runtime directly.
 */
UCLASS()
class AKUGCPLATFORM_API UAkUGCRpgNetSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    /** -RpgNet=host starts a room, -RpgNet=join joins one; anything else (or nothing) is standalone. */
    static EAkUGCRpgRoomRole RequestedRole();
    static const TCHAR* RoleName(EAkUGCRpgRoomRole InRole);

    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual bool IsTickable() const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    UFUNCTION(BlueprintCallable, Category = "UGC|RPG|Net")
    bool StartHost(FString& Error);
    UFUNCTION(BlueprintCallable, Category = "UGC|RPG|Net")
    bool StartGuest(FName PlayerId, FString& Error);
    void StopRoom(const FString& Reason);

    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    bool IsActive() const { return Role != EAkUGCRpgRoomRole::None; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    EAkUGCRpgRoomRole GetRole() const { return Role; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FString GetStatus() const { return Status; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    bool HasDesync() const { return bDesync; }
    /** Authored slot this machine drives; None until the room assigned a seat. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FName GetLocalPlayerSlot() const { return LocalPlayer; }

    /** Local player intent for the next frame the room will run; false leaves standalone handling in charge. */
    bool SubmitLocalInput(EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
        const FVector& Location, int32 SlotInInventory);

    // --- server side, driven by AAkUGCRpgPlayerController's Server RPCs.
    bool HostAccept(AAkUGCRpgPlayerController* PC);
    void HostDrop(AAkUGCRpgPlayerController* PC);
    bool HostSubmit(AAkUGCRpgPlayerController* PC, const FString& CommandJson);
    bool HostReportHash(AAkUGCRpgPlayerController* PC, int32 Frame, const FString& Hash);

    // --- client side, driven by the Client RPCs.
    void GuestJoined(int32 Slot, FName PlayerId, const FString& DocumentJson);
    void GuestReceiveFrame(const FString& FrameJson);
    void GuestDesync(const FString& Detail);
    void GuestClosed(const FString& Reason);

    const FAkUGCRpgRoomRelay& GetRelay() const { return Relay; }
    const FAkUGCRpgRoomClient& GetClient() const { return Client; }

private:
    UAkUGCRpgWorldSubsystem* Rpg() const;
    AAkUGCRpgPlayerController* LocalController() const;
    void BroadcastFrame(const FAkUGCRpgRoomFrame& Frame);
    void BroadcastDesync(const FString& Detail);
    void BroadcastClosed(const FString& Reason);
    int32 ConnectionIdFor(AAkUGCRpgPlayerController* PC);
    FName PlayerFor(AAkUGCRpgPlayerController* PC) const;
    void HostTick(float DeltaTime);
    void GuestTick(float DeltaTime);
    void HostFlushInput();
    void GuestPumpFrames();
    bool SendGuestCommand(const FAkUGCRpgNetCommand& Command);
    void DrainEvents();
    void NoteStatus(const FString& InStatus);

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomClient Client;
    TMap<TWeakObjectPtr<AAkUGCRpgPlayerController>, int32> ConnectionIds;
    /** Latest intent that has not been stamped into a frame yet; consumed exactly once. */
    FAkUGCRpgNetCommand PendingInput;
    FName LocalPlayer;
    FString Status;
    int32 NextConnectionId = 1;
    /** Highest frame this guest already sent a command for. */
    int32 LastSentFrame = -1;
    EAkUGCRpgRoomRole Role = EAkUGCRpgRoomRole::None;
    bool bHasPendingInput = false;
    bool bDesync = false;
};
