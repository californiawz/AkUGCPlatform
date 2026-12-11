#include "Rpg/AkUGCRpgDocument.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Validation/AkUGCInputBudget.h"

#include <initializer_list>

namespace AkUGCRpgDocumentPrivate
{
    bool Fail(FString* Error, const FString& Message)
    {
        if (Error) { *Error = Message; }
        return false;
    }

    bool Text(const FString& Value, int32 Limit, bool bRequired = false)
    {
        if (Value.Len() > Limit || (bRequired && Value.TrimStartAndEnd().IsEmpty())) { return false; }
        for (int32 Index = 0; Index < Value.Len(); ++Index)
        {
            if (Value[Index] == 0) { return false; }
        }
        return true;
    }

    /** Content-relative package path of an imported asset, e.g. /Game/Audio/SwordSwing. */
    bool ContentPath(const FString& Value)
    {
        return Text(Value, AkUGCRpgLimits::MaxAssetPathLength, true)
            && (Value.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
                || Value.StartsWith(TEXT("/Engine/"), ESearchCase::CaseSensitive))
            && !Value.EndsWith(TEXT("/"), ESearchCase::CaseSensitive)
            && !Value.Contains(TEXT("//"))
            && !Value.Contains(TEXT(".."));
    }

    bool Identifier(const FString& Value)
    {
        if (Value.IsEmpty() || Value.Len() > AkUGCRpgLimits::MaxIdLength
            || Value.Equals(TEXT("None"), ESearchCase::IgnoreCase)) { return false; }
        for (int32 Index = 0; Index < Value.Len(); ++Index)
        {
            const TCHAR C = Value[Index];
            const bool bLetter = (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || C == '_';
            const bool bSuffix = Index > 0 && ((C >= '0' && C <= '9') || C == '.' || C == '-');
            if (!bLetter && !bSuffix) { return false; }
        }
        return true;
    }

    bool Vector(const FVector& V, bool bExtent = false)
    {
        return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z)
            && FMath::Abs(V.X) <= AkUGCRpgLimits::MaxCoordinate
            && FMath::Abs(V.Y) <= AkUGCRpgLimits::MaxCoordinate
            && FMath::Abs(V.Z) <= AkUGCRpgLimits::MaxCoordinate
            && (!bExtent || (V.X > 0.0 && V.Y > 0.0 && V.Z > 0.0));
    }

    const TCHAR* const Factions[] = { TEXT("Friendly"), TEXT("Hostile"), TEXT("Neutral") };
    /** Silhouettes a unit can be drawn with; `Auto` keeps the built-in look. */
    const TCHAR* const UnitShapes[] = { TEXT("Auto"), TEXT("Cylinder"), TEXT("Cube"), TEXT("Sphere"), TEXT("Cone") };
    const TCHAR* const Events[] = { TEXT("GameStart"), TEXT("Interact"), TEXT("UnitKilled"), TEXT("RegionEnter"), TEXT("Timer"), TEXT("Function"), TEXT("AbilityCast"), TEXT("ItemPickedUp"),
        TEXT("QuestAccepted"), TEXT("QuestCompleted"), TEXT("DoodadDestroyed"), TEXT("DialogButtonClicked") };
    const TCHAR* const ItemKinds[] = { TEXT("Stash"), TEXT("Equipment"), TEXT("Consumable") };
    const TCHAR* const PlayerColors[] = { TEXT("Red"), TEXT("Blue"), TEXT("Teal"), TEXT("Purple"), TEXT("Yellow"), TEXT("Orange"),
        TEXT("Green"), TEXT("Pink"), TEXT("Gray"), TEXT("LightBlue"), TEXT("DarkGreen"), TEXT("Brown") };
    const TCHAR* const PlayerControls[] = { TEXT("Human"), TEXT("Computer"), TEXT("None") };
    const TCHAR* const UiAnchors[] = { TEXT("TopLeft"), TEXT("TopCenter"), TEXT("TopRight"), TEXT("CenterLeft"), TEXT("Center"),
        TEXT("CenterRight"), TEXT("BottomLeft"), TEXT("BottomCenter"), TEXT("BottomRight") };
    const TCHAR* const UiKinds[] = { TEXT("Text"), TEXT("Bar"), TEXT("Panel") };
    const TCHAR* const UiColors[] = { TEXT("White"), TEXT("Gold"), TEXT("Cyan"), TEXT("Green"), TEXT("Red"), TEXT("Dim") };
    const TCHAR* const AbilityTargets[] = { TEXT("Enemy"), TEXT("Ally"), TEXT("Self"), TEXT("NoTarget") };
    const TCHAR* const Operators[] = { TEXT("Equal"), TEXT("NotEqual"), TEXT("Less"), TEXT("GreaterOrEqual"), TEXT("Greater"), TEXT("LessOrEqual") };
    const TCHAR* const Actions[] = { TEXT("SetVariable"), TEXT("AddVariable"), TEXT("GiveItem"), TEXT("Message"),
        TEXT("DamageUnit"), TEXT("HealUnit"), TEXT("KillUnit"), TEXT("ReviveUnit"), TEXT("RemoveItem"),
        TEXT("EnableTrigger"), TEXT("DisableTrigger"), TEXT("If"), TEXT("Else"), TEXT("End"), TEXT("Repeat"),
        TEXT("ForEachUnitOfType"), TEXT("ForEachUnitInRegion"), TEXT("RunTrigger"),
        TEXT("CreateUnit"), TEXT("OrderMove"), TEXT("OrderAttack"), TEXT("OrderStop"),
        TEXT("CastAbility"), TEXT("ApplyBuff"), TEXT("RemoveBuff"), TEXT("GiveUnitItem"), TEXT("TakeUnitItem"), TEXT("CreateGroundItem"),
        TEXT("AcceptQuest"), TEXT("CompleteQuest"), TEXT("FailQuest"), TEXT("AdvanceObjective"), TEXT("DamageDoodad"),
        TEXT("ShowDialog"), TEXT("HideDialog"), TEXT("SetDialogButtonEnabled"), TEXT("RunFunction"),
        TEXT("PlaySound") };
    const TCHAR* const Operands[] = { TEXT("Literal"), TEXT("Variable"), TEXT("Random"), TEXT("ItemCount"),
        TEXT("UnitHealth"), TEXT("AliveUnits"), TEXT("ElapsedSeconds"), TEXT("KillCount"), TEXT("UnitMana"), TEXT("UnitHasBuff"), TEXT("UnitItemCount"), TEXT("UnitFreeSlots"),
        TEXT("QuestState"), TEXT("QuestProgress"), TEXT("DoodadHealth"), TEXT("DialogVisible"), TEXT("DialogButtonClicks"),
        TEXT("IndexedVariable") };
    const TCHAR* const ObjectiveKinds[] = { TEXT("Manual"), TEXT("Kill") };
    const TCHAR* const TerrainKinds[] = { TEXT("Grass"), TEXT("Dirt"), TEXT("Water"), TEXT("Stone") };
    const TCHAR* const DoodadKinds[] = { TEXT("Tree"), TEXT("Rock"), TEXT("Fence"), TEXT("Crate"), TEXT("Totem") };
    const TCHAR* const Arithmetic[] = { TEXT("None"), TEXT("Add"), TEXT("Subtract"), TEXT("Multiply"),
        TEXT("Divide"), TEXT("Modulo"), TEXT("Min"), TEXT("Max") };

    using FObject = TSharedPtr<FJsonObject>;
    using FValue = TSharedPtr<FJsonValue>;

    bool Has(const FObject& Object, const TCHAR* Key)
    {
        for (const auto& Pair : Object->Values)
        {
            if (FString(Pair.Key.ToView()).Equals(Key, ESearchCase::CaseSensitive)) { return true; }
        }
        return false;
    }

    /** Every Expected field is required; Optional fields may be absent but nothing else may appear. */
    bool Fields(const FObject& Object, std::initializer_list<const TCHAR*> Expected, FString* Error,
        std::initializer_list<const TCHAR*> Optional = {})
    {
        if (!Object.IsValid()) { return Fail(Error, TEXT("RPG JSON must contain objects.")); }
        int32 PresentOptional = 0;
        for (const TCHAR* Name : Optional) { PresentOptional += Has(Object, Name) ? 1 : 0; }
        if (Object->Values.Num() != static_cast<int32>(Expected.size()) + PresentOptional)
        {
            return Fail(Error, TEXT("RPG JSON has missing or unknown fields."));
        }
        for (const auto& Pair : Object->Values)
        {
            const FString Key(Pair.Key.ToView());
            bool bFound = false;
            for (const TCHAR* Name : Expected) { bFound |= Key.Equals(Name, ESearchCase::CaseSensitive); }
            for (const TCHAR* Name : Optional) { bFound |= Key.Equals(Name, ESearchCase::CaseSensitive); }
            if (!bFound) { return Fail(Error, FString::Printf(TEXT("Unknown RPG field '%s'."), *Key)); }
        }
        return true;
    }

    FValue Field(const FObject& Object, const TCHAR* Key, EJson Type)
    {
        // Do not inherit FString/FAnsiString map-key equality or heterogeneous Find semantics.
        // Both schema validation and lookup compare the actual stored spelling explicitly.
        for (const auto& Pair : Object->Values)
        {
            const FString StoredKey(Pair.Key.ToView());
            if (StoredKey.Equals(Key, ESearchCase::CaseSensitive))
            {
                return Pair.Value.IsValid() && Pair.Value->Type == Type ? Pair.Value : nullptr;
            }
        }
        return nullptr;
    }

