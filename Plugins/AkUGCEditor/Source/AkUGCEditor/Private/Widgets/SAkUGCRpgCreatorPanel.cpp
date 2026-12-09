#include "Widgets/SAkUGCRpgCreatorPanel.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SAkUGCRpgMapCanvas.h"
#include "Widgets/SAkUGCRpgMapPalette.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace AkUGCRpgPanelPrivate
{
    const TArray<FString> Events={TEXT("游戏开始"),TEXT("交互"),TEXT("单位死亡"),TEXT("进入区域"),TEXT("计时器"),TEXT("函数（仅被运行触发器调用）"),TEXT("施放技能"),TEXT("拾取物品"),TEXT("任务已接受"),TEXT("任务已完成"),TEXT("装饰物被摧毁"),TEXT("对话框按钮被点击")};
    const TArray<FString> Operators={TEXT("等于 =="),TEXT("不等于 !="),TEXT("小于 <"),TEXT("大于等于 >="),TEXT("大于 >"),TEXT("小于等于 <=")};
    const TArray<FString> Actions={TEXT("设置变量"),TEXT("增加变量"),TEXT("给予物品"),TEXT("显示消息"),
        TEXT("伤害单位"),TEXT("治疗单位"),TEXT("杀死单位"),TEXT("复活单位"),TEXT("移除物品"),TEXT("启用触发器"),TEXT("禁用触发器"),
        TEXT("如果"),TEXT("否则"),TEXT("结束"),TEXT("重复执行"),TEXT("遍历某类单位"),TEXT("遍历区域内单位"),TEXT("运行触发器"),
        TEXT("创建单位"),TEXT("命令移动"),TEXT("命令攻击"),TEXT("命令停止"),TEXT("施放技能"),TEXT("添加Buff"),TEXT("移除Buff"),
        TEXT("给予单位物品"),TEXT("收回单位物品"),TEXT("放置地面物品"),TEXT("接受任务"),TEXT("完成任务"),TEXT("放弃任务"),TEXT("推进任务目标"),TEXT("破坏装饰物"),
        TEXT("显示对话"),TEXT("隐藏对话"),TEXT("设置对话按钮可点"),TEXT("运行函数（带参数）"),TEXT("播放音效")};
    const TArray<FString> Operands={TEXT("常量"),TEXT("变量"),TEXT("随机整数"),TEXT("物品数量"),TEXT("单位生命"),TEXT("存活单位数"),TEXT("游戏秒数"),TEXT("击杀总数"),
        TEXT("单位法力"),TEXT("当前单位有Buff（1/0）"),TEXT("当前单位携带数"),TEXT("单位空余物品栏"),TEXT("任务状态（0未开始/1进行中/2已完成/3已失败）"),TEXT("任务目标进度"),TEXT("装饰物生命"),
        TEXT("对话是否显示（1/0）"),TEXT("对话按钮点击次数"),TEXT("数组元素（按下标取值）")};
    const TArray<FString> ObjectiveKinds={TEXT("手动推进"),TEXT("击杀指定单位后自动计数")};
    const TArray<FString> AbilityTargets={TEXT("敌方单位"),TEXT("友方单位"),TEXT("自身"),TEXT("无目标（以自身为中心）")};
    const TArray<FString> ItemKinds={TEXT("仓库物品（任务/材料，作品全局计数）"),TEXT("装备（占物品栏，提供加成）"),TEXT("消耗品（占物品栏，使用后消失）")};
    TArray<FName> ItemIdsOf(const FAkUGCRpgDocument& D,bool bStash)
    {
        TArray<FName> Out;
        for(const auto& I:D.Items){if((I.Kind==EAkUGCRpgItemKind::Stash)==bStash){Out.Add(I.Id);}}
        return Out;
    }
    /** Objective ids are flat across quests, matching how operators reference them. */
    TArray<FName> ObjectiveIdsOf(const FAkUGCRpgDocument& D)
    {
        TArray<FName> Out;
        for(const auto& Q:D.Quests){for(const auto& O:Q.Objectives){Out.Add(O.Id);}}
        return Out;
    }
    /** All button ids, or just one dialog's buttons when DialogId is given. */
    TArray<FName> DialogButtonIdsOf(const FAkUGCRpgDocument& D,FName DialogId=NAME_None)
    {
        TArray<FName> Out;
        for(const auto& Dialog:D.Dialogs)
        {
            if(!DialogId.IsNone()&&Dialog.Id!=DialogId){continue;}
            for(const auto& Button:Dialog.Buttons){Out.Add(Button.Id);}
        }
        return Out;
    }
    const TArray<FString> Arithmetic={TEXT("无运算"),TEXT("加 +"),TEXT("减 -"),TEXT("乘 ×"),TEXT("除 ÷"),TEXT("取余 %"),TEXT("取较小"),TEXT("取较大")};
    const TArray<FString> Factions={TEXT("友方"),TEXT("敌方"),TEXT("中立")};
    const TArray<FString> TerrainKinds={TEXT("草地"),TEXT("泥土"),TEXT("水面"),TEXT("岩石")};
    const TArray<FString> DoodadKinds={TEXT("树"),TEXT("岩石"),TEXT("栅栏"),TEXT("木箱"),TEXT("图腾")};
    const TArray<FString> UiKinds={TEXT("文本"),TEXT("进度条"),TEXT("面板")};
    const TArray<FString> UiAnchors={TEXT("左上"),TEXT("中上"),TEXT("右上"),TEXT("左中"),TEXT("正中"),TEXT("右中"),TEXT("左下"),TEXT("中下"),TEXT("右下")};
    const TArray<FString> UiColors={TEXT("白色"),TEXT("金色"),TEXT("青色"),TEXT("绿色"),TEXT("红色"),TEXT("灰色")};
    template<class T> TArray<FName> Ids(const TArray<T>& List)
    { TArray<FName> Out;for(const auto& E:List){Out.Add(E.Id);}return Out; }
    TArray<FName> ScalarVariableIds(const FAkUGCRpgDocument& D)
    { TArray<FName> Out;for(const auto& V:D.Variables){if(V.ArraySize==0){Out.Add(V.Id);}}return Out; }
    TArray<FName> ArrayVariableIds(const FAkUGCRpgDocument& D)
    { TArray<FName> Out;for(const auto& V:D.Variables){if(V.ArraySize>0){Out.Add(V.Id);}}return Out; }
    bool IsUnitAction(EAkUGCRpgActionType Type)
    {
        return Type==EAkUGCRpgActionType::DamageUnit||Type==EAkUGCRpgActionType::HealUnit
            ||Type==EAkUGCRpgActionType::KillUnit||Type==EAkUGCRpgActionType::ReviveUnit;
    }
    bool HasAmount(EAkUGCRpgActionType Type)
    {
        switch(Type)
        {
        case EAkUGCRpgActionType::SetVariable:case EAkUGCRpgActionType::AddVariable:case EAkUGCRpgActionType::GiveItem:
        case EAkUGCRpgActionType::RemoveItem:case EAkUGCRpgActionType::DamageUnit:case EAkUGCRpgActionType::HealUnit:
        case EAkUGCRpgActionType::Repeat:case EAkUGCRpgActionType::CreateUnit:
        case EAkUGCRpgActionType::GiveUnitItem:case EAkUGCRpgActionType::TakeUnitItem:case EAkUGCRpgActionType::CreateGroundItem:
        case EAkUGCRpgActionType::AdvanceObjective:case EAkUGCRpgActionType::DamageDoodad:return true;
        default:return false;
        }
    }
    // Storage keeps plain literals/variables in the classic field; the editor always sees Left [op Right].
    FAkUGCRpgExpression FullFromLiteral(const FAkUGCRpgExpression& X,int32 Literal)
    { if(!X.IsUnused()){return X;}FAkUGCRpgExpression R;R.Left.Value=Literal;return R; }
    void StoreLiteral(FAkUGCRpgExpression Full,FAkUGCRpgExpression& X,int32& Literal)
    {
        if(Full.Operator==EAkUGCRpgArithmetic::None){Full.Right=FAkUGCRpgOperand();}
        if(Full.Left.Type==EAkUGCRpgOperandType::Literal&&Full.Operator==EAkUGCRpgArithmetic::None){X=FAkUGCRpgExpression();Literal=Full.Left.Value;}
        else{X=Full;Literal=0;}
    }
    FAkUGCRpgExpression FullFromVariable(const FAkUGCRpgExpression& X,FName Variable)
    { if(!X.IsUnused()){return X;}FAkUGCRpgExpression R;R.Left.Type=EAkUGCRpgOperandType::Variable;R.Left.Key=Variable;return R; }
    void StoreVariable(FAkUGCRpgExpression Full,FAkUGCRpgExpression& X,FName& Variable)
    {
        if(Full.Operator==EAkUGCRpgArithmetic::None){Full.Right=FAkUGCRpgOperand();}
        if(Full.Left.Type==EAkUGCRpgOperandType::Variable&&Full.Operator==EAkUGCRpgArithmetic::None){X=FAkUGCRpgExpression();Variable=Full.Left.Key;}
        else{X=Full;Variable=NAME_None;}
    }
}

