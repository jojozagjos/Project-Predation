#include "Engine/Application.h"
#include "Engine/Core/CrashLog.h"
#include "Engine/Core/Denormals.h"
#include "Game/PredationGame.h"

int main(int argc, char** argv)
{
    pred::InstallCrashLog();
    pred::FlushDenormals();
    pred::PredationGame game;
    pred::Application app;
    return app.Run(game, argc, argv);
}
