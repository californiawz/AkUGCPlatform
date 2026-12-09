#include "Widgets/SAkUGCRpgMapCanvas.h"
#include "Widgets/SAkUGCRpgMapPalette.h"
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
    if(Subsystem.IsValid()&&Revision!=Subsystem->GetRevision())
    {
        Revision=Subsystem->GetRevision();
        // A reload or undo can remove the selected id; never keep a selection the document no longer has.
        const auto& Doc=Subsystem->GetDocument();
        const bool bStillThere=bSelectedRegion
            ?Doc.Regions.ContainsByPredicate([this](const auto& R){return R.Id==SelectedId;})
            :Doc.Entities.ContainsByPredicate([this](const auto& E){return E.Id==SelectedId;});
        if(!bStillThere){SelectedId=NAME_None;bSelectedRegion=false;}
        Invalidate(EInvalidateWidgetReason::Paint);
    }
}
int32 SAkUGCRpgMapCanvas::OnPaint(const FPaintArgs& Args,const FGeometry& G,const FSlateRect& Cull,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle& Style,bool Enabled) const
{
    const FVector2D Size=G.GetLocalSize();
    FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor(0.025f,0.04f,0.055f));
    const auto Font=FCoreStyle::GetDefaultFontStyle(TEXT("Regular"),10);
    const auto Text=[&](FVector2D P,const FString& S,const FLinearColor& C){FSlateDrawElement::MakeText(Out,Layer+3,G.ToPaintGeometry(FVector2D(1,1),FSlateLayoutTransform(P)),S,Font,ESlateDrawEffect::None,C);};
    const auto Stroke=[&](const TArray<FVector2D>& V,const FLinearColor& C,float W){FSlateDrawElement::MakeLines(Out,Layer+2,G.ToPaintGeometry(),V,ESlateDrawEffect::None,C,false,W);};
    for(int32 I=0;I<=10;++I)
    {
        TArray<FVector2D> V={FVector2D(Size.X*I/10,0),FVector2D(Size.X*I/10,Size.Y)};
        FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),V,ESlateDrawEffect::None,FLinearColor(0.09f,0.12f,0.15f),false,1);
        TArray<FVector2D> H={FVector2D(0,Size.Y*I/10),FVector2D(Size.X,Size.Y*I/10)};
        FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),H,ESlateDrawEffect::None,FLinearColor(0.09f,0.12f,0.15f),false,1);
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
            const bool bSelected=bSelectedRegion&&SelectedId==R.Id;
            Stroke(Rect,bSelected?FLinearColor(1,0.95f,0.3f):FLinearColor(0.25f,0.85f,0.8f),bSelected?3.f:2.f);
            FSlateDrawElement::MakeBox(Out,Layer+2,G.ToPaintGeometry(FVector2D(10,10),FSlateLayoutTransform(B-FVector2D(5,5))),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor::Yellow);
            Text(A+FVector2D(4,4),FString(bSelected?TEXT("▶ "):TEXT(""))+R.Id.ToString(),bSelected?FLinearColor::Yellow:FLinearColor(0.4f,1,0.95f));
        }
        for(const auto& E:D.Entities)
        {
            const auto* Def=D.Units.FindByPredicate([&](const auto& U){return U.Id==E.UnitId;});
            const auto P=ToCanvas(!bRegion&&DragId==E.Id?Preview:E.Location,G);
            const FLinearColor C=Def&&Def->Faction==EAkUGCRpgFaction::Hostile?FLinearColor(1,0.3f,0.25f):FLinearColor(0.4f,0.8f,0.5f);
            const bool bSelected=!bSelectedRegion&&SelectedId==E.Id;
            if(bSelected)
            {
                FSlateDrawElement::MakeBox(Out,Layer+2,G.ToPaintGeometry(FVector2D(20,20),FSlateLayoutTransform(P-FVector2D(10,10))),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor(1,0.95f,0.3f));
            }
            FSlateDrawElement::MakeBox(Out,Layer+3,G.ToPaintGeometry(FVector2D(14,14),FSlateLayoutTransform(P-FVector2D(7,7))),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,C);
            Text(P+FVector2D(10,-8),FString(bSelected?TEXT("▶ "):TEXT(""))+E.Id.ToString(),bSelected?FLinearColor::Yellow:C);
        }
        if(bDropHover)
        {
            // Placement ghost: the same 50cm grid cell the drop will be committed to.
            const FVector2D P=ToCanvas(DropHover,G);
            FSlateDrawElement::MakeBox(Out,Layer+4,G.ToPaintGeometry(FVector2D(12,12),FSlateLayoutTransform(P-FVector2D(6,6))),FAppStyle::GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,FLinearColor(1,1,1,0.85f));
            TArray<FVector2D> Cross={P-FVector2D(18,0),P+FVector2D(18,0)};
            Stroke(Cross,FLinearColor(1,1,1,0.6f),1.f);
            TArray<FVector2D> CrossV={P-FVector2D(0,18),P+FVector2D(0,18)};
            Stroke(CrossV,FLinearColor(1,1,1,0.6f),1.f);
            Text(P+FVector2D(12,4),FString::Printf(TEXT("%.0f / %.0f cm"),DropHover.X,DropHover.Y),FLinearColor::White);
        }
    }
    Text(FVector2D(8,Size.Y-60),TEXT("调色板拖入放置 · 左拖单位/区域移动 · 黄角缩放区域 · Delete 删除 · F 适配视野 · 右拖平移 · 滚轮缩放 · 50cm吸附"),FLinearColor::White);
    const FString Selection=SelectedId.IsNone()?FString(TEXT("未选中（点选单位实例或区域）"))
        :FString::Printf(TEXT("已选 %s %s · Delete 删除 · Esc 取消"),bSelectedRegion?TEXT("区域"):TEXT("单位实例"),*SelectedId.ToString());
    const FString Cursor=bHasCursor?FString::Printf(TEXT(" · 光标 %.0f / %.0f cm"),CursorWorld.X,CursorWorld.Y):FString();
    Text(FVector2D(8,Size.Y-40),Selection+Cursor,FLinearColor(0.7f,0.85f,1));
    Text(FVector2D(8,Size.Y-20),Status,FLinearColor(1,0.85f,0.4f));
    // Paint the semantic child too; this also registers the custom canvas in Slate's hit-test path.
    return SCompoundWidget::OnPaint(Args,G,Cull,Out,Layer+5,Style,Enabled);
}
void SAkUGCRpgMapCanvas::FitView(const FGeometry& G)
{
    if(!Subsystem.IsValid()){return;}
    const auto& D=Subsystem->GetDocument();
    bool bAny=false;FVector2D Lo(0,0),Hi(0,0);
    const auto Add=[&](const FVector2D& P){if(!bAny){Lo=P;Hi=P;bAny=true;return;}Lo.X=FMath::Min(Lo.X,P.X);Lo.Y=FMath::Min(Lo.Y,P.Y);Hi.X=FMath::Max(Hi.X,P.X);Hi.Y=FMath::Max(Hi.Y,P.Y);};
    for(const auto& E:D.Entities){Add(FVector2D(E.Location.X,E.Location.Y));}
    for(const auto& R:D.Regions){Add(FVector2D(R.Center.X-R.Extent.X,R.Center.Y-R.Extent.Y));Add(FVector2D(R.Center.X+R.Extent.X,R.Center.Y+R.Extent.Y));}
    if(!bAny){WorldCenter=FVector2D(400,0);PixelsPerCm=0.16;Status=TEXT("地图上还没有单位实例或区域。");Invalidate(EInvalidateWidgetReason::Paint);return;}
    WorldCenter=(Lo+Hi)*0.5;
    const FVector2D Span(FMath::Max(200.0,Hi.X-Lo.X+200.0),FMath::Max(200.0,Hi.Y-Lo.Y+200.0));
    const FVector2D Size=G.GetLocalSize();
    PixelsPerCm=FMath::Clamp(FMath::Min(Size.X/Span.X,Size.Y/Span.Y),0.005,0.8);
    Status=FString::Printf(TEXT("视野已适配：%d 个单位实例、%d 个区域。"),D.Entities.Num(),D.Regions.Num());
    Invalidate(EInvalidateWidgetReason::Paint);
}
bool SAkUGCRpgMapCanvas::DeleteSelected()
{
    if(!Subsystem.IsValid()){return false;}
    if(SelectedId.IsNone()){Status=TEXT("先在画布上点选一个单位实例或区域。");Invalidate(EInvalidateWidgetReason::Paint);return false;}
    const FName Id=SelectedId;FString Error;
    const bool Ok=Subsystem->DeleteElement(bSelectedRegion?EAkUGCRpgAuthorElement::Region:EAkUGCRpgAuthorElement::Entity,Id,Error);
    Status=Ok?FString::Printf(TEXT("已删除 %s；可撤销。"),*Id.ToString()):Error;
    if(Ok){SelectedId=NAME_None;bSelectedRegion=false;}
    Invalidate(EInvalidateWidgetReason::Paint);return Ok;
}
FReply SAkUGCRpgMapCanvas::OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{
    if(!Subsystem.IsValid()){return FReply::Unhandled();}
    const auto P=G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if(E.GetEffectingButton()==EKeys::RightMouseButton){bPanning=true;PanGrab=P;PanCenter=WorldCenter;return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));}
    if(E.GetEffectingButton()!=EKeys::LeftMouseButton){return FReply::Unhandled();}
    const auto& D=Subsystem->GetDocument();GrabWorld=ToWorld(P,G);
    for(int32 I=D.Entities.Num()-1;I>=0;--I)
    {
        const auto& V=D.Entities[I];if((ToCanvas(V.Location,G)-P).SizeSquared()<=225)
        {SelectedId=V.Id;bSelectedRegion=false;DragId=V.Id;bRegion=false;bResize=false;Original=V.Location;Preview=Original;return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));}
    }
    for(int32 I=D.Regions.Num()-1;I>=0;--I)
    {
        const auto& R=D.Regions[I];const auto A=ToCanvas(R.Center+FVector(-R.Extent.X,R.Extent.Y,0),G),B=ToCanvas(R.Center+FVector(R.Extent.X,-R.Extent.Y,0),G);
        const bool Handle=(B-P).SizeSquared()<=225;
        if(Handle||(P.X>=A.X&&P.X<=B.X&&P.Y>=A.Y&&P.Y<=B.Y))
        {SelectedId=R.Id;bSelectedRegion=true;DragId=R.Id;bRegion=true;bResize=Handle;Original=R.Center;OriginalExtent=R.Extent;Preview=Original;PreviewExtent=R.Extent;return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));}
    }
    // Empty space clears the selection but keeps keyboard focus, so Delete/F still work right after a click.
    if(!SelectedId.IsNone()){SelectedId=NAME_None;bSelectedRegion=false;Invalidate(EInvalidateWidgetReason::Paint);}
    return FReply::Handled().SetUserFocus(SharedThis(this));
}
FReply SAkUGCRpgMapCanvas::OnMouseMove(const FGeometry& G,const FPointerEvent& E)
{
    const auto P=G.AbsoluteToLocal(E.GetScreenSpacePosition());
    if(bPanning){const auto Delta=(P-PanGrab)/PixelsPerCm;WorldCenter=PanCenter+FVector2D(-Delta.X,Delta.Y);Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();}
    // The status line reads out the cursor in centimetres; repaint only when the 5cm bucket changes.
    const FVector World=ToWorld(P,G);
    const bool bMovedCursor=!bHasCursor||FMath::Abs(World.X-CursorWorld.X)>=5.0||FMath::Abs(World.Y-CursorWorld.Y)>=5.0;
    CursorWorld=World;bHasCursor=true;
    if(!DragId.IsNone())
    {
        if(bResize){PreviewExtent=OriginalExtent;PreviewExtent.X=FMath::Max(50.0,FMath::GridSnap(FMath::Abs(World.X-Original.X),50.0));PreviewExtent.Y=FMath::Max(50.0,FMath::GridSnap(FMath::Abs(World.Y-Original.Y),50.0));}
        else{Preview=Original+(World-GrabWorld);Preview.X=FMath::GridSnap(Preview.X,50.0);Preview.Y=FMath::GridSnap(Preview.Y,50.0);Preview.Z=Original.Z;}
        Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();
    }
    if(bMovedCursor){Invalidate(EInvalidateWidgetReason::Paint);}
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
        // A click without movement keeps the selection and says so, instead of reporting a silent no-op.
        Status=!Changed?FString::Printf(TEXT("已选中 %s。"),*DragId.ToString())
            :Ok?TEXT("位置已提交；支持撤销/重做。"):Error;
        DragId=NAME_None;Invalidate(EInvalidateWidgetReason::Paint);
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
FReply SAkUGCRpgMapCanvas::OnDragOver(const FGeometry& G,const FDragDropEvent& E)
{
    if(!Subsystem.IsValid()||!E.GetOperationAs<FAkUGCRpgMapDragOp>().IsValid()){return FReply::Unhandled();}
    const FVector World=ToWorld(G.AbsoluteToLocal(E.GetScreenSpacePosition()),G);
    DropHover=FVector(FMath::GridSnap(World.X,50.0),FMath::GridSnap(World.Y,50.0),0);
    bDropHover=true;Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();
}
void SAkUGCRpgMapCanvas::OnDragLeave(const FDragDropEvent& E)
{
    bDropHover=false;Invalidate(EInvalidateWidgetReason::Paint);SCompoundWidget::OnDragLeave(E);
}
FReply SAkUGCRpgMapCanvas::OnDrop(const FGeometry& G,const FDragDropEvent& E)
{
    bDropHover=false;
    const TSharedPtr<FAkUGCRpgMapDragOp> Op=E.GetOperationAs<FAkUGCRpgMapDragOp>();
    if(!Subsystem.IsValid()||!Op.IsValid()){Invalidate(EInvalidateWidgetReason::Paint);return FReply::Unhandled();}
    const FVector World=ToWorld(G.AbsoluteToLocal(E.GetScreenSpacePosition()),G);
    FString Error;FName Id;
    const bool Ok=Subsystem->PlaceElement(Op->Kind,Op->TemplateId,World,Id,Error);
    Status=Ok?FString::Printf(TEXT("已放置 %s · %.0f/%.0f cm；可撤销。"),*Id.ToString(),FMath::GridSnap(World.X,50.0),FMath::GridSnap(World.Y,50.0)):Error;
    if(Ok){SelectedId=Id;bSelectedRegion=Op->Kind==EAkUGCRpgAuthorElement::Region;}
    Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();
}
FReply SAkUGCRpgMapCanvas::OnKeyDown(const FGeometry& G,const FKeyEvent& E)
{
    if(E.GetKey()==EKeys::Delete||E.GetKey()==EKeys::BackSpace){DeleteSelected();return FReply::Handled();}
    if(E.GetKey()==EKeys::F){FitView(G);return FReply::Handled();}
    if(E.GetKey()==EKeys::Escape)
    {
        if(!SelectedId.IsNone()){SelectedId=NAME_None;bSelectedRegion=false;Status=TEXT("已取消选择。");Invalidate(EInvalidateWidgetReason::Paint);}
        return FReply::Handled();
    }
    return SCompoundWidget::OnKeyDown(G,E);
}
