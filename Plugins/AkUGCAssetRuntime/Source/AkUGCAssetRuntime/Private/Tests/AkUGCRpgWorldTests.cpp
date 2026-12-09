#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgWorldWorkflowTest,"AkUGC.Runtime.RpgWorld.AuthorityPrimitives",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgWorldWorkflowTest::RunTest(const FString& Parameters)
{
    const auto Init = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false);
    // CreateWorld already initializes; never call InitializeNewWorld twice (duplicates WorldSettings).
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,TEXT("RpgPrimitiveTest"),nullptr,true,ERHIFeatureLevel::Num,&Init);
    if(!World){return false;}
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    auto* Rpg=World->GetSubsystem<UAkUGCRpgWorldSubsystem>();FString Error;
    if(TestNotNull(TEXT("World subsystem"),Rpg))
    {
        TestTrue(TEXT("Load example"),Rpg->LoadExample(Error));TestTrue(TEXT("Start"),Rpg->StartProject(Error));
        TestTrue(TEXT("Interact with NPC"),Rpg->Interact(TEXT("hero"),TEXT("quest_giver"),Error));
        TestFalse(TEXT("Out of range attack rejected"),Rpg->Attack(TEXT("hero"),TEXT("wolf_1"),Error));
        TestTrue(TEXT("Move"),Rpg->MoveUnit(TEXT("hero"),FVector(700,0,0),Error));
        TestTrue(TEXT("Attack uses unit damage"),Rpg->Attack(TEXT("hero"),TEXT("wolf_1"),Error));
        TestFalse(TEXT("Immediate repeat attack rejected by cooldown"),Rpg->Attack(TEXT("hero"),TEXT("wolf_1"),Error));
        TestFalse(TEXT("Hostile cannot issue player commands"),Rpg->Attack(TEXT("wolf_2"),TEXT("wolf_3"),Error));
        const auto S=Rpg->GetSnapshot();
        const auto* Enemy=S.Units.FindByPredicate([](const auto& U){return U.Id==TEXT("wolf_1");});
        TestTrue(TEXT("45 damage applied to 90 HP enemy"),Enemy&&Enemy->CurrentHealth==45);
        auto Timed=FAkUGCRpgDocumentCodec::CreateExample();
        FAkUGCRpgTriggerDefinition Timer;Timer.Id=TEXT("world_tick_timer");Timer.DisplayName=TEXT("World Tick");
        Timer.Event=EAkUGCRpgEventType::Timer;Timer.TimerPeriodSeconds=0.5;Timer.bTimerRepeating=true;
        FAkUGCRpgAction Action;Action.Type=EAkUGCRpgActionType::AddVariable;Action.Key=TEXT("gold");Action.Amount=2;Timer.Actions.Add(Action);Timed.Triggers.Add(Timer);
        FString Json;FAkUGCRpgDocumentCodec::ToJson(Timed,Json,&Error);
        TestTrue(TEXT("Load timed document"),Rpg->LoadProjectJson(Json,Error));Rpg->StartProject(Error);
        Rpg->Tick(0.25f);TestEqual(TEXT("World tick does not fire early"),Rpg->GetSnapshot().TimerFirings,0);
        Rpg->Tick(0.25f);TestEqual(TEXT("World tick executes author timer"),Rpg->GetSnapshot().Variables.FindRef(TEXT("gold")),2);
        Rpg->Tick(1.0f);TestEqual(TEXT("Repeated timer in world adapter"),Rpg->GetSnapshot().Variables.FindRef(TEXT("gold")),6);
        auto Spawning=FAkUGCRpgDocumentCodec::CreateExample();Spawning.Units[2].MaxHealth=40;
        FAkUGCRpgTriggerDefinition Spawn;Spawn.Id=TEXT("spawn");Spawn.DisplayName=TEXT("Spawn");Spawn.Event=EAkUGCRpgEventType::GameStart;
        FAkUGCRpgAction Create;Create.Type=EAkUGCRpgActionType::CreateUnit;Create.Key=TEXT("gnoll");Create.Target=TEXT("forest");Create.Amount=1;
        Spawn.Actions.Add(Create);Spawning.Triggers.Add(Spawn);
        FAkUGCRpgDocumentCodec::ToJson(Spawning,Json,&Error);
        TestTrue(TEXT("Load spawning document"),Rpg->LoadProjectJson(Json,Error)&&Rpg->StartProject(Error));
        Rpg->Tick(0.05f);
        TestNotNull(TEXT("Runtime-created unit gets a visual"),Rpg->FindVisual(TEXT("gnoll#1")));
        const auto Spawned=Rpg->GetSnapshot();
        const auto* Created=Spawned.Units.FindByPredicate([](const auto& U){return U.Id==TEXT("gnoll#1");});
        if(Created)
        {
            TestTrue(TEXT("Approach created unit"),Rpg->MoveUnit(TEXT("hero"),Created->Location+FVector(100,0,0),Error));
            TestTrue(TEXT("Player attack kills created unit"),Rpg->Attack(TEXT("hero"),TEXT("gnoll#1"),Error));
        }
        Rpg->Tick(8.2f);
        TestNull(TEXT("Decayed corpse visual destroyed"),Rpg->FindVisual(TEXT("gnoll#1")));
        TestNotNull(TEXT("Authored unit visual stays"),Rpg->FindVisual(TEXT("wolf_1")));
        // End to end: a runtime failure reaches the HUD status line as a Chinese reason.
        TestFalse(TEXT("Use an empty item slot"),Rpg->UseItemSlot(TEXT("hero"),0,NAME_None,Error));
        TestEqual(TEXT("Chinese status for runtime failure"),Rpg->GetLastStatus(),FString(TEXT("这一格物品栏是空的。")));
        Rpg->CloseProject();TestFalse(TEXT("Close clears project"),Rpg->HasProject());
        TestEqual(TEXT("Close clears game clock"),Rpg->GetSnapshot().ElapsedGameSeconds,0.0);
    }
    GEngine->DestroyWorldContext(World);World->DestroyWorld(false);return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgChineseFeedbackTest,"AkUGC.Runtime.RpgWorld.ChinesePlayerFeedback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgChineseFeedbackTest::RunTest(const FString& Parameters)
{
    using EAT=EAkUGCRpgActionType;
    const auto MakeAction=[](EAT Type,FName Key=NAME_None,int32 Amount=0,FName Target=NAME_None){FAkUGCRpgAction A;A.Type=Type;A.Key=Key;A.Amount=Amount;A.Target=Target;return A;};
    const auto MakeTrigger=[](FName Id,EAkUGCRpgEventType Event,FName Key,TArray<FAkUGCRpgAction> Actions){FAkUGCRpgTriggerDefinition T;T.Id=Id;T.DisplayName=Id.ToString();T.Event=Event;T.EventKey=Key;T.Actions=MoveTemp(Actions);return T;};
    // Provoke real runtime failures so the mapping is checked against the actual English texts.
    auto D=FAkUGCRpgDocumentCodec::CreateExample();D.Triggers.Reset();
    FAkUGCRpgAbilityDefinition Zap;Zap.Id=TEXT("zap");Zap.DisplayName=TEXT("zap");Zap.Range=600;Zap.Cooldown=5;Zap.Damage=5;
    FAkUGCRpgAbilityDefinition Costly=Zap;Costly.Id=TEXT("costly");Costly.ManaCost=50;
    D.Abilities={Zap,Costly};
    D.Units[0].Abilities={TEXT("zap"),TEXT("costly")};D.Units[0].MaxMana=10;D.Units[0].InventorySlots=2;
    FAkUGCRpgItemDefinition Sword;Sword.Id=TEXT("sword");Sword.DisplayName=TEXT("sword");Sword.Kind=EAkUGCRpgItemKind::Equipment;Sword.AttackBonus=5;D.Items.Add(Sword);
    auto Divide=MakeAction(EAT::SetVariable,TEXT("gold"));
    Divide.AmountExpression.Left.Value=1;Divide.AmountExpression.Operator=EAkUGCRpgArithmetic::Divide;
    Divide.AmountExpression.Right.Type=EAkUGCRpgOperandType::Variable;Divide.AmountExpression.Right.Key=TEXT("kills");
    D.Triggers={MakeTrigger(TEXT("arm"),EAkUGCRpgEventType::GameStart,NAME_None,{MakeAction(EAT::GiveUnitItem,TEXT("hero"),1,TEXT("sword"))}),
        MakeTrigger(TEXT("math"),EAkUGCRpgEventType::Interact,TEXT("quest_giver"),{Divide})};
    TArray<FString> Errors;FString Error;
    FAkUGCRpgRuntime R;R.Load(D,&Error);
    if(!R.Damage(TEXT("hero"),TEXT("wolf_1"),1,&Error)){Errors.Add(Error);}
    if(!R.Start(&Error)){AddError(Error);return false;}
    const auto Collect=[&](bool bOk){if(!bOk){Errors.Add(Error);}};
    Collect(R.CastAbility(TEXT("hero"),TEXT("zap"),NAME_None,&Error));             // no target in range
    R.Move(TEXT("hero"),FVector(500,0,0),&Error);
    R.CastAbility(TEXT("hero"),TEXT("zap"),NAME_None,&Error);
    Collect(R.CastAbility(TEXT("hero"),TEXT("zap"),NAME_None,&Error));             // cooldown
    Collect(R.CastAbility(TEXT("hero"),TEXT("costly"),NAME_None,&Error));          // mana
    Collect(R.CastAbility(TEXT("hero"),TEXT("zap"),TEXT("quest_giver"),&Error));   // invalid explicit target
    Collect(R.UseItem(TEXT("hero"),1,NAME_None,&Error));                           // empty slot
    Collect(R.UseItem(TEXT("hero"),0,NAME_None,&Error));                           // not usable
    Collect(R.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("wolf_1"),&Error)); // hostile source
    Collect(R.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error));   // divide by zero
    Collect(R.Damage(TEXT("hero"),TEXT("wolf_1"),-1,&Error));                      // invalid damage
    Collect(R.Move(TEXT("hero"),FVector(1e12,0,0),&Error));                        // bad coordinates
    Collect(R.AdvanceTime(-1,&Error));                                             // bad time
    R.Damage(TEXT("hero"),TEXT("wolf_2"),90,&Error);
    Collect(R.Damage(TEXT("hero"),TEXT("wolf_2"),1,&Error));                       // dead target
    auto Capped=D;Capped.Triggers={MakeTrigger(TEXT("flood"),EAkUGCRpgEventType::GameStart,NAME_None,
        {MakeAction(EAT::Repeat,NAME_None,33),MakeAction(EAT::CreateUnit,TEXT("gnoll"),16,TEXT("forest")),MakeAction(EAT::End)})};
    FAkUGCRpgRuntime C;C.Load(Capped,&Error);Collect(C.Start(&Error));             // unit cap
    auto Looping=D;Looping.Triggers={MakeTrigger(TEXT("self"),EAkUGCRpgEventType::Interact,TEXT("quest_giver"),{MakeAction(EAT::RunTrigger,TEXT("self"),0)})};
    FAkUGCRpgRuntime L;L.Load(Looping,&Error);L.Start(&Error);
    Collect(L.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error)); // depth
    auto Busy=D;Busy.Triggers={MakeTrigger(TEXT("busy"),EAkUGCRpgEventType::Interact,TEXT("quest_giver"),
        {MakeAction(EAT::Repeat,NAME_None,1000),MakeAction(EAT::Repeat,NAME_None,1000),MakeAction(EAT::AddVariable,TEXT("gold"),1),MakeAction(EAT::End),MakeAction(EAT::End)})};
    FAkUGCRpgRuntime B;B.Load(Busy,&Error);B.Start(&Error);
    Collect(B.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error)); // budget
    TestEqual(TEXT("All provoked failures collected"),Errors.Num(),16);
    const FString Generic=UAkUGCRpgWorldSubsystem::PlayerFacing(TEXT("some future unmapped runtime error"));
    const auto HasLatin=[](const FString& Text){for(const TCHAR C:Text){if((C>='A'&&C<='Z')||(C>='a'&&C<='z')){return true;}}return false;};
    TestFalse(TEXT("Unmapped errors show a Chinese notice"),Generic.IsEmpty()||HasLatin(Generic));
    for(const FString& Raw:Errors)
    {
        const FString Shown=UAkUGCRpgWorldSubsystem::PlayerFacing(Raw);
        TestFalse(*FString::Printf(TEXT("Chinese reason for: %s"),*Raw),Shown.IsEmpty()||HasLatin(Shown)||Shown==Generic);
    }
    return true;
}
#endif
