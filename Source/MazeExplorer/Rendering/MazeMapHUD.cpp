#include "Rendering/MazeMapHUD.h"

#include "Async/Async.h"
#include "Engine/Canvas.h"
#include "InputCoreTypes.h"
#include "Player/MazeCharacter.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Game/MazeGameMode.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/MazeActor.h"
#include "Rendering/MazeMapD3D12.h"

#if PLATFORM_WINDOWS
#include "ID3D12DynamicRHI.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMazeMap, Log, All);

void AMazeMapHUD::BeginPlay()
{
    Super::BeginPlay();
    if (!PlayerOwner)
    {
        return;
    }
    if (MapSettings.bShowOnStart || FParse::Param(FCommandLine::Get(), TEXT("MazeDX12Map")))
    {
        ToggleMap();
    }
}

#if PLATFORM_WINDOWS
static MazeMapD3D12::Color ToMapColor(FColor Color)
{
    constexpr float MaxChannel = 255.f;
    return {Color.R / MaxChannel, Color.G / MaxChannel, Color.B / MaxChannel, 1.f};
}
static std::vector<MazeMapD3D12::Instance> CollectMapCells(const FMazeLayout& Layout, int32 Side)
{
    std::vector<MazeMapD3D12::Instance> Cells;
    Cells.reserve(Side * Side / 2);
    for (int32 Y = 0; Y < Side; ++Y)
    {
        for (int32 X = 0; X < Side; ++X)
        {
            if (Layout.Grid.GetCell(X, Y) != EMazeCell::Open)
            {
                continue;
            }
            using MazeMapD3D12::Tile;
            const FIntPoint Cell(X, Y);
            Cells.push_back({float(X), float(Y),
                Cell == Layout.Start ? Tile::Start : Cell == Layout.Exit ? Tile::Exit : Tile::Passage});
        }
    }
    return Cells;
}

static std::vector<uint8> RenderMazeMap(ID3D12Device* Device, int32 Side,
    const MazeMapD3D12::Palette& Colors, const std::vector<MazeMapD3D12::Instance>& Cells)
{
    std::vector<uint8> Pixels;
    const long Result = MazeMapD3D12::Render(Device, Side, Cells, Colors, Pixels);
    if (FAILED(Result))
    {
        UE_LOG(LogMazeMap, Warning, TEXT("D3D12 map failed (HRESULT 0x%08x)"), uint32(Result));
        return std::vector<uint8>();
    }
    UE_LOG(LogMazeMap, Display, TEXT("D3D12 map rendered %d cells in one DrawInstanced"), int32(Cells.size()));
    return Pixels;
}
#endif

void AMazeMapHUD::ToggleMap()
{
    if (MapTexture || Pending.IsValid())
    {
        bMapRequested = !bMapRequested;
        bMapDrawn = false;
        HintPawn.Reset();
        return;
    }
#if PLATFORM_WINDOWS
    if (!IsRHID3D12())
    {
        UE_LOG(LogMazeMap, Display, TEXT("The maze map requires Windows and -d3d12"));
        return;
    }

    const AMazeGameMode* Mode = GetWorld()->GetAuthGameMode<AMazeGameMode>();
    if (!Mode)
    {
        return;
    }
    const FMazeLayout& Layout = Mode->GetLayout();
    Side = Layout.Grid.GetWidth();
    MapTitle = FString::Printf(TEXT("DX12    /    %d x %d"), Side, Side);
    std::vector<MazeMapD3D12::Instance> Cells = CollectMapCells(Layout, Side);
    TRefCountPtr<ID3D12Device> Device(GetID3D12DynamicRHI()->RHIGetDevice(0));

    const MazeMapD3D12::Palette Colors{ToMapColor(MapSettings.BackgroundColor), ToMapColor(MapSettings.PassageColor),
        ToMapColor(MapSettings.StartColor), ToMapColor(MapSettings.ExitColor), ToMapColor(MapSettings.DiamondColor),
        MapSettings.DiamondRadius};
    // The worker owns its COM device reference and all inputs. Ending play can
    // discard the future without ever waiting on the game thread.
    Pending = Async(EAsyncExecution::ThreadPool, [Device, Size = Side, Colors, Cells = MoveTemp(Cells)]
    {
        return RenderMazeMap(Device.GetReference(), Size, Colors, Cells);
    });
    bMapRequested = true;
#else
    UE_LOG(LogMazeMap, Display, TEXT("The maze map requires Windows and -d3d12"));
#endif
}

