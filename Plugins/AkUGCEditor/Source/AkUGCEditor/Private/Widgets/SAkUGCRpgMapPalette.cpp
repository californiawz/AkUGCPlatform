#include "Widgets/SAkUGCRpgMapPalette.h"
#include "InputCoreTypes.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<FAkUGCRpgMapDragOp> FAkUGCRpgMapDragOp::New(EAkUGCRpgAuthorElement InKind,FName InTemplateId,const FString& InLabel)
{
    TSharedRef<FAkUGCRpgMapDragOp> Op=MakeShared<FAkUGCRpgMapDragOp>();
    Op->Kind=InKind;Op->TemplateId=InTemplateId;Op->Label=InLabel;
    return Op;
}

TSharedPtr<SWidget> FAkUGCRpgMapDragOp::GetDefaultDecorator() const
{
    // A plain label cursor; the ghost that lands on the map is drawn by the canvas itself.
    return SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(FLinearColor(0.1f,0.28f,0.32f,0.9f)).Padding(4)
        [SNew(STextBlock).Text(FText::FromString(TEXT("放置 · ")+Label))
            .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),10))];
}

void SAkUGCRpgMapPaletteRow::Construct(const FArguments& Args)
{
    Kind=Args._Kind;TemplateId=Args._TemplateId;Label=Args._Label;OnClicked=Args._OnClicked;
    ChildSlot[SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(Args._Tint).Padding(FMargin(4,2))
        .ToolTipText(FText::FromString(TEXT("按住拖到地图上放置；单击放到原点")))
        [SNew(STextBlock).Text(FText::FromString(Label))
            .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),9))]];
}

FReply SAkUGCRpgMapPaletteRow::OnMouseButtonDown(const FGeometry&,const FPointerEvent& E)
{
    if(E.GetEffectingButton()!=EKeys::LeftMouseButton){return FReply::Unhandled();}
    bDragged=false;
    // DetectDrag keeps this row as the press owner: a release without movement still reaches OnMouseButtonUp.
    return FReply::Handled().DetectDrag(SharedThis(this),EKeys::LeftMouseButton);
}

FReply SAkUGCRpgMapPaletteRow::OnDragDetected(const FGeometry&,const FPointerEvent&)
{
    bDragged=true;
    return FReply::Handled().BeginDragDrop(FAkUGCRpgMapDragOp::New(Kind,TemplateId,Label));
}

FReply SAkUGCRpgMapPaletteRow::OnMouseButtonUp(const FGeometry&,const FPointerEvent& E)
{
    if(E.GetEffectingButton()!=EKeys::LeftMouseButton){return FReply::Unhandled();}
    if(OnClicked.IsBound()){OnClicked.Execute();}
    return FReply::Handled();
}

void SAkUGCRpgMapPalette::Construct(const FArguments&,UAkUGCRpgCreatorSubsystem* InSubsystem)
{
    Subsystem=InSubsystem;
    TSharedPtr<SVerticalBox> Box;
    ChildSlot[SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
        .BorderBackgroundColor(FLinearColor(0.03f,0.05f,0.07f,0.9f)).Padding(4)
        [SAssignNew(Box,SVerticalBox)]];
    Box->AddSlot().AutoHeight().Padding(2)[SNew(STextBlock).Text(FText::FromString(TEXT("地图调色板")))
        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"),10))];
    if(!Subsystem.IsValid()){return;}
    const auto D=Subsystem->GetDocument();
    Box->AddSlot().AutoHeight().Padding(2)[SNew(STextBlock)
        .Text(FText::FromString(FString::Printf(TEXT("单位 %d 种 · 拖动放置 / 单击放原点"),D.Units.Num())))
        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),8)).ColorAndOpacity(FLinearColor(0.6f,0.65f,0.7f))];
    for(const auto& U:D.Units)
    {
        Box->AddSlot().AutoHeight().Padding(1)[Row(EAkUGCRpgAuthorElement::Entity,U.Id,FString::Printf(TEXT("单位 · %s"),*U.DisplayName))];
    }
    Box->AddSlot().AutoHeight().Padding(1)[Row(EAkUGCRpgAuthorElement::Region,NAME_None,TEXT("区域 · 6m 方框"))];
    Box->AddSlot().AutoHeight().Padding(2)[SAssignNew(StatusBlock,STextBlock)
        .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),8)).ColorAndOpacity(FLinearColor(1,0.85f,0.4f))];
}

TSharedRef<SWidget> SAkUGCRpgMapPalette::Row(EAkUGCRpgAuthorElement Kind,FName TemplateId,const FString& Label)
{
    const bool bRegion=Kind==EAkUGCRpgAuthorElement::Region;
    const FName UnitId=TemplateId;
    return SNew(SAkUGCRpgMapPaletteRow).Kind(Kind).TemplateId(TemplateId).Label(Label)
        .Tint(bRegion?FLinearColor(0.06f,0.24f,0.24f,0.9f):FLinearColor(0.09f,0.16f,0.2f,0.9f))
        .OnClicked(FSimpleDelegate::CreateLambda([this,Kind,UnitId](){PlaceAtOrigin(Kind,UnitId);}));
}

void SAkUGCRpgMapPalette::PlaceAtOrigin(EAkUGCRpgAuthorElement Kind,FName TemplateId)
{
    if(!Subsystem.IsValid()){return;}
    FString Error;FName Id;
    const bool Ok=Subsystem->PlaceElement(Kind,TemplateId,FVector::ZeroVector,Id,Error);
    // The panel rebuilds this widget from Revision, so the status only reports the outcome of this click.
    if(StatusBlock.IsValid())
    {
        StatusBlock->SetText(FText::FromString(Ok?FString::Printf(TEXT("已在原点放置 %s，可在地图上拖动。"),*Id.ToString()):Error));
    }
}
