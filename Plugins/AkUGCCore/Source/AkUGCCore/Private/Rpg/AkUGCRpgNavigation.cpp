#include "Rpg/AkUGCRpgNavigation.h"

#include "Rpg/AkUGCRpgDocument.h"
#include "Algo/Reverse.h"

namespace AkUGCRpgNavigationPrivate
{
    /** Fixed neighbour order: E, W, N, S, then the four diagonals. Keeps A* ties reproducible. */
    constexpr int32 NeighbourColumns[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
    constexpr int32 NeighbourRows[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

    double OctileDistance(int32 FromColumn, int32 FromRow, int32 ToColumn, int32 ToRow)
    {
        const double DX = FMath::Abs(static_cast<double>(FromColumn - ToColumn));
        const double DY = FMath::Abs(static_cast<double>(FromRow - ToRow));
        return FMath::Max(DX, DY) + (FMath::Sqrt(2.0) - 1.0) * FMath::Min(DX, DY);
    }

    /** Binary min-heap over cell indices, ordered by (F, then index) so equal-cost paths stay deterministic. */
    struct FCellHeap
    {
        TArray<int32> Cells;
        const TArray<double>* Scores = nullptr;

        bool Less(int32 Left, int32 Right) const
        {
            const double L = (*Scores)[Left];
            const double R = (*Scores)[Right];
            return L < R || (L == R && Left < Right);
        }

        void Push(int32 Cell)
        {
            int32 Index = Cells.Add(Cell);
            while (Index > 0)
            {
                const int32 Parent = (Index - 1) / 2;
                if (!Less(Cells[Index], Cells[Parent])) { break; }
                Cells.Swap(Index, Parent);
                Index = Parent;
            }
        }

        int32 Pop()
        {
            const int32 Top = Cells[0];
            Cells[0] = Cells.Last();
            Cells.Pop();
            int32 Index = 0;
            while (true)
            {
                const int32 Left = Index * 2 + 1;
                const int32 Right = Left + 1;
                int32 Best = Index;
                if (Cells.IsValidIndex(Left) && Less(Cells[Left], Cells[Best])) { Best = Left; }
                if (Cells.IsValidIndex(Right) && Less(Cells[Right], Cells[Best])) { Best = Right; }
                if (Best == Index) { break; }
                Cells.Swap(Index, Best);
                Index = Best;
            }
            return Top;
        }

        bool IsEmpty() const { return Cells.IsEmpty(); }
    };
}

int32 FAkUGCRpgNavGrid::IndexAt(const FVector2D& XY) const
{
    if (!IsValid()) { return INDEX_NONE; }
    const int32 Column = FMath::RoundToInt((XY.X - Origin.X) / CellSize);
    const int32 Row = FMath::RoundToInt((XY.Y - Origin.Y) / CellSize);
    if (Column < 0 || Column >= Columns || Row < 0 || Row >= Rows) { return INDEX_NONE; }
    return Row * Columns + Column;
}

FVector2D FAkUGCRpgNavGrid::CellCenter(int32 Column, int32 Row) const
{
    return FVector2D(Origin.X + Column * CellSize, Origin.Y + Row * CellSize);
}

FVector2D FAkUGCRpgNavGrid::CellCenterAt(int32 Index) const
{
    if (!Blocked.IsValidIndex(Index)) { return Origin; }
    return CellCenter(Index % Columns, Index / Columns);
}

int32 FAkUGCRpgNavGrid::NearestWalkable(const FVector2D& XY, int32 MaxRings) const
{
    if (!IsValid()) { return INDEX_NONE; }
    const int32 StartColumn = FMath::Clamp(FMath::RoundToInt((XY.X - Origin.X) / CellSize), 0, Columns - 1);
    const int32 StartRow = FMath::Clamp(FMath::RoundToInt((XY.Y - Origin.Y) / CellSize), 0, Rows - 1);
    for (int32 Ring = 0; Ring <= MaxRings; ++Ring)
    {
        int32 Best = INDEX_NONE;
        double BestDistance = 0.0;
        for (int32 Row = StartRow - Ring; Row <= StartRow + Ring; ++Row)
        {
            for (int32 Column = StartColumn - Ring; Column <= StartColumn + Ring; ++Column)
            {
                // Only the ring's rim is new; the interior was already searched by a smaller ring.
                if (FMath::Max(FMath::Abs(Row - StartRow), FMath::Abs(Column - StartColumn)) != Ring) { continue; }
                if (Column < 0 || Column >= Columns || Row < 0 || Row >= Rows) { continue; }
                const int32 Index = Row * Columns + Column;
                if (IsBlockedIndex(Index)) { continue; }
                const double Distance = FVector2D::DistSquared(CellCenter(Column, Row), XY);
                if (Best == INDEX_NONE || Distance < BestDistance) { Best = Index; BestDistance = Distance; }
            }
        }
        if (Best != INDEX_NONE) { return Best; }
    }
    return INDEX_NONE;
}

bool FAkUGCRpgNavGrid::FindPath(const FVector2D& Start, const FVector2D& Goal, TArray<FVector2D>& OutPath) const
{
    using namespace AkUGCRpgNavigationPrivate;
    OutPath.Reset();
    if (!IsValid()) { return false; }
    const int32 StartCell = NearestWalkable(Start);
    const int32 GoalCell = NearestWalkable(Goal);
    if (StartCell == INDEX_NONE || GoalCell == INDEX_NONE) { return false; }
    if (StartCell == GoalCell) { return true; }

    const int32 Total = Count();
    TArray<double> GScore;
    TArray<double> FScore;
    TArray<int32> CameFrom;
    TArray<uint8> Closed;
    GScore.Init(TNumericLimits<double>::Max(), Total);
    FScore.Init(TNumericLimits<double>::Max(), Total);
    CameFrom.Init(INDEX_NONE, Total);
    Closed.Init(0, Total);

    GScore[StartCell] = 0.0;
    FScore[StartCell] = OctileDistance(ColumnOf(StartCell), RowOf(StartCell), ColumnOf(GoalCell), RowOf(GoalCell));
    FCellHeap Open; Open.Scores = &FScore; Open.Push(StartCell);

    bool bFound = false;
    while (!Open.IsEmpty())
    {
        const int32 Current = Open.Pop();
        if (Closed[Current]) { continue; }
        Closed[Current] = 1;
        if (Current == GoalCell) { bFound = true; break; }
        const int32 Column = ColumnOf(Current);
        const int32 Row = RowOf(Current);
        for (int32 Direction = 0; Direction < 8; ++Direction)
        {
            const int32 NextColumn = Column + NeighbourColumns[Direction];
            const int32 NextRow = Row + NeighbourRows[Direction];
            if (NextColumn < 0 || NextColumn >= Columns || NextRow < 0 || NextRow >= Rows) { continue; }
            const int32 Next = NextRow * Columns + NextColumn;
            if (IsBlockedIndex(Next) || Closed[Next]) { continue; }
            const bool bDiagonal = NeighbourColumns[Direction] != 0 && NeighbourRows[Direction] != 0;
            if (bDiagonal)
            {
                // No corner cutting: both orthogonal cells of a diagonal step must be walkable.
                if (IsBlockedIndex(Row * Columns + NextColumn) || IsBlockedIndex(NextRow * Columns + Column)) { continue; }
            }
            const double Step = bDiagonal ? CellSize * FMath::Sqrt(2.0) : CellSize;
            const double Candidate = GScore[Current] + Step;
            if (Candidate >= GScore[Next]) { continue; }
            GScore[Next] = Candidate;
            CameFrom[Next] = Current;
            FScore[Next] = Candidate + OctileDistance(NextColumn, NextRow, ColumnOf(GoalCell), RowOf(GoalCell)) * CellSize;
            Open.Push(Next);
        }
    }
    if (!bFound) { return false; }

    TArray<FVector2D> Cells;
    for (int32 Cell = GoalCell; Cell != INDEX_NONE && Cell != StartCell; Cell = CameFrom[Cell])
    {
        Cells.Add(CellCenterAt(Cell));
        if (Cells.Num() > AkUGCRpgLimits::MaxPathWaypoints * 4) { break; }
    }
    Algo::Reverse(Cells);

    // Straight-line shortcutting: keep only the waypoints where the path actually bends around geometry.
    const auto HasClearLine = [this](const FVector2D& From, const FVector2D& To)
    {
        const double Distance = FVector2D::Distance(From, To);
        const int32 Samples = FMath::Max(1, FMath::CeilToInt(Distance / (CellSize * 0.25)));
        for (int32 Sample = 0; Sample <= Samples; ++Sample)
        {
            const FVector2D Point = FMath::Lerp(From, To, static_cast<double>(Sample) / Samples);
            if (IsBlockedAt(Point)) { return false; }
        }
        return true;
    };

    TArray<FVector2D> Smoothed;
    FVector2D Anchor = Start;
    int32 Index = 0;
    while (Index < Cells.Num())
    {
        int32 Furthest = Index;
        for (int32 Candidate = Cells.Num() - 1; Candidate > Index; --Candidate)
        {
            if (HasClearLine(Anchor, Cells[Candidate])) { Furthest = Candidate; break; }
        }
        Smoothed.Add(Cells[Furthest]);
        Anchor = Cells[Furthest];
        Index = Furthest + 1;
        if (Smoothed.Num() >= AkUGCRpgLimits::MaxPathWaypoints) { break; }
    }
    OutPath = MoveTemp(Smoothed);
    return true;
}

bool AkUGCRpgBuildNavGrid(const FAkUGCRpgDocument& Document, FAkUGCRpgNavGrid& OutGrid,
    const TSet<FName>* BrokenDoodads)
{
    OutGrid = FAkUGCRpgNavGrid();
    if (!AkUGCRpgHasGeometry(Document)) { return false; }

    const FAkUGCRpgHeightmap& Map = Document.Heightmap;
    const bool bHasHeightmap = AkUGCRpgHasHeightmap(Document);
    double CellSize = bHasHeightmap ? Map.CellSize : AkUGCRpgLimits::DefaultNavCellSize;
    CellSize = FMath::Clamp(CellSize, AkUGCRpgLimits::MinHeightmapCellSize, AkUGCRpgLimits::MaxHeightmapCellSize);

    // Footprint: the heightmap when present, then every patch and doodad radius, padded by two cells.
    bool bAny = false;
    double MinX = 0.0, MinY = 0.0, MaxX = 0.0, MaxY = 0.0;
    const auto Extend = [&bAny, &MinX, &MinY, &MaxX, &MaxY](double InMinX, double InMinY, double InMaxX, double InMaxY)
    {
        if (!bAny) { MinX = InMinX; MinY = InMinY; MaxX = InMaxX; MaxY = InMaxY; bAny = true; return; }
        MinX = FMath::Min(MinX, InMinX); MinY = FMath::Min(MinY, InMinY);
        MaxX = FMath::Max(MaxX, InMaxX); MaxY = FMath::Max(MaxY, InMaxY);
    };
    if (bHasHeightmap)
    {
        Extend(Map.Origin.X - Map.CellSize * 0.5, Map.Origin.Y - Map.CellSize * 0.5,
            Map.Origin.X + (Map.Columns - 0.5) * Map.CellSize, Map.Origin.Y + (Map.Rows - 0.5) * Map.CellSize);
    }
    for (const FAkUGCRpgTerrainPatch& Patch : Document.Terrain)
    {
        Extend(Patch.Center.X - Patch.Extent.X, Patch.Center.Y - Patch.Extent.Y,
            Patch.Center.X + Patch.Extent.X, Patch.Center.Y + Patch.Extent.Y);
    }
    for (const FAkUGCRpgDoodadDefinition& Doodad : Document.Doodads)
    {
        const double Radius = AkUGCRpgDoodadBlockingRadius(Doodad.Kind) * Doodad.Scale;
        Extend(Doodad.Location.X - Radius, Doodad.Location.Y - Radius,
            Doodad.Location.X + Radius, Doodad.Location.Y + Radius);
    }
    if (!bAny) { return false; }

    const double Padding = CellSize * 2.0;
    MinX -= Padding; MinY -= Padding; MaxX += Padding; MaxY += Padding;
    const int32 Columns = FMath::Max(1, FMath::CeilToInt((MaxX - MinX) / CellSize) + 1);
    const int32 Rows = FMath::Max(1, FMath::CeilToInt((MaxY - MinY) / CellSize) + 1);
    // The navigation grid is a runtime helper, so it may be larger than one authored heightmap; it stays bounded.
    if (Columns * Rows > 65536) { return false; }

    OutGrid.CellSize = CellSize;
    OutGrid.Columns = Columns;
    OutGrid.Rows = Rows;
    OutGrid.Origin = FVector2D(MinX, MinY);
    OutGrid.Blocked.Init(0, Columns * Rows);

    TArray<double> Ground;
    Ground.SetNumUninitialized(Columns * Rows);
    for (int32 Row = 0; Row < Rows; ++Row)
    {
        for (int32 Column = 0; Column < Columns; ++Column)
        {
            const int32 Index = Row * Columns + Column;
            const FVector2D Center = OutGrid.CellCenter(Column, Row);
            Ground[Index] = AkUGCRpgGroundHeight(Document, Center);
            if (AkUGCRpgIsBlockedAt(Document, FVector(Center.X, Center.Y, Ground[Index]), nullptr, BrokenDoodads))
            {
                OutGrid.Blocked[Index] = 1;
            }
            else if (AkUGCRpgSurfaceAt(Document, Center) == EAkUGCRpgTerrainKind::Water)
            {
                // Ground units cannot swim; rivers and moats split the map instead of swallowing units.
                OutGrid.Blocked[Index] = 1;
            }
        }
    }
    // Second pass: cliffs and steep slopes are walls, so paths never climb an unclimbable face.
    for (int32 Row = 0; Row < Rows; ++Row)
    {
        for (int32 Column = 0; Column < Columns; ++Column)
        {
            const int32 Index = Row * Columns + Column;
            if (OutGrid.Blocked[Index]) { continue; }
            const double Height = Ground[Index];
            for (int32 Direction = 0; Direction < 4; ++Direction)
            {
                const int32 NextColumn = Column + AkUGCRpgNavigationPrivate::NeighbourColumns[Direction];
                const int32 NextRow = Row + AkUGCRpgNavigationPrivate::NeighbourRows[Direction];
                if (NextColumn < 0 || NextColumn >= Columns || NextRow < 0 || NextRow >= Rows) { continue; }
                const int32 Next = NextRow * Columns + NextColumn;
                if (FMath::Abs(Ground[Next] - Height) > AkUGCRpgLimits::MaxWalkableStep)
                {
                    OutGrid.Blocked[Index] = 1;
                    break;
                }
            }
        }
    }
    return true;
}
