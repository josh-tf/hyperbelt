// Throwaway test mod: no new belts, recipes or assets. It rewrites mSpeed on the
// class defaults of the six vanilla belts, so the game's own conveyor code runs
// them at speeds it was never tuned for and we can see where items go missing.
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogBeltSpeedTest, Log, All);

static void ApplyBeltSpeeds()
{
    // Items per minute for Mk.1 .. Mk.6. Override without a rebuild by putting up to six
    // numbers (space, comma or newline separated) in FactoryGame/Configs/BeltSpeedTest.txt.
    float PerMinute[6] = {2400, 4800, 9600, 15000, 24000, 30000};
    const FString Override = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Configs/BeltSpeedTest.txt"));
    FString Text;
    if (FFileHelper::LoadFileToString(Text, *Override))
    {
        TArray<FString> Parts;
        Text.ParseIntoArrayWS(Parts, TEXT(","));
        for (int32 i = 0; i < 6 && i < Parts.Num(); ++i)
        {
            if (const float Value = FCString::Atof(*Parts[i]); Value > 0.f) PerMinute[i] = Value;
        }
    }
    UE_LOG(LogBeltSpeedTest, Display, TEXT("Override file %s: %s"), *Override, Text.IsEmpty() ? TEXT("not used") : TEXT("read"));

    const FFloatProperty* Speed = FindFProperty<FFloatProperty>(AFGBuildableConveyorBase::StaticClass(), TEXT("mSpeed"));
    for (int32 i = 0; i < 6; ++i)
    {
        const int32 Mk = i + 1;
        const FString Path = FString::Printf(
            TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorBeltMk%d/Build_ConveyorBeltMk%d.Build_ConveyorBeltMk%d_C"), Mk, Mk, Mk);
        UClass* Class = LoadClass<AFGBuildableConveyorBelt>(nullptr, *Path);
        if (!Speed || !Class)
        {
            UE_LOG(LogBeltSpeedTest, Error, TEXT("Mk.%d: could not load %s (or mSpeed property missing)"), Mk, *Path);
            continue;
        }
        // One item per ITEM_SPACING (120 cm), so items/min * 120 / 60 = cm/s.
        const float NewSpeed = PerMinute[i] * AFGBuildableConveyorBase::ITEM_SPACING / 60.f;
        // Keep the class loaded: an unreferenced Blueprint class is garbage collected between
        // worlds and comes back with its vanilla speed (seen in the first test log).
        Class->AddToRoot();
        UObject* Defaults = Class->GetDefaultObject();
        const float OldSpeed = Speed->GetPropertyValue_InContainer(Defaults);
        Speed->SetPropertyValue_InContainer(Defaults, NewSpeed);
        UE_LOG(LogBeltSpeedTest, Display, TEXT("Mk.%d: %.0f -> %.0f cm/s (%.0f items/min)"), Mk, OldSpeed, NewSpeed, PerMinute[i]);
    }
}

class FBeltSpeedTestModule : public FDefaultGameModuleImpl
{
  public:
    virtual void StartupModule() override
    {
        // Before any world spawns belts, so every belt instance copies the new default.
        FWorldDelegates::OnPreWorldInitialization.AddLambda(
            [](UWorld*, const UWorld::InitializationValues) { ApplyBeltSpeeds(); });
    }
};
IMPLEMENT_MODULE(FBeltSpeedTestModule, BeltSpeedTest)
