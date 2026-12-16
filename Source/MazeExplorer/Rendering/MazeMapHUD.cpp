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

void AMazeMapHUD::EndPlay(const EEndPlayReason::Type Reason)
{
    // Release our reference to the engine device before RHI shutdown.
    if (Pending.IsValid())
    {
        Pending.Wait();
    }
    Super::EndPlay(Reason);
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
    if (bVisible || MapTexture || Pending.IsValid())
    {
        bVisible = !bVisible;
        return;
    }
#if PLATFORM_WINDOWS
    if (IsRHID3D12())
    {
        const AMazeGameMode* Mode = GetWorld()->GetAuthGameMode<AMazeGameMode>();
        if (!Mode)
        {
            return;
        }
        const FMazeLayout& Layout = Mode->GetLayout();
        Side = Layout.Grid.GetWidth();
        std::vector<MazeMapD3D12::Instance> Cells;
        for (int32 Y = 0; Y < Side; ++Y)
        {
            for (int32 X = 0; X < Side; ++X)
            {
                if (Layout.Grid.GetCell(X, Y) == EMazeCell::Open)
                {
                    using MazeMapD3D12::Tile;
                    const FIntPoint Cell(X, Y);
                    Cells.push_back({float(X), float(Y),
                        Cell == Layout.Start ? Tile::Start : Cell == Layout.Exit ? Tile::Exit : Tile::Passage});
                }
            }
        }
        TRefCountPtr<ID3D12Device> Device(GetID3D12DynamicRHI()->RHIGetDevice(0));

        const MazeMapD3D12::Palette Colors{ToMapColor(MapSettings.BackgroundColor), ToMapColor(MapSettings.PassageColor),
            ToMapColor(MapSettings.StartColor), ToMapColor(MapSettings.ExitColor), ToMapColor(MapSettings.DiamondColor),
            MapSettings.DiamondRadius};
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
        return;
    }
#endif
    UE_LOG(LogMazeMap, Display, TEXT("The maze map requires Windows and -d3d12"));
}

void AMazeMapHUD::DrawHUD()
{
    Super::DrawHUD();
    if (Pending.IsValid() && Pending.IsReady())
    {
        const std::vector<uint8> Pixels = Pending.Consume();
        if (!Pixels.empty())
        {
            constexpr int32 Resolution = MazeMapD3D12::Resolution;
            MapTexture = UTexture2D::CreateTransient(Resolution, Resolution, PF_R8G8B8A8, NAME_None,
                TConstArrayView64<uint8>(Pixels.data(), Pixels.size()));
            if (MapTexture)
            {
                MapTexture->SRGB = true;
                MapTexture->Filter = TF_Bilinear;
                MapTexture->UpdateResource();
            }
        }
        if (!MapTexture)
        {
            bVisible = false;
        }
    }
    if (!GetVisibleMap() || !Canvas || !PlayerOwner || !PlayerOwner->GetPawn())
    {
        return;
    }

    const AMazeGameMode* Mode = GetWorld()->GetAuthGameMode<AMazeGameMode>();
    if (!Mode || !Mode->Maze)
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
    DrawText(FString::Printf(TEXT("DX12    /    %d x %d"), Side, Side), Style.TextColor, Left + TextInset, TextTop);
    if (Size > Style.MinHintSize)
    {
        const AMazeCharacter* Character = Cast<AMazeCharacter>(PlayerOwner->GetPawn());
        if (Character && Character->InputContext && Character->ToggleMapAction)
        {
            for (const auto& Mapping : Character->InputContext->GetMappings())
            {
                if (Mapping.Action == Character->ToggleMapAction)
                {
                    const FString Hint = FString::Printf(TEXT("[%s]"), *Mapping.Key.GetDisplayName().ToString());
                    float Width, Height;
                    GetTextSize(Hint, Width, Height);
                    DrawText(Hint, Style.TextColor, Left + Size - Width - TextInset, TextTop);
                    break;
                }
            }
        }
    }
    DrawTextureSimple(MapTexture, Left, Top, Size / MazeMapD3D12::Resolution);

    const FTransform Transform = Mode->Maze->GetActorTransform();
    const FVector Position = Transform.InverseTransformPosition(PlayerOwner->GetPawn()->GetActorLocation());
    const double PixelsPerCm = Size / (Side * Mode->Maze->Geometry.CellSizeCm);
    const FVector2D Center = FVector2D(Left, Top) + FVector2D(Position) * PixelsPerCm;
    const double Yaw = PlayerOwner->GetControlRotation().Yaw - Transform.Rotator().Yaw;
    const FVector2D Forward = FVector2D(1.0, 0.0).GetRotated(Yaw);
    const FVector2D Right(-Forward.Y, Forward.X);
    const FVector2D Tip = Center + Forward * Style.ArrowLength;
    for (bool bOutline : {true, false})
    {
        const FLinearColor Color = bOutline ? Style.FrameColor : Style.ArrowColor;
        const float Width = bOutline ? Style.ArrowOutlineWidth : Style.ArrowWidth;
        for (float Sign : {-1.f, 1.f})
        {
            const FVector2D Wing = Center - Forward * Style.ArrowRearOffset + Right * (Style.ArrowHalfWidth * Sign);
            DrawLine(Tip.X, Tip.Y, Wing.X, Wing.Y, Color, Width);
        }
    }
}
