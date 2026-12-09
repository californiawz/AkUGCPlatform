#include "Rpg/AkUGCRpgCreatorSubsystem.h"

namespace AkUGCRpgAuthoringPrivate
{
    bool Fail(FString& Error,const TCHAR* Text) { Error=Text;return false; }
    bool HasId(const FAkUGCRpgDocument& D,FName Id)
    {
        const auto Contains=[Id](const auto& List){return List.ContainsByPredicate([Id](const auto& E){return E.Id==Id;});};
        if(Contains(D.Units)||Contains(D.Items)||Contains(D.Entities)||Contains(D.Regions)||Contains(D.Variables)||Contains(D.Triggers)
            ||Contains(D.Abilities)||Contains(D.Buffs)||Contains(D.Quests)||Contains(D.Terrain)||Contains(D.Doodads)
            ||Contains(D.Dialogs)||Contains(D.Players)||Contains(D.Sounds)||Contains(D.Ui)){return true;}
        for(const auto& Quest:D.Quests)
        {for(const auto& Objective:Quest.Objectives){if(Objective.Id==Id){return true;}}}
        // Dialog button ids share the same global namespace as every other element.
        for(const auto& Dialog:D.Dialogs)
        {for(const auto& Button:Dialog.Buttons){if(Button.Id==Id){return true;}}}
        // Trigger locals live in that same namespace too, so generated ids must skip them.
        for(const auto& Trigger:D.Triggers)
        {for(const auto& Local:Trigger.Locals){if(Local.Id==Id){return true;}}}
        return false;
    }
    FName NewId(const FAkUGCRpgDocument& D,const TCHAR* Prefix)
    {
        for(int32 I=1;I<10000;++I){const FName Id(*FString::Printf(TEXT("%s_%d"),Prefix,I));if(!HasId(D,Id)){return Id;}}
        return NAME_None;
    }
    bool ConfigureAction(const FAkUGCRpgDocument& D,EAkUGCRpgEventType Event,FAkUGCRpgAction& A,EAkUGCRpgActionType Type,FString& Error)
    {
        A=FAkUGCRpgAction();A.Type=Type;
        const auto UnitTarget=[&](){
            if(FAkUGCRpgDocumentCodec::HasTriggeringUnit(Event)){return true;}
            if(D.Entities.IsEmpty()){return Fail(Error,TEXT("该事件没有触发单位，请先创建单位实例。"));}
            A.Key=D.Entities[0].Id;return true;};
        switch(Type)
        {
        case EAkUGCRpgActionType::Message:A.Text=TEXT("新消息");return true;
        case EAkUGCRpgActionType::GiveItem:
        case EAkUGCRpgActionType::RemoveItem:
        {
            const auto* Stash=D.Items.FindByPredicate([](const auto& I){return I.Kind==EAkUGCRpgItemKind::Stash;});
            if(!Stash){return Fail(Error,TEXT("请先创建仓库类物品定义。"));}
            A.Key=Stash->Id;A.Amount=1;return true;
        }
        case EAkUGCRpgActionType::GiveUnitItem:
        case EAkUGCRpgActionType::TakeUnitItem:
        {
            const auto* Carried=D.Items.FindByPredicate([](const auto& I){return I.Kind!=EAkUGCRpgItemKind::Stash;});
            if(!Carried){return Fail(Error,TEXT("请先创建装备或消耗品。"));}
            A.Target=Carried->Id;A.Amount=1;return UnitTarget();
        }
        case EAkUGCRpgActionType::CreateGroundItem:
            if(D.Items.IsEmpty()||D.Regions.IsEmpty()){return Fail(Error,TEXT("请先创建物品定义和区域。"));}
            A.Key=D.Items[0].Id;A.Target=D.Regions[0].Id;A.Amount=1;return true;
        case EAkUGCRpgActionType::AddVariable:
        case EAkUGCRpgActionType::SetVariable:
        {
            if(D.Variables.IsEmpty()){return Fail(Error,TEXT("请先创建变量。"));}
            // Prefer a scalar variable; a declared array needs an explicit element index.
            const auto* Scalar=D.Variables.FindByPredicate([](const auto& V){return V.ArraySize==0;});
            const FAkUGCRpgVariableDefinition& V=Scalar?*Scalar:D.Variables[0];
            A.Key=V.Id;
            if(V.ArraySize>0){A.Index.Type=EAkUGCRpgOperandType::Literal;A.Index.Value=0;}
            A.Amount=Type==EAkUGCRpgActionType::AddVariable?1:0;return true;
        }
        case EAkUGCRpgActionType::DamageUnit:
        case EAkUGCRpgActionType::HealUnit:
            A.Amount=50;return UnitTarget();
        case EAkUGCRpgActionType::KillUnit:
        case EAkUGCRpgActionType::ReviveUnit:
            return UnitTarget();
        case EAkUGCRpgActionType::EnableTrigger:
        case EAkUGCRpgActionType::DisableTrigger:
        case EAkUGCRpgActionType::RunTrigger:
            if(D.Triggers.IsEmpty()){return Fail(Error,TEXT("请先创建触发器。"));}
            A.Key=D.Triggers[0].Id;A.Amount=Type==EAkUGCRpgActionType::RunTrigger?1:0;return true;
        case EAkUGCRpgActionType::RunFunction:
        {
            const auto* Function=D.Triggers.FindByPredicate([](const auto& T){return T.Event==EAkUGCRpgEventType::Function;});
            if(!Function){return Fail(Error,TEXT("请先创建事件为 Function 的触发器。"));}
            A.Key=Function->Id;
            // Seed one constant argument per declared parameter so the action validates immediately.
            for(const FName& Parameter:Function->Parameters)
            {
                const auto* Local=Function->Locals.FindByPredicate([Parameter](const auto& L){return L.Id==Parameter;});
                FAkUGCRpgExpression Argument;
                Argument.Left.Type=EAkUGCRpgOperandType::Literal;
                Argument.Left.Value=Local?Local->InitialValue:0;
                A.Arguments.Add(Argument);
            }
            return true;
        }
        case EAkUGCRpgActionType::If:
            if(D.Variables.IsEmpty()){return Fail(Error,TEXT("请先创建变量。"));}
            A.Condition.Variable=D.Variables[0].Id;return true;
        case EAkUGCRpgActionType::Else:
        case EAkUGCRpgActionType::End:
            return true;
        case EAkUGCRpgActionType::Repeat:
            A.Amount=3;return true;
        case EAkUGCRpgActionType::ForEachUnitOfType:
            if(D.Units.IsEmpty()){return Fail(Error,TEXT("请先创建单位定义。"));}
            A.Key=D.Units[0].Id;return true;
        case EAkUGCRpgActionType::ForEachUnitInRegion:
            if(D.Regions.IsEmpty()){return Fail(Error,TEXT("请先创建区域。"));}
            A.Key=D.Regions[0].Id;return true;
        case EAkUGCRpgActionType::CreateUnit:
            if(D.Units.IsEmpty()||D.Regions.IsEmpty()){return Fail(Error,TEXT("请先创建单位定义和出生区域。"));}
            A.Key=D.Units[0].Id;A.Target=D.Regions[0].Id;A.Amount=1;return true;
        case EAkUGCRpgActionType::OrderMove:
            if(D.Regions.IsEmpty()&&D.Entities.IsEmpty()){return Fail(Error,TEXT("请先创建目标区域或单位实例。"));}
            A.Target=D.Regions.IsEmpty()?D.Entities[0].Id:D.Regions[0].Id;return UnitTarget();
        case EAkUGCRpgActionType::OrderAttack:
        {
            if(!UnitTarget()){return false;}
            // Prefer a hostile victim that is not the attacker itself.
            const auto IsHostile=[&D](const FAkUGCRpgEntityDefinition& E){const auto* U=D.Units.FindByPredicate([&E](const auto& V){return V.Id==E.UnitId;});return U&&U->Faction==EAkUGCRpgFaction::Hostile;};
            const auto* Victim=D.Entities.FindByPredicate([&](const auto& E){return E.Id!=A.Key&&IsHostile(E);});
            if(!Victim){Victim=D.Entities.FindByPredicate([&](const auto& E){return E.Id!=A.Key;});}
            if(!Victim){return Fail(Error,TEXT("攻击命令需要另一个单位实例作为目标。"));}
            A.Target=Victim->Id;return true;
        }
        case EAkUGCRpgActionType::OrderStop:
            return UnitTarget();
        case EAkUGCRpgActionType::CastAbility:
            if(D.Abilities.IsEmpty()){return Fail(Error,TEXT("请先创建技能。"));}
            A.Target=D.Abilities[0].Id;return UnitTarget();
        case EAkUGCRpgActionType::ApplyBuff:
        case EAkUGCRpgActionType::RemoveBuff:
            if(D.Buffs.IsEmpty()){return Fail(Error,TEXT("请先创建Buff。"));}
            A.Target=D.Buffs[0].Id;return UnitTarget();
        case EAkUGCRpgActionType::AcceptQuest:
        case EAkUGCRpgActionType::CompleteQuest:
        case EAkUGCRpgActionType::FailQuest:
            if(D.Quests.IsEmpty()){return Fail(Error,TEXT("请先创建任务。"));}
            A.Key=D.Quests[0].Id;return true;
        case EAkUGCRpgActionType::AdvanceObjective:
            if(D.Quests.IsEmpty()||D.Quests[0].Objectives.IsEmpty()){return Fail(Error,TEXT("请先创建任务目标。"));}
            A.Key=D.Quests[0].Objectives[0].Id;A.Amount=1;return true;
        case EAkUGCRpgActionType::ShowDialog:
        case EAkUGCRpgActionType::HideDialog:
            if(D.Dialogs.IsEmpty()){return Fail(Error,TEXT("请先创建对话。"));}
            A.Key=D.Dialogs[0].Id;return true;
        case EAkUGCRpgActionType::SetDialogButtonEnabled:
        {
            const auto* Target=D.Dialogs.FindByPredicate([](const auto& V){return !V.Buttons.IsEmpty();});
            if(!Target){return Fail(Error,TEXT("请先创建至少有一个按钮的对话。"));}
            A.Key=Target->Id;A.Target=Target->Buttons[0].Id;A.Amount=1;return true;
        }
        case EAkUGCRpgActionType::PlaySound:
            if(D.Sounds.IsEmpty()){return Fail(Error,TEXT("请先创建音效。"));}
            A.Key=D.Sounds[0].Id;return true;
        default:return Fail(Error,TEXT("不支持的动作类型。"));
        }
    }
    void RenameExpression(FAkUGCRpgExpression& X,FName Id,FName NewId)
    {
        if(X.Left.Key==Id){X.Left.Key=NewId;}
        if(X.Right.Key==Id){X.Right.Key=NewId;}
    }
    FString RenamePlaceholders(const FString& Text,FName Id,FName NewId)
    {
        FString Result;int32 Cursor=0;
        FAkUGCRpgDocumentCodec::VisitPlaceholders(Text,[&](int32 Start,int32 Length,FName Found){
            if(Found!=Id){return;}
            Result+=Text.Mid(Cursor,Start-Cursor)+TEXT("{")+NewId.ToString()+TEXT("}");Cursor=Start+Length;});
        return Result+Text.Mid(Cursor);
    }
}

