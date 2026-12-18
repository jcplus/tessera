#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "session.hpp"
#include "TesseraWorld.generated.h"

UCLASS(BlueprintType)
class TESSERARUNTIME_API UTesseraWorld : public UObject
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category="Tessera")
    FString OpenWorld(const FString& EngineId, const FString& OptionsJson);

    UFUNCTION(BlueprintCallable, Category="Tessera")
    FString Request(const FString& Operation, const FString& ArgsJson);

    UFUNCTION(BlueprintCallable, Category="Tessera")
    bool Step(double Seconds);

    UFUNCTION(BlueprintCallable, Category="Tessera")
    void CloseWorld();

private:
    tessera_binding::Session Session;
};
