#include <Functions/Core.h>
#include <Interface/UI.h>
#include <Main.h>
#include <Misc/BSFixedString.h>
#include <SaveLoad.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Exit.h>
#include <adapters/Saves/Scratch.h>

namespace Coop::Native
{
bool MainMenuOpen()
{
    return Creation::MainMenu();
}

bool RequestMainMenu()
{
    const auto* main = Main::Get();
    const auto* game = BGSSaveLoadGame::Get();
    if (!main || main->quitGame || !game || game->IsSavingOrLoading() || !UIMessageQueue::Get() ||
        Creation::Loading() || MainMenuOpen())
        return false;

    // Game.QuitToMainMenu queues a fade. Its callback asks the main loop to reset the game.
    ENGINE_FUNCTION(quit, 55490);
    quit();
    return true;
}

void ClearRefusedLoad()
{
    // Both console and Journal call 35728. Only the Journal leaves a stay-black fade (53344).
    static const BSFixedString journal("Journal Menu");
    static const BSFixedString fader("Fader Menu");
    const auto* ui = UI::Get();
    if (ui && ui->GetMenuOpen(journal) && ui->GetMenuOpen(fader))
        Scratch::ClearFade();
}
} // namespace Coop::Native
