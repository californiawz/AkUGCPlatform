#pragma once

#include "CoreMinimal.h"

struct FAkUGCRpgDocument;

/** Uniform walkability grid derived from authored geometry. Deterministic: fixed neighbour order, stable A* ties. */
struct AKUGCCORE_API FAkUGCRpgNavGrid
{
    /** World XY of the centre of cell (0, 0). */
    FVector2D Origin = FVector2D::ZeroVector;
    double CellSize = 200.0;
    int32 Columns = 0;
    int32 Rows = 0;
    /** One byte per cell; 0 walkable, 1 blocked by an obstacle, water or an unclimbable slope. */
    TArray<uint8> Blocked;

    bool IsValid() const { return Columns > 0 && Rows > 0 && CellSize > 0.0 && Blocked.Num() == Columns * Rows; }
    int32 Count() const { return Columns * Rows; }
    /** Cell index containing XY, or INDEX_NONE outside the grid. */
    int32 IndexAt(const FVector2D& XY) const;
    int32 ColumnOf(int32 Index) const { return Index % Columns; }
    int32 RowOf(int32 Index) const { return Index / Columns; }
    /** Centre of a cell by index; INDEX_NONE returns the grid origin. */
    FVector2D CellCenterAt(int32 Index) const;
    FVector2D CellCenter(int32 Column, int32 Row) const;
    bool IsBlockedIndex(int32 Index) const { return !Blocked.IsValidIndex(Index) || Blocked[Index] != 0; }
    /** Outside the grid counts as blocked, so A* never leaves the authored area. */
    bool IsBlockedAt(const FVector2D& XY) const { return IsBlockedIndex(IndexAt(XY)); }

    /** A* from Start to Goal (world XY). OutPath holds cell centres starting at the first waypoint after
     * Start's cell, excluding Start itself. Blocked endpoints snap to the nearest walkable cell; false when
     * no walkable path exists. Points are de-duplicated and line-of-sight smoothed.
     */
    bool FindPath(const FVector2D& Start, const FVector2D& Goal, TArray<FVector2D>& OutPath) const;

    /** Nearest walkable cell to XY within MaxRings grid steps, or INDEX_NONE. */
    int32 NearestWalkable(const FVector2D& XY, int32 MaxRings = 8) const;
};

/** Builds the walkability grid for Document: footprint of the heightmap plus every patch and doodad, padded by
 * two cells. Cells are blocked by blocking geometry, by Water, and by ground steps above MaxWalkableStep.
 * BrokenDoodads lists props already destroyed at runtime; their cells stay walkable.
 * Returns false when the document has no geometry at all (units then keep straight-line movement).
 */
AKUGCCORE_API bool AkUGCRpgBuildNavGrid(const FAkUGCRpgDocument& Document, FAkUGCRpgNavGrid& OutGrid,
    const TSet<FName>* BrokenDoodads = nullptr);