bool UAkUGCRpgCreatorSubsystem::AddElement(EAkUGCRpgAuthorElement Kind,FName& OutId,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先创建或加载项目。"));}
    auto D=Document;FName Id;
    switch(Kind)
    {
    case EAkUGCRpgAuthorElement::Unit:{FAkUGCRpgUnitDefinition E;Id=NewId(D,TEXT("unit"));E.Id=Id;E.DisplayName=TEXT("新单位");D.Units.Add(E);break;}
    case EAkUGCRpgAuthorElement::Item:{FAkUGCRpgItemDefinition E;Id=NewId(D,TEXT("item"));E.Id=Id;E.DisplayName=TEXT("新物品");D.Items.Add(E);break;}
    case EAkUGCRpgAuthorElement::Entity:{
        if(D.Units.IsEmpty()){return Fail(Error,TEXT("请先创建单位定义。"));}
        FAkUGCRpgEntityDefinition E;Id=NewId(D,TEXT("entity"));E.Id=Id;E.UnitId=D.Units[0].Id;D.Entities.Add(E);break;}
    case EAkUGCRpgAuthorElement::Region:{FAkUGCRpgRegionDefinition E;Id=NewId(D,TEXT("region"));E.Id=Id;D.Regions.Add(E);break;}
    case EAkUGCRpgAuthorElement::Variable:{FAkUGCRpgVariableDefinition E;Id=NewId(D,TEXT("variable"));E.Id=Id;D.Variables.Add(E);break;}
    case EAkUGCRpgAuthorElement::Trigger:{FAkUGCRpgTriggerDefinition E;Id=NewId(D,TEXT("trigger"));E.Id=Id;E.DisplayName=TEXT("新触发器");D.Triggers.Add(E);break;}
    case EAkUGCRpgAuthorElement::Ability:{FAkUGCRpgAbilityDefinition E;Id=NewId(D,TEXT("ability"));E.Id=Id;E.DisplayName=TEXT("新技能");E.Damage=50;D.Abilities.Add(E);break;}
    case EAkUGCRpgAuthorElement::Buff:{FAkUGCRpgBuffDefinition E;Id=NewId(D,TEXT("buff"));E.Id=Id;E.DisplayName=TEXT("新Buff");E.MoveSpeedMultiplier=0.5;D.Buffs.Add(E);break;}
    case EAkUGCRpgAuthorElement::Quest:{
        // A quest is invalid without a goal, so creation seeds one manual objective.
        FAkUGCRpgQuestDefinition E;Id=NewId(D,TEXT("quest"));E.Id=Id;E.DisplayName=TEXT("新任务");D.Quests.Add(E);
        FAkUGCRpgObjectiveDefinition Goal;Goal.Id=NewId(D,TEXT("goal"));Goal.Text=TEXT("新目标");
        if(Goal.Id.IsNone()){return Fail(Error,TEXT("无法创建任务目标的标识。"));}
        D.Quests.Last().Objectives.Add(Goal);break;}
    case EAkUGCRpgAuthorElement::Terrain:{
        // A new patch is a 10m square platform whose top sits at 50cm above the floor.
        FAkUGCRpgTerrainPatch E;Id=NewId(D,TEXT("terrain"));E.Id=Id;E.Center=FVector(0,0,50);E.Extent=FVector(500,500,50);D.Terrain.Add(E);break;}
    case EAkUGCRpgAuthorElement::Doodad:{
        FAkUGCRpgDoodadDefinition E;Id=NewId(D,TEXT("doodad"));E.Id=Id;D.Doodads.Add(E);break;}
    case EAkUGCRpgAuthorElement::Dialog:{
        // A dialog is invalid without a button, so creation seeds one enabled button.
        FAkUGCRpgDialogDefinition E;Id=NewId(D,TEXT("dialog"));E.Id=Id;E.DisplayName=TEXT("新对话");E.Message=TEXT("说点什么。");D.Dialogs.Add(E);
        FAkUGCRpgDialogButtonDefinition Button;Button.Id=NewId(D,TEXT("button"));Button.Text=TEXT("确定");
        if(Button.Id.IsNone()){return Fail(Error,TEXT("无法创建对话按钮的标识。"));}
        D.Dialogs.Last().Buttons.Add(Button);break;}
    case EAkUGCRpgAuthorElement::Player:{
        // A fresh slot takes the next war3 colour and team, so a new map is playable without more authoring.
        FAkUGCRpgPlayerDefinition E;Id=NewId(D,TEXT("player"));E.Id=Id;
        const int32 Index=D.Players.Num();
        E.DisplayName=FString::Printf(TEXT("玩家 %d"),Index+1);
        E.Color=static_cast<EAkUGCRpgPlayerColor>(Index%AkUGCRpgLimits::MaxPlayers);
        E.Team=Index%AkUGCRpgLimits::MaxTeams;
        E.Control=Index==0?EAkUGCRpgPlayerControl::Human:EAkUGCRpgPlayerControl::Computer;
        D.Players.Add(E);break;}
    case EAkUGCRpgAuthorElement::Sound:{
        // A fresh cue points at the engine's default click so the document stays valid before the author picks one.
        FAkUGCRpgSoundDefinition E;Id=NewId(D,TEXT("sound"));E.Id=Id;E.DisplayName=TEXT("新音效");
        E.AssetPath=TEXT("/Engine/EditorSounds/Notifications/CompileSuccess");
        D.Sounds.Add(E);break;}
    case EAkUGCRpgAuthorElement::Ui:{
        // Bottom-left text is the least surprising start: it is a valid element before any further authoring.
        FAkUGCRpgUiElement E;Id=NewId(D,TEXT("ui"));E.Id=Id;E.Text=TEXT("新界面文本");
        D.Ui.Add(E);break;}
    default:return Fail(Error,TEXT("不支持的元素类型。"));
    }
    if(!ApplyDocument(D,Error)){return false;}OutId=Id;return true;
}