void AMazeMapHUD::UpdateMapTexture()
{
    if (!Pending.IsValid() || !Pending.IsReady())
    {
        return;
    }
    const std::vector<uint8> Pixels = Pending.Consume();
    if (Pixels.empty())
    {
        bMapRequested = false;
        return;
    }

    constexpr int32 Resolution = MazeMapD3D12::Resolution;
    MapTexture = UTexture2D::CreateTransient(Resolution, Resolution, PF_R8G8B8A8, NAME_None,
        TConstArrayView64<uint8>(Pixels.data(), Pixels.size()));
    if (!MapTexture)
    {
        bMapRequested = false;
        return;
    }
    MapTexture->SRGB = true;
    MapTexture->Filter = TF_Bilinear;
    MapTexture->UpdateResource();
}

float FMazeMapSettings::FitToCanvas(FIntPoint CanvasSize, float& Left, float& Top) const
{
    Top = FMath::Max(TopMargin, HeaderHeight);
    const float Right = CanvasSize.X - FMath::Max(RightMargin, Border);
    const float Available = FMath::Min(Right - Border, CanvasSize.Y - Top - Border);
    const float Requested = FMath::RoundToFloat(FMath::Min(CanvasSize.X, CanvasSize.Y) * ScreenFraction);
    const float Size = FMath::Max(0.f, FMath::Min(Requested, Available));
    Left = Right - Size;
    return Size;
}

bool FMazeMapSettings::CanShowHint(float Size, float TitleWidth, float HintWidth) const
{
    // Reserve both outer insets and a gap between the title and key label.
    return Size > MinHintSize && TitleWidth + HintWidth + 3.f * TextInset <= Size;
}

#if PLATFORM_WINDOWS
void AMazeMapHUD::PollDeferredCopies()
{
    if (Cleanup.IsValid() && !Cleanup.IsReady())
    {
        return;
    }
    if (Cleanup.IsValid() && !Cleanup.Consume())
    {
        // Keep checking for late completion or device removal without dispatching every frame.
        CleanupDelay = FMath::Clamp(CleanupDelay * 2.0, 0.1, 5.0);
        NextCleanupTime = FPlatformTime::Seconds() + CleanupDelay;
    }
    if (!MazeMapD3D12::HasDeferredCopies())
    {
        CleanupDelay = NextCleanupTime = 0.0;
        return;
    }
    if (FPlatformTime::Seconds() >= NextCleanupTime)
    {
        Cleanup = Async(EAsyncExecution::ThreadPool, &MazeMapD3D12::CollectFinishedCopies);
    }
}
#endif

void AMazeMapHUD::DrawHUD()
{
    // ReceiveDrawHUD can query the last completed draw, or toggle the map.
    Super::DrawHUD();
    bMapDrawn = false;
#if PLATFORM_WINDOWS
    PollDeferredCopies();
#endif
    UpdateMapTexture();
    if (!bMapRequested || !MapTexture || !Canvas || !PlayerOwner)
    {
        return;
    }

    const APawn* Pawn = PlayerOwner->GetPawn();
    const AMazeGameMode* Mode = GetWorld()->GetAuthGameMode<AMazeGameMode>();
    const AMazeActor* Maze = Mode ? Mode->Maze.Get() : nullptr;
    if (!Pawn || !Maze)
    {
        return;
    }
    float Left, Top;
    const float Size = MapSettings.FitToCanvas({Canvas->SizeX, Canvas->SizeY}, Left, Top);
    if (Size < 1.f)
    {
        return;
    }
    DrawMapFrame(*Pawn, Left, Top, Size);
    DrawMapArrow(*Pawn, *Maze, Left, Top, Size);
    bMapDrawn = true;
}

