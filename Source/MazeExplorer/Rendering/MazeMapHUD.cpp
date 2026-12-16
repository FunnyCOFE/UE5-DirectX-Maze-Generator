#include "Rendering/MazeMapHUD.h"

#include "Async/Async.h"
#include "Engine/Canvas.h"
#include "InputMappingContext.h"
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
#endif

void AMazeMapHUD::ToggleMap()
{
    if (MapTexture || Pending.IsValid())
    {
        bVisible = !bVisible;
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
    TRefCountPtr<ID3D12Device> Device(GetID3D12DynamicRHI()->RHIGetDevice(0));

    const MazeMapD3D12::Palette Colors{ToMapColor(MapSettings.BackgroundColor), ToMapColor(MapSettings.PassageColor),
        ToMapColor(MapSettings.StartColor), ToMapColor(MapSettings.ExitColor), ToMapColor(MapSettings.DiamondColor),
        MapSettings.DiamondRadius};
    // The worker owns its COM device reference and all inputs. Ending play can
    // discard the future without ever waiting on the game thread.
    Pending = Async(EAsyncExecution::ThreadPool, [Device, Size = Side, Colors, Cells = MoveTemp(Cells)]
    {
        std::vector<uint8> Pixels;
        const long Result = MazeMapD3D12::Render(Device.GetReference(), Size, Cells, Colors, Pixels);
        if (FAILED(Result))
        {
            UE_LOG(LogMazeMap, Warning, TEXT("D3D12 map failed (HRESULT 0x%08x)"), uint32(Result));
            return std::vector<uint8>();
        }
        UE_LOG(LogMazeMap, Display, TEXT("D3D12 map rendered %d cells in one DrawInstanced"), int32(Cells.size()));
        return Pixels;
    });
    bVisible = true;
#else
    UE_LOG(LogMazeMap, Display, TEXT("The maze map requires Windows and -d3d12"));
#endif
}

void AMazeMapHUD::DrawHUD()
{
    Super::DrawHUD();
#if PLATFORM_WINDOWS
    MazeMapD3D12::CollectFinishedCopies();
#endif
    if (Pending.IsValid() && Pending.IsReady())
    {
        const std::vector<uint8> Pixels = Pending.Consume();
        if (Pixels.empty())
        {
            bVisible = false;
            return;
        }

        constexpr int32 Resolution = MazeMapD3D12::Resolution;
        MapTexture = UTexture2D::CreateTransient(Resolution, Resolution, PF_R8G8B8A8, NAME_None,
            TConstArrayView64<uint8>(Pixels.data(), Pixels.size()));
        if (!MapTexture)
        {
            bVisible = false;
            return;
        }
        MapTexture->SRGB = true;
        MapTexture->Filter = TF_Bilinear;
        MapTexture->UpdateResource();
    }
    if (!GetVisibleMap() || !Canvas || !PlayerOwner)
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
    const FMazeMapSettings& Style = MapSettings;
    const float Size = FMath::RoundToFloat(FMath::Min(Canvas->SizeX, Canvas->SizeY) * Style.ScreenFraction);
    const float Left = Canvas->SizeX - Size - Style.RightMargin;
    const float Top = Style.TopMargin;
    constexpr float HeaderHeight = 26.f;
    constexpr float AccentWidth = 3.f;
    constexpr float TextInset = 6.f;
    const float HeaderTop = Top - HeaderHeight;
    const float TextTop = HeaderTop + Style.Border;
    DrawRect(Style.FrameColor, Left - Style.Border, HeaderTop,
        Size + 2.f * Style.Border, Size + HeaderHeight + Style.Border);
    DrawRect(Style.TextColor, Left - Style.Border, HeaderTop, AccentWidth, HeaderHeight - Style.Border);
    DrawText(MapTitle, Style.TextColor, Left + TextInset, TextTop);
    if (Size > Style.MinHintSize)
    {
        DrawMapHint(*Pawn, Left + Size - TextInset, TextTop);
    }
    DrawTextureSimple(MapTexture, Left, Top, Size / MazeMapD3D12::Resolution);

    const FTransform& Transform = Maze->GetActorTransform();
    const FVector Position = Transform.InverseTransformPosition(Pawn->GetActorLocation());
    const double PixelsPerCm = Size / (Side * Maze->Geometry.CellSizeCm);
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
    if (!Character || !Character->InputContext || !Character->ToggleMapAction)
    {
        return {};
    }

    for (const auto& Mapping : Character->InputContext->GetMappings())
    {
        if (Mapping.Action == Character->ToggleMapAction)
        {
            return FString::Printf(TEXT("[%s]"), *Mapping.Key.GetDisplayName().ToString());
        }
    }
    return {};
}

void AMazeMapHUD::DrawMapHint(const APawn& Pawn, float RightEdge, float Top)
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
    DrawText(MapHint, MapSettings.TextColor, RightEdge - Width, Top);
}