    bool String(const FObject& Object, const TCHAR* Key, FString& Out, int32 Limit, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::String);
        if (!Value.IsValid() || !Text(Value->AsString(), Limit))
        {
            return Fail(Error, FString::Printf(TEXT("%s must be bounded text."), Key));
        }
        Out = Value->AsString();
        return true;
    }

    bool Name(const FObject& Object, const TCHAR* Key, FName& Out, FString* Error, bool bAllowNone = false)
    {
        FString Value;
        if (!String(Object, Key, Value, AkUGCRpgLimits::MaxIdLength, Error)) { return false; }
        // Empty string is the sole canonical JSON representation of NAME_None.
        if (bAllowNone && Value.IsEmpty()) { Out = NAME_None; return true; }
        if (!Identifier(Value)) { return Fail(Error, FString::Printf(TEXT("%s is not a valid RPG ID."), Key)); }
        Out = FName(*Value);
        return true;
    }

    bool Number(const FObject& Object, const TCHAR* Key, double& Out, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::Number);
        if (!Value.IsValid() || !FMath::IsFinite(Value->AsNumber()))
        {
            return Fail(Error, FString::Printf(TEXT("%s must be a finite number."), Key));
        }
        Out = Value->AsNumber();
        return true;
    }

    /** Absent means Default; an explicit default value is non-canonical and rejected. */
    bool OptionalNumber(const FObject& Object, const TCHAR* Key, double Default, double& Out, FString* Error)
    {
        if (!Has(Object, Key)) { Out = Default; return true; }
        if (!Number(Object, Key, Out, Error)) { return false; }
        return Out != Default || Fail(Error, FString::Printf(TEXT("%s must be omitted when it equals its default."), Key));
    }

    /** Absent means none; an explicit empty string is non-canonical because absence already encodes NAME_None. */
    bool OptionalName(const FObject& Object, const TCHAR* Key, FName& Out, FString* Error)    {
        Out = NAME_None;
        if (!Has(Object, Key)) { return true; }
        return Name(Object, Key, Out, Error);
    }

    /** Absent means Default; a present value equal to Default is non-canonical. */
    bool OptionalInteger(const FObject& Object, const TCHAR* Key, int32 Default, int32& Out, FString* Error)
    {
        if (!Has(Object, Key)) { Out = Default; return true; }
        double Value = 0.0;
        if (!Number(Object, Key, Value, Error)) { return false; }
        if (Value < MIN_int32 || Value > MAX_int32 || FMath::TruncToDouble(Value) != Value)
        {
            return Fail(Error, FString::Printf(TEXT("%s must be an exact int32."), Key));
        }
        Out = static_cast<int32>(Value);
        return Out != Default || Fail(Error, FString::Printf(TEXT("%s must be omitted when it equals its default."), Key));
    }

    bool Integer(const FObject& Object, const TCHAR* Key, int32& Out, FString* Error)
    {
        double Value;
        if (!Number(Object, Key, Value, Error)) { return false; }
        if (Value < MIN_int32 || Value > MAX_int32 || FMath::TruncToDouble(Value) != Value)
        {
            return Fail(Error, FString::Printf(TEXT("%s must be an exact int32."), Key));
        }
        Out = static_cast<int32>(Value);
        return true;
    }

    /** `#RRGGBB` and nothing else: a colour that cannot be parsed would silently fall back to the material. */
    bool IsHexColor(const FString& Value)
    {
        if (Value.Len() != 7 || Value[0] != TEXT('#')) { return false; }
        for (int32 Index = 1; Index < Value.Len(); ++Index)
        {
            if (!FChar::IsHexDigit(Value[Index])) { return false; }
        }
        return true;
    }

    bool Bool(const FObject& Object, const TCHAR* Key, bool& Out, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::Boolean);
        if (!Value.IsValid()) { return Fail(Error, FString::Printf(TEXT("%s must be a boolean."), Key)); }
        Out = Value->AsBool();
        return true;
    }

    template <typename T, size_t N>
    bool Enum(const FObject& Object, const TCHAR* Key, T& Out, const TCHAR* const (&Names)[N], FString* Error)
    {
        FString Value;
        if (!String(Object, Key, Value, 32, Error)) { return false; }
        for (size_t Index = 0; Index < N; ++Index)
        {
            if (Value.Equals(Names[Index], ESearchCase::CaseSensitive)) { Out = static_cast<T>(Index); return true; }
        }
        return Fail(Error, FString::Printf(TEXT("%s has an unknown enum value."), Key));
    }

    bool ReadVector(const FObject& Object, const TCHAR* Key, FVector& Out, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::Object);
        if (!Value.IsValid() || !Fields(Value->AsObject(), { TEXT("x"), TEXT("y"), TEXT("z") }, Error))
        {
            return Fail(Error, FString::Printf(TEXT("%s must be an x/y/z object."), Key));
        }
        double X, Y, Z;
        if (!Number(Value->AsObject(), TEXT("x"), X, Error)
            || !Number(Value->AsObject(), TEXT("y"), Y, Error)
            || !Number(Value->AsObject(), TEXT("z"), Z, Error)) { return false; }
        if (FMath::Abs(X) > AkUGCRpgLimits::MaxCoordinate
            || FMath::Abs(Y) > AkUGCRpgLimits::MaxCoordinate
            || FMath::Abs(Z) > AkUGCRpgLimits::MaxCoordinate)
        {
            return Fail(Error, TEXT("RPG coordinates exceed the spatial budget."));
        }
        Out = FVector(X, Y, Z);
        return true;
    }

    /** UI rects are 2D pixel pairs, written as {x, y} like a vector without z. */
    bool ReadVector2(const FObject& Object, const TCHAR* Key, FVector2D& Out, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::Object);
        if (!Value.IsValid() || !Fields(Value->AsObject(), { TEXT("x"), TEXT("y") }, Error))
        {
            return Fail(Error, FString::Printf(TEXT("%s must be an x/y object."), Key));
        }
        double X, Y;
        if (!Number(Value->AsObject(), TEXT("x"), X, Error) || !Number(Value->AsObject(), TEXT("y"), Y, Error)) { return false; }
        Out = FVector2D(X, Y);
        return true;
    }

    template <typename T, typename F>
    bool Array(const FObject& Object, const TCHAR* Key, TArray<T>& Out, int32 Limit, F Read, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::Array);
        if (!Value.IsValid() || Value->AsArray().Num() > Limit)
        {
            return Fail(Error, FString::Printf(TEXT("%s exceeds its array budget or is not an array."), Key));
        }
        for (const FValue& Entry : Value->AsArray())
        {
            if (!Entry.IsValid() || Entry->Type != EJson::Object) { return Fail(Error, TEXT("RPG array entries must be objects.")); }
            T Item;
            if (!Read(Entry->AsObject(), Item)) { return false; }
            Out.Add(MoveTemp(Item));
        }
        return true;
    }

    bool ReadOperand(const FObject& O, const TCHAR* Key, FAkUGCRpgOperand& Out, FString* E)
    {
        const FValue Value = Field(O, Key, EJson::Object);
        if (!Value.IsValid()) { return Fail(E, FString::Printf(TEXT("%s must be an operand object."), Key)); }
        const FObject Operand = Value->AsObject();
        return Fields(Operand, { TEXT("type"), TEXT("value"), TEXT("maxValue"), TEXT("key") }, E, { TEXT("indexKey") })
            && Enum(Operand, TEXT("type"), Out.Type, Operands, E)
            && Integer(Operand, TEXT("value"), Out.Value, E)
            && Integer(Operand, TEXT("maxValue"), Out.MaxValue, E)
            && Name(Operand, TEXT("key"), Out.Key, E, true)
            && OptionalName(Operand, TEXT("indexKey"), Out.IndexKey, E);
    }

    /** Absent means unused; a present expression must not be the unused default. */
    bool ReadExpression(const FObject& O, const TCHAR* Key, FAkUGCRpgExpression& Out, FString* E)
    {
        if (!Has(O, Key)) { Out = FAkUGCRpgExpression(); return true; }
        const FValue Value = Field(O, Key, EJson::Object);
        if (!Value.IsValid()) { return Fail(E, FString::Printf(TEXT("%s must be an expression object."), Key)); }
        const FObject Expression = Value->AsObject();
        if (!Fields(Expression, { TEXT("left"), TEXT("operator"), TEXT("right") }, E)
            || !ReadOperand(Expression, TEXT("left"), Out.Left, E)
            || !Enum(Expression, TEXT("operator"), Out.Operator, Arithmetic, E)
            || !ReadOperand(Expression, TEXT("right"), Out.Right, E)) { return false; }
        return !Out.IsUnused() || Fail(E, FString::Printf(TEXT("%s must be omitted when unused."), Key));
    }

    /** Absent means empty; present arguments must be non-empty, bounded and never the unused default. */
    bool ReadExpressionList(const FObject& O, const TCHAR* Key, TArray<FAkUGCRpgExpression>& Out, FString* E)
    {
        Out.Reset();
        if (!Has(O, Key)) { return true; }
        const FValue Value = Field(O, Key, EJson::Array);
        if (!Value.IsValid() || Value->AsArray().IsEmpty() || Value->AsArray().Num() > AkUGCRpgLimits::MaxFunctionParameters)
        {
            return Fail(E, FString::Printf(TEXT("%s must be omitted when empty and hold at most %d expressions."),
                Key, AkUGCRpgLimits::MaxFunctionParameters));
        }
        for (const FValue& Entry : Value->AsArray())
        {
            if (!Entry.IsValid() || Entry->Type != EJson::Object) { return Fail(E, TEXT("RPG expression entries must be objects.")); }
            const FObject Expression = Entry->AsObject();
            if (!Fields(Expression, { TEXT("left"), TEXT("operator"), TEXT("right") }, E)) { return false; }
            FAkUGCRpgExpression Item;
            if (!ReadOperand(Expression, TEXT("left"), Item.Left, E)
                || !Enum(Expression, TEXT("operator"), Item.Operator, Arithmetic, E)
                || !ReadOperand(Expression, TEXT("right"), Item.Right, E)) { return false; }
            if (Item.IsUnused()) { return Fail(E, FString::Printf(TEXT("%s entries must not be unused."), Key)); }
            Out.Add(Item);
        }
        return true;
    }

    bool ReadCondition(const FObject& O, FAkUGCRpgCondition& C, FString* E)
    {
        return Fields(O, { TEXT("variable"), TEXT("operator"), TEXT("value") }, E, { TEXT("leftExpression"), TEXT("valueExpression") })
            && Name(O, TEXT("variable"), C.Variable, E, true)
            && Enum(O, TEXT("operator"), C.Operator, Operators, E)
            && Integer(O, TEXT("value"), C.Value, E)
            && ReadExpression(O, TEXT("leftExpression"), C.LeftExpression, E)
            && ReadExpression(O, TEXT("valueExpression"), C.ValueExpression, E);
    }

    bool ReadAction(const FObject& O, FAkUGCRpgAction& A, FString* E)
    {
        if (!Fields(O, { TEXT("type"), TEXT("key"), TEXT("amount"), TEXT("text") }, E,
            { TEXT("amountExpression"), TEXT("condition"), TEXT("target"), TEXT("index"), TEXT("arguments") })
            || !Enum(O, TEXT("type"), A.Type, Actions, E)
            || !Name(O, TEXT("key"), A.Key, E, true)
            // Present target is never empty: None is written by omitting the field.
            || (Has(O, TEXT("target")) && !Name(O, TEXT("target"), A.Target, E))
            || !Integer(O, TEXT("amount"), A.Amount, E)
            || !ReadExpression(O, TEXT("amountExpression"), A.AmountExpression, E)
            || !ReadExpressionList(O, TEXT("arguments"), A.Arguments, E)
            || !String(O, TEXT("text"), A.Text, AkUGCRpgLimits::MaxTextLength, E)) { return false; }
        // index is optional; absent means the unused default (Literal 0), which doubles as array element 0.
        if (Has(O, TEXT("index")) && !ReadOperand(O, TEXT("index"), A.Index, E)) { return false; }
        if (!Has(O, TEXT("index"))) { A.Index = FAkUGCRpgOperand(); }
        // The condition field exists exactly when the action is an If.
        const bool bIf = A.Type == EAkUGCRpgActionType::If;
        if (Has(O, TEXT("condition")) != bIf) { return Fail(E, TEXT("condition is required on If actions and forbidden elsewhere.")); }
        if (!bIf) { return true; }
        const FValue Condition = Field(O, TEXT("condition"), EJson::Object);
        return (Condition.IsValid() || Fail(E, TEXT("condition must be an object.")))
            && ReadCondition(Condition->AsObject(), A.Condition, E);
    }

    /** Absent means empty; a present list must be a non-empty array of IDs. */
    bool OptionalNames(const FObject& Object, const TCHAR* Key, TArray<FName>& Out, int32 Limit, FString* Error)
    {
        Out.Reset();
        if (!Has(Object, Key)) { return true; }
        const FValue Value = Field(Object, Key, EJson::Array);
        if (!Value.IsValid() || Value->AsArray().IsEmpty() || Value->AsArray().Num() > Limit)
        {
            return Fail(Error, FString::Printf(TEXT("%s must be omitted when empty and hold at most %d IDs."), Key, Limit));
        }
        for (const FValue& Entry : Value->AsArray())
        {
            if (!Entry.IsValid() || Entry->Type != EJson::String || !Identifier(Entry->AsString()))
            {
                return Fail(Error, FString::Printf(TEXT("%s entries must be RPG IDs."), Key));
            }
            Out.Add(FName(*Entry->AsString()));
        }
        return true;
    }

    template <typename T, typename F>
    bool OptionalArray(const FObject& Object, const TCHAR* Key, TArray<T>& Out, int32 Limit, F Read, FString* Error)
    {
        Out.Reset();
        if (!Has(Object, Key)) { return true; }
        if (!Array(Object, Key, Out, Limit, Read, Error)) { return false; }
        return !Out.IsEmpty() || Fail(Error, FString::Printf(TEXT("%s must be omitted when empty."), Key));
    }

    /** Arrays of plain numbers (heightmaps), capped by Limit. */
    bool NumberArray(const FObject& Object, const TCHAR* Key, TArray<double>& Out, int32 Limit, FString* Error)
    {
        const FValue Value = Field(Object, Key, EJson::Array);
        if (!Value.IsValid() || Value->AsArray().Num() > Limit)
        {
            return Fail(Error, FString::Printf(TEXT("%s exceeds its array budget or is not an array."), Key));
        }
        Out.Reset();
        for (const FValue& Entry : Value->AsArray())
        {
            if (!Entry.IsValid() || Entry->Type != EJson::Number || !FMath::IsFinite(Entry->AsNumber()))
            {
                return Fail(Error, FString::Printf(TEXT("%s must contain only finite numbers."), Key));
            }
            Out.Add(Entry->AsNumber());
        }
        return true;
    }

    /** Absent clears the heightmap; a present one must be canonical (exact cell count, no default surfaces). */
    bool ReadHeightmap(const FObject& O, const TCHAR* Key, FAkUGCRpgHeightmap& Out, FString* E)
    {
        Out = FAkUGCRpgHeightmap();
        if (!Has(O, Key)) { return true; }
        const FValue Value = Field(O, Key, EJson::Object);
        if (!Value.IsValid()
            || !Fields(Value->AsObject(), { TEXT("origin"), TEXT("cellSize"), TEXT("columns"), TEXT("rows"), TEXT("heights") },
                E, { TEXT("surfaces"), TEXT("palette"), TEXT("base"), TEXT("overlay"), TEXT("blend") }))
        {
            return Fail(E, TEXT("heightmap must be an object with origin/cellSize/columns/rows/heights."));
        }
        const FObject H = Value->AsObject();
        if (!ReadVector(H, TEXT("origin"), Out.Origin, E)
            || !Number(H, TEXT("cellSize"), Out.CellSize, E)
            || !Integer(H, TEXT("columns"), Out.Columns, E)
            || !Integer(H, TEXT("rows"), Out.Rows, E)) { return false; }
        if (Out.Columns < AkUGCRpgLimits::MinHeightmapCellsPerAxis || Out.Columns > AkUGCRpgLimits::MaxHeightmapCellsPerAxis
            || Out.Rows < AkUGCRpgLimits::MinHeightmapCellsPerAxis || Out.Rows > AkUGCRpgLimits::MaxHeightmapCellsPerAxis)
        {
            return Fail(E, TEXT("heightmap columns/rows must be 4..64."));
        }
        if (Out.CellSize < AkUGCRpgLimits::MinHeightmapCellSize || Out.CellSize > AkUGCRpgLimits::MaxHeightmapCellSize)
        {
            return Fail(E, TEXT("heightmap cellSize must be 50..2000."));
        }
        const int32 Cells = Out.Columns * Out.Rows;
        if (!NumberArray(H, TEXT("heights"), Out.Heights, AkUGCRpgLimits::MaxHeightmapCells, E)) { return false; }
        if (Out.Heights.Num() != Cells) { return Fail(E, TEXT("heightmap heights must contain exactly columns*rows entries.")); }
        for (const double Height : Out.Heights)
        {
            if (FMath::Abs(Height) > AkUGCRpgLimits::MaxTerrainHeight)
            {
                return Fail(E, TEXT("heightmap heights must stay within ±5000."));
            }
        }
        Out.Surfaces.Reset();
        Out.Palette.Reset();
        Out.BaseLayers.Reset();
        Out.OverlayLayers.Reset();
        Out.BlendWeights.Reset();
        const bool bHasSurfaces = Has(H, TEXT("surfaces"));
        const bool bHasPalette = Has(H, TEXT("palette"));
        const bool bHasOverlay = Has(H, TEXT("overlay"));
        const bool bHasBlend = Has(H, TEXT("blend"));
        if (!bHasPalette && (bHasOverlay || bHasBlend || Has(H, TEXT("base"))))
        {
            return Fail(E, TEXT("heightmap base/overlay/blend require a palette."));
        }
        if (bHasSurfaces && bHasPalette)
        {
            return Fail(E, TEXT("heightmap must not mix surfaces with a layered palette."));
        }
        if (bHasSurfaces)
        {
            TArray<double> RawSurfaces;
            if (!NumberArray(H, TEXT("surfaces"), RawSurfaces, AkUGCRpgLimits::MaxHeightmapCells, E)) { return false; }
            if (RawSurfaces.Num() != Cells) { return Fail(E, TEXT("heightmap surfaces must contain exactly columns*rows entries.")); }
            bool bAnySurface = false;
            Out.Surfaces.SetNum(Cells);
            for (int32 Index = 0; Index < Cells; ++Index)
            {
                const double Value2 = RawSurfaces[Index];
                if (Value2 < 0.0 || Value2 > 3.0 || FMath::TruncToDouble(Value2) != Value2)
                {
                    return Fail(E, TEXT("heightmap surfaces must be integer indices 0..3."));
                }
                Out.Surfaces[Index] = static_cast<EAkUGCRpgTerrainKind>(static_cast<uint8>(Value2));
                bAnySurface = bAnySurface || Out.Surfaces[Index] != EAkUGCRpgTerrainKind::Grass;
            }
            return bAnySurface || Fail(E, TEXT("surfaces must be omitted when every cell is Grass."));
        }
        if (!bHasPalette) { return true; }
        TArray<double> RawPalette;
        if (!NumberArray(H, TEXT("palette"), RawPalette, AkUGCRpgLimits::MaxHeightmapPalette, E)) { return false; }
        if (RawPalette.IsEmpty()) { return Fail(E, TEXT("heightmap palette must list 1..4 ground kinds.")); }
        for (const double Value2 : RawPalette)
        {
            if (Value2 < 0.0 || Value2 > 3.0 || FMath::TruncToDouble(Value2) != Value2)
            {
                return Fail(E, TEXT("heightmap palette must contain integer indices 0..3."));
            }
            const auto Kind = static_cast<EAkUGCRpgTerrainKind>(static_cast<uint8>(Value2));
            if (Out.Palette.Contains(Kind)) { return Fail(E, TEXT("heightmap palette must not repeat a ground kind.")); }
            Out.Palette.Add(Kind);
        }
        const auto ReadLayer = [&H, Cells, E](const TCHAR* Key, int32 MaxValue, TArray<uint8>& Out)
        {
            TArray<double> Raw;
            if (!NumberArray(H, Key, Raw, AkUGCRpgLimits::MaxHeightmapCells, E)) { return false; }
            if (Raw.Num() != Cells)
            {
                return Fail(E, FString::Printf(TEXT("heightmap %s must contain exactly columns*rows entries."), Key));
            }
            bool bNonZero = false;
            Out.SetNum(Cells);
            for (int32 Index = 0; Index < Cells; ++Index)
            {
                const double Value2 = Raw[Index];
                if (Value2 < 0.0 || Value2 > static_cast<double>(MaxValue) || FMath::TruncToDouble(Value2) != Value2)
                {
                    return Fail(E, FString::Printf(TEXT("heightmap %s values must be integers 0..%d."), Key, MaxValue));
                }
                Out[Index] = static_cast<uint8>(Value2);
                bNonZero = bNonZero || Out[Index] != 0;
            }
            return bNonZero || Fail(E, FString::Printf(TEXT("%s must be omitted when no cell differs from its default."), Key));
        };
        const int32 KindMax = Out.Palette.Num() - 1;
        if (Has(H, TEXT("base")) && !ReadLayer(TEXT("base"), KindMax, Out.BaseLayers)) { return false; }
        if (bHasOverlay != bHasBlend)
        {
            return Fail(E, TEXT("heightmap overlay and blend must be written together."));
        }
        if (bHasOverlay)
        {
            if (!ReadLayer(TEXT("overlay"), KindMax, Out.OverlayLayers)
                || !ReadLayer(TEXT("blend"), 255, Out.BlendWeights))
            {
                return false;
            }
            for (int32 Index = 0; Index < Cells; ++Index)
            {
                const int32 FloorSlot = Out.BaseLayers.IsValidIndex(Index) ? Out.BaseLayers[Index] : 0;
                if (Out.BlendWeights[Index] == 0)
                {
                    if (Out.OverlayLayers[Index] != 0)
                    {
                        return Fail(E, TEXT("heightmap overlay must be omitted where blend is 0."));
                    }
                    continue;
                }
                if (Out.OverlayLayers[Index] == FloorSlot)
                {
                    return Fail(E, TEXT("heightmap overlay must differ from the floor layer of its cell."));
                }
            }
        }
        return true;
    }

    bool ReadDocument(const FObject& O, FAkUGCRpgDocument& D, FString* E)
    {
        if (!Fields(O, { TEXT("schemaVersion"), TEXT("displayName"), TEXT("units"), TEXT("items"),
            TEXT("entities"), TEXT("regions"), TEXT("variables"), TEXT("triggers") }, E, { TEXT("abilities"), TEXT("buffs"), TEXT("quests"),
            TEXT("dialogs"), TEXT("terrain"), TEXT("doodads"), TEXT("heightmap"), TEXT("players"), TEXT("sounds"), TEXT("ui") })
            || !Integer(O, TEXT("schemaVersion"), D.SchemaVersion, E)
            || !String(O, TEXT("displayName"), D.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)) { return false; }
        return Array(O, TEXT("units"), D.Units, AkUGCRpgLimits::MaxUnits,
            [E](const FObject& U, FAkUGCRpgUnitDefinition& V)
            {
                return Fields(U, { TEXT("id"), TEXT("displayName"), TEXT("maxHealth"), TEXT("attackDamage"), TEXT("attackRange"), TEXT("faction") }, E,
                        { TEXT("moveSpeed"), TEXT("attackCooldown"), TEXT("acquireRange"), TEXT("maxMana"), TEXT("manaRegen"), TEXT("abilities"),
                          TEXT("inventorySlots"), TEXT("drops"), TEXT("threatWeight"), TEXT("experienceBounty"),
                          TEXT("levelExperience"), TEXT("levelHealthGrowth"), TEXT("levelDamageGrowth"), TEXT("maxLevel"), TEXT("autoAcquire"), TEXT("bodyRadius"),
                          TEXT("shape"), TEXT("visualScale"), TEXT("color"), TEXT("model") })
                    && Name(U, TEXT("id"), V.Id, E)
                    && String(U, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    && Number(U, TEXT("maxHealth"), V.MaxHealth, E)
                    && Number(U, TEXT("attackDamage"), V.AttackDamage, E)
                    && Number(U, TEXT("attackRange"), V.AttackRange, E)
                    && Enum(U, TEXT("faction"), V.Faction, Factions, E)
                    && OptionalNumber(U, TEXT("moveSpeed"), AkUGCRpgLimits::DefaultMoveSpeed, V.MoveSpeed, E)
                    && OptionalNumber(U, TEXT("attackCooldown"), AkUGCRpgLimits::DefaultAttackCooldown, V.AttackCooldown, E)
                    && OptionalNumber(U, TEXT("acquireRange"), 0.0, V.AcquireRange, E)
                    && OptionalNumber(U, TEXT("maxMana"), 0.0, V.MaxMana, E)
                    && OptionalNumber(U, TEXT("manaRegen"), 0.0, V.ManaRegen, E)
                    && OptionalNumber(U, TEXT("threatWeight"), 1.0, V.ThreatWeight, E)
                    && OptionalNumber(U, TEXT("bodyRadius"), AkUGCRpgLimits::DefaultBodyRadius, V.BodyRadius, E)
                    && OptionalNumber(U, TEXT("experienceBounty"), 0.0, V.ExperienceBounty, E)
                    && OptionalNumber(U, TEXT("levelExperience"), 0.0, V.LevelExperience, E)
                    && OptionalNumber(U, TEXT("levelHealthGrowth"), 0.0, V.LevelHealthGrowth, E)
                    && OptionalNumber(U, TEXT("levelDamageGrowth"), 0.0, V.LevelDamageGrowth, E)
                    && (!Has(U, TEXT("maxLevel")) || Integer(U, TEXT("maxLevel"), V.MaxLevel, E))
                    && (!Has(U, TEXT("autoAcquire")) || Bool(U, TEXT("autoAcquire"), V.bAutoAcquireIdle, E))
                    && (!Has(U, TEXT("shape")) || Enum(U, TEXT("shape"), V.Shape, UnitShapes, E))
                    && OptionalNumber(U, TEXT("visualScale"), 1.0, V.VisualScale, E)
                    && (!Has(U, TEXT("model")) || String(U, TEXT("model"), V.VisualModel, 160, E))
                    && (!Has(U, TEXT("color")) || String(U, TEXT("color"), V.VisualColor, 7, E))
                    && OptionalNames(U, TEXT("abilities"), V.Abilities, AkUGCRpgLimits::MaxAbilitiesPerUnit, E)
                    && (!Has(U, TEXT("inventorySlots")) || (Integer(U, TEXT("inventorySlots"), V.InventorySlots, E)
                        && (V.InventorySlots != 0 || Fail(E, TEXT("inventorySlots must be omitted when it equals its default.")))))
                    && OptionalArray(U, TEXT("drops"), V.Drops, AkUGCRpgLimits::MaxDropsPerUnit,
                        [E](const FObject& Drop, FAkUGCRpgDropDefinition& Out)
                        {
                            return Fields(Drop, { TEXT("item"), TEXT("chance") }, E) && Name(Drop, TEXT("item"), Out.Item, E)
                                && Number(Drop, TEXT("chance"), Out.Chance, E);
                        }, E);
            }, E)
            && Array(O, TEXT("items"), D.Items, AkUGCRpgLimits::MaxItems,
            [E](const FObject& I, FAkUGCRpgItemDefinition& V)
            {
                if (!Fields(I, { TEXT("id"), TEXT("displayName") }, E,
                        { TEXT("kind"), TEXT("attackBonus"), TEXT("healthBonus"), TEXT("manaBonus"), TEXT("speedBonus"), TEXT("useAbility") })
                    || !Name(I, TEXT("id"), V.Id, E)
                    || !String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)) { return false; }
                if (Has(I, TEXT("kind")))
                {
                    if (!Enum(I, TEXT("kind"), V.Kind, ItemKinds, E)) { return false; }
                    if (V.Kind == EAkUGCRpgItemKind::Stash) { return Fail(E, TEXT("kind must be omitted for Stash items.")); }
                }
                if (Has(I, TEXT("useAbility")) && !Name(I, TEXT("useAbility"), V.UseAbility, E)) { return false; }
                return OptionalNumber(I, TEXT("attackBonus"), 0.0, V.AttackBonus, E)
                    && OptionalNumber(I, TEXT("healthBonus"), 0.0, V.HealthBonus, E)
                    && OptionalNumber(I, TEXT("manaBonus"), 0.0, V.ManaBonus, E)
                    && OptionalNumber(I, TEXT("speedBonus"), 0.0, V.SpeedBonus, E);
            }, E)
            && Array(O, TEXT("entities"), D.Entities, AkUGCRpgLimits::MaxEntities,
            [E](const FObject& I, FAkUGCRpgEntityDefinition& V)
            {
                return Fields(I, { TEXT("id"), TEXT("unitId"), TEXT("location") }, E, { TEXT("owner") })
                    && Name(I, TEXT("id"), V.Id, E) && Name(I, TEXT("unitId"), V.UnitId, E)
                    && ReadVector(I, TEXT("location"), V.Location, E)
                    && OptionalName(I, TEXT("owner"), V.Owner, E);
            }, E)
            && Array(O, TEXT("regions"), D.Regions, AkUGCRpgLimits::MaxRegions,
            [E](const FObject& I, FAkUGCRpgRegionDefinition& V)
            {
                return Fields(I, { TEXT("id"), TEXT("center"), TEXT("extent") }, E)
                    && Name(I, TEXT("id"), V.Id, E) && ReadVector(I, TEXT("center"), V.Center, E)
                    && ReadVector(I, TEXT("extent"), V.Extent, E);
            }, E)
            && Array(O, TEXT("variables"), D.Variables, AkUGCRpgLimits::MaxVariables,
            [E](const FObject& I, FAkUGCRpgVariableDefinition& V)
            {
                return Fields(I, { TEXT("id"), TEXT("initialValue") }, E, { TEXT("arraySize") })
                    && Name(I, TEXT("id"), V.Id, E) && Integer(I, TEXT("initialValue"), V.InitialValue, E)
                    && OptionalInteger(I, TEXT("arraySize"), 0, V.ArraySize, E);
            }, E)
            && Array(O, TEXT("triggers"), D.Triggers, AkUGCRpgLimits::MaxTriggers,
            [E](const FObject& I, FAkUGCRpgTriggerDefinition& V)
            {
                if (!Enum(I, TEXT("event"), V.Event, Events, E)) { return false; }
                // Timer fields are required only on Timer triggers; existing schema-1 documents stay byte-stable.
                if (V.Event == EAkUGCRpgEventType::Timer)
                {
                    if (!Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("bEnabled"), TEXT("event"),
                        TEXT("eventKey"), TEXT("conditions"), TEXT("actions"), TEXT("timerPeriodSeconds"), TEXT("bTimerRepeating") }, E,
                        { TEXT("locals"), TEXT("parameters") })
                        || !Number(I, TEXT("timerPeriodSeconds"), V.TimerPeriodSeconds, E)) { return false; }
                    const FValue Repeating = Field(I, TEXT("bTimerRepeating"), EJson::Boolean);
                    if (!Repeating.IsValid()) { return Fail(E, TEXT("bTimerRepeating must be a boolean.")); }
                    V.bTimerRepeating = Repeating->AsBool();
                }
                else if (!Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("bEnabled"), TEXT("event"),
                    TEXT("eventKey"), TEXT("conditions"), TEXT("actions") }, E, { TEXT("locals"), TEXT("parameters") })) { return false; }
                const FValue Enabled = Field(I, TEXT("bEnabled"), EJson::Boolean);
                if (!Enabled.IsValid()) { return Fail(E, TEXT("bEnabled must be a boolean.")); }
                V.bEnabled = Enabled->AsBool();
                return Name(I, TEXT("id"), V.Id, E)
                    && String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    && Enum(I, TEXT("event"), V.Event, Events, E) && Name(I, TEXT("eventKey"), V.EventKey, E, true)
                    && Array(I, TEXT("conditions"), V.Conditions, AkUGCRpgLimits::MaxConditionsPerTrigger,
                        [E](const FObject& C, FAkUGCRpgCondition& Out) { return ReadCondition(C, Out, E); }, E)
                    && Array(I, TEXT("actions"), V.Actions, AkUGCRpgLimits::MaxActionsPerTrigger,
                        [E](const FObject& A, FAkUGCRpgAction& Out) { return ReadAction(A, Out, E); }, E)
                    && OptionalArray(I, TEXT("locals"), V.Locals, AkUGCRpgLimits::MaxLocalsPerTrigger,
                        [E](const FObject& L, FAkUGCRpgVariableDefinition& Out)
                        {
                            return Fields(L, { TEXT("id"), TEXT("initialValue") }, E, { TEXT("arraySize") })
                                && Name(L, TEXT("id"), Out.Id, E) && Integer(L, TEXT("initialValue"), Out.InitialValue, E)
                                && OptionalInteger(L, TEXT("arraySize"), 0, Out.ArraySize, E);
                        }, E)
                    && OptionalNames(I, TEXT("parameters"), V.Parameters, AkUGCRpgLimits::MaxFunctionParameters, E);
            }, E)
            && OptionalArray(O, TEXT("abilities"), D.Abilities, AkUGCRpgLimits::MaxAbilities,
            [E](const FObject& I, FAkUGCRpgAbilityDefinition& V)
            {
                return Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("target"), TEXT("range"), TEXT("radius"), TEXT("manaCost"),
                        TEXT("cooldown"), TEXT("damage"), TEXT("heal"), TEXT("buff") }, E)
                    && Name(I, TEXT("id"), V.Id, E)
                    && String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    && Enum(I, TEXT("target"), V.Target, AbilityTargets, E)
                    && Number(I, TEXT("range"), V.Range, E) && Number(I, TEXT("radius"), V.Radius, E)
                    && Number(I, TEXT("manaCost"), V.ManaCost, E) && Number(I, TEXT("cooldown"), V.Cooldown, E)
                    && Number(I, TEXT("damage"), V.Damage, E) && Number(I, TEXT("heal"), V.Heal, E)
                    && Name(I, TEXT("buff"), V.Buff, E, true);
            }, E)
            && OptionalArray(O, TEXT("buffs"), D.Buffs, AkUGCRpgLimits::MaxBuffs,
            [E](const FObject& I, FAkUGCRpgBuffDefinition& V)
            {
                if (!Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("duration"), TEXT("damagePerSecond"), TEXT("healPerSecond"),
                        TEXT("moveSpeedMultiplier"), TEXT("attackDamageBonus"), TEXT("stun") }, E)) { return false; }
                const FValue Stun = Field(I, TEXT("stun"), EJson::Boolean);
                if (!Stun.IsValid()) { return Fail(E, TEXT("stun must be a boolean.")); }
                V.bStun = Stun->AsBool();
                return Name(I, TEXT("id"), V.Id, E)
                    && String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    && Number(I, TEXT("duration"), V.Duration, E)
                    && Number(I, TEXT("damagePerSecond"), V.DamagePerSecond, E) && Number(I, TEXT("healPerSecond"), V.HealPerSecond, E)
                    && Number(I, TEXT("moveSpeedMultiplier"), V.MoveSpeedMultiplier, E)
                    && Number(I, TEXT("attackDamageBonus"), V.AttackDamageBonus, E);
            }, E)
            && OptionalArray(O, TEXT("quests"), D.Quests, AkUGCRpgLimits::MaxQuests,
            [E](const FObject& I, FAkUGCRpgQuestDefinition& V)
            {
                return Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("description"), TEXT("objectives") }, E)
                    && Name(I, TEXT("id"), V.Id, E)
                    && String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    && String(I, TEXT("description"), V.Description, AkUGCRpgLimits::MaxTextLength, E)
                    && Array(I, TEXT("objectives"), V.Objectives, AkUGCRpgLimits::MaxObjectivesPerQuest,
                        [E](const FObject& J, FAkUGCRpgObjectiveDefinition& Out)
                        {
                            if (!Fields(J, { TEXT("id"), TEXT("text") }, E, { TEXT("kind"), TEXT("target"), TEXT("required") })
                                || !Name(J, TEXT("id"), Out.Id, E)
                                || !String(J, TEXT("text"), Out.Text, AkUGCRpgLimits::MaxTextLength, E)) { return false; }
                            if (Has(J, TEXT("kind")))
                            {
                                if (!Enum(J, TEXT("kind"), Out.Kind, ObjectiveKinds, E)) { return false; }
                                if (Out.Kind == EAkUGCRpgObjectiveKind::Manual) { return Fail(E, TEXT("kind must be omitted for Manual objectives.")); }
                            }
                            // target is required exactly when the objective counts kills.
                            const bool bKill = Out.Kind == EAkUGCRpgObjectiveKind::Kill;
                            if (Has(J, TEXT("target")) != bKill)
                            {
                                return Fail(E, TEXT("target is required on Kill objectives and forbidden elsewhere."));
                            }
                            if (bKill && !Name(J, TEXT("target"), Out.Target, E)) { return false; }
                            return !Has(J, TEXT("required")) || (Integer(J, TEXT("required"), Out.Required, E)
                                && (Out.Required != 1 || Fail(E, TEXT("required must be omitted when it equals its default."))));
                        }, E);
            }, E)
            && OptionalArray(O, TEXT("dialogs"), D.Dialogs, AkUGCRpgLimits::MaxDialogs,
            [E](const FObject& I, FAkUGCRpgDialogDefinition& V)
            {
                return Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("message"), TEXT("buttons") }, E)
                    && Name(I, TEXT("id"), V.Id, E)
                    && String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    && String(I, TEXT("message"), V.Message, AkUGCRpgLimits::MaxTextLength, E)
                    && Array(I, TEXT("buttons"), V.Buttons, AkUGCRpgLimits::MaxDialogButtons,
                        [E](const FObject& J, FAkUGCRpgDialogButtonDefinition& Out)
                        {
                            if (!Fields(J, { TEXT("id"), TEXT("text"), TEXT("enabled") }, E)
                                || !Name(J, TEXT("id"), Out.Id, E)
                                || !String(J, TEXT("text"), Out.Text, AkUGCRpgLimits::MaxTextLength, E)) { return false; }
                            const FValue Enabled = Field(J, TEXT("enabled"), EJson::Boolean);
                            if (!Enabled.IsValid()) { return Fail(E, TEXT("enabled must be a boolean.")); }
                            Out.bEnabled = Enabled->AsBool();
                            return true;
                        }, E);
            }, E)
            && OptionalArray(O, TEXT("players"), D.Players, AkUGCRpgLimits::MaxPlayers,
            [E](const FObject& I, FAkUGCRpgPlayerDefinition& V)
            {
                if (!Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("color"), TEXT("team") }, E,
                        { TEXT("control"), TEXT("active"), TEXT("handicap"), TEXT("startLocation") })
                    || !Name(I, TEXT("id"), V.Id, E)
                    || !String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    || !Enum(I, TEXT("color"), V.Color, PlayerColors, E)
                    || !Integer(I, TEXT("team"), V.Team, E)
                    || (Has(I, TEXT("control")) && !Enum(I, TEXT("control"), V.Control, PlayerControls, E))
                    || !OptionalNumber(I, TEXT("handicap"), 1.0, V.Handicap, E)
                    || (Has(I, TEXT("startLocation")) && !ReadVector(I, TEXT("startLocation"), V.StartLocation, E))) { return false; }
                if (Has(I, TEXT("active")))
                {
                    const FValue Active = Field(I, TEXT("active"), EJson::Boolean);
                    if (!Active.IsValid()) { return Fail(E, TEXT("active must be a boolean.")); }
                    V.bActive = Active->AsBool();
                }
                return true;
            }, E)
            && OptionalArray(O, TEXT("sounds"), D.Sounds, AkUGCRpgLimits::MaxSounds,
            [E](const FObject& I, FAkUGCRpgSoundDefinition& V)
            {
                if (!Fields(I, { TEXT("id"), TEXT("displayName"), TEXT("assetPath") }, E,
                        { TEXT("volume"), TEXT("pitch"), TEXT("loop"), TEXT("b3D") })
                    || !Name(I, TEXT("id"), V.Id, E)
                    || !String(I, TEXT("displayName"), V.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, E)
                    || !String(I, TEXT("assetPath"), V.AssetPath, AkUGCRpgLimits::MaxAssetPathLength, E)
                    || !OptionalNumber(I, TEXT("volume"), 1.0, V.Volume, E)
                    || !OptionalNumber(I, TEXT("pitch"), 1.0, V.Pitch, E)) { return false; }
                const auto OptionalBool = [E, &I](const TCHAR* Key, bool& Out)
                {
                    if (!Has(I, Key)) { return true; }
                    const FValue Value = Field(I, Key, EJson::Boolean);
                    if (!Value.IsValid()) { return Fail(E, TEXT("RPG sound flags must be booleans.")); }
                    Out = Value->AsBool();
                    return true;
                };
                if (!OptionalBool(TEXT("loop"), V.bLoop)) { return false; }
                return OptionalBool(TEXT("b3D"), V.b3D);
            }, E)
            && OptionalArray(O, TEXT("ui"), D.Ui, AkUGCRpgLimits::MaxUiElements,
            [E](const FObject& I, FAkUGCRpgUiElement& V)
            {
                if (!Fields(I, { TEXT("id") }, E,
                        { TEXT("text"), TEXT("kind"), TEXT("anchor"), TEXT("offset"), TEXT("size"), TEXT("depth"),
                          TEXT("color"), TEXT("valueVariable"), TEXT("maxValue") })
                    || !Name(I, TEXT("id"), V.Id, E)
                    || (Has(I, TEXT("text")) && !String(I, TEXT("text"), V.Text, AkUGCRpgLimits::MaxTextLength, E))
                    || (Has(I, TEXT("kind")) && !Enum(I, TEXT("kind"), V.Kind, UiKinds, E))
                    || (Has(I, TEXT("anchor")) && !Enum(I, TEXT("anchor"), V.Anchor, UiAnchors, E))
                    || (Has(I, TEXT("color")) && !Enum(I, TEXT("color"), V.Color, UiColors, E))
                    || (Has(I, TEXT("offset")) && !ReadVector2(I, TEXT("offset"), V.Offset, E))
                    || (Has(I, TEXT("size")) && !ReadVector2(I, TEXT("size"), V.Size, E))
                    || (Has(I, TEXT("depth")) && !Integer(I, TEXT("depth"), V.Depth, E))
                    || (Has(I, TEXT("maxValue")) && !Number(I, TEXT("maxValue"), V.MaxValue, E))) { return false; }
                return !Has(I, TEXT("valueVariable")) || Name(I, TEXT("valueVariable"), V.ValueVariable, E);
            }, E)
            && OptionalArray(O, TEXT("terrain"), D.Terrain, AkUGCRpgLimits::MaxTerrainPatches,
            [E](const FObject& I, FAkUGCRpgTerrainPatch& V)
            {
                if (!Fields(I, { TEXT("id"), TEXT("center"), TEXT("extent"), TEXT("kind"), TEXT("bBlocking") }, E)
                    || !Name(I, TEXT("id"), V.Id, E)
                    || !ReadVector(I, TEXT("center"), V.Center, E)
                    || !ReadVector(I, TEXT("extent"), V.Extent, E)
                    || !Enum(I, TEXT("kind"), V.Kind, TerrainKinds, E)) { return false; }
                const FValue Blocking = Field(I, TEXT("bBlocking"), EJson::Boolean);
                if (!Blocking.IsValid()) { return Fail(E, TEXT("bBlocking must be a boolean.")); }
                V.bBlocking = Blocking->AsBool();
                return true;
            }, E)
            && OptionalArray(O, TEXT("doodads"), D.Doodads, AkUGCRpgLimits::MaxDoodads,
            [E](const FObject& I, FAkUGCRpgDoodadDefinition& V)
            {
                if (!Fields(I, { TEXT("id"), TEXT("kind"), TEXT("location"), TEXT("bBlocking") }, E,
                        { TEXT("yaw"), TEXT("scale"), TEXT("health"), TEXT("yieldItem"), TEXT("yieldCount") })
                    || !Name(I, TEXT("id"), V.Id, E)
                    || !Enum(I, TEXT("kind"), V.Kind, DoodadKinds, E)
                    || !ReadVector(I, TEXT("location"), V.Location, E)
                    || !OptionalNumber(I, TEXT("yaw"), 0.0, V.Yaw, E)
                    || !OptionalNumber(I, TEXT("scale"), 1.0, V.Scale, E)) { return false; }
                const FValue Blocking = Field(I, TEXT("bBlocking"), EJson::Boolean);
                if (!Blocking.IsValid()) { return Fail(E, TEXT("bBlocking must be a boolean.")); }
                V.bBlocking = Blocking->AsBool();
                const FValue Health = Field(I, TEXT("health"), EJson::Number);
                if (Health.IsValid())
                {
                    const double Value = Health->AsNumber();
                    if (FMath::Frac(Value) != 0.0 || Value < 1.0 || Value > AkUGCRpgLimits::MaxDoodadHealth)
                    {
                        return Fail(E, TEXT("doodad health must be an integer in 1..5000."));
                    }
                    V.Health = static_cast<int32>(Value);
                }
                if (!OptionalName(I, TEXT("yieldItem"), V.YieldItem, E)) { return false; }
                const FValue YieldCount = Field(I, TEXT("yieldCount"), EJson::Number);
                if (YieldCount.IsValid())
                {
                    const double Value = YieldCount->AsNumber();
                    if (FMath::Frac(Value) != 0.0 || Value < 1.0 || Value > AkUGCRpgLimits::MaxDoodadYield)
                    {
                        return Fail(E, TEXT("doodad yieldCount must be an integer in 1..999."));
                    }
                    V.YieldCount = static_cast<int32>(Value);
                }
                // Canonical form: yield fields exist only on destructible props, and yieldCount is
                // omitted when it equals 1, so each value has exactly one encoding.
                if (V.Health == 0 && (!V.YieldItem.IsNone() || YieldCount.IsValid()))
                {
                    return Fail(E, TEXT("doodad yield needs health."));
                }
                if (YieldCount.IsValid() && V.YieldCount == 1)
                {
                    return Fail(E, TEXT("doodad yieldCount must be omitted when it equals 1."));
                }
                if (V.YieldItem.IsNone() && V.YieldCount != 1)
                {
                    return Fail(E, TEXT("doodad yieldCount requires yieldItem."));
                }
                return true;
            }, E)
            && ReadHeightmap(O, TEXT("heightmap"), D.Heightmap, E);
    }

    FObject WriteVector(const FVector& V)
    {
        FObject O = MakeShared<FJsonObject>();
        O->SetNumberField(TEXT("x"), V.X); O->SetNumberField(TEXT("y"), V.Y); O->SetNumberField(TEXT("z"), V.Z);
        return O;
    }

    FObject WriteVector2(const FVector2D& V)
    {
        FObject O = MakeShared<FJsonObject>();
        O->SetNumberField(TEXT("x"), V.X); O->SetNumberField(TEXT("y"), V.Y);
        return O;
    }

    void WriteName(const FObject& O, const TCHAR* Key, FName Id)
    {
        O->SetStringField(Key, Id.IsNone() ? FString() : Id.ToString());
    }

    FObject WriteOperand(const FAkUGCRpgOperand& V)
    {
        FObject O = MakeShared<FJsonObject>();
        O->SetStringField(TEXT("type"), Operands[static_cast<uint8>(V.Type)]);
        O->SetNumberField(TEXT("value"), V.Value); O->SetNumberField(TEXT("maxValue"), V.MaxValue); WriteName(O, TEXT("key"), V.Key);
        if (!V.IndexKey.IsNone()) { WriteName(O, TEXT("indexKey"), V.IndexKey); }
        return O;
    }

    void WriteExpression(const FObject& Owner, const TCHAR* Key, const FAkUGCRpgExpression& V)
    {
        if (V.IsUnused()) { return; }
        FObject O = MakeShared<FJsonObject>();
        O->SetObjectField(TEXT("left"), WriteOperand(V.Left));
        O->SetStringField(TEXT("operator"), Arithmetic[static_cast<uint8>(V.Operator)]);
        O->SetObjectField(TEXT("right"), WriteOperand(V.Right));
        Owner->SetObjectField(Key, O);
    }

    FObject WriteCondition(const FAkUGCRpgCondition& C)
    {
        FObject J = MakeShared<FJsonObject>(); WriteName(J, TEXT("variable"), C.Variable);
        J->SetStringField(TEXT("operator"), Operators[static_cast<uint8>(C.Operator)]); J->SetNumberField(TEXT("value"), C.Value);
        WriteExpression(J, TEXT("leftExpression"), C.LeftExpression);
        WriteExpression(J, TEXT("valueExpression"), C.ValueExpression);
        return J;
    }

    template <typename T, typename F>
    void WriteArray(const FObject& O, const TCHAR* Key, const TArray<T>& Values, F Write)
    {
        TArray<FValue> ArrayValues;
        for (const T& Value : Values) { ArrayValues.Add(MakeShared<FJsonValueObject>(Write(Value))); }
        O->SetArrayField(Key, ArrayValues);
    }

    FObject WriteDocument(const FAkUGCRpgDocument& D)
    {
        FObject O = MakeShared<FJsonObject>();
        O->SetNumberField(TEXT("schemaVersion"), D.SchemaVersion);
        O->SetStringField(TEXT("displayName"), D.DisplayName);
        WriteArray(O, TEXT("units"), D.Units, [](const FAkUGCRpgUnitDefinition& V)
        {
            FObject I = MakeShared<FJsonObject>();
            WriteName(I, TEXT("id"), V.Id); I->SetStringField(TEXT("displayName"), V.DisplayName);
            I->SetNumberField(TEXT("maxHealth"), V.MaxHealth); I->SetNumberField(TEXT("attackDamage"), V.AttackDamage);
            I->SetNumberField(TEXT("attackRange"), V.AttackRange); I->SetStringField(TEXT("faction"), Factions[static_cast<uint8>(V.Faction)]);
            if (V.MoveSpeed != AkUGCRpgLimits::DefaultMoveSpeed) { I->SetNumberField(TEXT("moveSpeed"), V.MoveSpeed); }
            if (V.AttackCooldown != AkUGCRpgLimits::DefaultAttackCooldown) { I->SetNumberField(TEXT("attackCooldown"), V.AttackCooldown); }
            if (V.AcquireRange != 0.0) { I->SetNumberField(TEXT("acquireRange"), V.AcquireRange); }
            if (V.MaxMana != 0.0) { I->SetNumberField(TEXT("maxMana"), V.MaxMana); }
            if (V.ManaRegen != 0.0) { I->SetNumberField(TEXT("manaRegen"), V.ManaRegen); }
            if (V.ThreatWeight != 1.0) { I->SetNumberField(TEXT("threatWeight"), V.ThreatWeight); }
            if (V.BodyRadius != AkUGCRpgLimits::DefaultBodyRadius) { I->SetNumberField(TEXT("bodyRadius"), V.BodyRadius); }
            if (V.ExperienceBounty != 0.0) { I->SetNumberField(TEXT("experienceBounty"), V.ExperienceBounty); }
            if (V.LevelExperience != 0.0) { I->SetNumberField(TEXT("levelExperience"), V.LevelExperience); }
            if (V.LevelHealthGrowth != 0.0) { I->SetNumberField(TEXT("levelHealthGrowth"), V.LevelHealthGrowth); }
            if (V.LevelDamageGrowth != 0.0) { I->SetNumberField(TEXT("levelDamageGrowth"), V.LevelDamageGrowth); }
            if (V.MaxLevel != 1) { I->SetNumberField(TEXT("maxLevel"), V.MaxLevel); }
            if (V.bAutoAcquireIdle) { I->SetBoolField(TEXT("autoAcquire"), true); }
            if (V.Shape != EAkUGCRpgUnitShape::Auto) { I->SetStringField(TEXT("shape"), UnitShapes[static_cast<uint8>(V.Shape)]); }
            if (V.VisualScale != 1.0) { I->SetNumberField(TEXT("visualScale"), V.VisualScale); }
            if (!V.VisualModel.IsEmpty()) { I->SetStringField(TEXT("model"), V.VisualModel); }
            if (!V.VisualColor.IsEmpty()) { I->SetStringField(TEXT("color"), V.VisualColor); }
            if (!V.Abilities.IsEmpty())
            {
                TArray<FValue> Names;
                for (FName Ability : V.Abilities) { Names.Add(MakeShared<FJsonValueString>(Ability.ToString())); }
                I->SetArrayField(TEXT("abilities"), Names);
            }
            if (V.InventorySlots != 0) { I->SetNumberField(TEXT("inventorySlots"), V.InventorySlots); }
            if (!V.Drops.IsEmpty())
            {
                WriteArray(I, TEXT("drops"), V.Drops, [](const FAkUGCRpgDropDefinition& Drop)
                {
                    FObject J = MakeShared<FJsonObject>(); WriteName(J, TEXT("item"), Drop.Item); J->SetNumberField(TEXT("chance"), Drop.Chance); return J;
                });
            }
            return I;
        });
        WriteArray(O, TEXT("items"), D.Items, [](const FAkUGCRpgItemDefinition& V)
        {
            FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
            I->SetStringField(TEXT("displayName"), V.DisplayName);
            if (V.Kind != EAkUGCRpgItemKind::Stash) { I->SetStringField(TEXT("kind"), ItemKinds[static_cast<uint8>(V.Kind)]); }
            if (V.AttackBonus != 0.0) { I->SetNumberField(TEXT("attackBonus"), V.AttackBonus); }
            if (V.HealthBonus != 0.0) { I->SetNumberField(TEXT("healthBonus"), V.HealthBonus); }
            if (V.ManaBonus != 0.0) { I->SetNumberField(TEXT("manaBonus"), V.ManaBonus); }
            if (V.SpeedBonus != 0.0) { I->SetNumberField(TEXT("speedBonus"), V.SpeedBonus); }
            if (!V.UseAbility.IsNone()) { WriteName(I, TEXT("useAbility"), V.UseAbility); }
            return I;
        });
        WriteArray(O, TEXT("entities"), D.Entities, [](const FAkUGCRpgEntityDefinition& V)
        {
            FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id); WriteName(I, TEXT("unitId"), V.UnitId);
            I->SetObjectField(TEXT("location"), WriteVector(V.Location));
            if (!V.Owner.IsNone()) { WriteName(I, TEXT("owner"), V.Owner); }
            return I;
        });
        WriteArray(O, TEXT("regions"), D.Regions, [](const FAkUGCRpgRegionDefinition& V)
        {
            FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
            I->SetObjectField(TEXT("center"), WriteVector(V.Center)); I->SetObjectField(TEXT("extent"), WriteVector(V.Extent)); return I;
        });
        WriteArray(O, TEXT("variables"), D.Variables, [](const FAkUGCRpgVariableDefinition& V)
        {
            FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id); I->SetNumberField(TEXT("initialValue"), V.InitialValue);
            if (V.ArraySize != 0) { I->SetNumberField(TEXT("arraySize"), V.ArraySize); }
            return I;
        });
        WriteArray(O, TEXT("triggers"), D.Triggers, [](const FAkUGCRpgTriggerDefinition& V)
        {
            FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
            I->SetStringField(TEXT("displayName"), V.DisplayName); I->SetBoolField(TEXT("bEnabled"), V.bEnabled);
            I->SetStringField(TEXT("event"), Events[static_cast<uint8>(V.Event)]); WriteName(I, TEXT("eventKey"), V.EventKey);
            if (V.Event == EAkUGCRpgEventType::Timer)
            {
                I->SetNumberField(TEXT("timerPeriodSeconds"), V.TimerPeriodSeconds);
                I->SetBoolField(TEXT("bTimerRepeating"), V.bTimerRepeating);
            }
            WriteArray(I, TEXT("conditions"), V.Conditions, WriteCondition);
            if (!V.Locals.IsEmpty())
            {
                WriteArray(I, TEXT("locals"), V.Locals, [](const FAkUGCRpgVariableDefinition& L)
                {
                    FObject J = MakeShared<FJsonObject>(); WriteName(J, TEXT("id"), L.Id);
                    J->SetNumberField(TEXT("initialValue"), L.InitialValue);
                    if (L.ArraySize != 0) { J->SetNumberField(TEXT("arraySize"), L.ArraySize); }
                    return J;
                });
            }
            if (!V.Parameters.IsEmpty())
            {
                TArray<FValue> Parameters;
                for (FName Parameter : V.Parameters) { Parameters.Add(MakeShared<FJsonValueString>(Parameter.ToString())); }
                I->SetArrayField(TEXT("parameters"), Parameters);
            }
            WriteArray(I, TEXT("actions"), V.Actions, [](const FAkUGCRpgAction& A)
            {
                FObject J = MakeShared<FJsonObject>(); J->SetStringField(TEXT("type"), Actions[static_cast<uint8>(A.Type)]);
                WriteName(J, TEXT("key"), A.Key); J->SetNumberField(TEXT("amount"), A.Amount);
                WriteExpression(J, TEXT("amountExpression"), A.AmountExpression);
                J->SetStringField(TEXT("text"), A.Text);
                if (A.Type == EAkUGCRpgActionType::If) { J->SetObjectField(TEXT("condition"), WriteCondition(A.Condition)); }
                if (!A.Target.IsNone()) { WriteName(J, TEXT("target"), A.Target); }
                if (!(A.Index == FAkUGCRpgOperand())) { J->SetObjectField(TEXT("index"), WriteOperand(A.Index)); }
                if (!A.Arguments.IsEmpty())
                {
                    TArray<FValue> Arguments;
                    for (const FAkUGCRpgExpression& Argument : A.Arguments)
                    {
                        FObject K = MakeShared<FJsonObject>();
                        K->SetObjectField(TEXT("left"), WriteOperand(Argument.Left));
                        K->SetStringField(TEXT("operator"), Arithmetic[static_cast<uint8>(Argument.Operator)]);
                        K->SetObjectField(TEXT("right"), WriteOperand(Argument.Right));
                        Arguments.Add(MakeShared<FJsonValueObject>(K));
                    }
                    J->SetArrayField(TEXT("arguments"), Arguments);
                }
                return J;
            });
            return I;
        });
        if (!D.Abilities.IsEmpty())
        {
            WriteArray(O, TEXT("abilities"), D.Abilities, [](const FAkUGCRpgAbilityDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("displayName"), V.DisplayName);
                I->SetStringField(TEXT("target"), AbilityTargets[static_cast<uint8>(V.Target)]);
                I->SetNumberField(TEXT("range"), V.Range); I->SetNumberField(TEXT("radius"), V.Radius);
                I->SetNumberField(TEXT("manaCost"), V.ManaCost); I->SetNumberField(TEXT("cooldown"), V.Cooldown);
                I->SetNumberField(TEXT("damage"), V.Damage); I->SetNumberField(TEXT("heal"), V.Heal);
                WriteName(I, TEXT("buff"), V.Buff);
                return I;
            });
        }
        if (!D.Buffs.IsEmpty())
        {
            WriteArray(O, TEXT("buffs"), D.Buffs, [](const FAkUGCRpgBuffDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("displayName"), V.DisplayName); I->SetNumberField(TEXT("duration"), V.Duration);
                I->SetNumberField(TEXT("damagePerSecond"), V.DamagePerSecond); I->SetNumberField(TEXT("healPerSecond"), V.HealPerSecond);
                I->SetNumberField(TEXT("moveSpeedMultiplier"), V.MoveSpeedMultiplier);
                I->SetNumberField(TEXT("attackDamageBonus"), V.AttackDamageBonus); I->SetBoolField(TEXT("stun"), V.bStun);
                return I;
            });
        }
        if (!D.Quests.IsEmpty())
        {
            WriteArray(O, TEXT("quests"), D.Quests, [](const FAkUGCRpgQuestDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("displayName"), V.DisplayName); I->SetStringField(TEXT("description"), V.Description);
                WriteArray(I, TEXT("objectives"), V.Objectives, [](const FAkUGCRpgObjectiveDefinition& Out)
                {
                    FObject J = MakeShared<FJsonObject>(); WriteName(J, TEXT("id"), Out.Id); J->SetStringField(TEXT("text"), Out.Text);
                    if (Out.Kind != EAkUGCRpgObjectiveKind::Manual) { J->SetStringField(TEXT("kind"), ObjectiveKinds[static_cast<uint8>(Out.Kind)]); }
                    if (!Out.Target.IsNone()) { WriteName(J, TEXT("target"), Out.Target); }
                    if (Out.Required != 1) { J->SetNumberField(TEXT("required"), Out.Required); }
                    return J;
                });
                return I;
            });
        }
        if (!D.Dialogs.IsEmpty())
        {
            WriteArray(O, TEXT("dialogs"), D.Dialogs, [](const FAkUGCRpgDialogDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("displayName"), V.DisplayName); I->SetStringField(TEXT("message"), V.Message);
                WriteArray(I, TEXT("buttons"), V.Buttons, [](const FAkUGCRpgDialogButtonDefinition& Out)
                {
                    FObject J = MakeShared<FJsonObject>(); WriteName(J, TEXT("id"), Out.Id);
                    J->SetStringField(TEXT("text"), Out.Text); J->SetBoolField(TEXT("enabled"), Out.bEnabled);
                    return J;
                });
                return I;
            });
        }
        if (!D.Players.IsEmpty())
        {
            WriteArray(O, TEXT("players"), D.Players, [](const FAkUGCRpgPlayerDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("displayName"), V.DisplayName);
                I->SetStringField(TEXT("color"), PlayerColors[static_cast<uint8>(V.Color)]);
                I->SetNumberField(TEXT("team"), V.Team);
                if (V.Control != EAkUGCRpgPlayerControl::Human) { I->SetStringField(TEXT("control"), PlayerControls[static_cast<uint8>(V.Control)]); }
                if (!V.bActive) { I->SetBoolField(TEXT("active"), false); }
                if (V.Handicap != 1.0) { I->SetNumberField(TEXT("handicap"), V.Handicap); }
                if (!V.StartLocation.IsZero()) { I->SetObjectField(TEXT("startLocation"), WriteVector(V.StartLocation)); }
                return I;
            });
        }
        if (!D.Sounds.IsEmpty())
        {
            WriteArray(O, TEXT("sounds"), D.Sounds, [](const FAkUGCRpgSoundDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("displayName"), V.DisplayName);
                I->SetStringField(TEXT("assetPath"), V.AssetPath);
                if (V.Volume != 1.0) { I->SetNumberField(TEXT("volume"), V.Volume); }
                if (V.Pitch != 1.0) { I->SetNumberField(TEXT("pitch"), V.Pitch); }
                if (V.bLoop) { I->SetBoolField(TEXT("loop"), true); }
                if (!V.b3D) { I->SetBoolField(TEXT("b3D"), false); }
                return I;
            });
        }
        if (!D.Ui.IsEmpty())
        {
            WriteArray(O, TEXT("ui"), D.Ui, [](const FAkUGCRpgUiElement& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                if (!V.Text.IsEmpty()) { I->SetStringField(TEXT("text"), V.Text); }
                if (V.Kind != EAkUGCRpgUiElementKind::Text) { I->SetStringField(TEXT("kind"), UiKinds[static_cast<uint8>(V.Kind)]); }
                if (V.Anchor != EAkUGCRpgUiAnchor::BottomLeft) { I->SetStringField(TEXT("anchor"), UiAnchors[static_cast<uint8>(V.Anchor)]); }
                if (!V.Offset.IsZero()) { I->SetObjectField(TEXT("offset"), WriteVector2(V.Offset)); }
                if (V.Size != FVector2D(320.0, 40.0)) { I->SetObjectField(TEXT("size"), WriteVector2(V.Size)); }
                if (V.Depth != 0) { I->SetNumberField(TEXT("depth"), V.Depth); }
                if (V.Color != EAkUGCRpgUiColor::White) { I->SetStringField(TEXT("color"), UiColors[static_cast<uint8>(V.Color)]); }
                if (!V.ValueVariable.IsNone()) { WriteName(I, TEXT("valueVariable"), V.ValueVariable); }
                if (V.MaxValue != AkUGCRpgLimits::DefaultUiBarMax) { I->SetNumberField(TEXT("maxValue"), V.MaxValue); }
                return I;
            });
        }
        if (!D.Terrain.IsEmpty())
        {
            WriteArray(O, TEXT("terrain"), D.Terrain, [](const FAkUGCRpgTerrainPatch& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetObjectField(TEXT("center"), WriteVector(V.Center)); I->SetObjectField(TEXT("extent"), WriteVector(V.Extent));
                I->SetStringField(TEXT("kind"), TerrainKinds[static_cast<uint8>(V.Kind)]);
                I->SetBoolField(TEXT("bBlocking"), V.bBlocking);
                return I;
            });
        }
        if (!D.Doodads.IsEmpty())
        {
            WriteArray(O, TEXT("doodads"), D.Doodads, [](const FAkUGCRpgDoodadDefinition& V)
            {
                FObject I = MakeShared<FJsonObject>(); WriteName(I, TEXT("id"), V.Id);
                I->SetStringField(TEXT("kind"), DoodadKinds[static_cast<uint8>(V.Kind)]);
                I->SetObjectField(TEXT("location"), WriteVector(V.Location));
                if (V.Yaw != 0.0) { I->SetNumberField(TEXT("yaw"), V.Yaw); }
                if (V.Scale != 1.0) { I->SetNumberField(TEXT("scale"), V.Scale); }
                I->SetBoolField(TEXT("bBlocking"), V.bBlocking);
                if (V.Health != 0) { I->SetNumberField(TEXT("health"), V.Health); }
                if (!V.YieldItem.IsNone())
                {
                    WriteName(I, TEXT("yieldItem"), V.YieldItem);
                    if (V.YieldCount != 1) { I->SetNumberField(TEXT("yieldCount"), V.YieldCount); }
                }
                return I;
            });
        }
        if (AkUGCRpgHasHeightmap(D))
        {
            const FAkUGCRpgHeightmap& H = D.Heightmap;
            FObject Map = MakeShared<FJsonObject>();
            Map->SetObjectField(TEXT("origin"), WriteVector(H.Origin));
            Map->SetNumberField(TEXT("cellSize"), H.CellSize);
            Map->SetNumberField(TEXT("columns"), H.Columns);
            Map->SetNumberField(TEXT("rows"), H.Rows);
            TArray<FValue> Heights;
            for (const double Height : H.Heights) { Heights.Add(MakeShared<FJsonValueNumber>(Height)); }
            Map->SetArrayField(TEXT("heights"), Heights);
            const bool bAnySurface = H.Surfaces.ContainsByPredicate(
                [](EAkUGCRpgTerrainKind Kind) { return Kind != EAkUGCRpgTerrainKind::Grass; });
            if (bAnySurface)
            {
                TArray<FValue> Surfaces;
                for (const EAkUGCRpgTerrainKind Kind : H.Surfaces)
                {
                    Surfaces.Add(MakeShared<FJsonValueNumber>(static_cast<uint8>(Kind)));
                }
                Map->SetArrayField(TEXT("surfaces"), Surfaces);
            }
            if (!H.Palette.IsEmpty())
            {
                TArray<FValue> Palette;
                for (const EAkUGCRpgTerrainKind Kind : H.Palette)
                {
                    Palette.Add(MakeShared<FJsonValueNumber>(static_cast<uint8>(Kind)));
                }
                Map->SetArrayField(TEXT("palette"), Palette);
                const auto WriteLayer = [&Map](const TCHAR* Key, const TArray<uint8>& Array, bool bAnyNonZero)
                {
                    if (!bAnyNonZero) { return; }
                    TArray<FValue> Values;
                    for (const uint8 Value : Array) { Values.Add(MakeShared<FJsonValueNumber>(Value)); }
                    Map->SetArrayField(Key, Values);
                };
                const auto AnyNonZero = [](const TArray<uint8>& Array)
                {
                    return Array.ContainsByPredicate([](uint8 Value) { return Value != 0; });
                };
                WriteLayer(TEXT("base"), H.BaseLayers, AnyNonZero(H.BaseLayers));
                // Overlay and blend are a pair: a texture that never shows is not written at all.
                const bool bAnyBlend = AnyNonZero(H.BlendWeights);
                WriteLayer(TEXT("overlay"), H.OverlayLayers, bAnyBlend);
                WriteLayer(TEXT("blend"), H.BlendWeights, bAnyBlend);
            }
            O->SetObjectField(TEXT("heightmap"), Map);
        }
        return O;
    }
}

