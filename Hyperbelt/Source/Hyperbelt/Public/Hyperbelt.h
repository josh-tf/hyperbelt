#pragma once
#include "CoreMinimal.h"
#include "FGRecipe.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Settings/FGUserSettingCategory.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hyperbelt.generated.h"

/** Heading of the per-save speed settings (pause menu > Session Settings). */
UCLASS()
class HYPERBELT_API UHyperbeltSettingsCategory : public UFGUserSettingCategory
{
    GENERATED_BODY()
  public:
    UHyperbeltSettingsCategory() { mDisplayName = NSLOCTEXT("Hyperbelt", "SettingsCategory", "Hyperbelt"); }
};

/** Build menu entry; one Blueprint child per tier and part (scripts/make-assets.py). Filled in at startup. */
UCLASS(Blueprintable)
class HYPERBELT_API UHyperbeltDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    void Setup(UClass *Buildable, const UObject *VanillaDescriptor, const FText &Name, const FText &Description, int32 Tier);
};

UCLASS(Blueprintable)
class HYPERBELT_API UHyperbeltRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltRecipe();
    void Setup(TSubclassOf<UFGItemDescriptor> Descriptor, const TArray<FItemAmount> &Cost)
    {
        mProduct = {FItemAmount(Descriptor, 1)};
        mIngredients = Cost;
    }
};
UCLASS()
class HYPERBELT_API UHyperbeltUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    void Add(TSubclassOf<UFGRecipe> Recipe) { mRecipes.AddUnique(Recipe); }  // the game's AddRecipe is editor only
};
/** One MAM research per tier; Blueprint children are the nodes of ResearchTree_Hyperbelt (scripts/make-assets.py). */
UCLASS(Blueprintable)
class HYPERBELT_API UHyperbeltSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHyperbeltSchematic();
    void Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *Icon);
};

UCLASS()
class HYPERBELT_API UHyperbeltGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHyperbeltGameInstanceModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    /** Applies each tier's speed (items/min) and names to the classes and to any belt already spawned in World. */
    void Apply(const float (&PerMinute)[3], UWorld *World);
};
UCLASS()
class HYPERBELT_API UHyperbeltWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperbeltWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    FTimerHandle TickTimer;
};
