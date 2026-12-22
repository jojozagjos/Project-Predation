#include "Engine/Application.h"
#include "Engine/Core/CrashLog.h"
#include "Game/PredationGame.h"

int main(int argc, char** argv)
{
    pred::InstallCrashLog();
    pred::PredationGame game;
    pred::Application app;
    return app.Run(game, argc, argv);
}
