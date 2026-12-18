#include "TesseraWorld.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, TesseraRuntime)

FString UTesseraWorld::OpenWorld(const FString& EngineId, const FString& OptionsJson)
{
    auto Error = Session.open(TCHAR_TO_UTF8(*EngineId), TCHAR_TO_UTF8(*OptionsJson));
    return Error ? FString(UTF8_TO_TCHAR(Error.get())) : FString();
}

FString UTesseraWorld::Request(const FString& Operation, const FString& ArgsJson)
{
    auto Reply = Session.request(TCHAR_TO_UTF8(*Operation), TCHAR_TO_UTF8(*ArgsJson));
    return FString(UTF8_TO_TCHAR(Reply.get()));
}

bool UTesseraWorld::Step(double Seconds)
{
    return Session.step(Seconds);
}

void UTesseraWorld::CloseWorld()
{
    Session.close();
}
