#pragma once
#include "Widgets/SCompoundWidget.h"
#include "Rpg/AkUGCRpgCreatorSubsystem.h"

/** A document-space authoring map, not a screenshot or independent game state. */
class SAkUGCRpgMapCanvas final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SAkUGCRpgMapCanvas) {}
    SLATE_END_ARGS()
    void Construct(const FArguments&,UAkUGCRpgCreatorSubsystem* InSubsystem);
    virtual FVector2D ComputeDesiredSize(float) const override;
    virtual int32 OnPaint(const FPaintArgs&,const FGeometry&,const FSlateRect&,FSlateWindowElementList&,int32,const FWidgetStyle&,bool) const override;
    virtual FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent&) override;
    virtual FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent&) override;
    virtual FReply OnMouseMove(const FGeometry&,const FPointerEvent&) override;
    virtual FReply OnMouseWheel(const FGeometry&,const FPointerEvent&) override;
    virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override;
    virtual void Tick(const FGeometry&,double,float) override;
    virtual bool SupportsKeyboardFocus() const override {return true;}
    virtual FReply OnDragOver(const FGeometry&,const FDragDropEvent&) override;
    virtual void OnDragLeave(const FDragDropEvent&) override;
    virtual FReply OnDrop(const FGeometry&,const FDragDropEvent&) override;
    virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent&) override;
private:
    /** Frames every entity and region, the canvas equivalent of war3's "view whole map". */
    void FitView(const FGeometry&);
    bool DeleteSelected();
    FVector2D ToCanvas(const FVector&,const FGeometry&) const;
    FVector ToWorld(const FVector2D&,const FGeometry&) const;
    FVector2D WorldCenter=FVector2D(400,0);
    double PixelsPerCm=0.16;
    TWeakObjectPtr<UAkUGCRpgCreatorSubsystem> Subsystem;
    FName DragId;
    bool bRegion=false;
    bool bResize=false;
    bool bPanning=false;
    FVector Original=FVector::ZeroVector;
    FVector OriginalExtent=FVector::ZeroVector;
    FVector GrabWorld=FVector::ZeroVector;
    FVector Preview=FVector::ZeroVector;
    FVector PreviewExtent=FVector::ZeroVector;
    FVector2D PanGrab;
    FVector2D PanCenter;
    int64 Revision=-1;
    /** Selection survives repaints but not document reloads; the panel is the source of truth for ids. */
    FName SelectedId;
    bool bSelectedRegion=false;
    /** Ghost shown while a palette row is held over the canvas. */
    FVector DropHover=FVector::ZeroVector;
    bool bDropHover=false;
    /** Last cursor position in document centimetres, shown in the status line. */
    FVector CursorWorld=FVector::ZeroVector;
    bool bHasCursor=false;
    FString Status;
};
