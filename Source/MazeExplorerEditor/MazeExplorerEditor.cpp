#include "Modules/ModuleManager.h"
#include "Toolbar/MazePlayToolbar.h"
#include "ToolMenus.h"

class FMazeExplorerEditorModule : public IModuleInterface
{
    virtual void StartupModule() override
    {
        UToolMenus::RegisterStartupCallback(FSimpleDelegate::CreateRaw(this, &FMazeExplorerEditorModule::RegisterToolbar));
    }

    void RegisterToolbar()
    {
        FToolMenuOwnerScoped Owner(this);
        MazePlayToolbar::Register();
    }

    virtual void ShutdownModule() override
    {
        UToolMenus::UnRegisterStartupCallback(this);
        UToolMenus::UnregisterOwner(this);
    }
};

IMPLEMENT_MODULE(FMazeExplorerEditorModule, MazeExplorerEditor);