bool UAkUGCRpgCreatorSubsystem::DuplicateElement(EAkUGCRpgAuthorElement Kind,FName Id,FName& OutId,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;const FName New=NewId(D,TEXT("copy"));
    const auto Copy=[Id,New](auto& List){
        const auto* E=List.FindByPredicate([Id](const auto& V){return V.Id==Id;});if(!E){return false;}
        auto Clone=*E;Clone.Id=New;List.Add(Clone);return true;};
    bool Found=false;
    switch(Kind)
    {
    case EAkUGCRpgAuthorElement::Unit:Found=Copy(D.Units);break;
    case EAkUGCRpgAuthorElement::Item:Found=Copy(D.Items);break;
    case EAkUGCRpgAuthorElement::Entity:Found=Copy(D.Entities);break;
    case EAkUGCRpgAuthorElement::Region:Found=Copy(D.Regions);break;
    case EAkUGCRpgAuthorElement::Variable:Found=Copy(D.Variables);break;
    case EAkUGCRpgAuthorElement::Trigger:Found=Copy(D.Triggers);break;
    case EAkUGCRpgAuthorElement::Ability:Found=Copy(D.Abilities);break;
    case EAkUGCRpgAuthorElement::Buff:Found=Copy(D.Buffs);break;
    case EAkUGCRpgAuthorElement::Quest:{
        const auto* Source=D.Quests.FindByPredicate([Id](const auto& V){return V.Id==Id;});        if(Source)
        {
            auto Clone=*Source;Clone.Id=New;
            // Objective ids are global, so a copy must mint fresh ones instead of sharing the source goals.
            TSet<FName> Used;
            for(const auto& Other:D.Quests){Used.Add(Other.Id);for(const auto& Goal:Other.Objectives){Used.Add(Goal.Id);}}
            for(auto& Goal:Clone.Objectives)
            {
                FName Fresh=NAME_None;
                for(int32 I=1;I<1000;++I){const FName Candidate(*FString::Printf(TEXT("goal_%d"),I));if(!Used.Contains(Candidate)){Fresh=Candidate;break;}}
                if(Fresh.IsNone()){return Fail(Error,TEXT("无法创建任务目标的标识。"));}
                Used.Add(Fresh);Goal.Id=Fresh;
            }
            D.Quests.Add(Clone);Found=true;
        }
        break;}
    case EAkUGCRpgAuthorElement::Terrain:Found=Copy(D.Terrain);break;
    case EAkUGCRpgAuthorElement::Doodad:Found=Copy(D.Doodads);break;
    case EAkUGCRpgAuthorElement::Sound:Found=Copy(D.Sounds);break;
    case EAkUGCRpgAuthorElement::Ui:Found=Copy(D.Ui);break;
    case EAkUGCRpgAuthorElement::Dialog:{
        const auto* Source=D.Dialogs.FindByPredicate([Id](const auto& V){return V.Id==Id;});
        if(Source)
        {
            auto Clone=*Source;Clone.Id=New;
            // Button ids are global too, so the copy mints fresh ones instead of sharing the source buttons.
            TSet<FName> Used;
            for(auto& Button:Clone.Buttons){Used.Add(Button.Id);}
            for(auto& Button:Clone.Buttons)
            {
                FName Fresh=NAME_None;
                for(int32 I=1;I<1000;++I){const FName Candidate(*FString::Printf(TEXT("button_%d"),I));if(!HasId(D,Candidate)&&!Used.Contains(Candidate)){Fresh=Candidate;break;}}
                if(Fresh.IsNone()){return Fail(Error,TEXT("无法创建对话按钮的标识。"));}
                Used.Add(Fresh);Button.Id=Fresh;
            }
            D.Dialogs.Add(Clone);Found=true;
        }
        break;}
    default:break;
    }
    if(!Found){return Fail(Error,TEXT("找不到要复制的元素。"));}
    if(!ApplyDocument(D,Error)){return false;}OutId=New;return true;
}