void SAkUGCRpgCreatorPanel::Construct(const FArguments&,UAkUGCRpgCreatorSubsystem* InSubsystem)
{
    Subsystem=InSubsystem;
    ChildSlot[SNew(SScrollBox)+SScrollBox::Slot()[SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(STextBlock).Text(FText::FromString(TEXT("RPG 玩法工坊 · 对象 / 世界 / 事件—条件—动作")))]
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("底座提供核心操作；对象和触发器设计机制。新增、复制、删除、引用选择与顺序调整无需JSON。删除被引用的对象会拒绝；改标识自动更新所有引用。所有修改通过同一校验与撤销历史。")))]
        +SVerticalBox::Slot().AutoHeight().Padding(6)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("新建RPG示例"))).OnClicked_Lambda([this](){FString E;if(Subsystem.IsValid()&&Subsystem->NewExample(E)){Status=TEXT("已创建示例；请保存玩法。");}else{Status=E;}return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("保存玩法"))).OnClicked_Lambda([this](){FString E;Status=Subsystem.IsValid()&&Subsystem->SaveProject(UAkUGCRpgCreatorSubsystem::DefaultPath(),E)?TEXT("玩法已保存并回读。"):E;return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("加载玩法"))).OnClicked_Lambda([this](){FString E;Status=Subsystem.IsValid()&&Subsystem->LoadProject(UAkUGCRpgCreatorSubsystem::DefaultPath(),E)?TEXT("已加载文档。"):E;return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("撤销"))).IsEnabled_Lambda([this](){return Subsystem.IsValid()&&Subsystem->CanUndo();}).OnClicked_Lambda([this](){Subsystem->Undo();return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("重做"))).IsEnabled_Lambda([this](){return Subsystem.IsValid()&&Subsystem->CanRedo();}).OnClicked_Lambda([this](){Subsystem->Redo();return FReply::Handled();})]
        ]
        +SVerticalBox::Slot().AutoHeight().Padding(6)[SNew(SButton).Text(FText::FromString(TEXT("测试示例机制（隔离运行）"))).OnClicked_Lambda([this](){if(Subsystem.IsValid()){Status=Subsystem->TestExampleMechanisms();}return FReply::Handled();})]
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(STextBlock).Text_Lambda([this](){return FText::FromString(Status);}).AutoWrapText(true)]
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("对象定义"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(0);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("世界与变量"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(1);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("触发器机制"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(2);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("任务与目标"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(3);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("地形与装饰物"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(4);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("地形高度图"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(5);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("对话与按钮"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(6);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("触发器调试器"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(7);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("自定义UI"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(8);return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("地图分发"))).OnClicked_Lambda([this](){SectionSwitcher->SetActiveWidgetIndex(9);return FReply::Handled();})]
        ]
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SAssignNew(SectionSwitcher,SWidgetSwitcher)
            +SWidgetSwitcher::Slot()[SAssignNew(UnitsBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(WorldBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(TriggersBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(QuestBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(TerrainBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(HeightmapBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(DialogSection,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(DebugBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(UiBox,SVerticalBox)]
            +SWidgetSwitcher::Slot()[SAssignNew(PackBox,SVerticalBox)]
        ]
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(SExpandableArea).InitiallyCollapsed(true)
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("高级JSON（可选，不是必需的创作入口）")))]
            .BodyContent()[SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight()[SAssignNew(JsonBox,SMultiLineEditableTextBox)]
                +SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("校验并应用JSON（一次撤销）"))).OnClicked_Lambda([this](){FString E;Status=Subsystem->ApplyDocumentJson(JsonBox->GetText().ToString(),E)?TEXT("已应用JSON。"):E;return FReply::Handled();})]
            ]]
        +SVerticalBox::Slot().AutoHeight().Padding(8)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("试玩：/Game/Maps/RPG_CreatorDemo。保存后重新Play读取文档。I交互；点击地面移动；近距离空格攻击；Enter重置。数字键1-4施放英雄技能，5-0使用物品栏。命令行-RpgExample=BountyHunt、TotemTrial、GnollRaid、ArcaneSkirmish、LootRun、QuestRun、TerrainRun、HeightmapRun、GatherRun、PaintRun、DialogRun或ArrayRun试玩示例。已支持表达式、数组变量与触发器局部变量、带参与嵌套的函数调用、控制流、创建单位、单位命令、警戒AI、技能与Buff、物品栏/装备/掉落、任务与任务日志、地形块与装饰物（含2D阻挡与沿墙绕行）、高度图刷子与网格A*寻路、可破坏装饰物与采集、调色板分层地表纹理（混合/擦除笔刷）、模态对话面板与按钮事件；触发器调试器（记录/逐步回看/观察变量）已在作者的隔离调试运行与PIE叠加层中提供；玩家自定义UI布局（锚点/偏移/尺寸/进度条绑定）；地图分发（.rpkg单文件包、清单+内容哈希校验、本机安装库）已在“地图分发”页签提供，公开在线Mod仓库仍待建设。")))]
    ]];
    if(Subsystem.IsValid()&&!Subsystem->HasProject())
    {FString E;if(!Subsystem->LoadProject(UAkUGCRpgCreatorSubsystem::DefaultPath(),E)){Subsystem->NewExample(E);}}
    Refresh();
}
void SAkUGCRpgCreatorPanel::Tick(const FGeometry& G,double T,float D)
{
    SCompoundWidget::Tick(G,T,D);
    if(Subsystem.IsValid()&&Revision!=Subsystem->GetRevision()){Refresh();}
}
void SAkUGCRpgCreatorPanel::Commit(const FAkUGCRpgDocument& D)
{
    FString Error;Status=Subsystem.IsValid()&&Subsystem->ApplyDocument(D,Error)?TEXT("已应用修改；请保存玩法。"):Error;
}
void SAkUGCRpgCreatorPanel::Mutate(TFunction<void(FAkUGCRpgDocument&)> Edit)
{
    if(!Subsystem.IsValid()){return;}auto D=Subsystem->GetDocument();Edit(D);Commit(D);
}
void SAkUGCRpgCreatorPanel::Refresh()
{
    if(!Subsystem.IsValid()){Status=TEXT("作者子系统不可用。");return;}
    Revision=Subsystem->GetRevision();
    // First refresh adopts the subsystem identity; later refreshes keep the author's in-progress edits.
    if(PackTitle.IsEmpty()){PackTitle=Subsystem->GetPackageTitle();PackAuthor=Subsystem->GetPackageAuthor();PackVersion=Subsystem->GetPackageVersion();}
    BuildUnits();BuildWorld();BuildTriggers();BuildQuests();BuildTerrain();BuildHeightmap();BuildDialogs();BuildSounds();BuildUi();BuildPack();BuildDebug();
    if(JsonBox){JsonBox->SetText(FText::FromString(Subsystem->ExportDocumentJson()));}
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::Choice(const FString& Label,const TArray<FString>& Options,TFunction<void(int32)> Select)
{
    return SNew(SComboButton).ButtonContent()[SNew(STextBlock).Text(FText::FromString(Label))]
        .OnGetMenuContent_Lambda([Options,Select](){FMenuBuilder M(true,nullptr);for(int32 I=0;I<Options.Num();++I)
            {M.AddMenuEntry(FText::FromString(Options[I]),FText(),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Select,I](){Select(I);})));}return M.MakeWidget();});
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::Reference(FName Value,const TArray<FName>& Ids,TFunction<void(FName)> Select)
{
    TArray<FString> Names;for(FName Id:Ids){Names.Add(Id.ToString());}
    return Choice(Value.IsNone()?TEXT("选择引用"):Value.ToString(),Names,[Ids,Select](int32 I){if(Ids.IsValidIndex(I)){Select(Ids[I]);}});
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::TextField(const FString& Label,const FString& Value,TFunction<void(FString)> Select)
{
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(0.3f)[SNew(STextBlock).Text(FText::FromString(Label))]
        +SHorizontalBox::Slot().FillWidth(0.7f)[SNew(SEditableTextBox).Text(FText::FromString(Value)).OnTextCommitted_Lambda([Select](const FText& V,ETextCommit::Type){Select(V.ToString());})];
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::NumberField(const FString& Label,double Value,double Min,double Max,TFunction<void(double)> Select)
{
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(0.4f)[SNew(STextBlock).Text(FText::FromString(Label))]
        +SHorizontalBox::Slot().FillWidth(0.6f)[SNew(SNumericEntryBox<double>).Value(Value).MinValue(Min).MaxValue(Max)
            .OnValueCommitted_Lambda([Select](double V,ETextCommit::Type){Select(V);})];
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::UnitReference(FName Value,bool bTriggering,TFunction<void(FName)> Select)
{
    using namespace AkUGCRpgPanelPrivate;
    TArray<FName> Options=Ids(Subsystem->GetDocument().Entities);
    TArray<FString> Names;for(FName Id:Options){Names.Add(Id.ToString());}
    if(bTriggering){Options.Insert(NAME_None,0);Names.Insert(TEXT("触发单位"),0);}
    return Choice(TEXT("单位：")+(Value.IsNone()?FString(TEXT("触发单位")):Value.ToString()),Names,[Options,Select](int32 I){if(Options.IsValidIndex(I)){Select(Options[I]);}});
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::OperandEditor(const FAkUGCRpgOperand& O,bool bTriggering,TFunction<void(const FAkUGCRpgOperand&)> Set)
{
    using namespace AkUGCRpgPanelPrivate;const auto& D=Subsystem->GetDocument();
    TSharedRef<SVerticalBox> Box=SNew(SVerticalBox);
    Box->AddSlot().AutoHeight()[Choice(TEXT("来源：")+Operands[static_cast<uint8>(O.Type)],Operands,[this,bTriggering,Set](int32 V){
        const auto& Doc=Subsystem->GetDocument();FAkUGCRpgOperand N;N.Type=static_cast<EAkUGCRpgOperandType>(V);
        switch(N.Type)
        {
        case EAkUGCRpgOperandType::Variable:if(!ScalarVariableIds(Doc).IsEmpty()){N.Key=ScalarVariableIds(Doc)[0];}break;
        case EAkUGCRpgOperandType::IndexedVariable:{const auto Arrays=ArrayVariableIds(Doc);if(!Arrays.IsEmpty()){N.Key=Arrays[0];}break;}
        case EAkUGCRpgOperandType::Random:N.Value=1;N.MaxValue=6;break;
        case EAkUGCRpgOperandType::ItemCount:{const auto Stash=ItemIdsOf(Doc,true);if(!Stash.IsEmpty()){N.Key=Stash[0];}break;}
        case EAkUGCRpgOperandType::UnitItemCount:{const auto Carried=ItemIdsOf(Doc,false);if(!Carried.IsEmpty()){N.Key=Carried[0];}break;}
        case EAkUGCRpgOperandType::UnitHealth:
        case EAkUGCRpgOperandType::UnitMana:
        case EAkUGCRpgOperandType::UnitFreeSlots:if(!bTriggering&&!Doc.Entities.IsEmpty()){N.Key=Doc.Entities[0].Id;}break;
        case EAkUGCRpgOperandType::UnitHasBuff:if(!Doc.Buffs.IsEmpty()){N.Key=Doc.Buffs[0].Id;}break;
        case EAkUGCRpgOperandType::AliveUnits:if(!Doc.Units.IsEmpty()){N.Key=Doc.Units[0].Id;}break;
        case EAkUGCRpgOperandType::QuestState:if(!Doc.Quests.IsEmpty()){N.Key=Doc.Quests[0].Id;}break;
        case EAkUGCRpgOperandType::QuestProgress:{const auto Goals=ObjectiveIdsOf(Doc);if(!Goals.IsEmpty()){N.Key=Goals[0];}break;}
        case EAkUGCRpgOperandType::DialogVisible:if(!Doc.Dialogs.IsEmpty()){N.Key=Doc.Dialogs[0].Id;}break;
        case EAkUGCRpgOperandType::DialogButtonClicks:{const auto Buttons=DialogButtonIdsOf(Doc);if(!Buttons.IsEmpty()){N.Key=Buttons[0];}break;}
        default:break;
        }
        Set(N);})];
    const auto WithKey=[O,Set](FName K){auto N=O;N.Key=K;Set(N);};
    switch(O.Type)
    {
    case EAkUGCRpgOperandType::Literal:
        Box->AddSlot().AutoHeight()[NumberField(TEXT("整数"),O.Value,-1000000,1000000,[O,Set](double V){auto N=O;N.Value=static_cast<int32>(V);Set(N);})];break;
    case EAkUGCRpgOperandType::Random:
        Box->AddSlot().AutoHeight()[NumberField(TEXT("最小值"),O.Value,-AkUGCRpgLimits::MaxRandomRange,AkUGCRpgLimits::MaxRandomRange,[O,Set](double V){auto N=O;N.Value=static_cast<int32>(V);Set(N);})];
        Box->AddSlot().AutoHeight()[NumberField(TEXT("最大值"),O.MaxValue,-AkUGCRpgLimits::MaxRandomRange,AkUGCRpgLimits::MaxRandomRange,[O,Set](double V){auto N=O;N.MaxValue=static_cast<int32>(V);Set(N);})];break;
    case EAkUGCRpgOperandType::Variable:Box->AddSlot().AutoHeight()[Reference(O.Key,ScalarVariableIds(D),WithKey)];break;
    case EAkUGCRpgOperandType::IndexedVariable:
    {
        const auto* Array=D.Variables.FindByPredicate([&O](const auto& V){return V.Id==O.Key;});
        const int32 Size=Array?Array->ArraySize:0;
        const auto SetIndex=[O,Set](const FAkUGCRpgOperand& Index){auto N=O;N.Value=Index.Value;N.MaxValue=0;N.IndexKey=Index.IndexKey;Set(N);};
        Box->AddSlot().AutoHeight()[Reference(O.Key,ArrayVariableIds(D),WithKey)];
        Box->AddSlot().AutoHeight()[NumberField(TEXT("下标（常量）"),O.Value,0,FMath::Max(0,Size-1),[O,Set](double V){auto N=O;N.Value=static_cast<int32>(V);N.MaxValue=0;N.IndexKey=NAME_None;Set(N);})];
        TArray<FName> IndexVariables=ScalarVariableIds(D);IndexVariables.Insert(NAME_None,0);
        TArray<FString> Names={TEXT("不用变量下标")};for(int32 V=1;V<IndexVariables.Num();++V){Names.Add(IndexVariables[V].ToString());}
        Box->AddSlot().AutoHeight()[Choice(FString::Printf(TEXT("下标变量：%s"),O.IndexKey.IsNone()?TEXT("不用"):*O.IndexKey.ToString()),Names,[O,Set,IndexVariables](int32 V){
            if(!IndexVariables.IsValidIndex(V)){return;}
            auto N=O;
            if(IndexVariables[V].IsNone()){N.IndexKey=NAME_None;}
            else{N.IndexKey=IndexVariables[V];N.Value=0;}
            N.MaxValue=0;Set(N);})];
        if(Size<=0){Box->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("请先把上面引用的变量设置为数组（容量大于 0）。")))];}
        break;
    }
    case EAkUGCRpgOperandType::ItemCount:Box->AddSlot().AutoHeight()[Reference(O.Key,ItemIdsOf(D,true),WithKey)];break;
    case EAkUGCRpgOperandType::UnitItemCount:Box->AddSlot().AutoHeight()[Reference(O.Key,ItemIdsOf(D,false),WithKey)];break;
    case EAkUGCRpgOperandType::UnitHealth:
    case EAkUGCRpgOperandType::UnitMana:
    case EAkUGCRpgOperandType::UnitFreeSlots:Box->AddSlot().AutoHeight()[UnitReference(O.Key,bTriggering,WithKey)];break;
    case EAkUGCRpgOperandType::UnitHasBuff:Box->AddSlot().AutoHeight()[Reference(O.Key,Ids(D.Buffs),WithKey)];break;
    case EAkUGCRpgOperandType::AliveUnits:Box->AddSlot().AutoHeight()[Reference(O.Key,Ids(D.Units),WithKey)];break;
    case EAkUGCRpgOperandType::QuestState:Box->AddSlot().AutoHeight()[Reference(O.Key,Ids(D.Quests),WithKey)];break;
    case EAkUGCRpgOperandType::QuestProgress:Box->AddSlot().AutoHeight()[Reference(O.Key,ObjectiveIdsOf(D),WithKey)];break;
    case EAkUGCRpgOperandType::DialogVisible:Box->AddSlot().AutoHeight()[Reference(O.Key,Ids(D.Dialogs),WithKey)];break;
    case EAkUGCRpgOperandType::DialogButtonClicks:Box->AddSlot().AutoHeight()[Reference(O.Key,DialogButtonIdsOf(D),WithKey)];break;
    default:break;
    }
    return Box;
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::ExpressionEditor(const FString& Label,const FAkUGCRpgExpression& X,bool bTriggering,TFunction<void(const FAkUGCRpgExpression&)> Set)
{
    using namespace AkUGCRpgPanelPrivate;
    TSharedRef<SVerticalBox> Box=SNew(SVerticalBox);
    Box->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Label))];
    Box->AddSlot().AutoHeight().Padding(8,0,0,0)[OperandEditor(X.Left,bTriggering,[X,Set](const FAkUGCRpgOperand& O){auto N=X;N.Left=O;Set(N);})];
    Box->AddSlot().AutoHeight().Padding(8,0,0,0)[Choice(TEXT("运算：")+Arithmetic[static_cast<uint8>(X.Operator)],Arithmetic,[X,Set](int32 V){auto N=X;N.Operator=static_cast<EAkUGCRpgArithmetic>(V);Set(N);})];
    if(X.Operator!=EAkUGCRpgArithmetic::None)
    {
        Box->AddSlot().AutoHeight().Padding(8,0,0,0)[OperandEditor(X.Right,bTriggering,[X,Set](const FAkUGCRpgOperand& O){auto N=X;N.Right=O;Set(N);})];
    }
    return Box;
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::AddButton(EAkUGCRpgAuthorElement Kind,const FString& Label)
{
    return SNew(SButton).Text(FText::FromString(Label)).OnClicked_Lambda([this,Kind](){FName Id;FString E;
        if(Subsystem->AddElement(Kind,Id,E))
        {
            ExpandedElements.Add(Id);
            if(Kind==EAkUGCRpgAuthorElement::Trigger)
            {for(const auto& T:Subsystem->GetDocument().Triggers){CollapsedTriggers.Add(T.Id);}CollapsedTriggers.Remove(Id);}
            Status=TEXT("已新增：")+Id.ToString();
        }
        else{Status=E;}
        return FReply::Handled();});
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::ElementTools(EAkUGCRpgAuthorElement Kind,FName Id)
{
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("复制"))).OnClicked_Lambda([this,Kind,Id](){FName New;FString E;Status=Subsystem->DuplicateElement(Kind,Id,New,E)?TEXT("已复制：")+New.ToString():E;return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("删除"))).OnClicked_Lambda([this,Kind,Id](){FString E;Status=Subsystem->DeleteElement(Kind,Id,E)?TEXT("已删除，可撤销。"):E;return FReply::Handled();})];
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::Identity(EAkUGCRpgAuthorElement Kind,FName Id)
{
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[TextField(TEXT("标识（自动更新引用）"),Id.ToString(),[this,Id](FString V){FString E;Status=Subsystem->RenameIdentifier(Id,FName(*V),E)?TEXT("标识和引用已更新。"):E;})]
        +SVerticalBox::Slot().AutoHeight()[ElementTools(Kind,Id)];
}
void SAkUGCRpgCreatorPanel::BuildUnits()
{
    using namespace AkUGCRpgPanelPrivate;UnitsBox->ClearChildren();const auto D=Subsystem->GetDocument();
    UnitsBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Unit,TEXT("新增单位定义"))];
    for(const auto& U:D.Units)
    {
        const FName Id=U.Id;TSharedPtr<SVerticalBox> B;
        UnitsBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(U.DisplayName+TEXT(" · ")+Id.ToString()))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Unit,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("显示名称"),U.DisplayName,[this,Id](FString V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.DisplayName=V;}}});})];
        B->AddSlot().AutoHeight()[Choice(TEXT("阵营：")+Factions[static_cast<uint8>(U.Faction)],Factions,[this,Id](int32 V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.Faction=static_cast<EAkUGCRpgFaction>(V);}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("生命上限"),U.MaxHealth,1,100000,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.MaxHealth=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("攻击伤害"),U.AttackDamage,0,100000,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.AttackDamage=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("攻击范围（厘米）"),U.AttackRange,10,10000,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.AttackRange=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("移动速度（厘米/秒，0不可移动）"),U.MoveSpeed,0,AkUGCRpgLimits::MaxMoveSpeed,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.MoveSpeed=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("攻击间隔（秒）"),U.AttackCooldown,0.1,60,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.AttackCooldown=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("警戒范围（0=不主动攻击）"),U.AcquireRange,0,AkUGCRpgLimits::MaxAcquireRange,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.AcquireRange=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("法力上限"),U.MaxMana,0,100000,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.MaxMana=V;}}});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("法力回复（每秒）"),U.ManaRegen,0,1000,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.ManaRegen=V;}}});})];
        for(int32 Slot=0;Slot<U.Abilities.Num();++Slot)
        {
            const FName Owned=U.Abilities[Slot];
            B->AddSlot().AutoHeight()[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("技能栏 %d：%s"),Slot+1,*Owned.ToString())))]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("移除技能"))).OnClicked_Lambda([this,Id,Owned](){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.Abilities.Remove(Owned);}}});return FReply::Handled();})]];
        }
        B->AddSlot().AutoHeight()[NumberField(TEXT("物品栏格数（0-6）"),U.InventorySlots,0,AkUGCRpgLimits::MaxInventorySlots,[this,Id](double V){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.InventorySlots=FMath::RoundToInt(V);}}});})];
        for(int32 DropIndex=0;DropIndex<U.Drops.Num();++DropIndex)
        {
            const auto Drop=U.Drops[DropIndex];
            const auto EditDrop=[this,Id,DropIndex](TFunction<void(FAkUGCRpgDropDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id&&E.Drops.IsValidIndex(DropIndex)){Change(E.Drops[DropIndex]);}}});};
            B->AddSlot().AutoHeight()[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("掉落 %d："),DropIndex+1)))]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[Reference(Drop.Item,Ids(D.Items),[EditDrop](FName V){EditDrop([V](auto& E){E.Item=V;});})]
                +SHorizontalBox::Slot().FillWidth(1.0f).Padding(2)[NumberField(TEXT("概率（0-1）"),Drop.Chance,0.01,1,[EditDrop](double V){EditDrop([V](auto& E){E.Chance=V;});})]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("移除掉落"))).OnClicked_Lambda([this,Id,DropIndex](){Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id&&E.Drops.IsValidIndex(DropIndex)){E.Drops.RemoveAt(DropIndex);}}});return FReply::Handled();})]];
        }
        if(U.Drops.Num()<AkUGCRpgLimits::MaxDropsPerUnit&&!D.Items.IsEmpty())
        {
            B->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("新增掉落"))).OnClicked_Lambda([this,Id](){Mutate([&](auto& X){
                for(auto& E:X.Units){if(E.Id==Id){FAkUGCRpgDropDefinition Drop;Drop.Item=X.Items[0].Id;Drop.Chance=0.5;E.Drops.Add(Drop);}}});return FReply::Handled();})];
        }
        if(U.Abilities.Num()<AkUGCRpgLimits::MaxAbilitiesPerUnit)
        {
            TArray<FName> Available;TArray<FString> Names;
            for(const auto& Ability:D.Abilities){if(!U.Abilities.Contains(Ability.Id)){Available.Add(Ability.Id);Names.Add(Ability.DisplayName+TEXT(" · ")+Ability.Id.ToString());}}
            B->AddSlot().AutoHeight()[Choice(TEXT("添加技能"),Names,[this,Id,Available](int32 I){if(!Available.IsValidIndex(I)){return;}const FName Chosen=Available[I];
                Mutate([&](auto& X){for(auto& E:X.Units){if(E.Id==Id){E.Abilities.AddUnique(Chosen);}}});})];
        }
    }
    UnitsBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Item,TEXT("新增物品定义"))];
    for(const auto& I:D.Items)
    {
        TSharedPtr<SVerticalBox> B;const FName Id=I.Id;
        UnitsBox->AddSlot().AutoHeight().Padding(3)[SNew(SBorder)[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Item,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("物品名称"),I.DisplayName,[this,Id](FString V){Mutate([&](auto& X){for(auto& E:X.Items){if(E.Id==Id){E.DisplayName=V;}}});})];
        const auto EditItem=[this,Id](TFunction<void(FAkUGCRpgItemDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Items){if(E.Id==Id){Change(E);}}});};
        // Stash items may not carry effects, so switching to Stash clears them in the same edit.
        B->AddSlot().AutoHeight()[Choice(TEXT("种类：")+ItemKinds[static_cast<uint8>(I.Kind)],ItemKinds,[EditItem](int32 V){EditItem([V](auto& E){
            E.Kind=static_cast<EAkUGCRpgItemKind>(V);
            if(E.Kind==EAkUGCRpgItemKind::Stash){E.AttackBonus=E.HealthBonus=E.ManaBonus=E.SpeedBonus=0.0;E.UseAbility=NAME_None;}});})];
        if(I.Kind!=EAkUGCRpgItemKind::Stash)
        {
            B->AddSlot().AutoHeight()[NumberField(TEXT("攻击加成"),I.AttackBonus,0,100000,[EditItem](double V){EditItem([V](auto& E){E.AttackBonus=V;});})];
            B->AddSlot().AutoHeight()[NumberField(TEXT("生命上限加成"),I.HealthBonus,0,100000,[EditItem](double V){EditItem([V](auto& E){E.HealthBonus=V;});})];
            B->AddSlot().AutoHeight()[NumberField(TEXT("法力上限加成"),I.ManaBonus,0,100000,[EditItem](double V){EditItem([V](auto& E){E.ManaBonus=V;});})];
            B->AddSlot().AutoHeight()[NumberField(TEXT("移动速度加成"),I.SpeedBonus,0,1000,[EditItem](double V){EditItem([V](auto& E){E.SpeedBonus=V;});})];
            TArray<FName> Uses=Ids(D.Abilities);Uses.Insert(NAME_None,0);
            TArray<FString> UseNames={TEXT("不可使用")};for(int32 U=1;U<Uses.Num();++U){UseNames.Add(Uses[U].ToString());}
            B->AddSlot().AutoHeight()[Choice(TEXT("使用时施放：")+(I.UseAbility.IsNone()?FString(TEXT("无")):I.UseAbility.ToString()),UseNames,
                [EditItem,Uses](int32 V){if(Uses.IsValidIndex(V)){const FName Chosen=Uses[V];EditItem([Chosen](auto& E){E.UseAbility=Chosen;});}})];
        }
    }
    UnitsBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Ability,TEXT("新增技能"))];
    for(const auto& A:D.Abilities)
    {
        const FName Id=A.Id;TSharedPtr<SVerticalBox> B;
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgAbilityDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Abilities){if(E.Id==Id){Change(E);}}});};
        UnitsBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("技能 · ")+A.DisplayName+TEXT(" · ")+Id.ToString()))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Ability,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("技能名称"),A.DisplayName,[Edit](FString V){Edit([&V](auto& E){E.DisplayName=V;});})];
        // Self/NoTarget abilities must have range 0, so switching targeting also normalises range.
        B->AddSlot().AutoHeight()[Choice(TEXT("目标：")+AbilityTargets[static_cast<uint8>(A.Target)],AbilityTargets,[Edit](int32 V){Edit([V](auto& E){
            E.Target=static_cast<EAkUGCRpgAbilityTarget>(V);
            const bool bAimed=E.Target==EAkUGCRpgAbilityTarget::Enemy||E.Target==EAkUGCRpgAbilityTarget::Ally;
            E.Range=bAimed?(E.Range>0?E.Range:600.0):0.0;});})];
        if(A.Target==EAkUGCRpgAbilityTarget::Enemy||A.Target==EAkUGCRpgAbilityTarget::Ally)
        {B->AddSlot().AutoHeight()[NumberField(TEXT("施法距离"),A.Range,0,5000,[Edit](double V){Edit([V](auto& E){E.Range=V;});})];}
        B->AddSlot().AutoHeight()[NumberField(TEXT("作用半径（0=单体）"),A.Radius,0,2000,[Edit](double V){Edit([V](auto& E){E.Radius=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("法力消耗"),A.ManaCost,0,100000,[Edit](double V){Edit([V](auto& E){E.ManaCost=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("冷却（秒）"),A.Cooldown,0,600,[Edit](double V){Edit([V](auto& E){E.Cooldown=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("伤害"),A.Damage,0,100000,[Edit](double V){Edit([V](auto& E){E.Damage=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("治疗"),A.Heal,0,100000,[Edit](double V){Edit([V](auto& E){E.Heal=V;});})];
        TArray<FName> Buffs=Ids(D.Buffs);Buffs.Insert(NAME_None,0);
        TArray<FString> BuffNames={TEXT("不附加Buff")};for(int32 I=1;I<Buffs.Num();++I){BuffNames.Add(Buffs[I].ToString());}
        B->AddSlot().AutoHeight()[Choice(TEXT("附加Buff：")+(A.Buff.IsNone()?FString(TEXT("无")):A.Buff.ToString()),BuffNames,[Edit,Buffs](int32 V){if(Buffs.IsValidIndex(V)){const FName Chosen=Buffs[V];Edit([Chosen](auto& E){E.Buff=Chosen;});}})];
    }
    UnitsBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Buff,TEXT("新增Buff"))];
    for(const auto& Buff:D.Buffs)
    {
        const FName Id=Buff.Id;TSharedPtr<SVerticalBox> B;
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgBuffDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Buffs){if(E.Id==Id){Change(E);}}});};
        UnitsBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("Buff · ")+Buff.DisplayName+TEXT(" · ")+Id.ToString()))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Buff,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("Buff名称"),Buff.DisplayName,[Edit](FString V){Edit([&V](auto& E){E.DisplayName=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("持续时间（秒）"),Buff.Duration,0.1,3600,[Edit](double V){Edit([V](auto& E){E.Duration=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("每秒伤害"),Buff.DamagePerSecond,0,10000,[Edit](double V){Edit([V](auto& E){E.DamagePerSecond=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("每秒治疗"),Buff.HealPerSecond,0,10000,[Edit](double V){Edit([V](auto& E){E.HealPerSecond=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("移动速度倍率（0=定身）"),Buff.MoveSpeedMultiplier,0,5,[Edit](double V){Edit([V](auto& E){E.MoveSpeedMultiplier=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("攻击力加成"),Buff.AttackDamageBonus,-100000,100000,[Edit](double V){Edit([V](auto& E){E.AttackDamageBonus=V;});})];
        B->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(Buff.bStun?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
            .OnCheckStateChanged_Lambda([Edit](ECheckBoxState S){Edit([S](auto& E){E.bStun=S==ECheckBoxState::Checked;});})
            [SNew(STextBlock).Text(FText::FromString(TEXT("眩晕（不能移动、攻击、施法）")))]];
    }
}
void SAkUGCRpgCreatorPanel::BuildWorld()
{
    using namespace AkUGCRpgPanelPrivate;WorldBox->ClearChildren();const auto D=Subsystem->GetDocument();
    // Palette beside the canvas: drag a template onto the map (single undo step) or click to place at the origin.
    WorldBox->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(380)
        [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,4,0)[SNew(SBox).WidthOverride(190)[SNew(SAkUGCRpgMapPalette,Subsystem.Get())]]
            +SHorizontalBox::Slot().FillWidth(1.0f)[SNew(SAkUGCRpgMapCanvas,Subsystem.Get())]]];
    // Lobby slots: teams decide alliances, so the section sits right under the map instead of in a tab.
    WorldBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Player,TEXT("新增玩家槽位"))];
    const TCHAR* const ControlNames[]={TEXT("人类"),TEXT("电脑"),TEXT("关闭")};
    for(const auto& P:D.Players)
    {
        const FName Id=P.Id;
        WorldBox->AddSlot().AutoHeight().Padding(3)[SNew(SBorder)[SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Player,Id)]
            +SVerticalBox::Slot().AutoHeight()[SNew(SBorder).BorderBackgroundColor(AkUGCRpgPlayerColorValue(P.Color))
                [SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("槽位 · %s · 队伍 %d · %s · 强度 ×%.2f"),
                    *P.DisplayName,P.Team+1,ControlNames[static_cast<uint8>(P.Control)],P.Handicap)))]]
            +SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("下一队伍")))
                    .OnClicked_Lambda([this,Id,P](){FString E;Status=Subsystem->SetPlayerTeam(Id,(P.Team+1)%AkUGCRpgLimits::MaxTeams,E)?TEXT("队伍已更新。"):E;return FReply::Handled();})]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("切换控制")))
                    .OnClicked_Lambda([this,Id,P](){FString E;const EAkUGCRpgPlayerControl Next=static_cast<EAkUGCRpgPlayerControl>((static_cast<uint8>(P.Control)+1)%3);
                        Status=Subsystem->SetPlayerControl(Id,Next,E)?TEXT("控制方已更新；关闭的槽位不参与阵营判定。"):E;return FReply::Handled();})]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("删除")))
                    .OnClicked_Lambda([this,Id](){FString E;Status=Subsystem->DeleteElement(EAkUGCRpgAuthorElement::Player,Id,E)?TEXT("已删除玩家槽位，可撤销。"):E;return FReply::Handled();})]]]];
    }
    WorldBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Entity,TEXT("新增单位实例"))];
    for(const auto& E:D.Entities)
    {
        const FName Id=E.Id;TSharedPtr<SVerticalBox> B;
        WorldBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("单位实例 · ")+Id.ToString()))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Entity,Id)];
        B->AddSlot().AutoHeight()[Reference(E.UnitId,Ids(D.Units),[this,Id](FName V){Mutate([&](auto& X){for(auto& U:X.Entities){if(U.Id==Id){U.UnitId=V;}}});})];
        // Ownership decides the unit's side; clearing it falls back to the unit definition's faction.
        TArray<FName> Owners;Owners.Add(NAME_None);for(const auto& P:D.Players){Owners.Add(P.Id);}
        TArray<FString> OwnerLabels{TEXT("无归属（按单位阵营）")};for(const auto& P:D.Players){OwnerLabels.Add(P.Id.ToString());}
        B->AddSlot().AutoHeight()[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(0.45f)[SNew(STextBlock).Text(FText::FromString(TEXT("归属槽位")))]
            +SHorizontalBox::Slot().FillWidth(0.55f)[Choice(E.Owner.IsNone()?OwnerLabels[0]:E.Owner.ToString(),OwnerLabels,
                [this,Id,Owners](int32 Index){if(!Owners.IsValidIndex(Index)){return;}FString E2;
                    Status=Subsystem->SetEntityOwner(Id,Owners[Index],E2)?TEXT("归属已更新：同队互为友方。"):E2;})]];
        for(int32 Axis=0;Axis<3;++Axis)
        { B->AddSlot().AutoHeight()[NumberField(FString::Printf(TEXT("位置 %c（厘米）"),TEXT('X')+Axis),E.Location[Axis],-100000,100000,[this,Id,Axis](double V){Mutate([&](auto& X){for(auto& U:X.Entities){if(U.Id==Id){U.Location[Axis]=V;}}});})]; }
    }
    WorldBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Region,TEXT("新增区域"))];
    for(const auto& R:D.Regions)
    {
        const FName Id=R.Id;TSharedPtr<SVerticalBox> B;
        WorldBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("区域 · ")+Id.ToString()))].BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Region,Id)];
        for(int32 Axis=0;Axis<3;++Axis)
        {
            B->AddSlot().AutoHeight()[NumberField(FString::Printf(TEXT("中心 %c"),TEXT('X')+Axis),R.Center[Axis],-100000,100000,[this,Id,Axis](double V){Mutate([&](auto& X){for(auto& U:X.Regions){if(U.Id==Id){U.Center[Axis]=V;}}});})];
            B->AddSlot().AutoHeight()[NumberField(FString::Printf(TEXT("半尺寸 %c"),TEXT('X')+Axis),R.Extent[Axis],1,100000,[this,Id,Axis](double V){Mutate([&](auto& X){for(auto& U:X.Regions){if(U.Id==Id){U.Extent[Axis]=V;}}});})];
        }
    }
    WorldBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Variable,TEXT("新增变量"))];
    for(const auto& V:D.Variables)
    {
        const FName Id=V.Id;TSharedPtr<SVerticalBox> B;
        WorldBox->AddSlot().AutoHeight().Padding(3)[SNew(SBorder)[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Variable,Id)];
        B->AddSlot().AutoHeight()[NumberField(TEXT("整数初始值"),V.InitialValue,-1000000,1000000,[this,Id](double Value){Mutate([&](auto& X){for(auto& U:X.Variables){if(U.Id==Id){U.InitialValue=static_cast<int32>(Value);}}});})];
        // 0 keeps a plain scalar; any other value declares a fixed-size array whose elements all start at the initial value.
        B->AddSlot().AutoHeight()[NumberField(TEXT("数组容量（0=普通变量）"),V.ArraySize,0,AkUGCRpgLimits::MaxArraySize,[this,Id](double Value){Mutate([&](auto& X){for(auto& U:X.Variables){if(U.Id==Id){U.ArraySize=FMath::RoundToInt(Value);}}});})];
    }
}
void SAkUGCRpgCreatorPanel::BuildHeightmap()
{
    using namespace AkUGCRpgPanelPrivate;
    if(!HeightmapBox){return;}
    HeightmapBox->ClearChildren();const auto D=Subsystem->GetDocument();
    HeightmapBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("高度图是等距格网，节点高度决定地表，单位会站到上面并沿可走格网用 A* 绕开水面和陡坡。格网内勾选水面的单元会阻挡地面单位；相邻节点落差超过 120 厘米的地方也不可通行。刷子以圆形衰减修改节点高度，圆心是你填的中心点。")))];

    if(!AkUGCRpgHasHeightmap(D))
    {
        HeightmapBox->AddSlot().AutoHeight().Padding(4)[SNew(SButton).Text(FText::FromString(TEXT("创建 16×16 高度图（200 厘米格）")))
            .OnClicked_Lambda([this](){Mutate([](auto& X){AkUGCRpgInitHeightmap(X,16,16,200.0,FVector2D(-1500.0,-1500.0));});return FReply::Handled();})];
        HeightmapBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("当前文档没有高度图，地表由地形块拼出来。创建后格网原点在 (-1500,-1500) 厘米。")))]; 
        return;
    }

    const FAkUGCRpgHeightmap& Map=D.Heightmap;
    HeightmapBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(FString::Printf(
        TEXT("格网：%d × %d，格宽 %.0f 厘米，原点 (%.0f, %.0f)"),Map.Columns,Map.Rows,Map.CellSize,Map.Origin.X,Map.Origin.Y)))];
    int32 Water=0,Blended=0;
    for(int32 Row=0;Row<Map.Rows;++Row)
    {
        for(int32 Column=0;Column<Map.Columns;++Column)
        {
            if(AkUGCRpgSurfaceAt(D,AkUGCRpgHeightmapCellCenter(Map,Column,Row))==EAkUGCRpgTerrainKind::Water){++Water;}
            EAkUGCRpgTerrainKind Floor,Overlay;int32 Blend;
            AkUGCRpgHeightmapCellLayer(Map,Column,Row,Floor,Overlay,Blend);
            if(Blend>0){++Blended;}
        }
    }
    HeightmapBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("水面单元：%d"),Water)))];
    FString PaletteText=TEXT("调色板：未启用（每格只有一种地面纹理）");
    if(AkUGCRpgHeightmapHasLayers(Map))
    {
        TArray<FString> Names;
        for(const EAkUGCRpgTerrainKind Kind:Map.Palette){Names.Add(TerrainKinds[static_cast<uint8>(Kind)]);}
        PaletteText=FString::Printf(TEXT("调色板：%s；混合单元：%d"),*FString::Join(Names,TEXT("、")),Blended);
    }
    HeightmapBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(PaletteText))];

    const TArray<FString> Brushes{TEXT("抬高"),TEXT("降低"),TEXT("平整"),TEXT("上色")};
    const auto Apply=[this](EAkUGCRpgTerrainBrush Brush,double Radius,double Strength,int32 Surface){
        Mutate([this,Brush,Radius,Strength,Surface](auto& X){
            AkUGCRpgApplyTerrainBrush(X,FVector2D(BrushCenterX,BrushCenterY),Radius,Strength,Brush,static_cast<EAkUGCRpgTerrainKind>(Surface));});};
    const auto PaintLayer=[this](bool bErase){
        Mutate([this,bErase](auto& X){
            AkUGCRpgPaintTerrainLayer(X,FVector2D(BrushCenterX,BrushCenterY),BrushRadius,
                static_cast<EAkUGCRpgTerrainKind>(BrushSurface),BrushOpacity,bErase);});};
    HeightmapBox->AddSlot().AutoHeight()[NumberField(TEXT("中心 X（厘米）"),BrushCenterX,-10000,10000,[this](double V){BrushCenterX=V;})];
    HeightmapBox->AddSlot().AutoHeight()[NumberField(TEXT("中心 Y（厘米）"),BrushCenterY,-10000,10000,[this](double V){BrushCenterY=V;})];
    HeightmapBox->AddSlot().AutoHeight()[NumberField(TEXT("半径（厘米）"),BrushRadius,AkUGCRpgLimits::MinHeightmapCellSize,6000,[this](double V){BrushRadius=V;})];
    HeightmapBox->AddSlot().AutoHeight()[NumberField(TEXT("强度（厘米）"),BrushStrength,1,AkUGCRpgLimits::MaxTerrainHeight,[this](double V){BrushStrength=V;})];
    HeightmapBox->AddSlot().AutoHeight()[Choice(TEXT("表面：")+TerrainKinds[BrushSurface],TerrainKinds,[this](int32 V){BrushSurface=V;})];
    HeightmapBox->AddSlot().AutoHeight()[NumberField(TEXT("纹理笔刷不透明度（1..255）"),BrushOpacity,1,255,[this](double V){BrushOpacity=FMath::Clamp(FMath::RoundToInt(V),1,255);})];
    HeightmapBox->AddSlot().AutoHeight().Padding(2)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("抬高"))).OnClicked_Lambda([this,Apply](){Apply(EAkUGCRpgTerrainBrush::Raise,BrushRadius,BrushStrength,BrushSurface);return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("降低"))).OnClicked_Lambda([this,Apply](){Apply(EAkUGCRpgTerrainBrush::Lower,BrushRadius,BrushStrength,BrushSurface);return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("平整"))).OnClicked_Lambda([this,Apply](){Apply(EAkUGCRpgTerrainBrush::Flatten,BrushRadius,0.0,BrushSurface);return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("上色"))).OnClicked_Lambda([this,Apply](){Apply(EAkUGCRpgTerrainBrush::Paint,BrushRadius,0.0,BrushSurface);return FReply::Handled();})]
    ];
    HeightmapBox->AddSlot().AutoHeight().Padding(2)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("混合纹理"))).OnClicked_Lambda([this,PaintLayer](){PaintLayer(false);return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("擦除纹理"))).OnClicked_Lambda([this,PaintLayer](){PaintLayer(true);return FReply::Handled();})]
    ];
}
void SAkUGCRpgCreatorPanel::BuildTerrain()
{
    using namespace AkUGCRpgPanelPrivate;TerrainBox->ClearChildren();const auto D=Subsystem->GetDocument();
    TerrainBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("地形块的 Z 是顶面高度，块体向下延伸厚度；勾选阻挡的平台和装饰物会挡住单位直线移动（水平 2D 判定，单位沿墙绕行）。几何体由引擎基础体按类型预设材质生成，文档里只保存类型，不保存资产路径。")))];

    TerrainBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Terrain,TEXT("新增地形块"))];
    for(const auto& T:D.Terrain)
    {
        const FName Id=T.Id;TSharedPtr<SVerticalBox> B;
        TerrainBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("地形块 · ")+Id.ToString()))].BodyContent()[SAssignNew(B,SVerticalBox)]];
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgTerrainPatch&)> Change){Mutate([&](auto& X){for(auto& U:X.Terrain){if(U.Id==Id){Change(U);}}});};
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Terrain,Id)];
        B->AddSlot().AutoHeight()[Choice(TEXT("类型：")+TerrainKinds[static_cast<uint8>(T.Kind)],TerrainKinds,[Edit](int32 V){Edit([V](auto& E){E.Kind=static_cast<EAkUGCRpgTerrainKind>(V);});})];
        for(int32 Axis=0;Axis<2;++Axis)
        { B->AddSlot().AutoHeight()[NumberField(FString::Printf(TEXT("中心 %c（厘米）"),TEXT('X')+Axis),T.Center[Axis],-AkUGCRpgLimits::MaxTerrainHalfExtent,AkUGCRpgLimits::MaxTerrainHalfExtent,[Edit,Axis](double V){Edit([V,Axis](auto& E){E.Center[Axis]=V;});})]; }
        B->AddSlot().AutoHeight()[NumberField(TEXT("顶面高度 Z（厘米）"),T.Center.Z,-AkUGCRpgLimits::MaxTerrainHeight,AkUGCRpgLimits::MaxTerrainHeight,[Edit](double V){Edit([V](auto& E){E.Center.Z=V;});})];
        for(int32 Axis=0;Axis<2;++Axis)
        { B->AddSlot().AutoHeight()[NumberField(FString::Printf(TEXT("半宽 %c（厘米）"),TEXT('X')+Axis),T.Extent[Axis],AkUGCRpgLimits::MinTerrainHalfExtent,AkUGCRpgLimits::MaxTerrainHalfExtent,[Edit,Axis](double V){Edit([V,Axis](auto& E){E.Extent[Axis]=V;});})]; }
        B->AddSlot().AutoHeight()[NumberField(TEXT("厚度（厘米）"),T.Extent.Z,AkUGCRpgLimits::MinTerrainThickness,AkUGCRpgLimits::MaxTerrainThickness,[Edit](double V){Edit([V](auto& E){E.Extent.Z=V;});})];
        B->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(T.bBlocking?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
            .OnCheckStateChanged_Lambda([Edit](ECheckBoxState S){Edit([S](auto& E){E.bBlocking=S==ECheckBoxState::Checked;});})
            [SNew(STextBlock).Text(FText::FromString(TEXT("阻挡通行（悬崖/水面）")))]];
    }

    TerrainBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Doodad,TEXT("新增装饰物"))];
    for(const auto& P:D.Doodads)
    {
        const FName Id=P.Id;TSharedPtr<SVerticalBox> B;
        TerrainBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(DoodadKinds[static_cast<uint8>(P.Kind)]+TEXT(" · ")+Id.ToString()))].BodyContent()[SAssignNew(B,SVerticalBox)]];
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgDoodadDefinition&)> Change){Mutate([&](auto& X){for(auto& U:X.Doodads){if(U.Id==Id){Change(U);}}});};
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Doodad,Id)];
        B->AddSlot().AutoHeight()[Choice(TEXT("类型：")+DoodadKinds[static_cast<uint8>(P.Kind)],DoodadKinds,[Edit](int32 V){Edit([V](auto& E){E.Kind=static_cast<EAkUGCRpgDoodadKind>(V);});})];
        for(int32 Axis=0;Axis<3;++Axis)
        { B->AddSlot().AutoHeight()[NumberField(FString::Printf(TEXT("位置 %c（厘米）"),TEXT('X')+Axis),P.Location[Axis],
            Axis==2?-AkUGCRpgLimits::MaxDoodadHeight:-5000.0,Axis==2?AkUGCRpgLimits::MaxDoodadHeight:5000.0,[Edit,Axis](double V){Edit([V,Axis](auto& E){E.Location[Axis]=V;});})]; }
        B->AddSlot().AutoHeight()[NumberField(TEXT("朝向（度）"),P.Yaw,-180,180,[Edit](double V){Edit([V](auto& E){E.Yaw=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("缩放"),P.Scale,AkUGCRpgLimits::MinDoodadScale,AkUGCRpgLimits::MaxDoodadScale,[Edit](double V){Edit([V](auto& E){E.Scale=V;});})];
        B->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(P.bBlocking?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
            .OnCheckStateChanged_Lambda([Edit](ECheckBoxState S){Edit([S](auto& E){E.bBlocking=S==ECheckBoxState::Checked;});})
            [SNew(STextBlock).Text(FText::FromString(TEXT("阻挡通行")))]];
        B->AddSlot().AutoHeight()[NumberField(TEXT("生命（0=不可破坏）"),P.Health,0,AkUGCRpgLimits::MaxDoodadHealth,[Edit](double V){Edit([V](auto& E){E.Health=static_cast<int32>(V);});})];
        if(P.Health>0)
        {
            TArray<FName> YieldIds=Ids(D.Items);YieldIds.Insert(NAME_None,0);
            const auto SetYield=[Edit](FName V){Edit([V](auto& E){E.YieldItem=V;if(V.IsNone()){E.YieldCount=1;}});};
            B->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("被摧毁后掉落（地面物品，走近自动拾取）：")))];
            B->AddSlot().AutoHeight()[Reference(P.YieldItem,YieldIds,SetYield)];
            B->AddSlot().AutoHeight()[NumberField(TEXT("掉落数量"),P.YieldCount,1,AkUGCRpgLimits::MaxDoodadYield,[Edit](double V){Edit([V](auto& E){E.YieldCount=static_cast<int32>(V);});})];
        }
    }
}
TArray<FName> SAkUGCRpgCreatorPanel::EventReferences(EAkUGCRpgEventType Type) const{
    using namespace AkUGCRpgPanelPrivate;const auto& D=Subsystem->GetDocument();
    switch(Type){case EAkUGCRpgEventType::Interact:return Ids(D.Entities);case EAkUGCRpgEventType::UnitKilled:return Ids(D.Units);case EAkUGCRpgEventType::RegionEnter:return Ids(D.Regions);
        case EAkUGCRpgEventType::AbilityCast:return Ids(D.Abilities);case EAkUGCRpgEventType::ItemPickedUp:return Ids(D.Items);
        case EAkUGCRpgEventType::QuestAccepted:case EAkUGCRpgEventType::QuestCompleted:return Ids(D.Quests);
        case EAkUGCRpgEventType::DoodadDestroyed:return Ids(D.Doodads);case EAkUGCRpgEventType::DialogButtonClicked:return DialogButtonIdsOf(D);default:return {};}}
