#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgTimerTestsPrivate
{
    FAkUGCRpgTriggerDefinition Timer(FName Id,double Period,bool Repeat,int32 Amount)
    {
        FAkUGCRpgTriggerDefinition T;T.Id=Id;T.DisplayName=Id.ToString();T.Event=EAkUGCRpgEventType::Timer;
        T.TimerPeriodSeconds=Period;T.bTimerRepeating=Repeat;
        FAkUGCRpgAction A;A.Type=EAkUGCRpgActionType::AddVariable;A.Key=TEXT("ticks");A.Amount=Amount;T.Actions.Add(A);return T;
    }
    FAkUGCRpgDocument Document()
    {
        auto D=FAkUGCRpgDocumentCodec::CreateExample();D.Triggers.Reset();D.Variables.Reset();
        FAkUGCRpgVariableDefinition V;V.Id=TEXT("ticks");D.Variables.Add(V);return D;
    }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTimersTest,"AkUGC.Core.Rpg.TimerOrderAndPersistence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTimersTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTimerTestsPrivate;auto D=Document();FString Error,Json;
    D.Triggers.Add(Timer(TEXT("pulse"),0.25,true,1));D.Triggers.Add(Timer(TEXT("once"),0.5,false,10));
    TestTrue(TEXT("Timer document validates"),FAkUGCRpgDocumentCodec::Validate(D,&Error));
    TestTrue(TEXT("Timer JSON serializes"),FAkUGCRpgDocumentCodec::ToJson(D,Json,&Error));
    FAkUGCRpgDocument Reloaded;TestTrue(TEXT("Timer JSON reloads"),FAkUGCRpgDocumentCodec::FromJson(Json,Reloaded,&Error));
    TestEqual(TEXT("Period persisted"),Reloaded.Triggers[0].TimerPeriodSeconds,0.25);
    TestTrue(TEXT("Repeat flag persisted"),Reloaded.Triggers[0].bTimerRepeating);
    FAkUGCRpgRuntime R,Chunks;R.Load(Reloaded,&Error);Chunks.Load(Reloaded,&Error);
    TestFalse(TEXT("Unstarted clock cannot advance"),R.AdvanceTime(1,&Error));R.Start(&Error);Chunks.Start(&Error);
    TestTrue(TEXT("Partial interval"),R.AdvanceTime(0.125,&Error));TestEqual(TEXT("Not early"),R.GetSnapshot().TimerFirings,0);
    R.AdvanceTime(0.875,&Error);
    for(int32 I=0;I<8;++I){TestTrue(TEXT("Chunked game time"),Chunks.AdvanceTime(0.125,&Error));}
    TestEqual(TEXT("Four pulses and one once only"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),14);
    TestEqual(TEXT("Timer count"),R.GetSnapshot().TimerFirings,5);
    TestEqual(TEXT("Clock"),R.GetSnapshot().ElapsedGameSeconds,1.0);
    TestEqual(TEXT("Chunk invariance"),Chunks.GetSnapshot().Variables.FindRef(TEXT("ticks")),14);
    R.AdvanceTime(0.5,&Error);TestEqual(TEXT("Once trigger not repeated"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),16);
    TestFalse(TEXT("Cannot forge timer event"),R.Dispatch(EAkUGCRpgEventType::Timer,NAME_None,TEXT("hero"),&Error));
    TestFalse(TEXT("Negative time"),R.AdvanceTime(-1,&Error));
    TestFalse(TEXT("Nonfinite time"),R.AdvanceTime(std::numeric_limits<double>::quiet_NaN(),&Error));
    TestFalse(TEXT("Huge time"),R.AdvanceTime(3601,&Error));
    TestTrue(TEXT("Zero advance is no-op"),R.AdvanceTime(0,&Error));
    TestEqual(TEXT("Invalid commands keep clock"),R.GetSnapshot().ElapsedGameSeconds,1.5);
    R.Load(Reloaded,&Error);R.Start(&Error);TestEqual(TEXT("Reload resets clock"),R.GetSnapshot().ElapsedGameSeconds,0.0);
    auto Disabled=D;Disabled.Triggers[0].bEnabled=false;Disabled.Triggers[1].bEnabled=false;
    R.Load(Disabled,&Error);R.Start(&Error);R.AdvanceTime(5,&Error);TestEqual(TEXT("Disabled timers never scheduled"),R.GetSnapshot().TimerFirings,0);
    // On equal deadlines the first trigger sets a variable, the second tests that updated state.
    D=Document();auto First=Timer(TEXT("first"),1,false,0);First.Actions[0].Type=EAkUGCRpgActionType::SetVariable;First.Actions[0].Amount=7;
    auto Second=Timer(TEXT("second"),1,false,3);FAkUGCRpgCondition C;C.Variable=TEXT("ticks");C.Value=7;Second.Conditions.Add(C);
    D.Triggers={First,Second};R.Load(D,&Error);R.Start(&Error);R.AdvanceTime(1,&Error);
    TestEqual(TEXT("Tie order uses document order"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),10);
    D.Triggers={Second,First};R.Load(D,&Error);R.Start(&Error);R.AdvanceTime(1,&Error);
    TestEqual(TEXT("Author order changes mechanism"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),7);
    // Different deadlines use time order even when the document is reversed.
    First.TimerPeriodSeconds=0.5;D.Triggers={Second,First};R.Load(D,&Error);R.Start(&Error);R.AdvanceTime(1,&Error);
    TestEqual(TEXT("Deadlines override document order"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),10);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTimerSafetyTest,"AkUGC.Core.Rpg.TimerBudgetsAndRollback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTimerSafetyTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTimerTestsPrivate;auto D=Document();D.Triggers.Add(Timer(TEXT("pulse"),0.05,true,1));FString Error,Json;
    auto Bad=D;Bad.Triggers[0].TimerPeriodSeconds=0;
    TestFalse(TEXT("Zero period rejected"),FAkUGCRpgDocumentCodec::Validate(Bad,&Error));
    Bad=D;Bad.Triggers[0].TimerPeriodSeconds=std::numeric_limits<double>::infinity();
    TestFalse(TEXT("Nonfinite period rejected"),FAkUGCRpgDocumentCodec::Validate(Bad,&Error));
    Bad=D;Bad.Triggers[0].EventKey=TEXT("hero");TestFalse(TEXT("Timer cannot carry foreign event key"),FAkUGCRpgDocumentCodec::Validate(Bad,&Error));
    Bad=D;Bad.Triggers[0].Event=EAkUGCRpgEventType::GameStart;TestFalse(TEXT("Non timer rejects stale config"),FAkUGCRpgDocumentCodec::Validate(Bad,&Error));
    FAkUGCRpgDocumentCodec::ToJson(D,Json,&Error);FAkUGCRpgDocument Out;
    TestFalse(TEXT("Timer fields required"),FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("timerPeriodSeconds"),TEXT("unknownPeriod"),ESearchCase::CaseSensitive),Out,&Error));
    TestFalse(TEXT("Timer enum exact spelling"),FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"Timer\""),TEXT("\"timer\""),ESearchCase::CaseSensitive),Out,&Error));
    FAkUGCRpgRuntime R;R.Load(D,&Error);R.Start(&Error);
    TestFalse(TEXT("Catchup fire budget"),R.AdvanceTime(10,&Error));
    TestEqual(TEXT("Failed catchup keeps time"),R.GetSnapshot().ElapsedGameSeconds,0.0);
    TestEqual(TEXT("Failed catchup keeps rewards"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),0);
    TestEqual(TEXT("Failed catchup keeps fire count"),R.GetSnapshot().TimerFirings,0);
    TestTrue(TEXT("Retry smaller time from original deadline"),R.AdvanceTime(0.05,&Error));
    TestEqual(TEXT("Retry fires once"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),1);
    D=Document();D.Variables[0].InitialValue=MAX_int32-1;
    D.Triggers.Add(Timer(TEXT("first"),0.5,false,1));D.Triggers.Add(Timer(TEXT("overflow"),1,false,1));R.Load(D,&Error);R.Start(&Error);
    TestFalse(TEXT("Later overflow rolls entire advance back"),R.AdvanceTime(1,&Error));
    TestEqual(TEXT("No partial award"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),MAX_int32-1);
    TestEqual(TEXT("No clock advance on overflow"),R.GetSnapshot().ElapsedGameSeconds,0.0);
    TestTrue(TEXT("Schedule rolled back too"),R.AdvanceTime(0.5,&Error));
    TestEqual(TEXT("First timer after rollback"),R.GetSnapshot().Variables.FindRef(TEXT("ticks")),MAX_int32);
    // Many valid timers exceed the shared instruction budget, not just the firing count.
    D=Document();for(int32 I=0;I<64;++I){D.Triggers.Add(Timer(FName(*FString::Printf(TEXT("busy_%d"),I)),0.05,true,0));}
    R.Load(D,&Error);R.Start(&Error);TestFalse(TEXT("All due events share instruction budget"),R.AdvanceTime(0.05,&Error));
    TestEqual(TEXT("Budget rollback clock"),R.GetSnapshot().ElapsedGameSeconds,0.0);
    TestEqual(TEXT("Budget rollback actions"),R.GetSnapshot().ExecutedActions,0);
    return true;
}
#endif