bool UAkUGCRpgCreatorSubsystem::DeleteElement(EAkUGCRpgAuthorElement Kind,FName Id,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;
    const auto Remove=[Id](auto& List){return List.RemoveAll([Id](const auto& E){return E.Id==Id;})==1;};
    bool Found=false;
    switch(Kind)
    {
    case EAkUGCRpgAuthorElement::Unit:Found=Remove(D.Units);break;
    case EAkUGCRpgAuthorElement::Item:Found=Remove(D.Items);break;
    case EAkUGCRpgAuthorElement::Entity:Found=Remove(D.Entities);break;
    case EAkUGCRpgAuthorElement::Region:Found=Remove(D.Regions);break;
    case EAkUGCRpgAuthorElement::Variable:Found=Remove(D.Variables);break;
    case EAkUGCRpgAuthorElement::Trigger:Found=Remove(D.Triggers);break;
    case EAkUGCRpgAuthorElement::Ability:Found=Remove(D.Abilities);break;
    case EAkUGCRpgAuthorElement::Buff:Found=Remove(D.Buffs);break;
    case EAkUGCRpgAuthorElement::Quest:Found=Remove(D.Quests);break;
    case EAkUGCRpgAuthorElement::Terrain:Found=Remove(D.Terrain);break;
    case EAkUGCRpgAuthorElement::Doodad:Found=Remove(D.Doodads);break;
    case EAkUGCRpgAuthorElement::Dialog:Found=Remove(D.Dialogs);break;
    case EAkUGCRpgAuthorElement::Sound:Found=Remove(D.Sounds);break;
    case EAkUGCRpgAuthorElement::Ui:Found=Remove(D.Ui);break;
    case EAkUGCRpgAuthorElement::Player:{
        Found=Remove(D.Players);
        // Removing a slot only unsides its units; their definition faction takes over again.
        if(Found){for(auto& E:D.Entities){if(E.Owner==Id){E.Owner=NAME_None;}}}
        break;}
    default:break;
    }
    if(!Found){return Fail(Error,TEXT("找不到要删除的元素。"));}
    // Shared validation rejects dangling references; never silently cascade-delete mechanisms.
    if(!ApplyDocument(D,Error)){Error=TEXT("无法删除：元素仍被引用，或修改无效。 ")+Error;return false;}
    return true;
}