void SAkUGCRpgCreatorPanel::SetEvent(FName Id,EAkUGCRpgEventType Type)
{
    const auto Refs=EventReferences(Type);FString E;
    if(Type!=EAkUGCRpgEventType::GameStart&&Type!=EAkUGCRpgEventType::Timer&&Type!=EAkUGCRpgEventType::Function&&Refs.IsEmpty()){Status=TEXT("请先创建该事件需要的引用对象。");return;}
    Status=Subsystem->SetTriggerEvent(Id,Type,Refs.IsEmpty()?NAME_None:Refs[0],E)?TEXT("事件类型已更新，请选择具体引用。"):E;
}
void SAkUGCRpgCreatorPanel::BuildTriggers()
{
    using namespace AkUGCRpgPanelPrivate;TriggersBox->ClearChildren();const auto D=Subsystem->GetDocument();
    TriggersBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Trigger,TEXT("新增触发器"))];
    for(const auto& T:D.Triggers)
    {
        const FName Id=T.Id;TSharedPtr<SVerticalBox> B;
        TriggersBox->AddSlot().AutoHeight().Padding(4)[SNew(SExpandableArea).InitiallyCollapsed(CollapsedTriggers.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){CollapsedTriggers.Remove(Id);}else{CollapsedTriggers.Add(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(T.DisplayName+TEXT(" · ")+Id.ToString()))].BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Trigger,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("触发器名称"),T.DisplayName,[this,Id](FString V){Mutate([&](auto& X){for(auto& U:X.Triggers){if(U.Id==Id){U.DisplayName=V;}}});})];
        B->AddSlot().AutoHeight()[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth()[SNew(SCheckBox).IsChecked(T.bEnabled?ECheckBoxState::Checked:ECheckBoxState::Unchecked).OnCheckStateChanged_Lambda([this,Id](ECheckBoxState S){Mutate([&](auto& X){for(auto& U:X.Triggers){if(U.Id==Id){U.bEnabled=S==ECheckBoxState::Checked;}}});})[SNew(STextBlock).Text(FText::FromString(TEXT("启用触发器")))]]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("触发器上移"))).OnClicked_Lambda([this,Id](){FString E;Subsystem->MoveTrigger(Id,-1,E);Status=E;return FReply::Handled();})]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("触发器下移"))).OnClicked_Lambda([this,Id](){FString E;Subsystem->MoveTrigger(Id,1,E);Status=E;return FReply::Handled();})]
        ];
        B->AddSlot().AutoHeight()[Choice(TEXT("事件：")+Events[static_cast<uint8>(T.Event)],Events,[this,Id](int32 V){SetEvent(Id,static_cast<EAkUGCRpgEventType>(V));})];
        if(T.Event==EAkUGCRpgEventType::Timer)
        {
            B->AddSlot().AutoHeight()[NumberField(TEXT("计时周期（游戏秒）"),T.TimerPeriodSeconds,AkUGCRpgLimits::MinTimerPeriod,AkUGCRpgLimits::MaxTimerPeriod,[this,Id](double V){Mutate([&](auto& D){for(auto& U:D.Triggers){if(U.Id==Id){U.TimerPeriodSeconds=V;}}});})];
            B->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(T.bTimerRepeating?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                .OnCheckStateChanged_Lambda([this,Id](ECheckBoxState S){Mutate([&](auto& D){for(auto& U:D.Triggers){if(U.Id==Id){U.bTimerRepeating=S==ECheckBoxState::Checked;}}});})
                [SNew(STextBlock).Text(FText::FromString(TEXT("重复计时（不勾选只触发一次）")))]];
        }
        else if(T.Event!=EAkUGCRpgEventType::GameStart&&T.Event!=EAkUGCRpgEventType::Function){const auto Event=T.Event;B->AddSlot().AutoHeight()[Reference(T.EventKey,EventReferences(Event),[this,Id,Event](FName Key){FString E;Subsystem->SetTriggerEvent(Id,Event,Key,E);Status=E;})];}
        // Locals live only while this trigger runs, so they are the natural scratch space for loops and functions.
        {
            const auto EditTrigger=[this,Id](TFunction<void(FAkUGCRpgTriggerDefinition&)> Edit){
                Mutate([&](auto& Doc){for(auto& U:Doc.Triggers){if(U.Id==Id){Edit(U);}}});};
            B->AddSlot().AutoHeight().Padding(6,4,0,0)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
                TEXT("局部变量：每次运行这个触发器都会重新创建，运行结束即消失；适合循环下标和临时计算。数组局部变量同样按容量展开。增量随机等不会写回文档。")) )];
            for(int32 L=0;L<T.Locals.Num();++L)
            {
                const auto Local=T.Locals[L];
                const auto EditLocal=[EditTrigger,L](TFunction<void(FAkUGCRpgVariableDefinition&)> Edit){
                    EditTrigger([L,&Edit](FAkUGCRpgTriggerDefinition& U){if(U.Locals.IsValidIndex(L)){Edit(U.Locals[L]);}});};
                TSharedPtr<SVerticalBox> LocalRow;
                B->AddSlot().AutoHeight().Padding(12,2,0,2)[SNew(SBorder)[SAssignNew(LocalRow,SVerticalBox)]];
                LocalRow->AddSlot().AutoHeight()[SNew(SHorizontalBox)
                    +SHorizontalBox::Slot().FillWidth(0.6f)[SNew(STextBlock).Text(FText::FromString(TEXT("局部变量 · ")+Local.Id.ToString()))]
                    +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("删除局部变量"))).OnClicked_Lambda([EditTrigger,L](){
                        EditTrigger([L](FAkUGCRpgTriggerDefinition& U){if(U.Parameters.Num()>0&&U.Locals.IsValidIndex(L)){
                            // Removing a parameter local also removes its parameter slot, keeping arity honest.
                            U.Parameters.Remove(U.Locals[L].Id);}
                            if(U.Locals.IsValidIndex(L)){U.Locals.RemoveAt(L);}});
                        return FReply::Handled();})]];
                LocalRow->AddSlot().AutoHeight()[NumberField(TEXT("初始值"),Local.InitialValue,-1000000,1000000,[EditLocal](double V){EditLocal([V](FAkUGCRpgVariableDefinition& E){E.InitialValue=FMath::RoundToInt(V);});})];
                LocalRow->AddSlot().AutoHeight()[NumberField(TEXT("数组容量（0=普通）"),Local.ArraySize,0,AkUGCRpgLimits::MaxArraySize,[EditLocal](double V){EditLocal([V](FAkUGCRpgVariableDefinition& E){E.ArraySize=FMath::RoundToInt(V);});})];
            }
            if(T.Locals.Num()<AkUGCRpgLimits::MaxLocalsPerTrigger)
            {
                B->AddSlot().AutoHeight().Padding(12,2,0,2)[SNew(SButton).Text(FText::FromString(TEXT("新增局部变量"))).OnClicked_Lambda([this,Id](){
                    FName Local;FString E;Status=Subsystem->AddLocalVariable(Id,Local,E)?TEXT("已新增局部变量。"):E;return FReply::Handled();})];
            }
            if(T.Event==EAkUGCRpgEventType::Function)
            {
                B->AddSlot().AutoHeight().Padding(6,4,0,0)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
                    TEXT("函数参数：按顺序绑定到下面声明的标量局部变量。运行函数动作必须传入同样数量的实参。")) )];
                for(int32 P=0;P<T.Parameters.Num();++P)
                {
                    const FName Parameter=T.Parameters[P];
                    B->AddSlot().AutoHeight().Padding(12,2,0,2)[SNew(SHorizontalBox)
                        +SHorizontalBox::Slot().FillWidth(0.7f)[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("参数 %d：%s"),P+1,*Parameter.ToString())))]
                        +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("删除参数"))).OnClicked_Lambda([EditTrigger,P](){
                            EditTrigger([P](FAkUGCRpgTriggerDefinition& U){if(U.Parameters.IsValidIndex(P)){U.Parameters.RemoveAt(P);}});
                            return FReply::Handled();})]];
                }
                if(T.Parameters.Num()<AkUGCRpgLimits::MaxFunctionParameters)
                {
                    TArray<FName> Candidates;
                    for(const auto& Local:T.Locals){if(Local.ArraySize==0&&!T.Parameters.Contains(Local.Id)){Candidates.Add(Local.Id);}}
                    if(Candidates.IsEmpty())
                    {B->AddSlot().AutoHeight().Padding(12,2,0,2)[SNew(STextBlock).Text(FText::FromString(TEXT("先新增一个普通（非数组）局部变量，再把它设为参数。"))) ];}
                    else
                    {B->AddSlot().AutoHeight().Padding(12,2,0,2)[Reference(NAME_None,Candidates,[EditTrigger](FName V){
                        EditTrigger([V](FAkUGCRpgTriggerDefinition& U){U.Parameters.Add(V);});})];}
                }
            }
        }
        B->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("新增条件"))).OnClicked_Lambda([this,Id](){FString E;Subsystem->AddCondition(Id,E);Status=E;return FReply::Handled();})];
        for(int32 I=0;I<T.Conditions.Num();++I)
        {
            const auto C=T.Conditions[I];TSharedPtr<SVerticalBox> Row;
            B->AddSlot().AutoHeight().Padding(3)[SNew(SBorder)[SAssignNew(Row,SVerticalBox)]];
            const auto EditCondition=[this,Id,I](TFunction<void(FAkUGCRpgCondition&)> Edit){Mutate([&](auto& X){for(auto& U:X.Triggers){if(U.Id==Id&&U.Conditions.IsValidIndex(I)){Edit(U.Conditions[I]);}}});};
            Row->AddSlot().AutoHeight()[ConditionEditor(C,FAkUGCRpgDocumentCodec::HasTriggeringUnit(T.Event),EditCondition)];
            Row->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("删除条件"))).OnClicked_Lambda([this,Id,I](){FString E;Subsystem->DeleteCondition(Id,I,E);Status=E;return FReply::Handled();})];
        }
        B->AddSlot().AutoHeight()[Choice(TEXT("新增动作（如果/重复/遍历会自动配对“结束”）"),Actions,[this,Id](int32 Type){FString E;Subsystem->AddAction(Id,static_cast<EAkUGCRpgActionType>(Type),E);Status=E;})];
        TArray<int32> Match;
        const bool bBalanced=FAkUGCRpgDocumentCodec::MatchBlocks(T.Actions,Match);
        int32 Depth=0;int32 PickedDepth=0;TArray<bool> OpenedPick;
        for(int32 I=0;I<T.Actions.Num();++I)
        {
            const auto A=T.Actions[I];TSharedPtr<SVerticalBox> Row;
            const bool bCloser=A.Type==EAkUGCRpgActionType::Else||A.Type==EAkUGCRpgActionType::End;
            if(A.Type==EAkUGCRpgActionType::End&&!OpenedPick.IsEmpty()){PickedDepth-=OpenedPick.Pop()?1:0;}
            const int32 Indent=FMath::Max(0,Depth-(bCloser?1:0));
            B->AddSlot().AutoHeight().Padding(3+24*Indent,3,3,3)[SNew(SBorder)[SAssignNew(Row,SVerticalBox)]];
            Row->AddSlot().AutoHeight()[Choice(TEXT("动作：")+Actions[static_cast<uint8>(A.Type)],Actions,[this,Id,I](int32 V){FString E;Subsystem->SetActionType(Id,I,static_cast<EAkUGCRpgActionType>(V),E);Status=E;})];
            const bool bTriggering=FAkUGCRpgDocumentCodec::HasTriggeringUnit(T.Event)||PickedDepth>0;
            if(FAkUGCRpgDocumentCodec::IsBlockOpener(A.Type))
            {++Depth;const bool bPick=FAkUGCRpgDocumentCodec::IsUnitLoop(A.Type);OpenedPick.Push(bPick);PickedDepth+=bPick?1:0;}
            else if(A.Type==EAkUGCRpgActionType::End){Depth=FMath::Max(0,Depth-1);}
            const auto EditAction=[this,Id,I](TFunction<void(FAkUGCRpgAction&)> Edit){Mutate([&](auto& X){for(auto& U:X.Triggers){if(U.Id==Id&&U.Actions.IsValidIndex(I)){Edit(U.Actions[I]);}}});};
            const auto SetKey=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Key=V;});};
            if(bCloser){}
            else if(A.Type==EAkUGCRpgActionType::If)
            {Row->AddSlot().AutoHeight()[ConditionEditor(A.Condition,bTriggering,[EditAction](TFunction<void(FAkUGCRpgCondition&)> Edit){EditAction([&](FAkUGCRpgAction& Out){Edit(Out.Condition);});})];}
            else if(A.Type==EAkUGCRpgActionType::Repeat)
            {
                TArray<FName> Vars=ScalarVariableIds(D);Vars.Insert(NAME_None,0);
                TArray<FString> Names={TEXT("不记录序号")};for(int32 V=1;V<Vars.Num();++V){Names.Add(Vars[V].ToString());}
                Row->AddSlot().AutoHeight()[Choice(TEXT("序号变量：")+(A.Key.IsNone()?FString(TEXT("不记录")):A.Key.ToString()),Names,[Vars,SetKey](int32 V){if(Vars.IsValidIndex(V)){SetKey(Vars[V]);}})];
            }
            else if(A.Type==EAkUGCRpgActionType::ForEachUnitOfType){Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Units),SetKey)];}
            else if(A.Type==EAkUGCRpgActionType::ForEachUnitInRegion){Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Regions),SetKey)];}
            else if(A.Type==EAkUGCRpgActionType::RunFunction)
            {
                TArray<FName> Functions;
                for(const auto& Other:D.Triggers){if(Other.Event==EAkUGCRpgEventType::Function){Functions.Add(Other.Id);}}
                if(Functions.IsEmpty())
                {Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("请先创建事件为“函数”的触发器作为被调用方。"))) ];}
                else
                {
                    // Selecting a callee resizes the argument list to its parameter count.
                    Row->AddSlot().AutoHeight()[Reference(A.Key,Functions,[EditAction,D](FName V){EditAction([V,D](FAkUGCRpgAction& Out){
                        Out.Key=V;
                        const auto* Callee=D.Triggers.FindByPredicate([V](const auto& X){return X.Id==V;});
                        Out.Arguments.SetNum(Callee?Callee->Parameters.Num():0);});})];
                    const auto* Callee=D.Triggers.FindByPredicate([&A](const auto& V){return V.Id==A.Key;});
                    const int32 ParameterCount=Callee?Callee->Parameters.Num():0;
                    for(int32 Argument=0;Argument<A.Arguments.Num();++Argument)
                    {
                        const auto Expression=A.Arguments[Argument];
                        Row->AddSlot().AutoHeight()[ExpressionEditor(FString::Printf(TEXT("实参 %d"),Argument+1),Expression,bTriggering,
                            [EditAction,Argument](const FAkUGCRpgExpression& X){EditAction([X,Argument](FAkUGCRpgAction& Out){if(Out.Arguments.IsValidIndex(Argument)){Out.Arguments[Argument]=X;}});})];
                    }
                    if(A.Arguments.Num()!=ParameterCount)
                    {Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(FString::Printf(
                        TEXT("实参 %d 个，函数参数 %d 个：重新选择一次函数即可补齐或裁剪实参。"),A.Arguments.Num(),ParameterCount)))];}
                }
            }
            else if(A.Type==EAkUGCRpgActionType::RunTrigger)
            {
                Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Triggers),SetKey)];
                Row->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(A.Amount==1?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                    .OnCheckStateChanged_Lambda([EditAction](ECheckBoxState S){EditAction([S](FAkUGCRpgAction& Out){Out.Amount=S==ECheckBoxState::Checked?1:0;});})
                    [SNew(STextBlock).Text(FText::FromString(TEXT("先检查目标触发器的条件")))]];
            }
            else if(A.Type==EAkUGCRpgActionType::PlaySound)
            {
                // Empty target means "play at the triggering unit, or 2D when the event has no unit".
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                TArray<FName> SoundIds;for(const auto& S:D.Sounds){SoundIds.Add(S.Id);}
                if(SoundIds.IsEmpty())
                {Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("请先在“对话与音效”里新增一个音效。"))) ];}
                else
                {
                    Row->AddSlot().AutoHeight()[Reference(A.Key,SoundIds,SetKey)];
                    Row->AddSlot().AutoHeight()[UnitReference(A.Target,bTriggering,SetTarget)];
                }
            }
            else if(A.Type==EAkUGCRpgActionType::CreateUnit)
            {
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Units),SetKey)];
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("出生区域（区域内随机位置）：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Target,Ids(D.Regions),SetTarget)];
            }
            else if(A.Type==EAkUGCRpgActionType::GiveUnitItem||A.Type==EAkUGCRpgActionType::TakeUnitItem)
            {
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                Row->AddSlot().AutoHeight()[UnitReference(A.Key,bTriggering,SetKey)];
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("物品（装备/消耗品；物品栏满时多余的忽略）：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Target,ItemIdsOf(D,false),SetTarget)];
            }
            else if(A.Type==EAkUGCRpgActionType::CreateGroundItem)
            {
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Items),SetKey)];
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("放置区域（区域内随机位置，友方单位走近自动拾取）：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Target,Ids(D.Regions),SetTarget)];
            }
            else if(A.Type==EAkUGCRpgActionType::CastAbility||A.Type==EAkUGCRpgActionType::ApplyBuff||A.Type==EAkUGCRpgActionType::RemoveBuff)
            {
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                const bool bCast=A.Type==EAkUGCRpgActionType::CastAbility;
                Row->AddSlot().AutoHeight()[UnitReference(A.Key,bTriggering,SetKey)];
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(bCast?TEXT("技能（需在单位定义中拥有；自动选择目标，未就绪则跳过）："):TEXT("Buff：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Target,bCast?Ids(D.Abilities):Ids(D.Buffs),SetTarget)];
            }
            else if(A.Type==EAkUGCRpgActionType::OrderMove||A.Type==EAkUGCRpgActionType::OrderAttack||A.Type==EAkUGCRpgActionType::OrderStop)
            {
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                Row->AddSlot().AutoHeight()[UnitReference(A.Key,bTriggering,SetKey)];
                if(A.Type==EAkUGCRpgActionType::OrderMove)
                {
                    TArray<FName> Goals=Ids(D.Regions);Goals.Append(Ids(D.Entities));
                    Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("目的地（区域中心或单位当前位置）：")))];
                    Row->AddSlot().AutoHeight()[Reference(A.Target,Goals,SetTarget)];
                    Row->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(A.Amount==1?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                        .OnCheckStateChanged_Lambda([EditAction](ECheckBoxState S){EditAction([S](FAkUGCRpgAction& Out){Out.Amount=S==ECheckBoxState::Checked?1:0;});})
                        [SNew(STextBlock).Text(FText::FromString(TEXT("攻击移动（有警戒范围的单位途中遇敌会交战，之后继续前进）")))]];
                }
                else if(A.Type==EAkUGCRpgActionType::OrderAttack)
                {
                    Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("攻击目标：")))];
                    Row->AddSlot().AutoHeight()[UnitReference(A.Target,bTriggering&&!A.Key.IsNone(),SetTarget)];
                }
            }
            else if(A.Type==EAkUGCRpgActionType::Message)
            {
                Row->AddSlot().AutoHeight()[TextField(TEXT("消息文本"),A.Text,[EditAction](FString V){EditAction([&V](FAkUGCRpgAction& Out){Out.Text=V;});})];
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("用 {变量标识} 插入变量当前值，例如：金币 {gold}")))];
            }
            else if(A.Type==EAkUGCRpgActionType::AcceptQuest||A.Type==EAkUGCRpgActionType::CompleteQuest||A.Type==EAkUGCRpgActionType::FailQuest)
            {Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Quests),SetKey)];}
            else if(A.Type==EAkUGCRpgActionType::AdvanceObjective)
            {
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("目标（下方的数量就是推进量）：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Key,ObjectiveIdsOf(D),SetKey)];
            }
            else if(A.Type==EAkUGCRpgActionType::DamageDoodad){Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Doodads),SetKey)];}
            else if(A.Type==EAkUGCRpgActionType::ShowDialog||A.Type==EAkUGCRpgActionType::HideDialog){Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Dialogs),SetKey)];}
            else if(A.Type==EAkUGCRpgActionType::SetDialogButtonEnabled)
            {
                const auto SetTarget=[EditAction](FName V){EditAction([V](FAkUGCRpgAction& Out){Out.Target=V;});};
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("对话（切换后按钮列表随之变化）：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Dialogs),SetKey)];
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("按钮：")))];
                Row->AddSlot().AutoHeight()[Reference(A.Target,DialogButtonIdsOf(D,A.Key),SetTarget)];
                Row->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(A.Amount==1?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                    .OnCheckStateChanged_Lambda([EditAction](ECheckBoxState S){EditAction([S](FAkUGCRpgAction& Out){Out.Amount=S==ECheckBoxState::Checked?1:0;});})
                    [SNew(STextBlock).Text(FText::FromString(TEXT("可点击（不勾选则灰化）")))]];
            }
            else if(IsUnitAction(A.Type)){Row->AddSlot().AutoHeight()[UnitReference(A.Key,bTriggering,SetKey)];}
            else if(A.Type==EAkUGCRpgActionType::EnableTrigger||A.Type==EAkUGCRpgActionType::DisableTrigger){Row->AddSlot().AutoHeight()[Reference(A.Key,Ids(D.Triggers),SetKey)];}
            else
            {
                const bool bItem=A.Type==EAkUGCRpgActionType::GiveItem||A.Type==EAkUGCRpgActionType::RemoveItem;
                Row->AddSlot().AutoHeight()[Reference(A.Key,bItem?ItemIdsOf(D,true):Ids(D.Variables),SetKey)];
            }
            if(A.Type==EAkUGCRpgActionType::SetVariable||A.Type==EAkUGCRpgActionType::AddVariable)
            {
                const auto* Variable=D.Variables.FindByPredicate([&A](const auto& V){return V.Id==A.Key;});
                if(Variable&&Variable->ArraySize>0)
                {
                    const int32 Size=Variable->ArraySize;
                    Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(FString::Printf(
                        TEXT("数组元素：容量 %d，写入下标（越界会夹到 0..%d）"),Size,Size-1)))];
                    Row->AddSlot().AutoHeight()[NumberField(TEXT("下标（常量）"),A.Index.Type==EAkUGCRpgOperandType::Variable?0.0:static_cast<double>(A.Index.Value),0,Size-1,
                        [EditAction](double V){EditAction([V](FAkUGCRpgAction& Out){Out.Index.Type=EAkUGCRpgOperandType::Literal;Out.Index.Value=FMath::RoundToInt(V);Out.Index.MaxValue=0;Out.Index.IndexKey=NAME_None;});})];
                    TArray<FName> IndexVariables=ScalarVariableIds(D);IndexVariables.Insert(NAME_None,0);
                    TArray<FString> Names={TEXT("不用变量下标")};for(int32 V=1;V<IndexVariables.Num();++V){Names.Add(IndexVariables[V].ToString());}
                    Row->AddSlot().AutoHeight()[Choice(FString::Printf(TEXT("下标变量：%s"),A.Index.Type==EAkUGCRpgOperandType::Variable?*A.Index.Key.ToString():TEXT("不用")),Names,
                        [EditAction,IndexVariables](int32 V){if(!IndexVariables.IsValidIndex(V)){return;}const FName Key=IndexVariables[V];
                            EditAction([Key](FAkUGCRpgAction& Out){
                                if(Key.IsNone()){Out.Index=FAkUGCRpgOperand();}
                                else{Out.Index=FAkUGCRpgOperand();Out.Index.Type=EAkUGCRpgOperandType::Variable;Out.Index.Key=Key;}});})];
                }
            }
            if(HasAmount(A.Type))
            {
                Row->AddSlot().AutoHeight()[ExpressionEditor(TEXT("数量 / 值"),FullFromLiteral(A.AmountExpression,A.Amount),bTriggering,[EditAction](const FAkUGCRpgExpression& Full){EditAction([&](FAkUGCRpgAction& Out){StoreLiteral(Full,Out.AmountExpression,Out.Amount);});})];
            }
            Row->AddSlot().AutoHeight()[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("动作上移"))).OnClicked_Lambda([this,Id,I](){FString E;Subsystem->MoveAction(Id,I,-1,E);Status=E;return FReply::Handled();})]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("动作下移"))).OnClicked_Lambda([this,Id,I](){FString E;Subsystem->MoveAction(Id,I,1,E);Status=E;return FReply::Handled();})]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("删除动作"))).OnClicked_Lambda([this,Id,I](){FString E;Subsystem->DeleteAction(Id,I,E);Status=E;return FReply::Handled();})]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[Choice(TEXT("在此后插入"),Actions,[this,Id,I](int32 Type){FString E;Subsystem->InsertAction(Id,I+1,static_cast<EAkUGCRpgActionType>(Type),E);Status=E;})]
            ];
        }
        if(!bBalanced){B->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("动作块不配对：请检查“如果/否则/结束”。")))];}
    }
}
void SAkUGCRpgCreatorPanel::BuildQuests()
{
    using namespace AkUGCRpgPanelPrivate;QuestBox->ClearChildren();const auto D=Subsystem->GetDocument();
    QuestBox->AddSlot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("任务只描述目标与文本；何时接受、推进、完成由触发器决定（事件：任务已接受/任务已完成；动作：接受任务/推进任务目标/完成任务/放弃任务）。目标标识全文档唯一，击杀类目标在单位死亡时自动加 1。试玩时右上角显示任务日志。")))];
    QuestBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Quest,TEXT("新增任务"))];
    for(const auto& Q:D.Quests)
    {
        const FName Id=Q.Id;TSharedPtr<SVerticalBox> B;
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgQuestDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Quests){if(E.Id==Id){Change(E);}}});};
        QuestBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("任务 · ")+Q.DisplayName+TEXT(" · ")+Id.ToString()))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Quest,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("任务名称"),Q.DisplayName,[Edit](FString V){Edit([&V](auto& E){E.DisplayName=V;});})];
        B->AddSlot().AutoHeight()[TextField(TEXT("任务说明"),Q.Description,[Edit](FString V){Edit([&V](auto& E){E.Description=V;});})];
        for(int32 ObjectiveIndex=0;ObjectiveIndex<Q.Objectives.Num();++ObjectiveIndex)
        {
            const auto Objective=Q.Objectives[ObjectiveIndex];
            const auto EditObjective=[Edit,ObjectiveIndex](TFunction<void(FAkUGCRpgObjectiveDefinition&)> Change){
                Edit([&](FAkUGCRpgQuestDefinition& E){if(E.Objectives.IsValidIndex(ObjectiveIndex)){Change(E.Objectives[ObjectiveIndex]);}});};
            TSharedPtr<SVerticalBox> Row;
            B->AddSlot().AutoHeight().Padding(6,3,3,3)[SNew(SBorder)[SAssignNew(Row,SVerticalBox)]];
            Row->AddSlot().AutoHeight()[TextField(TEXT("目标文本（显示在任务日志）"),Objective.Text,[EditObjective](FString V){EditObjective([&V](auto& E){E.Text=V;});})];
            Row->AddSlot().AutoHeight()[TextField(TEXT("目标标识（全文档唯一，自动更新引用）"),Objective.Id.ToString(),[this,Objective](FString V){
                FString E;Status=Subsystem->RenameIdentifier(Objective.Id,FName(*V),E)?TEXT("目标标识和引用已更新。"):E;})];
            // Manual goals keep Target empty; kill goals must point at a registered unit definition.
            Row->AddSlot().AutoHeight()[Choice(TEXT("类型：")+ObjectiveKinds[static_cast<uint8>(Objective.Kind)],ObjectiveKinds,[this,EditObjective](int32 V){
                const auto& Doc=Subsystem->GetDocument();
                EditObjective([V,&Doc](FAkUGCRpgObjectiveDefinition& E){
                    E.Kind=static_cast<EAkUGCRpgObjectiveKind>(V);
                    if(E.Kind==EAkUGCRpgObjectiveKind::Kill){if(E.Target.IsNone()&&!Doc.Units.IsEmpty()){E.Target=Doc.Units[0].Id;}}
                    else{E.Target=NAME_None;}});})];
            if(Objective.Kind==EAkUGCRpgObjectiveKind::Kill)
            {
                Row->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("击杀哪个单位定义：")) )];
                Row->AddSlot().AutoHeight()[Reference(Objective.Target,Ids(D.Units),[EditObjective](FName V){EditObjective([V](auto& E){E.Target=V;});})];
            }
            Row->AddSlot().AutoHeight()[NumberField(TEXT("需要数量（1=单次）"),Objective.Required,1,AkUGCRpgLimits::MaxObjectiveRequired,
                [EditObjective](double V){EditObjective([V](auto& E){E.Required=FMath::RoundToInt(V);});})];
            Row->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("删除目标"))).OnClicked_Lambda([Edit,ObjectiveIndex](){
                Edit([ObjectiveIndex](FAkUGCRpgQuestDefinition& E){if(E.Objectives.IsValidIndex(ObjectiveIndex)){E.Objectives.RemoveAt(ObjectiveIndex);}});
                return FReply::Handled();})];
        }
        if(Q.Objectives.Num()<AkUGCRpgLimits::MaxObjectivesPerQuest)
        {
            B->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("新增目标"))).OnClicked_Lambda([this,Edit](){
                const auto Doc=Subsystem->GetDocument();TSet<FName> Used;
                for(const auto& Other:Doc.Quests){Used.Add(Other.Id);for(const auto& Goal:Other.Objectives){Used.Add(Goal.Id);}}
                FName NewObjective=NAME_None;
                for(int32 I=1;I<1000;++I){const FName Candidate(*FString::Printf(TEXT("goal_%d"),I));if(!Used.Contains(Candidate)){NewObjective=Candidate;break;}}
                FAkUGCRpgObjectiveDefinition Goal;Goal.Id=NewObjective;Goal.Text=TEXT("新目标");
                Edit([Goal](FAkUGCRpgQuestDefinition& E){E.Objectives.Add(Goal);});
                return FReply::Handled();})];
        }
    }
}
void SAkUGCRpgCreatorPanel::BuildDialogs()
{
    using namespace AkUGCRpgPanelPrivate;DialogSection->ClearChildren();const auto D=Subsystem->GetDocument();
    DialogSection->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("对话是作者驱动的面板：触发器用“显示对话/隐藏对话”控制显隐，玩家点按钮会发出“对话框按钮被点击”事件（事件引用填按钮标识）。按钮标识与对话标识全文档唯一，正文里的 {变量} 在显示时替换成当前值。")))];
    DialogSection->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Dialog,TEXT("新增对话"))];
    for(const auto& Dialog:D.Dialogs)
    {
        const FName Id=Dialog.Id;TSharedPtr<SVerticalBox> B;
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgDialogDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Dialogs){if(E.Id==Id){Change(E);}}});};
        DialogSection->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(TEXT("对话 · ")+Dialog.DisplayName+TEXT(" · ")+Id.ToString()))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Dialog,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("面板标题（留空则不显示标题行）"),Dialog.DisplayName,[Edit](FString V){Edit([&V](auto& E){E.DisplayName=V;});})];
        B->AddSlot().AutoHeight()[TextField(TEXT("正文"),Dialog.Message,[Edit](FString V){Edit([&V](auto& E){E.Message=V;});})];
        for(int32 ButtonIndex=0;ButtonIndex<Dialog.Buttons.Num();++ButtonIndex)
        {
            const auto Button=Dialog.Buttons[ButtonIndex];
            const auto EditButton=[Edit,ButtonIndex](TFunction<void(FAkUGCRpgDialogButtonDefinition&)> Change){
                Edit([&](FAkUGCRpgDialogDefinition& E){if(E.Buttons.IsValidIndex(ButtonIndex)){Change(E.Buttons[ButtonIndex]);}});};
            TSharedPtr<SVerticalBox> Row;
            B->AddSlot().AutoHeight().Padding(6,3,3,3)[SNew(SBorder)[SAssignNew(Row,SVerticalBox)]];
            Row->AddSlot().AutoHeight()[TextField(TEXT("按钮文字"),Button.Text,[EditButton](FString V){EditButton([&V](auto& E){E.Text=V;});})];
            Row->AddSlot().AutoHeight()[TextField(TEXT("按钮标识（全文档唯一，自动更新引用）"),Button.Id.ToString(),[this,Button](FString V){
                FString E;Status=Subsystem->RenameIdentifier(Button.Id,FName(*V),E)?TEXT("按钮标识和引用已更新。"):E;})];
            Row->AddSlot().AutoHeight()[SNew(SCheckBox).IsChecked(Button.bEnabled?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                .OnCheckStateChanged_Lambda([EditButton](ECheckBoxState S){EditButton([S](auto& E){E.bEnabled=S==ECheckBoxState::Checked;});})
                [SNew(STextBlock).Text(FText::FromString(TEXT("开局可点击（不勾选则先灰化，等触发器启用）")))]];
            Row->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("删除按钮"))).OnClicked_Lambda([Edit,ButtonIndex](){
                Edit([ButtonIndex](FAkUGCRpgDialogDefinition& E){if(E.Buttons.IsValidIndex(ButtonIndex)){E.Buttons.RemoveAt(ButtonIndex);}});
                return FReply::Handled();})];
        }
        if(Dialog.Buttons.Num()<AkUGCRpgLimits::MaxDialogButtons)
        {
            B->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("新增按钮"))).OnClicked_Lambda([this,Edit](){
                const auto Doc=Subsystem->GetDocument();TSet<FName> Used;
                for(const auto& Other:Doc.Dialogs){Used.Add(Other.Id);for(const auto& Other_Button:Other.Buttons){Used.Add(Other_Button.Id);}}
                FName Fresh=NAME_None;
                for(int32 I=1;I<1000;++I){const FName Candidate(*FString::Printf(TEXT("button_%d"),I));if(!Used.Contains(Candidate)){Fresh=Candidate;break;}}
                FAkUGCRpgDialogButtonDefinition Button;Button.Id=Fresh;Button.Text=TEXT("新按钮");
                Edit([Button](FAkUGCRpgDialogDefinition& E){E.Buttons.Add(Button);});
                return FReply::Handled();})];
        }
    }
}
TSharedRef<SWidget> SAkUGCRpgCreatorPanel::ConditionEditor(const FAkUGCRpgCondition& C,bool bTriggering,TFunction<void(TFunction<void(FAkUGCRpgCondition&)>)> Edit)
{
    using namespace AkUGCRpgPanelPrivate;
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[ExpressionEditor(TEXT("左侧"),FullFromVariable(C.LeftExpression,C.Variable),bTriggering,[Edit](const FAkUGCRpgExpression& Full){Edit([&](FAkUGCRpgCondition& Out){StoreVariable(Full,Out.LeftExpression,Out.Variable);});})]
        +SVerticalBox::Slot().AutoHeight()[Choice(Operators[static_cast<uint8>(C.Operator)],Operators,[Edit](int32 V){Edit([V](FAkUGCRpgCondition& Out){Out.Operator=static_cast<EAkUGCRpgConditionOperator>(V);});})]
        +SVerticalBox::Slot().AutoHeight()[ExpressionEditor(TEXT("右侧"),FullFromLiteral(C.ValueExpression,C.Value),bTriggering,[Edit](const FAkUGCRpgExpression& Full){Edit([&](FAkUGCRpgCondition& Out){StoreLiteral(Full,Out.ValueExpression,Out.Value);});})];
}
void SAkUGCRpgCreatorPanel::RunDebugTrace()
{
    DebugSteps.Reset();DebugCursor=-1;
    if(!Subsystem.IsValid()){DebugStatus=TEXT("作者子系统不可用。");BuildDebug();return;}
    FString Summary,Error;
    if(Subsystem->DebugExampleRun(DebugSteps,Summary,Error)){DebugStatus=Summary;DebugCursor=DebugSteps.Num()-1;}
    else{DebugStatus=Error;}
    BuildDebug();
}
void SAkUGCRpgCreatorPanel::BuildSounds()
{
    using namespace AkUGCRpgPanelPrivate;const auto D=Subsystem->GetDocument();
    DialogSection->AddSlot().AutoHeight().Padding(0,10,0,0)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("音效只登记资源路径（/Game/… 或 /Engine/…），由运行时按需加载：触发器用“播放音效”指定音效和可选目标，没有目标时在触发单位身上播放，事件没有触发单位则按 2D 播放。")))];
    DialogSection->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Sound,TEXT("新增音效"))];
    for(const auto& S:D.Sounds)
    {
        const FName Id=S.Id;TSharedPtr<SVerticalBox> B;
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgSoundDefinition&)> Change){Mutate([&](auto& X){for(auto& E:X.Sounds){if(E.Id==Id){Change(E);}}});};
        DialogSection->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("音效 · %s · ×%.2f · %s"),*S.DisplayName,S.Volume,S.b3D?TEXT("3D"):TEXT("2D"))))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Sound,Id)];
        B->AddSlot().AutoHeight()[TextField(TEXT("别名"),S.DisplayName,[Edit](FString V){Edit([&V](auto& E){E.DisplayName=V;});})];
        B->AddSlot().AutoHeight()[TextField(TEXT("资源路径（如 /Game/Audio/Hit）"),S.AssetPath,[this,Id](FString V){
            FString E;Status=Subsystem->SetSoundAsset(Id,V,E)?TEXT("音效资源路径已更新。"):E;})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("音量"),S.Volume,0.0,1.0,[Edit](double V){Edit([V](auto& E){E.Volume=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("音高"),S.Pitch,AkUGCRpgLimits::MinSoundPitch,AkUGCRpgLimits::MaxSoundPitch,[Edit](double V){Edit([V](auto& E){E.Pitch=V;});})];
        B->AddSlot().AutoHeight()[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SCheckBox).IsChecked(S.b3D?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                .OnCheckStateChanged_Lambda([Edit](ECheckBoxState State){Edit([State](auto& E){E.b3D=State==ECheckBoxState::Checked;});})
                [SNew(STextBlock).Text(FText::FromString(TEXT("3D（按目标位置衰减）")))]]
            +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SCheckBox).IsChecked(S.bLoop?ECheckBoxState::Checked:ECheckBoxState::Unchecked)
                .OnCheckStateChanged_Lambda([Edit](ECheckBoxState State){Edit([State](auto& E){E.bLoop=State==ECheckBoxState::Checked;});})
                [SNew(STextBlock).Text(FText::FromString(TEXT("循环播放")))] ]];
    }
}