void AMazeMapHUD::DrawMapFrame(const APawn& Pawn, float Left, float Top, float Size)
{
    const FMazeMapSettings& Style = MapSettings;
    constexpr float HeaderHeight = FMazeMapSettings::HeaderHeight;
    constexpr float AccentWidth = 3.f;
    constexpr float TextInset = FMazeMapSettings::TextInset;
    const float HeaderTop = Top - HeaderHeight;
    const float TextTop = HeaderTop + Style.Border;
    DrawRect(Style.FrameColor, Left - Style.Border, HeaderTop,
        Size + 2.f * Style.Border, Size + HeaderHeight + Style.Border);
    DrawTextureSimple(MapTexture, Left, Top, Size / MazeMapD3D12::Resolution);
    float Width, Height;
    GetTextSize(MapTitle, Width, Height);
    if (Width + 2.f * TextInset > Size || Height + Style.Border > HeaderHeight)
    {
        return;
    }
    DrawRect(Style.TextColor, Left - Style.Border, HeaderTop, AccentWidth, HeaderHeight - Style.Border);
    DrawText(MapTitle, Style.TextColor, Left + TextInset, TextTop);
    if (Size > Style.MinHintSize)
    {
        DrawMapHint(Pawn, Left + Size - TextInset, TextTop, Size, Width);
    }
}

void AMazeMapHUD::DrawMapArrow(const APawn& Pawn, const AMazeActor& Maze, float Left, float Top, float Size)
{
    const FMazeMapSettings& Style = MapSettings;
    const FTransform& Transform = Maze.GetActorTransform();
    const FVector Position = Transform.InverseTransformPosition(Pawn.GetActorLocation());
    const double PixelsPerCm = Size / (Side * Maze.Geometry.CellSizeCm);
    const FVector2D Center = FVector2D(Left, Top) + FVector2D(Position) * PixelsPerCm;
    const double Yaw = PlayerOwner->GetControlRotation().Yaw - Transform.Rotator().Yaw;
    const FVector2D Forward = FVector2D(1.0, 0.0).GetRotated(Yaw);
    const FVector2D Right(-Forward.Y, Forward.X);
    const FVector2D Tip = Center + Forward * Style.ArrowLength;
    const FVector2D Rear = Center - Forward * Style.ArrowRearOffset;
    const FVector2D Offset = Right * Style.ArrowHalfWidth;
    const FVector2D Wings[] = {Rear - Offset, Rear + Offset};
    for (bool bOutline : {true, false})
    {
        const FLinearColor Color = bOutline ? Style.FrameColor : Style.ArrowColor;
        const float Width = bOutline ? Style.ArrowOutlineWidth : Style.ArrowWidth;
        for (const FVector2D& Wing : Wings)
        {
            DrawLine(Tip.X, Tip.Y, Wing.X, Wing.Y, Color, Width);
        }
    }
}

static FString FindMapHint(const APawn& Pawn)
{
    const AMazeCharacter* Character = Cast<AMazeCharacter>(&Pawn);
    const FKey Key = Character ? Character->GetMapKey() : FKey();
    return Key.IsValid() ? FString::Printf(TEXT("[%s]"), *Key.GetDisplayName().ToString()) : FString();
}

void AMazeMapHUD::DrawMapHint(const APawn& Pawn, float RightEdge, float Top, float Size, float TitleWidth)
{
    if (HintPawn.Get() != &Pawn)
    {
        MapHint = FindMapHint(Pawn);
        HintPawn = &Pawn;
    }
    if (MapHint.IsEmpty())
    {
        return;
    }
    float Width, Height;
    GetTextSize(MapHint, Width, Height);
    if (MapSettings.CanShowHint(Size, TitleWidth, Width))
    {
        DrawText(MapHint, MapSettings.TextColor, RightEdge - Width, Top);
    }
}
