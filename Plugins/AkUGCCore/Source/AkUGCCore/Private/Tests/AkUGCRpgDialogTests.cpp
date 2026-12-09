#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgDialogTestsPrivate
{
    using EAT = EAkUGCRpgActionType;
    using EOT = EAkUGCRpgOperandType;
    using EET = EAkUGCRpgEventType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0, FName Target = NAME_None, const TCHAR* Text = TEXT(""))
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Target = Target; A.Text = Text; return A;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EET Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event; T.EventKey = Key;
        T.Actions = MoveTemp(Actions); return T;
    }
    FAkUGCRpgCondition OperandCondition(EOT Type, FName Key, EAkUGCRpgConditionOperator Operator, int32 Value)
    {
        FAkUGCRpgCondition C; C.Operator = Operator; C.Value = Value;
        C.LeftExpression.Left.Type = Type; C.LeftExpression.Left.Key = Key; return C;
    }
    FAkUGCRpgDialogButtonDefinition Button(FName Id, const TCHAR* Text, bool bEnabled = true)
    {
        FAkUGCRpgDialogButtonDefinition B; B.Id = Id; B.Text = Text; B.bEnabled = bEnabled; return B;
    }
    FAkUGCRpgDialogDefinition Dialog(FName Id, const TCHAR* Title, const TCHAR* Message, TArray<FAkUGCRpgDialogButtonDefinition> Buttons)
    {
        FAkUGCRpgDialogDefinition D; D.Id = Id; D.DisplayName = Title; D.Message = Message; D.Buttons = MoveTemp(Buttons); return D;
    }
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
    /** The classic example world plus one dialog: "gate" says its piece, "btn_go" hides it, "btn_no" starts disabled. */
    FAkUGCRpgDocument DialogDoc()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Dialogs = { Dialog(TEXT("gate"), TEXT("门房"), TEXT("你已经来过 {kills} 次。"),
            { Button(TEXT("btn_go"), TEXT("出发")), Button(TEXT("btn_no"), TEXT("再说"), false) }) };
        D.Triggers = {
            Trigger(TEXT("open_gate"), EET::Interact, TEXT("quest_giver"),
                { Action(EAT::ShowDialog, TEXT("gate")), Action(EAT::Message, NAME_None, 0, NAME_None, TEXT("门房开了口。")) }),
            Trigger(TEXT("take_go"), EET::DialogButtonClicked, TEXT("btn_go"),
                { Action(EAT::AddVariable, TEXT("kills"), 1), Action(EAT::HideDialog, TEXT("gate")) }),
            Trigger(TEXT("take_no"), EET::DialogButtonClicked, TEXT("btn_no"), { Action(EAT::AddVariable, TEXT("gold"), 5) }),
            Trigger(TEXT("unlock_no"), EET::UnitKilled, TEXT("gnoll"),
                { Action(EAT::SetDialogButtonEnabled, TEXT("gate"), 1, TEXT("btn_no")) }) };
        return D;
    }
    /** Snapshots are returned by value, so dialog state must be copied out instead of borrowed. */
    FAkUGCRpgDialogState FindDialog(const FAkUGCRpgRuntime& R, FName DialogId)
    {
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        const auto* Found = Snapshot.Dialogs.FindByPredicate([DialogId](const FAkUGCRpgDialogState& D) { return D.DialogId == DialogId; });
        return Found ? *Found : FAkUGCRpgDialogState();
    }
    bool Click(FAkUGCRpgRuntime& R, const TCHAR* DialogId, const TCHAR* ButtonId)
    {
        FString Error;
        return R.ClickDialogButton(DialogId, ButtonId, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDialogCodecTest, "AkUGC.Core.Rpg.DialogValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDialogCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDialogTestsPrivate;
    FString Error, Json, Again;
    FAkUGCRpgDocument Example, Read;
    if (!LoadExample(TEXT("DialogRun.json"), Example, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Dialog example round trip is byte stable"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Dialogs persisted"), Read.Dialogs.Num(), 2);
    TestEqual(TEXT("Buttons persisted"), Read.Dialogs[0].Buttons.Num(), 3);
    TestFalse(TEXT("Disabled button state persisted"), Read.Dialogs[0].Buttons[1].bEnabled);
    TestTrue(TEXT("Pretty JSON has the dialog pattern"), Json.Contains(TEXT("\"dialogs\": [")) && Json.Contains(TEXT("\"enabled\": false")));
    TestFalse(TEXT("Classic documents omit dialogs"), ([&]()
    {
        FString Classic;
        FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
        return Classic.Contains(TEXT("\"dialogs\""));
    })());

    const FAkUGCRpgDocument D = DialogDoc();
    TestTrue(TEXT("Dialog document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Dialog without buttons"), [](auto& X) { X.Dialogs[0].Buttons.Reset(); });
    Rejects(TEXT("Empty dialog title with no message"), [](auto& X) { X.Dialogs[0].Message.Reset(); });
    Rejects(TEXT("Button without caption"), [](auto& X) { X.Dialogs[0].Buttons[0].Text.Reset(); });
    Rejects(TEXT("Duplicate button id"), [](auto& X) { X.Dialogs[0].Buttons[1].Id = TEXT("btn_go"); });
    Rejects(TEXT("Button id collides with a dialog"), [](auto& X) { X.Dialogs[0].Buttons[1].Id = TEXT("gate"); });
    Rejects(TEXT("Button id collides with a unit"), [](auto& X) { X.Dialogs[0].Buttons[1].Id = TEXT("gnoll"); });
    Rejects(TEXT("Placeholder must be a variable"), [](auto& X) { X.Dialogs[0].Message = TEXT("未知 {ghost_var}"); });
    Rejects(TEXT("More than eight buttons"), [](auto& X) {
        for (int32 I = 0; I < AkUGCRpgLimits::MaxDialogButtons; ++I)
        { X.Dialogs[0].Buttons.Add(Button(*FString::Printf(TEXT("spare_%d"), I), TEXT("按钮"))); } });
    Rejects(TEXT("More than sixteen dialogs"), [](auto& X) {
        for (int32 I = 0; I <= AkUGCRpgLimits::MaxDialogs; ++I)
        { X.Dialogs.Add(Dialog(*FString::Printf(TEXT("extra_%d"), I), TEXT("额外"), TEXT("内容"),
            { Button(*FString::Printf(TEXT("extra_button_%d"), I), TEXT("好")) })); } });
    Rejects(TEXT("ShowDialog key must be a dialog"), [](auto& X) { X.Triggers[0].Actions[0].Key = TEXT("btn_go"); });
    Rejects(TEXT("ShowDialog takes no amount"), [](auto& X) { X.Triggers[0].Actions[0].Amount = 1; });
    Rejects(TEXT("HideDialog takes no target"), [](auto& X) { X.Triggers[1].Actions[1].Target = TEXT("btn_go"); });
    Rejects(TEXT("DialogButtonClicked key must be a button"), [](auto& X) { X.Triggers[1].EventKey = TEXT("gate"); });
    Rejects(TEXT("DialogVisible needs a dialog"), [](auto& X) {
        X.Triggers[0].Conditions = { OperandCondition(EOT::DialogVisible, TEXT("btn_go"), EAkUGCRpgConditionOperator::Equal, 1) }; });
    Rejects(TEXT("SetDialogButtonEnabled needs amount 0/1"), [](auto& X) { X.Triggers[3].Actions[0].Amount = 2; });
    Rejects(TEXT("SetDialogButtonEnabled needs a registered button"), [](auto& X) { X.Triggers[3].Actions[0].Target = TEXT("gate"); });
    Rejects(TEXT("SetDialogButtonEnabled needs a dialog key"), [](auto& X) { X.Triggers[3].Actions[0].Key = TEXT("btn_no"); });

    auto Good = D;
    Good.Triggers[0].Conditions = { OperandCondition(EOT::DialogVisible, TEXT("gate"), EAkUGCRpgConditionOperator::Equal, 0) };
    TestTrue(TEXT("DialogVisible condition validates"), FAkUGCRpgDocumentCodec::Validate(Good, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDialogRuntimeTest, "AkUGC.Core.Rpg.DialogsAndButtons",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDialogRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDialogTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    if (!R.Load(DialogDoc(), &Error) || !R.Start(&Error)) { AddError(Error); return false; }

    // Nothing is visible before an authored ShowDialog, and a click on a hidden dialog is rejected.
    TestFalse(TEXT("Dialogs start hidden"), FindDialog(R, TEXT("gate")).bVisible);
    TestFalse(TEXT("Click on a hidden dialog is rejected"), Click(R, TEXT("gate"), TEXT("btn_go")));

    TestTrue(TEXT("Interact opens the dialog"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    const FAkUGCRpgDialogState Open = FindDialog(R, TEXT("gate"));
    TestTrue(TEXT("Dialog is visible after ShowDialog"), Open.bVisible);
    TestEqual(TEXT("Visible dialog exposes every button"), Open.Buttons.Num(), 2);
    TestEqual(TEXT("Message resolves placeholders"), R.DialogMessage(TEXT("gate")), FString(TEXT("你已经来过 0 次。")));
    TestTrue(TEXT("Unknown dialog has no message"), R.DialogMessage(TEXT("ghost")).IsEmpty());

    // A disabled button keeps its slot but rejects clicks: neither the counter nor its trigger runs.
    TestFalse(TEXT("Disabled button rejects clicks"), Click(R, TEXT("gate"), TEXT("btn_no")));
    TestEqual(TEXT("Rejected click is not counted"), R.GetSnapshot().Variables.FindRef(TEXT("gold")), 0);

    // Clicking a live button counts it, fires DialogButtonClicked and never hides the dialog by itself.
    TestTrue(TEXT("Enabled button accepts clicks"), Click(R, TEXT("gate"), TEXT("btn_go")));
    TestEqual(TEXT("Click is counted"), FindDialog(R, TEXT("gate")).Buttons[0].Clicks, 1);
    TestEqual(TEXT("DialogButtonClicked ran its trigger"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 1);
    TestTrue(TEXT("Message shows the new value"), R.DialogMessage(TEXT("gate")) == FString(TEXT("你已经来过 1 次。")));
    TestFalse(TEXT("HideDialog hid the panel"), FindDialog(R, TEXT("gate")).bVisible);
    TestFalse(TEXT("Click after hiding is rejected"), Click(R, TEXT("gate"), TEXT("btn_go")));

    // SetDialogButtonEnabled is the authored way to un-grey a button later.
    TestTrue(TEXT("Kill the gnoll to unlock"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 500.0, &Error));
    TestTrue(TEXT("Unlock fired before the click"), FindDialog(R, TEXT("gate")).Buttons[1].bEnabled);
    TestTrue(TEXT("Reopen the dialog"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Unlocked button now accepts clicks"), Click(R, TEXT("gate"), TEXT("btn_no")));
    TestEqual(TEXT("Unlocked trigger ran"), R.GetSnapshot().Variables.FindRef(TEXT("gold")), 5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDialogRunExampleTest, "AkUGC.Core.Rpg.DialogRunExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDialogRunExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDialogTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D;
    if (!LoadExample(TEXT("DialogRun.json"), D, Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }

    // The example only opens its panel through the immortal door keeper, so talk to him twice.
    TestTrue(TEXT("Talk to the keeper"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("keeper"), TEXT("hero"), &Error));
    const FAkUGCRpgDialogState Open = FindDialog(R, TEXT("gate_dialog"));
    TestTrue(TEXT("Keeper dialog opens"), Open.bVisible);
    TestFalse(TEXT("Report button starts greyed out"), Open.Buttons.Num() > 1 && Open.Buttons[1].bEnabled);
    TestTrue(TEXT("Accepting the job runs"), Click(R, TEXT("gate_dialog"), TEXT("btn_accept")));
    TestEqual(TEXT("Quest accepted"), ([&]()
    {
        const auto* Progress = R.GetSnapshot().Quests.FindByPredicate([](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == TEXT("wolf_cull"); });
        return Progress ? static_cast<int32>(Progress->State) : -1;
    })(), static_cast<int32>(EAkUGCRpgQuestState::Active));
    return true;
}
#endif