void SAkUGCRpgCreatorPanel::BuildUi()
{
    using namespace AkUGCRpgPanelPrivate;
    if(!UiBox){return;}
    UiBox->ClearChildren();
    const auto D=Subsystem->GetDocument();
    UiBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("界面按锚点摆放：锚点钉住屏幕上的一个点，偏移以像素向内推，尺寸是像素大小，超出屏幕时自动拉回可见区域。文本里的 {变量} 会替换成当前值；进度条读取一个标量变量并按满格值取比例，满格值默认100。深度越大越靠上，同一深度按创作顺序。作者改动保存后，Play 里立即生效。")) )];
    UiBox->AddSlot().AutoHeight()[AddButton(EAkUGCRpgAuthorElement::Ui,TEXT("新增界面元素"))];
    for(const auto& Element:D.Ui)
    {
        const FName Id=Element.Id;TSharedPtr<SVerticalBox> B;
        const auto Edit=[this,Id](TFunction<void(FAkUGCRpgUiElement&)> Change)
        {
            Mutate([&](auto& X){for(auto& V:X.Ui){if(V.Id==Id){Change(V);}}});
        };
        const FString Header=FString::Printf(TEXT("%s · %s · %s · 深度%d"),*UiKinds[static_cast<uint8>(Element.Kind)],*Id.ToString(),
            *UiAnchors[static_cast<uint8>(Element.Anchor)],Element.Depth);
        UiBox->AddSlot().AutoHeight().Padding(3)[SNew(SExpandableArea).InitiallyCollapsed(!ExpandedElements.Contains(Id))
            .OnAreaExpansionChanged_Lambda([this,Id](bool Open){if(Open){ExpandedElements.Add(Id);}else{ExpandedElements.Remove(Id);}})
            .HeaderContent()[SNew(STextBlock).Text(FText::FromString(Header))]
            .BodyContent()[SAssignNew(B,SVerticalBox)]];
        B->AddSlot().AutoHeight()[Identity(EAkUGCRpgAuthorElement::Ui,Id)];
        B->AddSlot().AutoHeight()[Choice(TEXT("类型：")+UiKinds[static_cast<uint8>(Element.Kind)],UiKinds,[Edit](int32 V){
            Edit([V](auto& Element){Element.Kind=static_cast<EAkUGCRpgUiElementKind>(V);});})];
        B->AddSlot().AutoHeight()[TextField(TEXT("文本（{变量} 会替换）"),Element.Text,[Edit](FString V){Edit([&V](auto& Element){Element.Text=V;});})];
        B->AddSlot().AutoHeight()[Choice(TEXT("锚点：")+UiAnchors[static_cast<uint8>(Element.Anchor)],UiAnchors,[Edit](int32 V){
            Edit([V](auto& Element){Element.Anchor=static_cast<EAkUGCRpgUiAnchor>(V);});})];
        B->AddSlot().AutoHeight()[Choice(TEXT("颜色：")+UiColors[static_cast<uint8>(Element.Color)],UiColors,[Edit](int32 V){
            Edit([V](auto& Element){Element.Color=static_cast<EAkUGCRpgUiColor>(V);});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("偏移X（像素）"),Element.Offset.X,-AkUGCRpgLimits::MaxUiOffset,AkUGCRpgLimits::MaxUiOffset,
            [Edit](double V){Edit([V](auto& Element){Element.Offset.X=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("偏移Y（像素，向下为正）"),Element.Offset.Y,-AkUGCRpgLimits::MaxUiOffset,AkUGCRpgLimits::MaxUiOffset,
            [Edit](double V){Edit([V](auto& Element){Element.Offset.Y=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("宽度（像素）"),Element.Size.X,AkUGCRpgLimits::MinUiSize,AkUGCRpgLimits::MaxUiSize,
            [Edit](double V){Edit([V](auto& Element){Element.Size.X=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("高度（像素）"),Element.Size.Y,AkUGCRpgLimits::MinUiSize,AkUGCRpgLimits::MaxUiSize,
            [Edit](double V){Edit([V](auto& Element){Element.Size.Y=V;});})];
        B->AddSlot().AutoHeight()[NumberField(TEXT("深度（0-99）"),Element.Depth,0,AkUGCRpgLimits::MaxUiDepth,
            [Edit](double V){Edit([V](auto& Element){Element.Depth=FMath::RoundToInt(V);});})];
        // Only bars carry a binding; the shared validation rejects the fields on every other kind.
        const auto Bind=[this,Id](FName Variable,double MaxValue)
        {
            FString Error;Status=Subsystem->SetUiValueVariable(Id,Variable,MaxValue,Error)?TEXT("进度条绑定已更新。"):Error;
        };
        if(Element.Kind==EAkUGCRpgUiElementKind::Bar)
        {
            B->AddSlot().AutoHeight()[Reference(Element.ValueVariable,ScalarVariableIds(D),
                [Bind,MaxValue=Element.MaxValue](FName Variable){Bind(Variable,MaxValue);})];
            B->AddSlot().AutoHeight()[NumberField(TEXT("满格值"),Element.MaxValue,1.0,1000000.0,
                [Bind,Variable=Element.ValueVariable](double V){Bind(Variable,V);})];
        }
        else
        {
            B->AddSlot().AutoHeight()[Reference(TEXT("改成进度条并绑定变量"),ScalarVariableIds(D),
                [Bind](FName Variable){Bind(Variable,AkUGCRpgLimits::DefaultUiBarMax);})];
        }
    }
}

void SAkUGCRpgCreatorPanel::BuildDebug()
{
    if(!DebugBox){return;}DebugBox->ClearChildren();
    DebugBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("调试器只观察，不改变规则：轨迹在隔离运行时记录，绝不写入文档、撤销栈或PIE。PIE里按F10显示叠加层，控制台执行 RpgDebug 1 开始记录、RpgDebug 0 停止、RpgDebugClear 清空。")) )];
    DebugBox->AddSlot().AutoHeight().Padding(4)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("调试运行（记录轨迹）"))).OnClicked_Lambda([this](){RunDebugTrace();return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("清空轨迹"))).OnClicked_Lambda([this](){DebugSteps.Reset();DebugCursor=-1;DebugStatus=TEXT("已清空轨迹。");BuildDebug();return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("上一步"))).IsEnabled_Lambda([this](){return DebugCursor>0;}).OnClicked_Lambda([this](){--DebugCursor;BuildDebug();return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("下一步"))).IsEnabled_Lambda([this](){return DebugCursor>=0&&DebugCursor+1<DebugSteps.Num();}).OnClicked_Lambda([this](){++DebugCursor;BuildDebug();return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("最近一步"))).IsEnabled_Lambda([this](){return !DebugSteps.IsEmpty();}).OnClicked_Lambda([this](){DebugCursor=DebugSteps.Num()-1;BuildDebug();return FReply::Handled();})]
    ];
    DebugBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this](){return FText::FromString(DebugStatus);})];
    const int32 Total=DebugSteps.Num();
    const FAkUGCRpgDocument Doc=Subsystem.IsValid()?Subsystem->GetDocument():FAkUGCRpgDocument();
    // A bounded window around the cursor keeps a long trace readable without a scroll widget.
    const int32 MaxRows=12;int32 First=0;
    if(Total>MaxRows){First=FMath::Clamp(DebugCursor-MaxRows/2,0,Total-MaxRows);}
    DebugBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(Total>0
        ?FString::Printf(TEXT("轨迹 %d 步；当前第 %d 步（显示 %d-%d）"),Total,DebugCursor+1,First+1,FMath::Min(Total,First+MaxRows))
        :FString(TEXT("还没有轨迹；点“调试运行（记录轨迹）”生成。"))))];
    DebugBox->AddSlot().AutoHeight().Padding(4)[SAssignNew(DebugStepList,SVerticalBox)];
    DebugBox->AddSlot().AutoHeight().Padding(4)[SAssignNew(DebugWatchList,SVerticalBox)];
    for(int32 I=First;I<FMath::Min(Total,First+MaxRows);++I)
    {
        const FAkUGCRpgDebugStep& Step=DebugSteps[I];
        const auto* Trigger=Doc.Triggers.FindByPredicate([&Step](const FAkUGCRpgTriggerDefinition& T){return T.Id==Step.TriggerId;});
        const FString Name=Trigger&&!Trigger->DisplayName.IsEmpty()?Trigger->DisplayName:Step.TriggerId.ToString();
        const FString Line=FString::Printf(TEXT("%s%d. %s  动作#%d %s（层级%d）"),I==DebugCursor?TEXT("▶ "):TEXT("   "),I+1,*Name,
            Step.ActionIndex+1,*FAkUGCRpgDocumentCodec::ActionTypeToString(Step.ActionType),Step.Depth);
        DebugStepList->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Line))];
    }
    if(DebugSteps.IsValidIndex(DebugCursor))
    {
        const FAkUGCRpgDebugStep& Step=DebugSteps[DebugCursor];
        DebugWatchList->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("观察变量（该动作执行前）：")))];
        if(Step.Watch.IsEmpty()){DebugWatchList->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("  无标量变量")))];}
        for(const FAkUGCRpgWatchValue& Watch:Step.Watch)
        {
            DebugWatchList->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("  %s = %d"),*Watch.Id.ToString(),Watch.Value)))];
        }
    }
}

