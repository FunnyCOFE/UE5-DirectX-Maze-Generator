#include "Rendering/MazeMapHUD.h"

#include "Async/Async.h"
#include "Components/InputComponent.h"
#include "Engine/Canvas.h"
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
    EnableInput(PlayerOwner);
    InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AMazeMapHUD::ToggleMap);
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeDX12Map")))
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
        const auto* Mode = GetWorld()->GetAuthGameMode<AMazeGameMode>();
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
        Pending = Async(EAsyncExecution::ThreadPool, [Device, Size = Side, Cells = MoveTemp(Cells)]
        {
            std::vector<uint8> Pixels;
            const long Result = MazeMapD3D12::Render(Device.GetReference(), Size, Cells, Pixels);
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
        const auto Pixels = Pending.Consume();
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

    const float Size = FMath::RoundToFloat(FMath::Min(Canvas->SizeX, Canvas->SizeY) * 0.36f);
    const float Left = Canvas->SizeX - Size - 20;
    constexpr float Top = 42;
    const FLinearColor Ink(0.003f, 0.007f, 0.014f);
    const FLinearColor Mint(0.25f, 0.94f, 0.85f);
    DrawRect(Ink, Left - 4, Top - 26, Size + 8, Size + 30);
    DrawRect(Mint, Left - 4, Top - 26, 3, 22);
    DrawText(FString::Printf(TEXT("DX12    /    %d x %d"), Side, Side), Mint, Left + 6, Top - 22);
    if (Size > 160)
    {
        DrawText(TEXT("[M]"), Mint, Left + Size - 22, Top - 22);
    }
    DrawTextureSimple(MapTexture, Left, Top, Size / MazeMapD3D12::Resolution);

    // The game spawns the maze at the world origin, with +X right and +Y down on the map.
    const FVector Position = PlayerOwner->GetPawn()->GetActorLocation();
    const FVector2D Center = FVector2D(Left, Top) + FVector2D(Position) * (Size / (Side * AMazeActor::CellSizeCm));
    const FVector2D Forward = FVector2D(1, 0).GetRotated(PlayerOwner->GetControlRotation().Yaw);
    const FVector2D Right(-Forward.Y, Forward.X);
    const FVector2D Tip = Center + Forward * 6;
    for (float Width : {5.f, 2.5f})
    {
        for (float Sign : {-1.f, 1.f})
        {
            const FVector2D Wing = Center - Forward * 4 + Right * (5 * Sign);
            DrawLine(Tip.X, Tip.Y, Wing.X, Wing.Y, Width > 3 ? Ink : FLinearColor::White, Width);
        }
    }
}