bool UAkUGCRpgCreatorSubsystem::RenameIdentifier(FName Id,FName NewId,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen||!HasId(Document,Id)){return Fail(Error,TEXT("找不到元素。"));}
    if(Id==NewId){return Fail(Error,TEXT("新标识必须不同（标识不区分大小写）。"));}
    if(HasId(Document,NewId)){return Fail(Error,TEXT("新标识已被占用。"));}
    auto D=Document;
    const auto Rename=[Id,NewId](auto& List){for(auto& E:List){if(E.Id==Id){E.Id=NewId;}}};
    Rename(D.Units);Rename(D.Items);Rename(D.Entities);Rename(D.Regions);Rename(D.Variables);Rename(D.Triggers);
    Rename(D.Abilities);Rename(D.Buffs);Rename(D.Quests);Rename(D.Terrain);Rename(D.Doodads);Rename(D.Dialogs);Rename(D.Players);
    Rename(D.Sounds);Rename(D.Ui);
    // A bar binds a scalar variable by id and text placeholders name variables, so both follow the rename.
    for(auto& Element:D.Ui)
    {
        if(!Element.ValueVariable.IsNone()&&Element.ValueVariable==Id){Element.ValueVariable=NewId;}
        Element.Text=RenamePlaceholders(Element.Text,Id,NewId);
    }
    for(auto& Dialog:D.Dialogs)
    {
        // Button ids are referenced by SetDialogButtonEnabled and DialogButtonClicked, not by name.
        for(auto& Button:Dialog.Buttons){if(Button.Id==Id){Button.Id=NewId;}}
        Dialog.Message=RenamePlaceholders(Dialog.Message,Id,NewId);
    }
    for(auto& Quest:D.Quests)
    {
        for(auto& Objective:Quest.Objectives)
        {
            if(Objective.Id==Id){Objective.Id=NewId;}
            // Kill goals hold a unit definition id, so unit renames must follow through here too.
            if(Objective.Target==Id){Objective.Target=NewId;}
        }
    }
    for(auto& E:D.Entities){if(E.UnitId==Id){E.UnitId=NewId;}if(E.Owner==Id){E.Owner=NewId;}}
    for(auto& U:D.Units){for(FName& Ability:U.Abilities){if(Ability==Id){Ability=NewId;}}}
    for(auto& A:D.Abilities){if(A.Buff==Id){A.Buff=NewId;}}
    for(auto& U:D.Units){for(auto& Drop:U.Drops){if(Drop.Item==Id){Drop.Item=NewId;}}}
    for(auto& I:D.Items){if(I.UseAbility==Id){I.UseAbility=NewId;}}
    for(auto& T:D.Triggers)
    {
        if(T.EventKey==Id){T.EventKey=NewId;}
        for(auto& Local:T.Locals){if(Local.Id==Id){Local.Id=NewId;}}
        for(FName& Parameter:T.Parameters){if(Parameter==Id){Parameter=NewId;}}
        for(auto& C:T.Conditions)
        {
            if(C.Variable==Id){C.Variable=NewId;}
            RenameExpression(C.LeftExpression,Id,NewId);RenameExpression(C.ValueExpression,Id,NewId);
        }
        for(auto& A:T.Actions)
        {
            if(A.Key==Id){A.Key=NewId;}
            if(A.Target==Id){A.Target=NewId;}
            if(A.Condition.Variable==Id){A.Condition.Variable=NewId;}
            RenameExpression(A.Condition.LeftExpression,Id,NewId);RenameExpression(A.Condition.ValueExpression,Id,NewId);
            RenameExpression(A.AmountExpression,Id,NewId);
            if(A.Index.Key==Id){A.Index.Key=NewId;}
            if(A.Index.IndexKey==Id){A.Index.IndexKey=NewId;}
            for(auto& Argument:A.Arguments){RenameExpression(Argument,Id,NewId);}
            if(A.Type==EAkUGCRpgActionType::Message){A.Text=RenamePlaceholders(A.Text,Id,NewId);}
        }
    }
    return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::MoveTrigger(FName Id,int32 Offset,FString& Error)
{
    auto D=Document;const int32 I=D.Triggers.IndexOfByPredicate([Id](const auto& T){return T.Id==Id;});
    if((Offset!=-1&&Offset!=1)||!D.Triggers.IsValidIndex(I)||!D.Triggers.IsValidIndex(I+Offset))
    {return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("触发器不能移动到该位置。"));}
    D.Triggers.Swap(I,I+Offset);return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetTriggerEvent(FName Id,EAkUGCRpgEventType Event,FName Key,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("触发器不存在。"));}
    if (T->Event != Event) { T->TimerPeriodSeconds = 1.0; T->bTimerRepeating = false; }
    T->Event=Event;T->EventKey=Key;return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::AddCondition(FName Id,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T||D.Variables.IsEmpty()){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("需要触发器和至少一个变量。"));}
    FAkUGCRpgCondition C;C.Variable=D.Variables[0].Id;T->Conditions.Add(C);return ApplyDocument(D,Error);
}
bool UAkUGCRpgCreatorSubsystem::DeleteCondition(FName Id,int32 Index,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T||!T->Conditions.IsValidIndex(Index)){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("条件不存在。"));}
    T->Conditions.RemoveAt(Index);return ApplyDocument(D,Error);
}
bool UAkUGCRpgCreatorSubsystem::AddLocalVariable(FName Id,FName& OutId,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T){return Fail(Error,TEXT("找不到触发器。"));}
    if(T->Locals.Num()>=AkUGCRpgLimits::MaxLocalsPerTrigger){return Fail(Error,TEXT("局部变量已达上限。"));}
    // Locals share the global id namespace, so renames and references stay unambiguous.
    const FName Local=NewId(D,TEXT("local"));
    if(Local.IsNone()){return Fail(Error,TEXT("无法生成局部变量标识。"));}
    FAkUGCRpgVariableDefinition E;E.Id=Local;T->Locals.Add(E);
    if(!ApplyDocument(D,Error)){return false;}
    OutId=Local;return true;
}
bool UAkUGCRpgCreatorSubsystem::AddAction(FName Id,EAkUGCRpgActionType Type,FString& Error)
{
    const auto* T=Document.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    return InsertAction(Id,T?T->Actions.Num():0,Type,Error);
}
bool UAkUGCRpgCreatorSubsystem::InsertAction(FName Id,int32 Index,EAkUGCRpgActionType Type,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("触发器不存在。"));}
    if(Index<0||Index>T->Actions.Num()){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("插入位置无效。"));}
    FAkUGCRpgAction A;if(!AkUGCRpgAuthoringPrivate::ConfigureAction(D,T->Event,A,Type,Error)){return false;}
    T->Actions.Insert(A,Index);
    if(FAkUGCRpgDocumentCodec::IsBlockOpener(Type))
    {FAkUGCRpgAction Close;Close.Type=EAkUGCRpgActionType::End;T->Actions.Insert(Close,Index+1);}
    return ApplyDocument(D,Error);
}
bool UAkUGCRpgCreatorSubsystem::DeleteAction(FName Id,int32 Index,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T||!T->Actions.IsValidIndex(Index)){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("动作不存在。"));}
    TArray<int32> Remove={Index};
    TArray<int32> Match;
    if(FAkUGCRpgDocumentCodec::IsBlockOpener(T->Actions[Index].Type)&&FAkUGCRpgDocumentCodec::MatchBlocks(T->Actions,Match))
    {
        const int32 Middle=Match[Index];Remove.Add(Middle);
        if(T->Actions[Middle].Type==EAkUGCRpgActionType::Else){Remove.Add(Match[Middle]);}
    }
    Remove.Sort([](int32 A,int32 B){return A>B;});
    for(const int32 R:Remove){T->Actions.RemoveAt(R);}
    return ApplyDocument(D,Error);
}
bool UAkUGCRpgCreatorSubsystem::MoveAction(FName Id,int32 Index,int32 Offset,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T||(Offset!=-1&&Offset!=1)||!T->Actions.IsValidIndex(Index)||!T->Actions.IsValidIndex(Index+Offset))
    {return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("动作不能移动到该位置。"));}
    T->Actions.Swap(Index,Index+Offset);return ApplyDocument(D,Error);
}
bool UAkUGCRpgCreatorSubsystem::AddPlayer(FName& OutId,FString& Error)
{
    return AddElement(EAkUGCRpgAuthorElement::Player,OutId,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetPlayerTeam(FName Id,int32 Team,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    if(Team<0||Team>=AkUGCRpgLimits::MaxTeams){return Fail(Error,TEXT("队伍编号必须小于最大队伍数。"));}
    auto D=Document;
    auto* Slot=D.Players.FindByPredicate([Id](const FAkUGCRpgPlayerDefinition& V){return V.Id==Id;});
    if(!Slot){return Fail(Error,TEXT("找不到玩家槽位。"));}
    Slot->Team=Team;
    if(!ApplyDocument(D,Error)){return false;}return true;
}

bool UAkUGCRpgCreatorSubsystem::AddSound(FName& OutId,FString& Error)
{
    return AddElement(EAkUGCRpgAuthorElement::Sound,OutId,Error);
}

bool UAkUGCRpgCreatorSubsystem::AddUiElement(FName& OutId,FString& Error)
{
    return AddElement(EAkUGCRpgAuthorElement::Ui,OutId,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetUiText(FName Id,const FString& Text,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;
    auto* Element=D.Ui.FindByPredicate([Id](const FAkUGCRpgUiElement& V){return V.Id==Id;});
    if(!Element){return Fail(Error,TEXT("找不到UI元素。"));}
    Element->Text=Text;
    return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetUiValueVariable(FName Id,FName Variable,double MaxValue,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;
    auto* Element=D.Ui.FindByPredicate([Id](const FAkUGCRpgUiElement& V){return V.Id==Id;});
    if(!Element){return Fail(Error,TEXT("找不到UI元素。"));}
    // A bar without a binding is invalid, so clearning one also drops the element back to plain text.
    Element->ValueVariable=Variable;
    Element->MaxValue=Variable.IsNone()?AkUGCRpgLimits::DefaultUiBarMax:MaxValue;
    Element->Kind=Variable.IsNone()?EAkUGCRpgUiElementKind::Text:EAkUGCRpgUiElementKind::Bar;
    return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetSoundAsset(FName Id,const FString& AssetPath,FString& Error)
{
    auto D=Document;
    auto* Sound=D.Sounds.FindByPredicate([Id](const FAkUGCRpgSoundDefinition& V){return V.Id==Id;});
    if(!Sound){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("找不到音效。"));}
    Sound->AssetPath=AssetPath;
    return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetPlayerControl(FName Id,EAkUGCRpgPlayerControl Control,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;
    auto* Slot=D.Players.FindByPredicate([Id](const FAkUGCRpgPlayerDefinition& V){return V.Id==Id;});
    if(!Slot){return Fail(Error,TEXT("找不到玩家槽位。"));}
    Slot->Control=Control;
    if(!ApplyDocument(D,Error)){return false;}return true;
}

bool UAkUGCRpgCreatorSubsystem::SetEntityOwner(FName EntityId,FName Owner,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先加载项目。"));}
    auto D=Document;
    auto* Entity=D.Entities.FindByPredicate([EntityId](const FAkUGCRpgEntityDefinition& V){return V.Id==EntityId;});
    if(!Entity){return Fail(Error,TEXT("找不到单位实例。"));}
    if(!Owner.IsNone()&&!D.Players.ContainsByPredicate([Owner](const FAkUGCRpgPlayerDefinition& V){return V.Id==Owner;}))
    {return Fail(Error,TEXT("归属必须是已存在的玩家槽位。"));}
    Entity->Owner=Owner;
    if(!ApplyDocument(D,Error)){return false;}return true;
}

bool UAkUGCRpgCreatorSubsystem::SetEntityLocation(FName Id,const FVector& Location,FString& Error)
{
    auto D=Document;auto* E=D.Entities.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!E){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("单位实例不存在。"));}
    E->Location=Location;return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::SetRegionBounds(FName Id,const FVector& Center,const FVector& Extent,FString& Error)
{
    auto D=Document;auto* R=D.Regions.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!R){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("区域不存在。"));}
    R->Center=Center;R->Extent=Extent;return ApplyDocument(D,Error);
}

bool UAkUGCRpgCreatorSubsystem::PlaceElement(EAkUGCRpgAuthorElement Kind,FName TemplateId,const FVector& WorldLocation,FName& OutId,FString& Error)
{
    using namespace AkUGCRpgAuthoringPrivate;
    if(!bOpen){return Fail(Error,TEXT("请先创建或加载项目。"));}
    // The canvas hands us centimetres; snapping here (not only in the widget) keeps drag, keyboard and scripted
    // placement on the same grid, so a dropped unit never lands on a half-cell.
    const FVector Snapped(FMath::GridSnap(WorldLocation.X,50.0),FMath::GridSnap(WorldLocation.Y,50.0),WorldLocation.Z);
    auto D=Document;FName Id;
    switch(Kind)
    {
    case EAkUGCRpgAuthorElement::Entity:{
        if(D.Units.IsEmpty()){return Fail(Error,TEXT("请先创建单位定义，再把单位实例拖到地图上。"));}
        const FName UnitId=TemplateId.IsNone()?D.Units[0].Id:TemplateId;
        if(!D.Units.ContainsByPredicate([UnitId](const auto& U){return U.Id==UnitId;})){return Fail(Error,TEXT("拖放来源的单位定义不存在。"));}
        FAkUGCRpgEntityDefinition E;Id=NewId(D,TEXT("entity"));E.Id=Id;E.UnitId=UnitId;E.Location=Snapped;D.Entities.Add(E);break;}
    case EAkUGCRpgAuthorElement::Region:{
        FAkUGCRpgRegionDefinition E;Id=NewId(D,TEXT("region"));E.Id=Id;E.Center=Snapped;
        // A dropped region is a 6m square until the author drags the yellow corner handle.
        E.Extent=FVector(300,300,100);D.Regions.Add(E);break;}
    default:return Fail(Error,TEXT("画布只接受单位实例与区域；其它元素请在列表里新增。"));
    }
    if(!ApplyDocument(D,Error)){return false;}OutId=Id;return true;
}

bool UAkUGCRpgCreatorSubsystem::SetActionType(FName Id,int32 Index,EAkUGCRpgActionType Type,FString& Error)
{
    auto D=Document;auto* T=D.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(!T||!T->Actions.IsValidIndex(Index)){return AkUGCRpgAuthoringPrivate::Fail(Error,TEXT("动作不存在。"));}
    if(T->Actions[Index].Type==Type){Error.Reset();return true;}
    if(!AkUGCRpgAuthoringPrivate::ConfigureAction(D,T->Event,T->Actions[Index],Type,Error)){return false;}
    return ApplyDocument(D,Error);
}