void SAkUGCRpgCreatorPanel::ApplyPackIdentity()
{
    if(!Subsystem.IsValid()){return;}
    FString Error;
    PackStatus=Subsystem->SetPackageIdentity(PackTitle,PackAuthor,PackVersion,Error)?TEXT("地图身份已应用。"):Error;
    BuildPack();
}

void SAkUGCRpgCreatorPanel::BuildPack()
{
    if(!PackBox){return;}
    PackBox->ClearChildren();
    PackBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        TEXT("分发把整张地图打成一个 .rpkg 文件：清单（ID/标题/作者/版本/随包音效资源清单）+ 文档内容哈希。"
             "哈希只覆盖文档，因此改组名或说明不会让已发布的包失效；任何玩法内容改动都会让旧哈希校验失败，"
             "这是防止“改过内容却还叫同一个版本”的唯一闸门。安装库位于 Saved/Rpg/Packs，同名ID覆盖安装。")) )];
    PackBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(
        FString::Printf(TEXT("地图ID：%s"),Subsystem.IsValid()?*Subsystem->GetPackageId():TEXT("（无）"))))];
    PackBox->AddSlot().AutoHeight().Padding(4)[TextField(TEXT("地图标题"),PackTitle,[this](FString V){PackTitle=V;})];
    PackBox->AddSlot().AutoHeight().Padding(4)[TextField(TEXT("作者"),PackAuthor,[this](FString V){PackAuthor=V;})];
    PackBox->AddSlot().AutoHeight().Padding(4)[NumberField(TEXT("版本号"),PackVersion,1,AkUGCRpgPackLimits::MaxVersion,
        [this](double V){PackVersion=FMath::RoundToInt(V);})];
    PackBox->AddSlot().AutoHeight().Padding(4)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("应用身份"))).OnClicked_Lambda([this](){ApplyPackIdentity();return FReply::Handled();})]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("导出地图包"))).OnClicked_Lambda([this]()
        {
            if(!Subsystem.IsValid()){return FReply::Handled();}
            ApplyPackIdentity();
            // File names must survive every platform, so the title only supplies a readable stem.
            FString Stem=PackTitle;
            for(const TCHAR* Bad:{TEXT("/"),TEXT("\\"),TEXT(":"),TEXT("*"),TEXT("?"),TEXT("\""),TEXT("<"),TEXT(">"),TEXT("|")})
            {Stem.ReplaceInline(Bad,TEXT("_"));}
            if(Stem.IsEmpty()){Stem=TEXT("map");}
            FString Out,Error;
            PackStatus=Subsystem->SavePackage(FPaths::ProjectSavedDir()/TEXT("Rpg/Exports")/(Stem+TEXT(".rpkg")),Out,Error)
                ?FString::Printf(TEXT("已导出：%s"),*Out):Error;
            BuildPack();
            return FReply::Handled();
        })]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("安装到本机"))).OnClicked_Lambda([this]()
        {
            if(!Subsystem.IsValid()){return FReply::Handled();}
            FString Out,Error;
            PackStatus=Subsystem->InstallPackage(Out,Error)?FString::Printf(TEXT("已安装：%s"),*Out):Error;
            BuildPack();
            return FReply::Handled();
        })]
        +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("刷新已安装"))).OnClicked_Lambda([this](){PackStatus=TEXT("已刷新安装列表。");BuildPack();return FReply::Handled();})]
    ];
    PackBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this](){return FText::FromString(PackStatus);})];
    PackBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).Text(FText::FromString(TEXT("已安装地图包：")) )];
    PackBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
        Subsystem.IsValid()?Subsystem->DescribeInstalledPackages():FString(TEXT("作者子系统不可用。"))))];
    if(Subsystem.IsValid())
    {
        for(const FAkUGCRpgPackEntry& Entry:Subsystem->ListInstalledPackages())
        {
            const FString Id=Entry.Manifest.PackageId.ToString(EGuidFormats::DigitsWithHyphens).ToLower();
            PackBox->AddSlot().AutoHeight().Padding(4)[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(0.8f)[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%s v%d"),*Entry.Manifest.Title,Entry.Manifest.Version)))]
                +SHorizontalBox::Slot().AutoWidth().Padding(2)[SNew(SButton).Text(FText::FromString(TEXT("卸载"))).OnClicked_Lambda([this,Id]()
                {
                    FString Error;
                    PackStatus=Subsystem.IsValid()&&Subsystem->UninstallPackage(Id,Error)?FString::Printf(TEXT("已卸载 %s。"),*Id):Error;
                    BuildPack();
                    return FReply::Handled();
                })]
            ];
        }
        PackBox->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
            TEXT("试玩已安装的包：PIE命令行加 -RpgPack=<地图ID>，运行端会从 Saved/Rpg/Packs 读取并校验哈希后再加载。")) )];
    }
}
