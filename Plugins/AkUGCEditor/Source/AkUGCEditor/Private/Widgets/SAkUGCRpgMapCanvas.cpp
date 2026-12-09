#include "Widgets/SAkUGCRpgMapCanvas.h"
#include "Fonts/SlateFontInfo.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "InputCoreTypes.h"
#include "Widgets/Text/STextBlock.h"

void SAkUGCRpgMapCanvas::Construct(const FArguments&,UAkUGCRpgCreatorSubsystem* InSubsystem)
{
    Subsystem=InSubsystem;
    // Semantic label makes this custom-painted authoring surface discoverable without screenshots.
    ChildSlot[SNew(STextBlock).Text(FText::FromString(TEXT("RPG地图布置画布")))
        .Visibility(EVisibility::HitTestInvisible)];
}
FVector2D SAkUGCRpgMapCanvas::ComputeDesiredSize(float) const {return FVector2D(720,380);}
FVector2D SAkUGCRpgMapCanvas::ToCanvas(const FVector& V,const FGeometry& G) const
{
    return G.GetLocalSize()*0.5+FVector2D((V.X-WorldCenter.X)*PixelsPerCm,-(V.Y-WorldCenter.Y)*PixelsPerCm);
}
FVector SAkUGCRpgMapCanvas::ToWorld(const FVector2D& P,const FGeometry& G) const
{
    const auto V=(P-G.GetLocalSize()*0.5)/PixelsPerCm;
    return FVector(WorldCenter.X+V.X,WorldCenter.Y-V.Y,0);
}
void SAkUGCRpgMapCanvas::Tick(const FGeometry& G,double T,float D)
{
    SCompoundWidget::Tick(G,T,D);
    if(Subsystem.IsValid()&&Revision!=Subsystem->GetRevision()){Revision=Subsystem->GetRevision();Invalidate(EInvalidateWidgetReason::Paint);}
}
int32 SAkUGCRpgMapCanvas::OnPaint(const FPaintArgs& Args,const FGeometry& G,const FSlateRect& Cull,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool Enabled) const
{
    const FVector2D Size=G.GetLocalSize();
    FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor(0.025f,0.04f,0.055f));
    const auto Font=FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),10);
    const auto Text=[&](FVector2D P,const FString& S,const FLinearColor& C){FSlateDrawElement::MakeText(Out,Layer+3,G.ToPaintGeometry(FVector2D(1,1),FSlateLayoutTransform(P)),S,Font,ESlateDrawEffect::None,C);};
    for(int32 I=0;I<=10;++I)
    {
        TArray<FVector2D> V={FVector2D(Size.X*I/10,0),FVector2D(Size.X*I/10,Size.Y)};
        FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),V,ESlateDrawEffect::None,FLinearColor(0.09f,0.12f,0.15f),false,1);
    }
    if(Subsystem.IsValid())
    {
        const auto& D=Subsystem->GetDocument();
        for(const auto& R:D.Regions)
        {
            const FVector Center=bRegion&&DragId==R.Id?Preview:R.Center;
            const FVector Extent=bRegion&&DragId==R.Id?PreviewExtent:R.Extent;
            const FVector2D A=ToCanvas(Center+FVector(-Extent.X,Extent.Y,0),G),B=ToCanvas(Center+FVector(Extent.X,-Extent.Y,0),G);
            FSlateDrawElement::MakeBox(Out,Layer+1,G.ToPaintGeometry(B-A,FSlateLayoutTransform(A)),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor(0.08f,0.3f,0.3f,0.5f));
            TArray<FVector2D> Rect={A,FVector2D(B.X,A.Y),B,FVector2D(A.X,B.Y),A};
            FSlateDrawElement::MakeLines(Out,Layer+2,G.ToPaintGeometry(),Rect,ESlateDrawEffect::None,FLinearColor(0.25f,0.85f,0.8f),false,2);
            FSlateDrawElement::MakeBox(Out,Layer+2,G.ToPaintGeometry(FVector2D(10,10),FSlateLayoutTransform(B-FVector2D(5,5))),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor::Yellow);
            Text(A+FVector2D(4,4),R.Id.ToString(),FLinearColor(0.4f,1,0.95f));
        }
        for(const auto& E:D.Entities)
        {
            const auto* Def=D.Units.FindByPredicate([&](const auto& U){return U.Id==E.UnitId;});
            const auto P=ToCanvas(!bRegion&&DragId==E.Id?Preview:E.Location,G);
            const FLinearColor C=Def&&Def->Faction==EAkUGCRpgFaction::Hostile?FLinearColor(1,0.3f,0.25f):FLinearColor(0.4f,0.8f,0.5f);
            FSlateDrawElement::MakeBox(Out,Layer+2,G.ToPaintGeometry(FVector2D(14,14),FSlateLayoutTransform(P-FVector2D(7,7))),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,C);
            Text(P+FVector2D(10,-8),E.Id.ToString(),C);
        }
    }
    Text(FVector2D(8,Size.Y-42),TEXT("左拖单位/区域移动 · 黄角缩放区域 · 右拖平移 · 滚轮缩放 · 50cm吸附 · 松手一次撤销"),FLinearColor::White);
    Text(FVector2D(8,Size.Y-22),Status,FLinearColor(1,0.85f,0.4f));
    // Paint the semantic child too; this also registers the custom canvas in Slate's hit-test path.
    return SCompoundWidget::OnPaint(Args,G,Cull,Out,Layer+4,Style,Enabled);
}
FReply SAkUGCRpgMapCanvas::OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{
    if(!Subsystem.IsValid()){return FReply::Unhandled();}
    const auto P=G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if(E.GetEffectingButton()==EKeys::RightMouseButton){bPanning=true;PanGrab=P;PanCenter=WorldCenter;return FReply::Handled().CaptureMouse(SharedThis(this));}
    if(E.GetEffectingButton()!=EKeys::LeftMouseButton){return FReply::Unhandled();}
    const auto& D=Subsystem->GetDocument();GrabWorld=ToWorld(P,G);
    for(int32 I=D.Entities.Num()-1;I>=0;--I)
    {
        const auto& V=D.Entities[I];if((ToCanvas(V.Location,G)-P).SizeSquared()<=225)
        {DragId=V.Id;bRegion=false;bResize=false;Original=V.Location;Preview=Original;return FReply::Handled().CaptureMouse(SharedThis(this));}
    }
    for(int32 I=D.Regions.Num()-1;I>=0;--I)
    {
        const auto& R=D.Regions[I];const auto A=ToCanvas(R.Center+FVector(-R.Extent.X,R.Extent.Y,0),G),B=ToCanvas(R.Center+FVector(R.Extent.X,-R.Extent.Y,0),G);
        const bool Handle=(B-P).SizeSquared()<=225;
        if(Handle||(P.X>=A.X&&P.X<=B.X&&P.Y>=A.Y&&P.Y<=B.Y))
        {DragId=R.Id;bRegion=true;bResize=Handle;Original=R.Center;OriginalExtent=R.Extent;Preview=Original;PreviewExtent=R.Extent;return FReply::Handled().CaptureMouse(SharedThis(this));}
    }
    return FReply::Unhandled();
}
FReply SAkUGCRpgMapCanvas::OnMouseMove(const FGeometry& G,const FPointerEvent& E)
{
    const auto P=G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if(bPanning){const auto Delta=(P-PanGrab)/PixelsPerCm;WorldCenter=PanCenter+FVector2D(-Delta.X,Delta.Y);Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();}
    if(!DragId.IsNone())
    {
        const FVector World=ToWorld(P,G);
        if(bResize){PreviewExtent=OriginalExtent;PreviewExtent.X=FMath::Max(50.0,FMath::GridSnap(FMath::Abs(World.X-Original.X),50.0));PreviewExtent.Y=FMath::Max(50.0,FMath::GridSnap(FMath::Abs(World.Y-Original.Y),50.0));}
        else{Preview=Original+(World-GrabWorld);Preview.X=FMath::GridSnap(Preview.X,50.0);Preview.Y=FMath::GridSnap(Preview.Y,50.0);Preview.Z=Original.Z;}
        Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();
    }
    return FReply::Unhandled();
}
FReply SAkUGCRpgMapCanvas::OnMouseButtonUp(const FGeometry&,const FPointerEvent& E)
{
    if(bPanning&&E.GetEffectingButton()==EKeys::RightMouseButton){bPanning=false;return FReply::Handled().ReleaseMouseCapture();}
    if(!DragId.IsNone()&&E.GetEffectingButton()==EKeys::LeftMouseButton&&Subsystem.IsValid())
    {
        FString Error;
        const bool Changed=bResize?!PreviewExtent.Equals(OriginalExtent):!Preview.Equals(Original);
        bool Ok=true;if(Changed){Ok=bRegion?Subsystem->SetRegionBounds(DragId,Preview,PreviewExtent,Error):Subsystem->SetEntityLocation(DragId,Preview,Error);}
        Status=Ok?TEXT("位置已提交；支持撤销/重做。"):Error;DragId=NAME_None;Invalidate(EInvalidateWidgetReason::Paint);
        return FReply::Handled().ReleaseMouseCapture();
    }
    return FReply::Unhandled();
}
FReply SAkUGCRpgMapCanvas::OnMouseWheel(const FGeometry&,const FPointerEvent& E)
{
    PixelsPerCm=FMath::Clamp(PixelsPerCm*FMath::Pow(1.2,E.GetWheelDelta()),0.005,0.8);Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();
}
void SAkUGCRpgMapCanvas::OnMouseCaptureLost(const FCaptureLostEvent& E)
{
    DragId=NAME_None;bPanning=false;Invalidate(EInvalidateWidgetReason::Paint);SCompoundWidget::OnMouseCaptureLost(E);
}
