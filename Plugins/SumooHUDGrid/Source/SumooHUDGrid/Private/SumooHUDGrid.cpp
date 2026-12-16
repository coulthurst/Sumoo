// PROPOSAL ONLY. Not compiled, installed, or executed by this specialist.
// Put in a tiny Runtime plugin module if the root chooses native support.
// Build.cs dependencies: Core, CoreUObject, Engine.
// DefaultEngine.ini ThreePlayerSplitscreenLayout=FavorTop remains valid.
#include "Modules/ModuleManager.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/EngineTypes.h"

class FSumooHUDGridModule final : public IModuleInterface
{
    FDelegateHandle TickHandle;
    static void EnsureThreePlayerGrid(UWorld* World, ELevelTick, float)
    {
        if (!World || !World->IsGameWorld()) return;
        UGameViewportClient* Viewport = World->GetGameViewport();
        if (!Viewport) return;
        auto& Data = Viewport->SplitscreenInfo[ESplitScreenType::ThreePlayer_FavorTop].PlayerData;
        // Preserve the existing 1/2/4-player paths and cinematic disable switch.
        // Exactly three real LocalPlayers remain; no ghost player/controller.
        if (Data.Num() == 3 && Data[0].SizeX == .5f &&
            Data[1].OriginX == .5f && Data[1].OriginY == 0.f &&
            Data[2].OriginX == 0.f && Data[2].OriginY == .5f) return;
        Data.Reset(3);
        Data.Add(FPerPlayerSplitscreenData(.5f, .5f, 0.f, 0.f));
        Data.Add(FPerPlayerSplitscreenData(.5f, .5f, .5f, 0.f));
        Data.Add(FPerPlayerSplitscreenData(.5f, .5f, 0.f, .5f));
        UE_LOG(LogTemp, Display, TEXT("SumooHUDGrid: installed true three-player TL/TR/BL grid in %s"), *World->GetName());
    }
public:
    virtual void StartupModule() override
    {
        TickHandle = FWorldDelegates::OnWorldPostActorTick.AddStatic(&EnsureThreePlayerGrid);
        UE_LOG(LogTemp, Display, TEXT("SumooHUDGrid: runtime module loaded"));
    }
    virtual void ShutdownModule() override
    {
        FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);
    }
};

IMPLEMENT_MODULE(FSumooHUDGridModule, SumooHUDGrid)

// Optional no-restart bridge. The root may load this DLL with ctypes from the
// editor's Python game thread, then call this exported function. It registers
// the plugin's existing binary directory through the public engine API, so the
// normal module manager loads/starts the module and owns its lifetime. It does
// not poke native memory, manually invoke a vtable, or reinstate UObject types.
extern "C" DLLEXPORT bool SumooHUDGrid_Load(const wchar_t* BinariesDirectory)
{
    if (!IsInGameThread() || !BinariesDirectory || !BinariesDirectory[0]) return false;
    FModuleManager::Get().AddBinariesDirectory(BinariesDirectory, true);
    return FModuleManager::Get().LoadModule(FName(TEXT("SumooHUDGrid"))) != nullptr;
}