bool FAkUGCRpgDocumentCodec::Validate(const FAkUGCRpgDocument& D, FString* Error)
{
    using namespace AkUGCRpgDocumentPrivate;
    if (D.SchemaVersion != 1) { return Fail(Error, TEXT("Only RPG schemaVersion 1 is supported.")); }
    if (!Text(D.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)) { return Fail(Error, TEXT("Invalid RPG display name.")); }
    if (D.Units.Num() > AkUGCRpgLimits::MaxUnits || D.Items.Num() > AkUGCRpgLimits::MaxItems
        || D.Entities.Num() > AkUGCRpgLimits::MaxEntities || D.Regions.Num() > AkUGCRpgLimits::MaxRegions
        || D.Variables.Num() > AkUGCRpgLimits::MaxVariables || D.Triggers.Num() > AkUGCRpgLimits::MaxTriggers
        || D.Players.Num() > AkUGCRpgLimits::MaxPlayers || D.Sounds.Num() > AkUGCRpgLimits::MaxSounds
        || D.Ui.Num() > AkUGCRpgLimits::MaxUiElements)
    {
        return Fail(Error, TEXT("RPG document exceeds its array budget."));
    }
    TSet<FName> AllIds, UnitIds, ItemIds, EntityIds, RegionIds, VariableIds, StashItemIds, CarriedItemIds, DoodadIds, PlayerIds;
    /** Element count of every declared array variable; LocalIds/ActiveArraySizes are rebuilt per trigger. */
    TMap<FName, int32> GlobalArraySizes, ActiveArraySizes;
    TSet<FName> LocalIds;
    const auto Register = [&AllIds, Error](FName Id, TSet<FName>* Category)
    {
        if (!Identifier(Id.ToString()) || Id.IsNone() || AllIds.Contains(Id))
        {
            return Fail(Error, FString::Printf(TEXT("Invalid or duplicate RPG ID '%s'."), *Id.ToString()));
        }
        AllIds.Add(Id);
        if (Category) { Category->Add(Id); }
        return true;
    };
    for (const auto& U : D.Units)
    {
        if (!Register(U.Id, &UnitIds)) { return false; }
        if (!Text(U.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)
            || !FMath::IsFinite(U.MaxHealth) || U.MaxHealth < 1.0 || U.MaxHealth > 100000.0
            || !FMath::IsFinite(U.AttackDamage) || U.AttackDamage < 0.0 || U.AttackDamage > AkUGCRpgLimits::MaxDamage
            || !FMath::IsFinite(U.AttackRange) || U.AttackRange < 10.0 || U.AttackRange > 10000.0
            || !FMath::IsFinite(U.MoveSpeed) || U.MoveSpeed < 0.0 || U.MoveSpeed > AkUGCRpgLimits::MaxMoveSpeed
            || !FMath::IsFinite(U.AttackCooldown) || U.AttackCooldown < 0.1 || U.AttackCooldown > 60.0
            || !FMath::IsFinite(U.AcquireRange) || U.AcquireRange < 0.0 || U.AcquireRange > AkUGCRpgLimits::MaxAcquireRange
            || !FMath::IsFinite(U.ThreatWeight) || U.ThreatWeight < 0.0 || U.ThreatWeight > 100.0
            || !FMath::IsFinite(U.BodyRadius) || U.BodyRadius < 5.0 || U.BodyRadius > AkUGCRpgLimits::MaxBodyRadius
            || !FMath::IsFinite(U.VisualScale) || U.VisualScale < 0.2 || U.VisualScale > 4.0
            || static_cast<uint8>(U.Shape) > static_cast<uint8>(EAkUGCRpgUnitShape::Cone)
            || (!U.VisualModel.IsEmpty() && (!U.VisualModel.StartsWith(TEXT("/Game/")) || U.VisualModel.Contains(TEXT(".."))))
            || (!U.VisualColor.IsEmpty() && !IsHexColor(U.VisualColor))
            || !FMath::IsFinite(U.ExperienceBounty) || U.ExperienceBounty < 0.0 || U.ExperienceBounty > AkUGCRpgLimits::MaxDamage
            || !FMath::IsFinite(U.LevelExperience) || U.LevelExperience < 0.0 || U.LevelExperience > AkUGCRpgLimits::MaxDamage
            || !FMath::IsFinite(U.LevelHealthGrowth) || U.LevelHealthGrowth < 0.0 || U.LevelHealthGrowth > AkUGCRpgLimits::MaxDamage
            || !FMath::IsFinite(U.LevelDamageGrowth) || U.LevelDamageGrowth < 0.0 || U.LevelDamageGrowth > AkUGCRpgLimits::MaxDamage
            || U.MaxLevel < 1 || U.MaxLevel > AkUGCRpgLimits::MaxHeroLevel
            || (U.MaxLevel > 1 && U.LevelExperience <= 0.0)
            || static_cast<uint8>(U.Faction) >= UE_ARRAY_COUNT(Factions)) { return Fail(Error, TEXT("Invalid RPG unit definition.")); }
    }
    for (const auto& I : D.Items)
    {
        if (!Register(I.Id, &ItemIds)) { return false; }
        if (!Text(I.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)) { return Fail(Error, TEXT("Invalid RPG item name.")); }
        const bool bStash = I.Kind == EAkUGCRpgItemKind::Stash;
        const bool bDefaultEffects = I.AttackBonus == 0.0 && I.HealthBonus == 0.0 && I.ManaBonus == 0.0 && I.SpeedBonus == 0.0 && I.UseAbility.IsNone();
        if (static_cast<uint8>(I.Kind) >= UE_ARRAY_COUNT(ItemKinds) || (bStash && !bDefaultEffects)
            || (I.Kind == EAkUGCRpgItemKind::Consumable && I.UseAbility.IsNone())
            || !FMath::IsFinite(I.AttackBonus) || I.AttackBonus < 0.0 || I.AttackBonus > AkUGCRpgLimits::MaxDamage
            || !FMath::IsFinite(I.HealthBonus) || I.HealthBonus < 0.0 || I.HealthBonus > 100000.0
            || !FMath::IsFinite(I.ManaBonus) || I.ManaBonus < 0.0 || I.ManaBonus > 100000.0
            || !FMath::IsFinite(I.SpeedBonus) || I.SpeedBonus < 0.0 || I.SpeedBonus > 1000.0)
        {
            return Fail(Error, TEXT("Invalid RPG item: Stash items carry no effects, Consumables need a use ability, bonuses are nonnegative and bounded."));
        }
        (bStash ? StashItemIds : CarriedItemIds).Add(I.Id);
    }
    for (const auto& P : D.Players)
    {
        if (!Register(P.Id, &PlayerIds)) { return false; }
        if (!Text(P.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)
            || P.Team < 0 || P.Team >= AkUGCRpgLimits::MaxTeams
            || static_cast<uint8>(P.Color) >= UE_ARRAY_COUNT(PlayerColors)
            || static_cast<uint8>(P.Control) >= UE_ARRAY_COUNT(PlayerControls)
            || !FMath::IsFinite(P.Handicap) || P.Handicap < AkUGCRpgLimits::MinHandicap || P.Handicap > AkUGCRpgLimits::MaxHandicap
            || !Vector(P.StartLocation)) { return Fail(Error, TEXT("Invalid RPG player slot.")); }
    }
    TSet<FName> SoundIds;
    for (const auto& S : D.Sounds)
    {
        if (!Register(S.Id, &SoundIds)) { return false; }
        if (!Text(S.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength)
            || !ContentPath(S.AssetPath)
            || !FMath::IsFinite(S.Volume) || S.Volume < 0.0 || S.Volume > 1.0
            || !FMath::IsFinite(S.Pitch) || S.Pitch < AkUGCRpgLimits::MinSoundPitch
            || S.Pitch > AkUGCRpgLimits::MaxSoundPitch)
        {
            return Fail(Error, TEXT("Invalid RPG sound: needs a content asset path, volume 0..1 and pitch 0.25..4."));
        }
    }
    for (const auto& E : D.Entities)
    {
        if (!Register(E.Id, &EntityIds)) { return false; }
        if (!UnitIds.Contains(E.UnitId) || !Vector(E.Location)) { return Fail(Error, TEXT("RPG entity has invalid unit reference or location.")); }
        if (!E.Owner.IsNone() && !PlayerIds.Contains(E.Owner)) { return Fail(Error, TEXT("RPG entity owner is not a player slot.")); }
    }
    for (const auto& R : D.Regions)
    {
        if (!Register(R.Id, &RegionIds)) { return false; }
        if (!Vector(R.Center) || !Vector(R.Extent, true)) { return Fail(Error, TEXT("Invalid RPG region bounds.")); }
    }
    for (const auto& V : D.Variables)
    {
        if (!Register(V.Id, &VariableIds)) { return false; }
        if (V.ArraySize < 0 || V.ArraySize > AkUGCRpgLimits::MaxArraySize)
        {
            return Fail(Error, TEXT("RPG variable arraySize must be 0..64."));
        }
        if (V.ArraySize > 0) { GlobalArraySizes.Add(V.Id, V.ArraySize); }
    }
    if (D.Terrain.Num() > AkUGCRpgLimits::MaxTerrainPatches || D.Doodads.Num() > AkUGCRpgLimits::MaxDoodads)
    {
        return Fail(Error, TEXT("RPG document exceeds its terrain/doodad budget."));
    }
    for (const auto& P : D.Terrain)
    {
        if (!Register(P.Id, nullptr)) { return false; }
        if (!Vector(P.Center) || !Vector(P.Extent) || static_cast<uint8>(P.Kind) >= UE_ARRAY_COUNT(TerrainKinds)
            || FMath::Abs(P.Center.Z) > AkUGCRpgLimits::MaxTerrainHeight
            || P.Extent.X < AkUGCRpgLimits::MinTerrainHalfExtent || P.Extent.X > AkUGCRpgLimits::MaxTerrainHalfExtent
            || P.Extent.Y < AkUGCRpgLimits::MinTerrainHalfExtent || P.Extent.Y > AkUGCRpgLimits::MaxTerrainHalfExtent
            || P.Extent.Z < AkUGCRpgLimits::MinTerrainThickness || P.Extent.Z > AkUGCRpgLimits::MaxTerrainThickness)
        {
            return Fail(Error, TEXT("Invalid RPG terrain patch: height within ±5000, half extents 50..20000, thickness 5..2000."));
        }
    }
    for (const auto& Doodad : D.Doodads)
    {
        if (!Register(Doodad.Id, &DoodadIds)) { return false; }
        if (!Vector(Doodad.Location) || static_cast<uint8>(Doodad.Kind) >= UE_ARRAY_COUNT(DoodadKinds)
            || !FMath::IsFinite(Doodad.Yaw) || FMath::Abs(Doodad.Yaw) > 180.0
            || !FMath::IsFinite(Doodad.Scale) || Doodad.Scale < AkUGCRpgLimits::MinDoodadScale || Doodad.Scale > AkUGCRpgLimits::MaxDoodadScale)
        {
            return Fail(Error, TEXT("Invalid RPG doodad: yaw within ±180, scale 0.25..4, finite placement."));
        }
        if (Doodad.Health < 0 || Doodad.Health > AkUGCRpgLimits::MaxDoodadHealth)
        {
            return Fail(Error, TEXT("Invalid RPG doodad health: 0 (indestructible) or 1..5000."));
        }
        if (Doodad.Health == 0 && (!Doodad.YieldItem.IsNone() || Doodad.YieldCount != 1))
        {
            return Fail(Error, TEXT("RPG doodad yield requires destructible health."));
        }
        if (Doodad.YieldCount < 1 || Doodad.YieldCount > AkUGCRpgLimits::MaxDoodadYield)
        {
            return Fail(Error, TEXT("Invalid RPG doodad yieldCount: 1..999."));
        }
        if (!Doodad.YieldItem.IsNone() && !ItemIds.Contains(Doodad.YieldItem))
        {
            return Fail(Error, TEXT("RPG doodad yieldItem references a missing item."));
        }
    }
    // Heights are the source of truth: a present-but-broken grid must fail instead of silently vanishing.
    const FAkUGCRpgHeightmap& Heightmap = D.Heightmap;
    const bool bDeclaredHeightmap = !Heightmap.Heights.IsEmpty() || !Heightmap.Surfaces.IsEmpty() || !Heightmap.Palette.IsEmpty();
    if (bDeclaredHeightmap)
    {
        const FAkUGCRpgHeightmap& H = D.Heightmap;
        if (H.Columns < AkUGCRpgLimits::MinHeightmapCellsPerAxis || H.Columns > AkUGCRpgLimits::MaxHeightmapCellsPerAxis
            || H.Rows < AkUGCRpgLimits::MinHeightmapCellsPerAxis || H.Rows > AkUGCRpgLimits::MaxHeightmapCellsPerAxis
            || !FMath::IsFinite(H.CellSize) || H.CellSize < AkUGCRpgLimits::MinHeightmapCellSize
            || H.CellSize > AkUGCRpgLimits::MaxHeightmapCellSize
            || !Vector(H.Origin) || H.Heights.Num() != H.Columns * H.Rows)
        {
            return Fail(Error, TEXT("Invalid RPG heightmap: 4..64 cells per axis, cellSize 50..2000, heights = columns*rows."));
        }
        for (const double Height : H.Heights)
        {
            if (!FMath::IsFinite(Height) || FMath::Abs(Height) > AkUGCRpgLimits::MaxTerrainHeight)
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: heights must be finite and within ±5000."));
            }
        }
        if (!H.Surfaces.IsEmpty())
        {
            bool bAnySurface = false;
            for (const EAkUGCRpgTerrainKind Kind : H.Surfaces)
            {
                if (static_cast<uint8>(Kind) >= UE_ARRAY_COUNT(TerrainKinds)) { return Fail(Error, TEXT("Invalid RPG heightmap surface kind.")); }
                bAnySurface = bAnySurface || Kind != EAkUGCRpgTerrainKind::Grass;
            }
            if (H.Surfaces.Num() != H.Columns * H.Rows || !bAnySurface)
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: surfaces must match columns*rows and never be all Grass."));
            }
        }
        if (!H.Palette.IsEmpty())
        {
            if (!H.Surfaces.IsEmpty())
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: surfaces and palette cannot be combined."));
            }
            if (H.Palette.Num() > AkUGCRpgLimits::MaxHeightmapPalette)
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: palette holds at most 4 kinds."));
            }
            for (int32 Slot = 0; Slot < H.Palette.Num(); ++Slot)
            {
                if (H.Palette.FindLast(H.Palette[Slot]) != Slot)
                {
                    return Fail(Error, TEXT("Invalid RPG heightmap: palette must not repeat a ground kind."));
                }
            }
            for (const EAkUGCRpgTerrainKind Kind : H.Palette)
            {
                if (static_cast<uint8>(Kind) >= UE_ARRAY_COUNT(TerrainKinds)) { return Fail(Error, TEXT("Invalid RPG heightmap palette kind.")); }
            }
            if (H.BaseLayers.Num() != H.Heights.Num() && !H.BaseLayers.IsEmpty())
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: base must match columns*rows."));
            }
            // Overlay and blend are optional as a pair: an empty pair means every cell shows only its floor.
            if (H.OverlayLayers.IsEmpty() != H.BlendWeights.IsEmpty())
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: overlay and blend must match columns*rows."));
            }
            const bool bLayered = !H.OverlayLayers.IsEmpty();
            if (bLayered && (H.OverlayLayers.Num() != H.Heights.Num() || H.BlendWeights.Num() != H.Heights.Num()))
            {
                return Fail(Error, TEXT("Invalid RPG heightmap: overlay and blend must match columns*rows."));
            }
            for (int32 Index = 0; Index < H.Heights.Num(); ++Index)
            {
                const int32 FloorSlot = H.BaseLayers.IsValidIndex(Index) ? H.BaseLayers[Index] : 0;
                if (FloorSlot >= H.Palette.Num())
                {
                    return Fail(Error, TEXT("Invalid RPG heightmap: layer indices must point into the palette."));
                }
                if (!bLayered) { continue; }
                if (H.OverlayLayers[Index] >= H.Palette.Num())
                {
                    return Fail(Error, TEXT("Invalid RPG heightmap: layer indices must point into the palette."));
                }
                if (H.BlendWeights[Index] == 0)
                {
                    if (H.OverlayLayers[Index] != 0) { return Fail(Error, TEXT("Invalid RPG heightmap: overlay needs a non-zero blend.")); }
                    continue;
                }
                if (H.OverlayLayers[Index] == FloorSlot)
                {
                    return Fail(Error, TEXT("Invalid RPG heightmap: overlay must differ from the floor layer."));
                }
            }
        }
        else if (!H.BaseLayers.IsEmpty() || !H.OverlayLayers.IsEmpty() || !H.BlendWeights.IsEmpty())
        {
            return Fail(Error, TEXT("Invalid RPG heightmap: layer arrays require a palette."));
        }
    }
    if (D.Abilities.Num() > AkUGCRpgLimits::MaxAbilities || D.Buffs.Num() > AkUGCRpgLimits::MaxBuffs)
    {
        return Fail(Error, TEXT("RPG document exceeds its ability/buff budget."));
    }
    TSet<FName> BuffIds, AbilityIds;
    for (const auto& B : D.Buffs)
    {
        if (!Register(B.Id, &BuffIds)) { return false; }
        if (!Text(B.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)
            || !FMath::IsFinite(B.Duration) || B.Duration < 0.1 || B.Duration > 3600.0
            || !FMath::IsFinite(B.DamagePerSecond) || B.DamagePerSecond < 0.0 || B.DamagePerSecond > 10000.0
            || !FMath::IsFinite(B.HealPerSecond) || B.HealPerSecond < 0.0 || B.HealPerSecond > 10000.0
            || !FMath::IsFinite(B.MoveSpeedMultiplier) || B.MoveSpeedMultiplier < 0.0 || B.MoveSpeedMultiplier > 5.0
            || !FMath::IsFinite(B.AttackDamageBonus) || FMath::Abs(B.AttackDamageBonus) > AkUGCRpgLimits::MaxDamage)
        {
            return Fail(Error, TEXT("Invalid RPG buff: duration 0.1..3600, per-second 0..10000, speed x0..5, attack bonus within ±100000."));
        }
    }
    for (const auto& A : D.Abilities)
    {
        if (!Register(A.Id, &AbilityIds)) { return false; }
        const bool bAimed = A.Target == EAkUGCRpgAbilityTarget::Enemy || A.Target == EAkUGCRpgAbilityTarget::Ally;
        if (!Text(A.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true) || static_cast<uint8>(A.Target) >= UE_ARRAY_COUNT(AbilityTargets)
            || !FMath::IsFinite(A.Range) || A.Range < 0.0 || A.Range > 5000.0 || (!bAimed && A.Range != 0.0)
            || !FMath::IsFinite(A.Radius) || A.Radius < 0.0 || A.Radius > 2000.0
            || !FMath::IsFinite(A.ManaCost) || A.ManaCost < 0.0 || A.ManaCost > 100000.0
            || !FMath::IsFinite(A.Cooldown) || A.Cooldown < 0.0 || A.Cooldown > 600.0
            || !FMath::IsFinite(A.Damage) || A.Damage < 0.0 || A.Damage > AkUGCRpgLimits::MaxDamage
            || !FMath::IsFinite(A.Heal) || A.Heal < 0.0 || A.Heal > AkUGCRpgLimits::MaxDamage
            || (!A.Buff.IsNone() && !BuffIds.Contains(A.Buff)))
        {
            return Fail(Error, TEXT("Invalid RPG ability: range 0..5000 (0 for Self/NoTarget), radius 0..2000, cost/cooldown/effects in budget, registered buff."));
        }
    }
    if (D.Quests.Num() > AkUGCRpgLimits::MaxQuests) { return Fail(Error, TEXT("RPG document exceeds its quest budget.")); }
    TSet<FName> QuestIds, ObjectiveIds;
    for (const auto& Q : D.Quests)
    {
        if (!Register(Q.Id, &QuestIds)) { return false; }
        if (!Text(Q.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)
            || !Text(Q.Description, AkUGCRpgLimits::MaxTextLength)
            || Q.Objectives.IsEmpty() || Q.Objectives.Num() > AkUGCRpgLimits::MaxObjectivesPerQuest)
        {
            return Fail(Error, TEXT("Invalid RPG quest: a title, a description and 1..8 objectives."));
        }
        for (const auto& Objective : Q.Objectives)
        {
            // Objectives are globally unique so AdvanceObjective/QuestProgress can name one directly.
            if (!Register(Objective.Id, &ObjectiveIds)) { return false; }
            const bool bKill = Objective.Kind == EAkUGCRpgObjectiveKind::Kill;
            if (!Text(Objective.Text, AkUGCRpgLimits::MaxTextLength, true)
                || static_cast<uint8>(Objective.Kind) >= UE_ARRAY_COUNT(ObjectiveKinds)
                || Objective.Required < 1 || Objective.Required > AkUGCRpgLimits::MaxObjectiveRequired
                || (bKill ? !UnitIds.Contains(Objective.Target) : !Objective.Target.IsNone()))
            {
                return Fail(Error, TEXT("Invalid RPG objective: text, required 1..999, and a registered unit target exactly on Kill objectives."));
            }
        }
    }
    if (D.Dialogs.Num() > AkUGCRpgLimits::MaxDialogs) { return Fail(Error, TEXT("RPG document exceeds its dialog budget.")); }
    TSet<FName> DialogIds, DialogButtonIds;
    for (const auto& Dialog : D.Dialogs)
    {
        if (!Register(Dialog.Id, &DialogIds)) { return false; }
        if (!Text(Dialog.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength)
            || !Text(Dialog.Message, AkUGCRpgLimits::MaxTextLength, true)
            || Dialog.Buttons.IsEmpty() || Dialog.Buttons.Num() > AkUGCRpgLimits::MaxDialogButtons)
        {
            return Fail(Error, TEXT("Invalid RPG dialog: optional title, a message and 1..8 buttons."));
        }
        FName Missing;
        VisitPlaceholders(Dialog.Message, [&](int32, int32, FName Id) { if (Missing.IsNone() && !VariableIds.Contains(Id)) { Missing = Id; } });
        if (!Missing.IsNone()) { return Fail(Error, FString::Printf(TEXT("Dialog placeholder {%s} is not a registered variable."), *Missing.ToString())); }
        for (const auto& Button : Dialog.Buttons)
        {
            // Button ids are globally unique too: DialogButtonClicked and SetDialogButtonEnabled name them alone.
            if (!Register(Button.Id, &DialogButtonIds)) { return false; }
            if (!Text(Button.Text, AkUGCRpgLimits::MaxTextLength, true))
            {
                return Fail(Error, TEXT("Invalid RPG dialog button: a caption is required."));
            }
        }
    }
    for (const auto& U : D.Units)
    {
        TSet<FName> Owned;
        bool bBadList = false;
        for (FName Ability : U.Abilities)        {
            bool bDuplicate = false;
            Owned.Add(Ability, &bDuplicate);
            bBadList |= bDuplicate || !AbilityIds.Contains(Ability);
        }
        for (const auto& Drop : U.Drops)
        {
            bBadList |= !ItemIds.Contains(Drop.Item) || !FMath::IsFinite(Drop.Chance) || Drop.Chance <= 0.0 || Drop.Chance > 1.0;
        }
        if (bBadList || U.Abilities.Num() > AkUGCRpgLimits::MaxAbilitiesPerUnit || U.Drops.Num() > AkUGCRpgLimits::MaxDropsPerUnit
            || U.InventorySlots < 0 || U.InventorySlots > AkUGCRpgLimits::MaxInventorySlots
            || !FMath::IsFinite(U.MaxMana) || U.MaxMana < 0.0 || U.MaxMana > 100000.0
            || !FMath::IsFinite(U.ManaRegen) || U.ManaRegen < 0.0 || U.ManaRegen > 1000.0)
        {
            return Fail(Error, TEXT("Invalid RPG unit mana/abilities/inventory: mana 0..100000, regen 0..1000, up to 4 distinct registered abilities, 0..6 slots, up to 8 drops with chance in (0,1]."));
        }
    }
    for (const auto& I : D.Items)
    {
        if (!I.UseAbility.IsNone() && !AbilityIds.Contains(I.UseAbility)) { return Fail(Error, TEXT("RPG item useAbility references a missing ability.")); }
    }
    TSet<FName> TriggerIds;
    for (const auto& T : D.Triggers) { if (!Register(T.Id, &TriggerIds)) { return false; } }
    const auto UnitKey = [&EntityIds](FName Key, bool bHasTriggeringUnit)
    {
        return Key.IsNone() ? bHasTriggeringUnit : EntityIds.Contains(Key);
    };
    const auto FindTrigger = [&](FName Id) -> const FAkUGCRpgTriggerDefinition*
    {
        for (const auto& T : D.Triggers) { if (T.Id == Id) { return &T; } }
        return nullptr;
    };
    /** Locals resolve before globals; validation keeps the two namespaces disjoint, so one lookup is enough. */
    const auto IsScalarVariable = [&](FName Id)
    {
        return (VariableIds.Contains(Id) || LocalIds.Contains(Id)) && !ActiveArraySizes.Contains(Id);
    };
    const auto IsArrayVariable = [&](FName Id) { return ActiveArraySizes.Contains(Id); };
    /** SetVariable/AddVariable index: a constant element or a scalar variable holding the element. */
    const auto ValidIndexOperand = [&](const FAkUGCRpgOperand& I)
    {
        if (!I.IndexKey.IsNone() || I.MaxValue != 0) { return false; }
        if (I.Type == EAkUGCRpgOperandType::Literal) { return I.Value >= 0 && I.Value < AkUGCRpgLimits::MaxArraySize; }
        return I.Type == EAkUGCRpgOperandType::Variable && I.Value == 0 && IsScalarVariable(I.Key);
    };
    const auto ValidOperand = [&](const FAkUGCRpgOperand& O, bool bHasTriggeringUnit)
    {
        const bool bNoNumbers = O.Value == 0 && O.MaxValue == 0;
        // indexKey belongs to IndexedVariable alone.
        if (O.Type != EAkUGCRpgOperandType::IndexedVariable && !O.IndexKey.IsNone()) { return false; }
        switch (O.Type)
        {
        case EAkUGCRpgOperandType::Literal: return O.Key.IsNone() && O.MaxValue == 0;
        case EAkUGCRpgOperandType::Variable: return bNoNumbers && IsScalarVariable(O.Key);
        case EAkUGCRpgOperandType::Random:
            return O.Key.IsNone() && O.Value <= O.MaxValue
                && FMath::Abs(O.Value) <= AkUGCRpgLimits::MaxRandomRange && FMath::Abs(O.MaxValue) <= AkUGCRpgLimits::MaxRandomRange;
        case EAkUGCRpgOperandType::ItemCount: return bNoNumbers && StashItemIds.Contains(O.Key);
        case EAkUGCRpgOperandType::UnitHealth: return bNoNumbers && UnitKey(O.Key, bHasTriggeringUnit);
        case EAkUGCRpgOperandType::AliveUnits: return bNoNumbers && UnitIds.Contains(O.Key);
        case EAkUGCRpgOperandType::ElapsedSeconds:
        case EAkUGCRpgOperandType::KillCount: return bNoNumbers && O.Key.IsNone();
        case EAkUGCRpgOperandType::UnitMana: return bNoNumbers && UnitKey(O.Key, bHasTriggeringUnit);
        case EAkUGCRpgOperandType::UnitHasBuff: return bNoNumbers && bHasTriggeringUnit && BuffIds.Contains(O.Key);
        case EAkUGCRpgOperandType::UnitItemCount: return bNoNumbers && bHasTriggeringUnit && CarriedItemIds.Contains(O.Key);
        case EAkUGCRpgOperandType::UnitFreeSlots: return bNoNumbers && UnitKey(O.Key, bHasTriggeringUnit);
        case EAkUGCRpgOperandType::QuestState: return bNoNumbers && QuestIds.Contains(O.Key);
        case EAkUGCRpgOperandType::QuestProgress: return bNoNumbers && ObjectiveIds.Contains(O.Key);
        case EAkUGCRpgOperandType::DoodadHealth: return bNoNumbers && DoodadIds.Contains(O.Key);
        case EAkUGCRpgOperandType::DialogVisible: return bNoNumbers && DialogIds.Contains(O.Key);
        case EAkUGCRpgOperandType::DialogButtonClicks: return bNoNumbers && DialogButtonIds.Contains(O.Key);
        case EAkUGCRpgOperandType::IndexedVariable:
        {
            if (!IsArrayVariable(O.Key) || O.MaxValue != 0) { return false; }
            if (O.IndexKey.IsNone()) { return O.Value >= 0 && O.Value < ActiveArraySizes[O.Key]; }
            return O.Value == 0 && IsScalarVariable(O.IndexKey);
        }
        default: return false;
        }
    };
    // A bare literal belongs in the owning Amount/Value field, never in an expression.
    const auto ValidExpression = [&](const FAkUGCRpgExpression& X, bool bHasTriggeringUnit)
    {
        if (static_cast<uint8>(X.Operator) >= UE_ARRAY_COUNT(Arithmetic) || !ValidOperand(X.Left, bHasTriggeringUnit)) { return false; }
        if (X.Operator == EAkUGCRpgArithmetic::None)
        {
            return X.Right == FAkUGCRpgOperand() && X.Left.Type != EAkUGCRpgOperandType::Literal;
        }
        return ValidOperand(X.Right, bHasTriggeringUnit);
    };
    int32 TotalOperations = 0;
    for (const auto& T : D.Triggers)
    {
        if (!Text(T.DisplayName, AkUGCRpgLimits::MaxDisplayNameLength, true)
            || static_cast<uint8>(T.Event) >= UE_ARRAY_COUNT(Events)) { return Fail(Error, TEXT("Invalid RPG trigger name/event.")); }
        if (!FMath::IsFinite(T.TimerPeriodSeconds) || T.TimerPeriodSeconds < AkUGCRpgLimits::MinTimerPeriod
            || T.TimerPeriodSeconds > AkUGCRpgLimits::MaxTimerPeriod
            || (T.Event != EAkUGCRpgEventType::Timer && (T.TimerPeriodSeconds != 1.0 || T.bTimerRepeating)))
        { return Fail(Error, TEXT("Invalid timer configuration: only Timer events accept a 0.05..3600 second period/repeat flag.")); }
        // Locals are scoped to this trigger and may not shadow any global ID.
        if (T.Locals.Num() > AkUGCRpgLimits::MaxLocalsPerTrigger) { return Fail(Error, TEXT("RPG trigger exceeds its local variable budget.")); }
        LocalIds.Reset();
        ActiveArraySizes = GlobalArraySizes;
        for (const auto& L : T.Locals)
        {
            if (L.ArraySize < 0 || L.ArraySize > AkUGCRpgLimits::MaxArraySize)
            {
                return Fail(Error, TEXT("RPG local variable arraySize must be 0..64."));
            }
            if (AllIds.Contains(L.Id) || LocalIds.Contains(L.Id))
            {
                return Fail(Error, FString::Printf(TEXT("RPG local variable '%s' duplicates a global or local ID."), *L.Id.ToString()));
            }
            LocalIds.Add(L.Id);
            if (L.ArraySize > 0) { ActiveArraySizes.Add(L.Id, L.ArraySize); }
        }
        if (T.Parameters.Num() > AkUGCRpgLimits::MaxFunctionParameters) { return Fail(Error, TEXT("RPG trigger exceeds its parameter budget.")); }
        if (!T.Parameters.IsEmpty())
        {
            if (T.Event != EAkUGCRpgEventType::Function) { return Fail(Error, TEXT("Only Function triggers may declare parameters.")); }
            TSet<FName> Seen;
            for (FName Parameter : T.Parameters)
            {
                if (!LocalIds.Contains(Parameter) || ActiveArraySizes.Contains(Parameter) || Seen.Contains(Parameter))
                {
                    return Fail(Error, TEXT("RPG trigger parameters must be distinct scalar local variables."));
                }
                Seen.Add(Parameter);
            }
        }
        const bool bValidKey = ((T.Event == EAkUGCRpgEventType::GameStart || T.Event == EAkUGCRpgEventType::Timer
                || T.Event == EAkUGCRpgEventType::Function) && T.EventKey.IsNone())
            || (T.Event == EAkUGCRpgEventType::Interact && EntityIds.Contains(T.EventKey))
            || (T.Event == EAkUGCRpgEventType::UnitKilled && UnitIds.Contains(T.EventKey))
            || (T.Event == EAkUGCRpgEventType::RegionEnter && RegionIds.Contains(T.EventKey))
            || (T.Event == EAkUGCRpgEventType::AbilityCast && AbilityIds.Contains(T.EventKey))
            || (T.Event == EAkUGCRpgEventType::ItemPickedUp && ItemIds.Contains(T.EventKey))
            || ((T.Event == EAkUGCRpgEventType::QuestAccepted || T.Event == EAkUGCRpgEventType::QuestCompleted)
                && QuestIds.Contains(T.EventKey))
            || (T.Event == EAkUGCRpgEventType::DoodadDestroyed && DoodadIds.Contains(T.EventKey))
            || (T.Event == EAkUGCRpgEventType::DialogButtonClicked && DialogButtonIds.Contains(T.EventKey));
        if (!bValidKey) { return Fail(Error, TEXT("RPG trigger eventKey has a missing or wrong-kind reference.")); }
        if (T.Conditions.Num() > AkUGCRpgLimits::MaxConditionsPerTrigger || T.Actions.Num() > AkUGCRpgLimits::MaxActionsPerTrigger)
        {
            return Fail(Error, TEXT("RPG trigger exceeds its condition/action budget."));
        }
        TotalOperations += 1 + T.Conditions.Num() + T.Actions.Num();
        if (TotalOperations > AkUGCRpgLimits::MaxTotalOperations) { return Fail(Error, TEXT("RPG document exceeds its total operation budget.")); }
        const auto ValidCondition = [&](const FAkUGCRpgCondition& C, bool bUnit)
        {
            if (static_cast<uint8>(C.Operator) >= UE_ARRAY_COUNT(Operators)) { return Fail(Error, TEXT("RPG condition has an invalid operator.")); }
            const bool bLeft = C.LeftExpression.IsUnused()
                ? IsScalarVariable(C.Variable)
                : C.Variable.IsNone() && ValidExpression(C.LeftExpression, bUnit);
            if (!bLeft) { return Fail(Error, TEXT("RPG condition left side must be a registered variable or a valid expression (with variable None).")); }
            if (!C.ValueExpression.IsUnused() && (C.Value != 0 || !ValidExpression(C.ValueExpression, bUnit)))
            {
                return Fail(Error, TEXT("RPG condition value expression is invalid, or the literal value is not zero."));
            }
            return true;
        };
        const bool bTriggering = HasTriggeringUnit(T.Event);
        for (const auto& C : T.Conditions) { if (!ValidCondition(C, bTriggering)) { return false; } }
        for (const auto& A : T.Actions)
        {
            if (static_cast<uint8>(A.Type) >= UE_ARRAY_COUNT(Actions)) { return Fail(Error, TEXT("RPG action has an invalid type.")); }
        }
        TArray<int32> Match;
        if (!MatchBlocks(T.Actions, Match, Error)) { return false; }
        // Inside a unit loop, an empty unit key means the picked unit even when the event has none.
        TArray<bool> Picked; Picked.Init(false, T.Actions.Num());
        for (int32 Index = 0; Index < T.Actions.Num(); ++Index)
        {
            if (!IsUnitLoop(T.Actions[Index].Type)) { continue; }
            for (int32 Inner = Index + 1; Inner < Match[Index]; ++Inner) { Picked[Inner] = true; }
        }
        for (int32 Index = 0; Index < T.Actions.Num(); ++Index)
        {
            const auto& A = T.Actions[Index];
            const bool bUnit = bTriggering || Picked[Index];
            if (!Text(A.Text, AkUGCRpgLimits::MaxTextLength)) { return Fail(Error, TEXT("RPG action has invalid text.")); }
            if (A.Type == EAkUGCRpgActionType::If) { if (!ValidCondition(A.Condition, bUnit)) { return false; } }
            else if (!(A.Condition == FAkUGCRpgCondition())) { return Fail(Error, TEXT("Only If actions may carry a condition.")); }
            const bool bTargeted = A.Type == EAkUGCRpgActionType::CreateUnit || A.Type == EAkUGCRpgActionType::OrderMove
                || A.Type == EAkUGCRpgActionType::OrderAttack || A.Type == EAkUGCRpgActionType::CastAbility
                || A.Type == EAkUGCRpgActionType::ApplyBuff || A.Type == EAkUGCRpgActionType::RemoveBuff
                || A.Type == EAkUGCRpgActionType::GiveUnitItem || A.Type == EAkUGCRpgActionType::TakeUnitItem
                || A.Type == EAkUGCRpgActionType::CreateGroundItem || A.Type == EAkUGCRpgActionType::SetDialogButtonEnabled
                || A.Type == EAkUGCRpgActionType::PlaySound;
            if (!bTargeted && !A.Target.IsNone()) { return Fail(Error, TEXT("Only unit-creation, order, ability and buff actions may carry a target.")); }
            if (A.Type != EAkUGCRpgActionType::RunFunction && !A.Arguments.IsEmpty())
            {
                return Fail(Error, TEXT("Only RunFunction actions may carry arguments."));
            }
            if (A.Type != EAkUGCRpgActionType::SetVariable && A.Type != EAkUGCRpgActionType::AddVariable
                && !(A.Index == FAkUGCRpgOperand()))
            {
                return Fail(Error, TEXT("Only variable actions may carry an index."));
            }
            const bool bExpression = !A.AmountExpression.IsUnused();
            if (bExpression && (A.Amount != 0 || !ValidExpression(A.AmountExpression, bUnit)))
            {
                return Fail(Error, TEXT("RPG action amount expression is invalid, or the literal amount is not zero."));
            }
            if (A.Type == EAkUGCRpgActionType::Message)
            {
                if (!A.Key.IsNone() || A.Amount != 0 || bExpression || !Text(A.Text, AkUGCRpgLimits::MaxTextLength, true))
                {
                    return Fail(Error, TEXT("Message requires text, None key and no amount."));
                }
                FName Missing;
                // Locals are printable too, so a loop counter can be shown in the trigger's own message.
                VisitPlaceholders(A.Text, [&](int32, int32, FName Id)
                {
                    if (Missing.IsNone() && !VariableIds.Contains(Id) && !LocalIds.Contains(Id)) { Missing = Id; }
                });
                if (!Missing.IsNone()) { return Fail(Error, FString::Printf(TEXT("Message placeholder {%s} is not a registered variable."), *Missing.ToString())); }
                continue;
            }
            if (!A.Text.IsEmpty()) { return Fail(Error, TEXT("Only Message actions may contain text.")); }
            const bool bNoAmount = A.Amount == 0 && !bExpression;
            switch (A.Type)
            {
            case EAkUGCRpgActionType::SetVariable:
            case EAkUGCRpgActionType::AddVariable:
                if (IsArrayVariable(A.Key))
                {
                    if (!ValidIndexOperand(A.Index)) { return Fail(Error, TEXT("Array variable actions need a constant or variable index.")); }
                    if (A.Index.Type == EAkUGCRpgOperandType::Literal && A.Index.Value >= ActiveArraySizes[A.Key])
                    {
                        return Fail(Error, TEXT("Array variable index is outside the declared element count."));
                    }
                    break;
                }
                if (!IsScalarVariable(A.Key)) { return Fail(Error, TEXT("Variable action references a missing variable.")); }
                if (!(A.Index == FAkUGCRpgOperand())) { return Fail(Error, TEXT("Scalar variable actions may not carry an index.")); }
                break;
            case EAkUGCRpgActionType::RunFunction:
            {
                const FAkUGCRpgTriggerDefinition* Callee = FindTrigger(A.Key);
                if (!Callee || Callee->Event != EAkUGCRpgEventType::Function)
                {
                    return Fail(Error, TEXT("RunFunction requires a Function trigger key."));
                }
                if (A.Amount != 0 || bExpression || !A.Target.IsNone()
                    || A.Arguments.Num() != Callee->Parameters.Num())
                {
                    return Fail(Error, TEXT("RunFunction takes exactly one argument per declared parameter and no amount/target."));
                }
                // A constant argument is written as a bare literal, which is not a valid condition side but is the
                // natural way to pass 40 to a function; anything else must be a real expression.
                const auto ValidArgument = [&](const FAkUGCRpgExpression& X)
                {
                    if (X.Operator == EAkUGCRpgArithmetic::None && X.Right == FAkUGCRpgOperand()
                        && X.Left.Type == EAkUGCRpgOperandType::Literal)
                    {
                        return X.Left.Key.IsNone() && X.Left.MaxValue == 0 && X.Left.IndexKey.IsNone();
                    }
                    return ValidExpression(X, bUnit);
                };
                for (const FAkUGCRpgExpression& Argument : A.Arguments)
                {
                    if (!ValidArgument(Argument)) { return Fail(Error, TEXT("RunFunction argument is not a valid expression.")); }
                }
                break;
            }
            case EAkUGCRpgActionType::GiveItem:
            case EAkUGCRpgActionType::RemoveItem:
                if (A.Amount < 0 || !StashItemIds.Contains(A.Key)) { return Fail(Error, TEXT("Give/RemoveItem require a Stash item and nonnegative amount.")); }
                break;
            case EAkUGCRpgActionType::GiveUnitItem:
            case EAkUGCRpgActionType::TakeUnitItem:
                if (!UnitKey(A.Key, bUnit) || !CarriedItemIds.Contains(A.Target)
                    || (!bExpression && (A.Amount < 1 || A.Amount > AkUGCRpgLimits::MaxInventorySlots)))
                {
                    return Fail(Error, TEXT("Give/TakeUnitItem require a unit (or current unit), a carried item target and 1..6 copies."));
                }
                break;
            case EAkUGCRpgActionType::CreateGroundItem:
                if (!ItemIds.Contains(A.Key) || !RegionIds.Contains(A.Target)
                    || (!bExpression && (A.Amount < 1 || A.Amount > AkUGCRpgLimits::MaxSpawnPerAction)))
                {
                    return Fail(Error, TEXT("CreateGroundItem requires an item, a target region and 1..16 copies."));
                }
                break;
            case EAkUGCRpgActionType::DamageDoodad:
            {
                const FAkUGCRpgDoodadDefinition* Doodad = D.Doodads.FindByPredicate(
                    [&A](const FAkUGCRpgDoodadDefinition& Dd) { return Dd.Id == A.Key; });
                if (!Doodad || Doodad->Health == 0 || (!bExpression && (A.Amount < 1 || A.Amount > AkUGCRpgLimits::MaxDamage)))
                {
                    return Fail(Error, TEXT("DamageDoodad requires a destructible doodad and 1..100000 damage."));
                }
                break;
            }
            case EAkUGCRpgActionType::DamageUnit:
            case EAkUGCRpgActionType::HealUnit:
                if (A.Amount < 0 || A.Amount > AkUGCRpgLimits::MaxDamage || !UnitKey(A.Key, bUnit))
                {
                    return Fail(Error, TEXT("Damage/Heal requires an entity (or a current unit) and amount 0..100000."));
                }
                break;
            case EAkUGCRpgActionType::KillUnit:
            case EAkUGCRpgActionType::ReviveUnit:
                if (!bNoAmount || !UnitKey(A.Key, bUnit)) { return Fail(Error, TEXT("Kill/Revive requires an entity (or a current unit) and no amount.")); }
                break;
            case EAkUGCRpgActionType::EnableTrigger:
            case EAkUGCRpgActionType::DisableTrigger:
                if (!bNoAmount || !TriggerIds.Contains(A.Key)) { return Fail(Error, TEXT("Enable/Disable trigger requires a registered trigger and no amount.")); }
                break;
            case EAkUGCRpgActionType::If:
            case EAkUGCRpgActionType::Else:
            case EAkUGCRpgActionType::End:
                if (!bNoAmount || !A.Key.IsNone()) { return Fail(Error, TEXT("If/Else/End carry no key or amount.")); }
                break;
            case EAkUGCRpgActionType::Repeat:
                // The counter is a counter: it may be a trigger local, but never an array.
                if ((!A.Key.IsNone() && !IsScalarVariable(A.Key)) || A.Amount < 0 || A.Amount > AkUGCRpgLimits::MaxRepeatCount)
                {
                    return Fail(Error, TEXT("Repeat requires 0..1000 iterations and an optional registered index variable."));
                }
                break;
            case EAkUGCRpgActionType::ForEachUnitOfType:
                if (!bNoAmount || !UnitIds.Contains(A.Key)) { return Fail(Error, TEXT("ForEachUnitOfType requires a unit definition and no amount.")); }
                break;
            case EAkUGCRpgActionType::ForEachUnitInRegion:
                if (!bNoAmount || !RegionIds.Contains(A.Key)) { return Fail(Error, TEXT("ForEachUnitInRegion requires a region and no amount.")); }
                break;
            case EAkUGCRpgActionType::RunTrigger:
                if (bExpression || (A.Amount != 0 && A.Amount != 1) || !TriggerIds.Contains(A.Key))
                {
                    return Fail(Error, TEXT("RunTrigger requires a registered trigger and amount 1 (check conditions) or 0."));
                }
                break;
            case EAkUGCRpgActionType::CreateUnit:
                if (!UnitIds.Contains(A.Key) || !RegionIds.Contains(A.Target)
                    || (!bExpression && (A.Amount < 1 || A.Amount > AkUGCRpgLimits::MaxSpawnPerAction)))
                {
                    return Fail(Error, TEXT("CreateUnit requires a unit definition, a target region and 1..16 units."));
                }
                break;
            case EAkUGCRpgActionType::OrderMove:
                if (bExpression || (A.Amount != 0 && A.Amount != 1) || !UnitKey(A.Key, bUnit)
                    || !(RegionIds.Contains(A.Target) || EntityIds.Contains(A.Target)))
                {
                    return Fail(Error, TEXT("OrderMove requires a unit (or current unit), a region or entity target and amount 0 (move) or 1 (attack-move)."));
                }
                break;
            case EAkUGCRpgActionType::OrderAttack:
                // Key and target may not both mean "current unit".
                if (!bNoAmount || !UnitKey(A.Key, bUnit) || !UnitKey(A.Target, bUnit && !A.Key.IsNone()))
                {
                    return Fail(Error, TEXT("OrderAttack requires an attacker and an entity target; only one of them may be the current unit."));
                }
                break;
            case EAkUGCRpgActionType::OrderStop:
                if (!bNoAmount || !UnitKey(A.Key, bUnit)) { return Fail(Error, TEXT("OrderStop requires a unit (or current unit) and no amount.")); }
                break;
            case EAkUGCRpgActionType::CastAbility:
                if (!bNoAmount || !UnitKey(A.Key, bUnit) || !AbilityIds.Contains(A.Target))
                {
                    return Fail(Error, TEXT("CastAbility requires a caster (or current unit), an ability target and no amount."));
                }
                break;
            case EAkUGCRpgActionType::ApplyBuff:
            case EAkUGCRpgActionType::RemoveBuff:
                if (!bNoAmount || !UnitKey(A.Key, bUnit) || !BuffIds.Contains(A.Target))
                {
                    return Fail(Error, TEXT("Apply/RemoveBuff requires a unit (or current unit), a buff target and no amount."));
                }
                break;
            case EAkUGCRpgActionType::AcceptQuest:
            case EAkUGCRpgActionType::CompleteQuest:
            case EAkUGCRpgActionType::FailQuest:
                if (!bNoAmount || !A.Target.IsNone() || !QuestIds.Contains(A.Key))
                {
                    return Fail(Error, TEXT("Accept/Complete/FailQuest require a quest and no amount or target."));
                }
                break;
            case EAkUGCRpgActionType::AdvanceObjective:
                if (!A.Target.IsNone() || !ObjectiveIds.Contains(A.Key)
                    || (!bExpression && (A.Amount < 1 || A.Amount > AkUGCRpgLimits::MaxObjectiveRequired)))
                {
                    return Fail(Error, TEXT("AdvanceObjective requires an objective and 1..999 progress."));
                }
                break;
            case EAkUGCRpgActionType::ShowDialog:
            case EAkUGCRpgActionType::HideDialog:
                if (!bNoAmount || !A.Target.IsNone() || !DialogIds.Contains(A.Key))
                {
                    return Fail(Error, TEXT("Show/HideDialog require a dialog and no amount or target."));
                }
                break;
            case EAkUGCRpgActionType::SetDialogButtonEnabled:
                if (bExpression || (A.Amount != 0 && A.Amount != 1) || !DialogIds.Contains(A.Key)
                    || !DialogButtonIds.Contains(A.Target))
                {
                    return Fail(Error, TEXT("SetDialogButtonEnabled requires a dialog, one of its buttons and amount 0 (disable) or 1 (enable)."));
                }
                break;
            case EAkUGCRpgActionType::PlaySound:
                if (bExpression || A.Amount != 0 || !SoundIds.Contains(A.Key)
                    || (!A.Target.IsNone() && !EntityIds.Contains(A.Target)))
                {
                    return Fail(Error, TEXT("PlaySound requires a registered sound and no amount; an optional entity target plays it there."));
                }
                break;
            default: return Fail(Error, TEXT("Unknown RPG action type."));
            }
        }
    }
    TSet<FName> UiIds;
    for (const auto& E : D.Ui)
    {
        if (!Register(E.Id, &UiIds)) { return false; }
        const bool bBar = E.Kind == EAkUGCRpgUiElementKind::Bar;
        const bool bPanel = E.Kind == EAkUGCRpgUiElementKind::Panel;
        if (static_cast<uint8>(E.Kind) >= UE_ARRAY_COUNT(UiKinds)
            || static_cast<uint8>(E.Anchor) >= UE_ARRAY_COUNT(UiAnchors)
            || static_cast<uint8>(E.Color) >= UE_ARRAY_COUNT(UiColors)
            || !Text(E.Text, AkUGCRpgLimits::MaxTextLength)
            || (bPanel && !E.Text.IsEmpty())
            || !FMath::IsFinite(E.Offset.X) || !FMath::IsFinite(E.Offset.Y)
            || FMath::Abs(E.Offset.X) > AkUGCRpgLimits::MaxUiOffset || FMath::Abs(E.Offset.Y) > AkUGCRpgLimits::MaxUiOffset
            || !FMath::IsFinite(E.Size.X) || !FMath::IsFinite(E.Size.Y)
            || E.Size.X < AkUGCRpgLimits::MinUiSize || E.Size.Y < AkUGCRpgLimits::MinUiSize
            || E.Size.X > AkUGCRpgLimits::MaxUiSize || E.Size.Y > AkUGCRpgLimits::MaxUiSize
            || E.Depth < 0 || E.Depth > AkUGCRpgLimits::MaxUiDepth)
        {
            return Fail(Error, TEXT("Invalid RPG UI element: bounded offset/size, depth 0..99, no text on Panels."));
        }
        if (bBar)
        {
            // Bars read one scalar; array elements have no unambiguous single value to show.
            if (E.ValueVariable.IsNone() || !VariableIds.Contains(E.ValueVariable)
                || GlobalArraySizes.Contains(E.ValueVariable)
                || !FMath::IsFinite(E.MaxValue) || E.MaxValue <= 0.0 || E.MaxValue > 1000000.0)
            {
                return Fail(Error, TEXT("Invalid RPG UI bar: needs a scalar value variable and maxValue 0..1000000."));
            }
        }
        else if (!E.ValueVariable.IsNone() || E.MaxValue != AkUGCRpgLimits::DefaultUiBarMax)
        {
            return Fail(Error, TEXT("Invalid RPG UI element: only Bars carry valueVariable/maxValue."));
        }
        FName Missing;
        VisitPlaceholders(E.Text, [&](int32, int32, FName Id) { if (Missing.IsNone() && !VariableIds.Contains(Id)) { Missing = Id; } });
        if (!Missing.IsNone()) { return Fail(Error, FString::Printf(TEXT("UI placeholder {%s} is not a registered variable."), *Missing.ToString())); }
    }
    // In-memory Load must enforce the same UTF-8 wire budget as JSON import.
    FString Wire;
    if (!FJsonSerializer::Serialize(WriteDocument(D).ToSharedRef(), TJsonWriterFactory<>::Create(&Wire)))
    {
        return Fail(Error, TEXT("RPG document could not be serialized for budget validation."));
    }
    if (!AkUGCInputBudget::ValidateJson(Wire, AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG document"), Error)) { return false; }
    if (Error) { Error->Reset(); }
    return true;
}

bool FAkUGCRpgDocumentCodec::ToJson(const FAkUGCRpgDocument& Document, FString& Json, FString* Error)
{
    if (!Validate(Document, Error)) { return false; }
    FString Candidate;
    if (!FJsonSerializer::Serialize(AkUGCRpgDocumentPrivate::WriteDocument(Document).ToSharedRef(), TJsonWriterFactory<>::Create(&Candidate)))
    {
        return AkUGCRpgDocumentPrivate::Fail(Error, TEXT("RPG JSON serialization failed."));
    }
    if (!AkUGCInputBudget::ValidateJson(Candidate, AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG document"), Error)) { return false; }
    Json = MoveTemp(Candidate);
    if (Error) { Error->Reset(); }
    return true;
}

bool FAkUGCRpgDocumentCodec::FromJson(const FString& Json, FAkUGCRpgDocument& Document, FString* Error)
{
    if (!AkUGCInputBudget::ValidateJson(Json, AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG document"), Error)) { return false; }
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
    {
        return AkUGCRpgDocumentPrivate::Fail(Error, TEXT("RPG JSON root must be an object."));
    }
    FAkUGCRpgDocument Candidate;
    if (!AkUGCRpgDocumentPrivate::ReadDocument(Root, Candidate, Error) || !Validate(Candidate, Error)) { return false; }
    Document = MoveTemp(Candidate);
    if (Error) { Error->Reset(); }
    return true;
}

void FAkUGCRpgDocumentCodec::VisitPlaceholders(const FString& Text, TFunctionRef<void(int32, int32, FName)> Visit)
{
    for (int32 Start = Text.Find(TEXT("{")); Start != INDEX_NONE; )
    {
        const int32 End = Text.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + 1);
        if (End == INDEX_NONE) { return; }
        const FString Inner = Text.Mid(Start + 1, End - Start - 1);
        // Non-identifier brace text such as "{ }" stays literal.
        if (AkUGCRpgDocumentPrivate::Identifier(Inner))
        {
            Visit(Start, End - Start + 1, FName(*Inner));
            Start = Text.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, End + 1);
        }
        else { Start = Text.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + 1); }
    }
}

bool FAkUGCRpgDocumentCodec::HasTriggeringUnit(EAkUGCRpgEventType Event)
{
    return Event == EAkUGCRpgEventType::Interact || Event == EAkUGCRpgEventType::UnitKilled
        || Event == EAkUGCRpgEventType::RegionEnter || Event == EAkUGCRpgEventType::Function
        || Event == EAkUGCRpgEventType::AbilityCast || Event == EAkUGCRpgEventType::ItemPickedUp
        || Event == EAkUGCRpgEventType::DoodadDestroyed;
}

FString FAkUGCRpgDocumentCodec::ActionTypeToString(EAkUGCRpgActionType Type)
{
    using namespace AkUGCRpgDocumentPrivate;
    const int32 Index = static_cast<uint8>(Type);
    return Index >= 0 && Index < UE_ARRAY_COUNT(Actions) ? FString(Actions[Index]) : FString(TEXT("Unknown"));
}

bool FAkUGCRpgDocumentCodec::IsBlockOpener(EAkUGCRpgActionType Type)
{
    return Type == EAkUGCRpgActionType::If || Type == EAkUGCRpgActionType::Repeat || IsUnitLoop(Type);
}

bool FAkUGCRpgDocumentCodec::IsUnitLoop(EAkUGCRpgActionType Type)
{
    return Type == EAkUGCRpgActionType::ForEachUnitOfType || Type == EAkUGCRpgActionType::ForEachUnitInRegion;
}

bool FAkUGCRpgDocumentCodec::MatchBlocks(const TArray<FAkUGCRpgAction>& Actions, TArray<int32>& Match, FString* Error)
{
    using namespace AkUGCRpgDocumentPrivate;
    TArray<int32> Result; Result.Init(INDEX_NONE, Actions.Num());
    TArray<int32, TInlineAllocator<AkUGCRpgLimits::MaxBlockDepth>> Open;
    for (int32 Index = 0; Index < Actions.Num(); ++Index)
    {
        const EAkUGCRpgActionType Type = Actions[Index].Type;
        if (IsBlockOpener(Type))
        {
            if (Open.Num() >= AkUGCRpgLimits::MaxBlockDepth) { return Fail(Error, TEXT("RPG action blocks nest deeper than 8 levels.")); }
            Open.Push(Index);
        }
        else if (Type == EAkUGCRpgActionType::Else)
        {
            if (Open.IsEmpty() || Actions[Open.Last()].Type != EAkUGCRpgActionType::If || Result[Open.Last()] != INDEX_NONE)
            {
                return Fail(Error, TEXT("Else must directly follow the body of an If that has no Else yet."));
            }
            Result[Open.Last()] = Index;
        }
        else if (Type == EAkUGCRpgActionType::End)
        {
            if (Open.IsEmpty()) { return Fail(Error, TEXT("End has no matching If/Repeat/ForEach.")); }
            const int32 Opener = Open.Pop();
            const int32 Else = Result[Opener];
            if (Else != INDEX_NONE) { Result[Else] = Index; } else { Result[Opener] = Index; }
            Result[Index] = Opener;
        }
    }
    if (!Open.IsEmpty()) { return Fail(Error, TEXT("Every If/Repeat/ForEach needs a matching End.")); }
    Match = MoveTemp(Result);
    return true;
}

FAkUGCRpgDocument FAkUGCRpgDocumentCodec::CreateExample()
{
    // All quest mechanics live in this authored document, never in the runtime evaluator.
    FAkUGCRpgDocument D;
    D.DisplayName = TEXT("林地委托：可编辑的事件机制");
    const auto Unit = [&D](const TCHAR* Id, const TCHAR* Label, double Health, double Damage, double Range, EAkUGCRpgFaction Faction)
    {
        FAkUGCRpgUnitDefinition U; U.Id = Id; U.DisplayName = Label; U.MaxHealth = Health;
        U.AttackDamage = Damage; U.AttackRange = Range; U.Faction = Faction; D.Units.Add(U);
    };
    Unit(TEXT("hero_unit"), TEXT("冒险者"), 300.0, 45.0, 500.0, EAkUGCRpgFaction::Friendly);
    Unit(TEXT("quest_npc"), TEXT("林地守望者"), 300.0, 0.0, 200.0, EAkUGCRpgFaction::Neutral);
    Unit(TEXT("gnoll"), TEXT("豺狼人"), 90.0, 10.0, 200.0, EAkUGCRpgFaction::Hostile);
    const auto Entity = [&D](const TCHAR* Id, const TCHAR* UnitId, FVector Location)
    {
        FAkUGCRpgEntityDefinition E; E.Id = Id; E.UnitId = UnitId; E.Location = Location; D.Entities.Add(E);
    };
    Entity(TEXT("hero"), TEXT("hero_unit"), FVector::ZeroVector);
    Entity(TEXT("quest_giver"), TEXT("quest_npc"), FVector(-400.0, 0.0, 0.0));
    Entity(TEXT("wolf_1"), TEXT("gnoll"), FVector(900.0, -300.0, 0.0));
    Entity(TEXT("wolf_2"), TEXT("gnoll"), FVector(900.0, 0.0, 0.0));
    Entity(TEXT("wolf_3"), TEXT("gnoll"), FVector(900.0, 300.0, 0.0));
    FAkUGCRpgRegionDefinition R; R.Id = TEXT("forest"); R.Center = FVector(900.0, 0.0, 0.0);
    R.Extent = FVector(500.0, 600.0, 300.0); D.Regions.Add(R);
    FAkUGCRpgItemDefinition I; I.Id = TEXT("token"); I.DisplayName = TEXT("守望者信物"); D.Items.Add(I);
    for (const TCHAR* Id : { TEXT("quest_state"), TEXT("kills"), TEXT("gold") })
    {
        FAkUGCRpgVariableDefinition V; V.Id = Id; D.Variables.Add(V);
    }
    const auto Condition = [](const TCHAR* Variable, EAkUGCRpgConditionOperator Operator, int32 Value)
    {
        FAkUGCRpgCondition C; C.Variable = Variable; C.Operator = Operator; C.Value = Value; return C;
    };
    const auto Action = [](EAkUGCRpgActionType Type, const TCHAR* Key, int32 Amount, const TCHAR* Text = TEXT(""))
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key ? FName(Key) : NAME_None; A.Amount = Amount; A.Text = Text; return A;
    };
    const auto Trigger = [&D](const TCHAR* Id, const TCHAR* Label, EAkUGCRpgEventType Event, const TCHAR* Key,
        TArray<FAkUGCRpgCondition> Conditions, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Label; T.Event = Event; T.EventKey = Key;
        T.Conditions = MoveTemp(Conditions); T.Actions = MoveTemp(Actions); D.Triggers.Add(MoveTemp(T));
    };
    Trigger(TEXT("accept_quest"), TEXT("接受委托"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Condition(TEXT("quest_state"), EAkUGCRpgConditionOperator::Equal, 0) },
        { Action(EAkUGCRpgActionType::SetVariable, TEXT("quest_state"), 1),
          Action(EAkUGCRpgActionType::Message, nullptr, 0, TEXT("请清除林地中的三名豺狼人。")) });
    Trigger(TEXT("count_kill"), TEXT("记录进度"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"),
        { Condition(TEXT("quest_state"), EAkUGCRpgConditionOperator::Equal, 1) },
        { Action(EAkUGCRpgActionType::AddVariable, TEXT("kills"), 1),
          Action(EAkUGCRpgActionType::Message, nullptr, 0, TEXT("委托进度增加。")) });
    Trigger(TEXT("complete_quest"), TEXT("完成委托"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"),
        { Condition(TEXT("quest_state"), EAkUGCRpgConditionOperator::Equal, 1),
          Condition(TEXT("kills"), EAkUGCRpgConditionOperator::GreaterOrEqual, 3) },
        { Action(EAkUGCRpgActionType::SetVariable, TEXT("quest_state"), 2),
          Action(EAkUGCRpgActionType::Message, nullptr, 0, TEXT("委托已完成，请返回领取奖励。")) });
    Trigger(TEXT("claim_reward"), TEXT("领取奖励"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Condition(TEXT("quest_state"), EAkUGCRpgConditionOperator::Equal, 2) },
        { Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), 1), Action(EAkUGCRpgActionType::AddVariable, TEXT("gold"), 100),
          Action(EAkUGCRpgActionType::SetVariable, TEXT("quest_state"), 3),
          Action(EAkUGCRpgActionType::Message, nullptr, 0, TEXT("获得守望者信物和一百金币。")) });
    return D;
}

const FAkUGCRpgPlayerDefinition* AkUGCRpgFindPlayer(const FAkUGCRpgDocument& Document, FName PlayerId)
{
    return Document.Players.FindByPredicate([PlayerId](const FAkUGCRpgPlayerDefinition& P) { return P.Id == PlayerId; });
}

const FAkUGCRpgSoundDefinition* AkUGCRpgFindSound(const FAkUGCRpgDocument& Document, FName SoundId)
{
    return Document.Sounds.FindByPredicate([SoundId](const FAkUGCRpgSoundDefinition& S) { return S.Id == SoundId; });
}

const FAkUGCRpgUiElement* AkUGCRpgFindUiElement(const FAkUGCRpgDocument& Document, FName ElementId)
{
    return Document.Ui.FindByPredicate([ElementId](const FAkUGCRpgUiElement& E) { return E.Id == ElementId; });
}

FLinearColor AkUGCRpgUiColorValue(EAkUGCRpgUiColor Color)
{
    static const FLinearColor Colors[] = {
        FLinearColor(0.93f, 0.93f, 0.93f), FLinearColor(1.00f, 0.82f, 0.40f), FLinearColor(0.45f, 0.92f, 1.00f),
        FLinearColor(0.45f, 1.00f, 0.55f), FLinearColor(1.00f, 0.42f, 0.36f), FLinearColor(0.65f, 0.70f, 0.75f) };
    const uint8 Index = static_cast<uint8>(Color);
    return Index < UE_ARRAY_COUNT(Colors) ? Colors[Index] : FLinearColor::White;
}

namespace AkUGCRpgUiPrivate
{
    /** Anchor point of a 0..2 grid column/row, expressed as the fraction of the viewport that stays fixed. */
    void AnchorFractions(EAkUGCRpgUiAnchor Anchor, double& OutFractionX, double& OutFractionY)
    {
        const uint8 Index = static_cast<uint8>(Anchor);
        OutFractionX = Index % 3 == 0 ? 0.0 : (Index % 3 == 1 ? 0.5 : 1.0);
        OutFractionY = Index < 3 ? 0.0 : (Index < 6 ? 0.5 : 1.0);
    }
}

FAkUGCRpgUiRect FAkUGCRpgUiLayout::Resolve(const FAkUGCRpgUiElement& Element, const FVector2D& ViewportSize)
{
    using namespace AkUGCRpgUiPrivate;
    const double W = FMath::Max(0.0, static_cast<double>(ViewportSize.X));
    const double H = FMath::Max(0.0, static_cast<double>(ViewportSize.Y));
    FAkUGCRpgUiRect Rect;
    Rect.Width = static_cast<double>(Element.Size.X);
    Rect.Height = static_cast<double>(Element.Size.Y);
    double FractionX = 0.0, FractionY = 0.0;
    AnchorFractions(Element.Anchor, FractionX, FractionY);
    // A corner element grows inward: the rect is pushed back by its own size along the pinned axes.
    Rect.X = W * FractionX + static_cast<double>(Element.Offset.X) - Rect.Width * FractionX;
    Rect.Y = H * FractionY + static_cast<double>(Element.Offset.Y) - Rect.Height * FractionY;
    Rect.X = Rect.Width <= W ? FMath::Clamp(Rect.X, 0.0, W - Rect.Width) : 0.0;
    Rect.Y = Rect.Height <= H ? FMath::Clamp(Rect.Y, 0.0, H - Rect.Height) : 0.0;
    return Rect;
}

void FAkUGCRpgUiLayout::ResolveInDrawOrder(const FAkUGCRpgDocument& Document, const FVector2D& ViewportSize,
    TArray<FAkUGCRpgUiPlacement>& OutPlacements)
{
    OutPlacements.Reset();
    // Stable ordering: low depth first, and authored order decides ties, so a preview never flickers.
    TArray<int32> Order;
    Order.Reserve(Document.Ui.Num());
    for (int32 Index = 0; Index < Document.Ui.Num(); ++Index) { Order.Add(Index); }
    Order.StableSort([&Document](int32 A, int32 B) { return Document.Ui[A].Depth < Document.Ui[B].Depth; });
    for (const int32 Index : Order)
    {
        FAkUGCRpgUiPlacement Placement;
        Placement.Id = Document.Ui[Index].Id;
        Placement.Rect = Resolve(Document.Ui[Index], ViewportSize);
        OutPlacements.Add(Placement);
    }
}

FLinearColor AkUGCRpgPlayerColorValue(EAkUGCRpgPlayerColor Color)
{
    // war3 lobby swatches; the底座 owns the palette so documents never carry colours.
    static const FLinearColor Colors[] = {
        FLinearColor(0.78f, 0.10f, 0.10f), FLinearColor(0.10f, 0.20f, 0.85f), FLinearColor(0.10f, 0.70f, 0.70f),
        FLinearColor(0.45f, 0.15f, 0.75f), FLinearColor(0.95f, 0.85f, 0.20f), FLinearColor(0.95f, 0.50f, 0.10f),
        FLinearColor(0.20f, 0.70f, 0.25f), FLinearColor(0.90f, 0.45f, 0.75f), FLinearColor(0.55f, 0.55f, 0.55f),
        FLinearColor(0.35f, 0.70f, 0.95f), FLinearColor(0.10f, 0.40f, 0.20f), FLinearColor(0.55f, 0.35f, 0.20f) };
    const uint8 Index = static_cast<uint8>(Color);
    return Index < UE_ARRAY_COUNT(Colors) ? Colors[Index] : FLinearColor::White;
}

const FAkUGCRpgDoodadDefinition* AkUGCRpgFindDoodad(const FAkUGCRpgDocument& Document, FName DoodadId)
{
    return Document.Doodads.FindByPredicate([DoodadId](const FAkUGCRpgDoodadDefinition& D) { return D.Id == DoodadId; });
}

double AkUGCRpgDoodadBlockingRadius(EAkUGCRpgDoodadKind Kind)
{
    // Fixed table: the底座 owns prop footprints so documents never carry asset or collider data.
    switch (Kind)
    {
    case EAkUGCRpgDoodadKind::Tree: return 70.0;
    case EAkUGCRpgDoodadKind::Rock: return 60.0;
    case EAkUGCRpgDoodadKind::Fence: return 35.0;
    case EAkUGCRpgDoodadKind::Crate: return 40.0;
    case EAkUGCRpgDoodadKind::Totem: return 45.0;
    default: return 0.0;
    }
}

bool AkUGCRpgIsBlockedAt(const FAkUGCRpgDocument& Document, FVector Location, FName* OutObstacle,
    const TSet<FName>* BrokenDoodads)
{
    for (const FAkUGCRpgTerrainPatch& Patch : Document.Terrain)
    {
        if (!Patch.bBlocking) { continue; }
        if (FMath::Abs(Location.X - Patch.Center.X) <= Patch.Extent.X
            && FMath::Abs(Location.Y - Patch.Center.Y) <= Patch.Extent.Y)
        {
            if (OutObstacle) { *OutObstacle = Patch.Id; }
            return true;
        }
    }
    for (const FAkUGCRpgDoodadDefinition& Doodad : Document.Doodads)
    {
        if (!Doodad.bBlocking) { continue; }
        if (BrokenDoodads && BrokenDoodads->Contains(Doodad.Id)) { continue; }
        const double Radius = AkUGCRpgDoodadBlockingRadius(Doodad.Kind) * Doodad.Scale;
        if (Radius > 0.0 && FVector::DistSquared2D(Location, Doodad.Location) <= Radius * Radius)
        {
            if (OutObstacle) { *OutObstacle = Doodad.Id; }
            return true;
        }
    }
    if (OutObstacle) { *OutObstacle = NAME_None; }
    return false;
}

bool AkUGCRpgHasHeightmap(const FAkUGCRpgDocument& Document)
{
    const FAkUGCRpgHeightmap& Map = Document.Heightmap;
    return Map.Columns > 0 && Map.Rows > 0 && Map.CellSize > 0.0 && Map.Heights.Num() == Map.Columns * Map.Rows;
}

FVector2D AkUGCRpgHeightmapCellCenter(const FAkUGCRpgHeightmap& Map, int32 Column, int32 Row)
{
    return FVector2D(Map.Origin.X + Column * Map.CellSize, Map.Origin.Y + Row * Map.CellSize);
}

bool AkUGCRpgHeightmapContains(const FAkUGCRpgHeightmap& Map, const FVector2D& XY)
{
    // An unauthored map is the struct default: 16x16 cells but no heights. It must report no coverage,
    // otherwise every ground query samples an empty height array and the editor crashes.
    if (Map.Columns <= 0 || Map.Rows <= 0 || Map.CellSize <= 0.0) { return false; }
    if (Map.Heights.Num() != Map.Columns * Map.Rows) { return false; }
    const double Half = Map.CellSize * 0.5;
    const double MinX = Map.Origin.X - Half;
    const double MinY = Map.Origin.Y - Half;
    return XY.X >= MinX && XY.X <= MinX + Map.Columns * Map.CellSize
        && XY.Y >= MinY && XY.Y <= MinY + Map.Rows * Map.CellSize;
}

double AkUGCRpgHeightmapHeightAt(const FAkUGCRpgHeightmap& Map, const FVector2D& XY, bool* bOutCovered)
{
    if (bOutCovered) { *bOutCovered = false; }
    // Only a fully authored grid yields coverage; the bare struct default has cells but no heights.
    if (Map.Heights.Num() != Map.Columns * Map.Rows || !AkUGCRpgHeightmapContains(Map, XY)) { return 0.0; }
    if (bOutCovered) { *bOutCovered = true; }
    // Cell centres sit on the Origin grid, so the sample is a plain bilinear blend of the four nearest heights.
    const double LocalX = FMath::Clamp((XY.X - Map.Origin.X) / Map.CellSize, 0.0, Map.Columns - 1.0);
    const double LocalY = FMath::Clamp((XY.Y - Map.Origin.Y) / Map.CellSize, 0.0, Map.Rows - 1.0);
    const int32 Column = FMath::Clamp(FMath::FloorToInt(LocalX), 0, Map.Columns - 1);
    const int32 Row = FMath::Clamp(FMath::FloorToInt(LocalY), 0, Map.Rows - 1);
    const int32 NextColumn = FMath::Min(Column + 1, Map.Columns - 1);
    const int32 NextRow = FMath::Min(Row + 1, Map.Rows - 1);
    const double FracX = FMath::Clamp(LocalX - Column, 0.0, 1.0);
    const double FracY = FMath::Clamp(LocalY - Row, 0.0, 1.0);
    const auto Height = [&Map](int32 C, int32 R) { return Map.Heights[R * Map.Columns + C]; };
    const double Bottom = FMath::Lerp(Height(Column, Row), Height(NextColumn, Row), FracX);
    const double Top = FMath::Lerp(Height(Column, NextRow), Height(NextColumn, NextRow), FracX);
    return Map.Origin.Z + FMath::Lerp(Bottom, Top, FracY);
}

double AkUGCRpgGroundHeight(const FAkUGCRpgDocument& Document, const FVector2D& XY)
{
    // The heightmap is a smooth surface; patches are plateaus. A unit always stands on the higher one.
    double Height = AkUGCRpgHeightmapContains(Document.Heightmap, XY)
        ? AkUGCRpgHeightmapHeightAt(Document.Heightmap, XY) : 0.0;
    for (const FAkUGCRpgTerrainPatch& Patch : Document.Terrain)
    {
        if (FMath::Abs(XY.X - Patch.Center.X) <= Patch.Extent.X && FMath::Abs(XY.Y - Patch.Center.Y) <= Patch.Extent.Y)
        {
            Height = FMath::Max(Height, Patch.Center.Z);
        }
    }
    return Height;
}

bool AkUGCRpgHeightmapHasLayers(const FAkUGCRpgHeightmap& Map)
{
    return !Map.Palette.IsEmpty();
}

int32 AkUGCRpgHeightmapPaletteIndex(const FAkUGCRpgHeightmap& Map, EAkUGCRpgTerrainKind Kind)
{
    return Map.Palette.IndexOfByKey(Kind);
}

int32 AkUGCRpgAddHeightmapPaletteKind(FAkUGCRpgHeightmap& Map, EAkUGCRpgTerrainKind Kind)
{
    const int32 Cells = Map.Columns * Map.Rows;
    if (Map.Palette.IsEmpty() && Map.Surfaces.Num() == Cells)
    {
        // Legacy per-cell paint converts into floor layers, so the two models never coexist in one map.
        // There are exactly four terrain kinds and the palette holds four, so conversion cannot overflow.
        TArray<uint8> Floors;
        Floors.SetNumUninitialized(Cells);
        for (int32 Index = 0; Index < Cells; ++Index)
        {
            int32 Slot = Map.Palette.IndexOfByKey(Map.Surfaces[Index]);
            if (Slot == INDEX_NONE) { Slot = Map.Palette.Add(Map.Surfaces[Index]); }
            Floors[Index] = static_cast<uint8>(Slot);
        }
        Map.BaseLayers = MoveTemp(Floors);
        Map.Surfaces.Reset();
    }
    const int32 Existing = AkUGCRpgHeightmapPaletteIndex(Map, Kind);
    // A layered map keeps enough state for every paint stroke to write full per-cell arrays, even when the
    // document only declared a palette and let every cell default.
    if (Map.BaseLayers.Num() != Cells) { Map.BaseLayers.Init(0, Cells); }
    if (Map.OverlayLayers.Num() != Cells) { Map.OverlayLayers.Init(0, Cells); }
    if (Map.BlendWeights.Num() != Cells) { Map.BlendWeights.Init(0, Cells); }
    if (Existing != INDEX_NONE) { return Existing; }
    if (Map.Palette.Num() >= AkUGCRpgLimits::MaxHeightmapPalette) { return INDEX_NONE; }
    return Map.Palette.Add(Kind);
}

void AkUGCRpgHeightmapCellLayer(const FAkUGCRpgHeightmap& Map, int32 Column, int32 Row,
    EAkUGCRpgTerrainKind& OutBase, EAkUGCRpgTerrainKind& OutOverlay, int32& OutBlend)
{
    OutBase = Map.Palette.IsEmpty() ? EAkUGCRpgTerrainKind::Grass : Map.Palette[0];
    OutOverlay = OutBase;
    OutBlend = 0;
    if (Column < 0 || Column >= Map.Columns || Row < 0 || Row >= Map.Rows || Map.Palette.IsEmpty()) { return; }
    const int32 Index = Row * Map.Columns + Column;
    const auto At = [Index](const TArray<uint8>& Array, int32 Fallback)
    {
        return Array.IsValidIndex(Index) ? static_cast<int32>(Array[Index]) : Fallback;
    };
    const auto KindAt = [&Map](int32 PaletteIndex, EAkUGCRpgTerrainKind Fallback)
    {
        return Map.Palette.IsValidIndex(PaletteIndex) ? Map.Palette[PaletteIndex] : Fallback;
    };
    OutBase = KindAt(At(Map.BaseLayers, 0), Map.Palette[0]);
    OutBlend = FMath::Clamp(At(Map.BlendWeights, 0), 0, 255);
    OutOverlay = KindAt(At(Map.OverlayLayers, 0), OutBase);
}


EAkUGCRpgTerrainKind AkUGCRpgSurfaceAt(const FAkUGCRpgDocument& Document, const FVector2D& XY)
{
    const FAkUGCRpgHeightmap& Map = Document.Heightmap;
    if (!AkUGCRpgHeightmapContains(Map, XY)) { return EAkUGCRpgTerrainKind::Grass; }
    const bool bLayers = AkUGCRpgHeightmapHasLayers(Map);
    if (!bLayers && Map.Surfaces.Num() != Map.Columns * Map.Rows) { return EAkUGCRpgTerrainKind::Grass; }
    const int32 Column = FMath::Clamp(FMath::RoundToInt((XY.X - Map.Origin.X) / Map.CellSize), 0, Map.Columns - 1);
    const int32 Row = FMath::Clamp(FMath::RoundToInt((XY.Y - Map.Origin.Y) / Map.CellSize), 0, Map.Rows - 1);
    if (!bLayers) { return Map.Surfaces[Row * Map.Columns + Column]; }
    // Layered maps answer with the dominant texture, so blocking and footstep rules read the painted ground.
    EAkUGCRpgTerrainKind Base = EAkUGCRpgTerrainKind::Grass;
    EAkUGCRpgTerrainKind Overlay = EAkUGCRpgTerrainKind::Grass;
    int32 Blend = 0;
    AkUGCRpgHeightmapCellLayer(Map, Column, Row, Base, Overlay, Blend);
    return Blend >= 128 ? Overlay : Base;
}

void AkUGCRpgInitHeightmap(FAkUGCRpgDocument& Document, int32 Columns, int32 Rows, double CellSize, const FVector2D& Origin)
{
    FAkUGCRpgHeightmap& Map = Document.Heightmap;
    Map = FAkUGCRpgHeightmap();
    Map.Columns = FMath::Clamp(Columns, AkUGCRpgLimits::MinHeightmapCellsPerAxis, AkUGCRpgLimits::MaxHeightmapCellsPerAxis);
    Map.Rows = FMath::Clamp(Rows, AkUGCRpgLimits::MinHeightmapCellsPerAxis, AkUGCRpgLimits::MaxHeightmapCellsPerAxis);
    Map.CellSize = FMath::Clamp(CellSize, AkUGCRpgLimits::MinHeightmapCellSize, AkUGCRpgLimits::MaxHeightmapCellSize);
    Map.Origin = FVector(Origin.X, Origin.Y, 0.0);
    Map.Heights.Init(0.0, Map.Columns * Map.Rows);
}

int32 AkUGCRpgApplyTerrainBrush(FAkUGCRpgDocument& Document, const FVector2D& Center, double RadiusCm,
    double StrengthCm, EAkUGCRpgTerrainBrush Brush, EAkUGCRpgTerrainKind Surface)
{
    FAkUGCRpgHeightmap& Map = Document.Heightmap;
    if (!AkUGCRpgHasHeightmap(Document) || !FMath::IsFinite(Center.X) || !FMath::IsFinite(Center.Y)
        || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.0 || !FMath::IsFinite(StrengthCm)
        || static_cast<uint8>(Surface) >= 4)
    {
        return 0;
    }
    // Flatten needs the untouched centre height, sampled before any cell is written (Heights are Origin-relative).
    const double Basis = AkUGCRpgHeightmapHeightAt(Map, Center) - Map.Origin.Z;
    int32 Affected = 0;
    for (int32 Row = 0; Row < Map.Rows; ++Row)
    {
        for (int32 Column = 0; Column < Map.Columns; ++Column)
        {
            const double Distance = FVector2D::Distance(AkUGCRpgHeightmapCellCenter(Map, Column, Row), Center);
            if (Distance > RadiusCm) { continue; }
            // Smooth circular falloff: full strength at the centre, nothing at the rim.
            const double Falloff = FMath::Cos(Distance / RadiusCm * HALF_PI);
            const int32 Index = Row * Map.Columns + Column;
            if (Brush == EAkUGCRpgTerrainBrush::Paint)
            {
                if (AkUGCRpgHeightmapHasLayers(Map))
                {
                    const int32 Slot = AkUGCRpgAddHeightmapPaletteKind(Map, Surface);
                    if (Slot == INDEX_NONE) { continue; }
                    // A floor stroke always clears the overlay: painting ground replaces whatever blended on it.
                    Map.BaseLayers[Index] = static_cast<uint8>(Slot);
                    Map.OverlayLayers[Index] = 0;
                    Map.BlendWeights[Index] = 0;
                }
                else
                {
                    if (Map.Surfaces.Num() != Map.Heights.Num()) { Map.Surfaces.Init(EAkUGCRpgTerrainKind::Grass, Map.Heights.Num()); }
                    Map.Surfaces[Index] = Surface;
                }
            }
            else
            {
                double& Height = Map.Heights[Index];
                if (Brush == EAkUGCRpgTerrainBrush::Raise) { Height += StrengthCm * Falloff; }
                else if (Brush == EAkUGCRpgTerrainBrush::Lower) { Height -= StrengthCm * Falloff; }
                else { Height = FMath::Lerp(Height, Basis, FMath::Clamp(Falloff, 0.0, 1.0)); }
                Height = FMath::Clamp(Height, -AkUGCRpgLimits::MaxTerrainHeight, AkUGCRpgLimits::MaxTerrainHeight);
            }
            ++Affected;
        }
    }
    return Affected;
}

int32 AkUGCRpgPaintTerrainLayer(FAkUGCRpgDocument& Document, const FVector2D& Center, double RadiusCm,
    EAkUGCRpgTerrainKind Kind, int32 Opacity, bool bErase)
{
    FAkUGCRpgHeightmap& Map = Document.Heightmap;
    if (!AkUGCRpgHasHeightmap(Document) || Map.Heights.Num() != Map.Columns * Map.Rows
        || !FMath::IsFinite(Center.X) || !FMath::IsFinite(Center.Y)
        || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.0
        || static_cast<uint8>(Kind) >= 4 || Opacity < 1 || Opacity > 255)
    {
        return 0;
    }
    // Erasing a texture that was never painted cannot touch anything; painting always grows the palette.
    if (bErase && !AkUGCRpgHeightmapHasLayers(Map) && Map.Surfaces.IsEmpty()) { return 0; }
    const int32 Slot = AkUGCRpgAddHeightmapPaletteKind(Map, Kind);
    if (Slot == INDEX_NONE || Map.BaseLayers.Num() != Map.Heights.Num()
        || Map.OverlayLayers.Num() != Map.Heights.Num() || Map.BlendWeights.Num() != Map.Heights.Num())
    {
        return 0;
    }
    int32 Affected = 0;
    for (int32 Row = 0; Row < Map.Rows; ++Row)
    {
        for (int32 Column = 0; Column < Map.Columns; ++Column)
        {
            const double Distance = FVector2D::Distance(AkUGCRpgHeightmapCellCenter(Map, Column, Row), Center);
            if (Distance > RadiusCm) { continue; }
            const int32 Index = Row * Map.Columns + Column;
            if (Map.BaseLayers[Index] == Slot) { continue; }  // already the floor texture
            // Same smooth falloff as the height brushes, so a stroke fades out exactly like a war3 texture brush.
            const double Falloff = FMath::Cos(Distance / RadiusCm * HALF_PI);
            const int32 Delta = FMath::Clamp(FMath::RoundToInt(Falloff * Opacity), 0, 255);
            // A new stroke replaces whatever texture sat there instead of averaging two overlays together.
            const int32 Previous = Map.OverlayLayers[Index] == Slot ? Map.BlendWeights[Index] : 0;
            const int32 Weight = bErase ? FMath::Max(0, Previous - Delta) : FMath::Max(Previous, Delta);
            Map.OverlayLayers[Index] = Weight > 0 ? static_cast<uint8>(Slot) : 0;
            Map.BlendWeights[Index] = static_cast<uint8>(Weight);
            ++Affected;
        }
    }
    return Affected;
}

