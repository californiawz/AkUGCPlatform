#pragma once
#include "Widgets/SCompoundWidget.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Rpg/AkUGCRpgCreatorSubsystem.h"

class UAkUGCRpgCreatorSubsystem;

/** Drop payload for the authoring map: which element to create, never a live document pointer.
 * The canvas decides the world position, so the same payload works from the palette or a future minimap.
 */
class FAkUGCRpgMapDragOp final : public FDragDropOperation
{
public:
    DRAG_DROP_OPERATOR_TYPE(FAkUGCRpgMapDragOp,FDragDropOperation)
    EAkUGCRpgAuthorElement Kind=EAkUGCRpgAuthorElement::Entity;
    /** Unit definition to instantiate; ignored for regions. */
    FName TemplateId;
    FString Label;
    static TSharedRef<FAkUGCRpgMapDragOp> New(EAkUGCRpgAuthorElement InKind,FName InTemplateId,const FString& InLabel);
    virtual TSharedPtr<SWidget> GetDefaultDecorator() const override;
};

/** One palette row: press+drag carries a payload to the canvas, press+release places one at the origin. */
class SAkUGCRpgMapPaletteRow final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SAkUGCRpgMapPaletteRow){}
        SLATE_ARGUMENT(EAkUGCRpgAuthorElement,Kind)
        SLATE_ARGUMENT(FName,TemplateId)
        SLATE_ARGUMENT(FString,Label)
        /** Called on a click that never turned into a drag. */
        SLATE_EVENT(FSimpleDelegate,OnClicked)
        SLATE_ARGUMENT(FLinearColor,Tint)
    SLATE_END_ARGS()
    void Construct(const FArguments&);
    virtual FReply OnMouseButtonDown(const FGeometry&,const FPointerEvent&) override;
    virtual FReply OnDragDetected(const FGeometry&,const FPointerEvent&) override;
    virtual FReply OnMouseButtonUp(const FGeometry&,const FPointerEvent&) override;
private:
    EAkUGCRpgAuthorElement Kind=EAkUGCRpgAuthorElement::Entity;
    FName TemplateId;
    FString Label;
    FSimpleDelegate OnClicked;
    /** Set once a real drag started, so releasing the drag does not also place a second element. */
    bool bDragged=false;
};

/** War3-style unit/region palette: drag a template onto the map canvas, or click it to drop one at the origin. */
class SAkUGCRpgMapPalette final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SAkUGCRpgMapPalette){}
    SLATE_END_ARGS()
    void Construct(const FArguments&,UAkUGCRpgCreatorSubsystem* InSubsystem);
private:
    /** One draggable row; a press that never moves becomes a click-to-place. */
    TSharedRef<SWidget> Row(EAkUGCRpgAuthorElement Kind,FName TemplateId,const FString& Label);
    void PlaceAtOrigin(EAkUGCRpgAuthorElement Kind,FName TemplateId);
    TWeakObjectPtr<UAkUGCRpgCreatorSubsystem> Subsystem;
    TSharedPtr<class STextBlock> StatusBlock;
};
