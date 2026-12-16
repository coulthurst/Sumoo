#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, SumooTactics)

#if WITH_EDITOR
// Register the newly built module without restarting an editor with unsaved assets.
extern "C" DLLEXPORT bool SumooTactics_Load(const wchar_t* BinariesDirectory)
{
    if (!IsInGameThread() || !BinariesDirectory || !BinariesDirectory[0]) return false;
    FModuleManager::Get().AddBinariesDirectory(BinariesDirectory, true);
    FModuleManager::Get().ResetModulePathsCache();
    return FModuleManager::Get().LoadModule(TEXT("SumooTactics")) != nullptr;
}
#endif
