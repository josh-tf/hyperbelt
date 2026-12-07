#pragma once
#include "CoreMinimal.h"
#include "Configuration/ModConfiguration.h"
#include "FGRecipe.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hyperbelt.generated.h"

/** Settings under Mods > Hyperbelt. In multiplayer the host's values are the ones that count. */
UCLASS()
class HYPERBELT_API UHyperbeltConfig : public UModConfiguration
{
    GENERATED_BODY()
  public:
    UHyperbeltConfig();
};

/** Build menu entry. Its buildable, icons and category are filled in at startup from the vanilla Mk.6. */
UCLASS(Abstract)
class HYPERBELT_API UHyperbeltDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    void Setup(UClass *Buildable, const UObject *VanillaDescriptor, const FText &Name, const FText &Description);
};
UCLASS()
class HYPERBELT_API UHyperbeltBeltDescriptor : public UHyperbeltDescriptor
{
    GENERATED_BODY()
};
UCLASS()
class HYPERBELT_API UHyperbeltLiftDescriptor : public UHyperbeltDescriptor
{
    GENERATED_BODY()
};

UCLASS(Abstract)
class HYPERBELT_API UHyperbeltRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltRecipe();
};
UCLASS()
class HYPERBELT_API UHyperbeltBeltRecipe : public UHyperbeltRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltBeltRecipe();
};
UCLASS()
class HYPERBELT_API UHyperbeltLiftRecipe : public UHyperbeltRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltLiftRecipe();
};
UCLASS()
class HYPERBELT_API UHyperbeltUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltUnlock();
};
UCLASS()
class HYPERBELT_API UHyperbeltSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHyperbeltSchematic();
};

UCLASS()
class HYPERBELT_API UHyperbeltGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHyperbeltGameInstanceModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    /** Reads the settings and applies belt speed, names and the factory tick rate. */
    void Apply();
};
UCLASS()
class HYPERBELT_API UHyperbeltWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperbeltWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    FTimerHandle UnlockTimer;
};
