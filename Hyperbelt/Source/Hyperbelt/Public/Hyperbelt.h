#pragma once
#include "CoreMinimal.h"
#include "FGRecipe.h"
#include "FGRemoteCallObject.h"
#include "FGSaveInterface.h"
#include "FGBuildCategory.h"
#include "FGBuildSubCategory.h"
#include "Configuration/ModConfiguration.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Online/PlayerInfoCache.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Settings/FGUserSettingCategory.h"
#include "Styling/SlateBrush.h"
#include "Subsystem/ModSubsystem.h"
#include "UI/FGInteractWidget.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hyperbelt.generated.h"

/** Heading of the per-save speed settings (pause menu > Mod Savegame Settings). */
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
    void SetDescription(const FText &Description) { mDescription = Description; }
    /** Into the shared Hyper tab, or back to the inline place Setup copied from the vanilla part. */
    void PlaceInMenu(bool InHyperTab);

  private:
    TSubclassOf<UFGCategory> InlineCategory;
};

/** The shared "Hyper" build menu tab (pause menu > Mods > Hyperbelt). Hyperpipes and Hyperspawner define the same tab; all
 *  three use the first one loaded (see HyperTab in Hyperbelt.cpp), so one tab holds whichever are installed. */
UCLASS()
class HYPERBELT_API UHyperbeltHyperCategory : public UFGBuildCategory
{
    GENERATED_BODY()
  public:
    UHyperbeltHyperCategory();
};

/** Client-side preferences (pause menu > Mods): where the build menu shows Hyperbelt's parts. */
UCLASS()
class HYPERBELT_API UHyperbeltConfig : public UModConfiguration
{
    GENERATED_BODY()
  public:
    UHyperbeltConfig();
};

/** Build menu sections of their own, each just after its vanilla one: Conveyor Belts, Hyperbelts, Conveyor Lifts, Hyperlifts. */
UCLASS()
class HYPERBELT_API UHyperbeltSubCategory : public UFGBuildSubCategory
{
    GENERATED_BODY()
  public:
    UHyperbeltSubCategory();
    static void Follow(UClass *Ours, TSubclassOf<UFGCategory> Vanilla);
    /** Inline: just after the vanilla section (Follow). In the Hyper tab: InTab, Hyperpipes and Hyperspawner's after. */
    static void Place(UClass *Ours, bool InHyperTab, float InTab);
};

UCLASS()
class HYPERBELT_API UHyperliftSubCategory : public UHyperbeltSubCategory
{
    GENERATED_BODY()
  public:
    UHyperliftSubCategory();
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
    void SetDescription(const FText &Description) { mDescription = Description; }
};

UCLASS()
class HYPERBELT_API UHyperbeltGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHyperbeltGameInstanceModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    /** Applies the "Show in the Hyper tab" setting; bound to its change so the build menu follows at once. */
    UFUNCTION()
    void PlaceInMenu();
};
UCLASS()
class HYPERBELT_API UHyperbeltWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperbeltWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

/** A belt or lift that carries its own speed (cm/s) instead of its class's: every Flux, and tier belts while "keep speed as placed" is on. */
USTRUCT()
struct FHyperbeltRecord
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    TObjectPtr<class AFGBuildableConveyorBase> Belt;
    UPROPERTY(SaveGame)
    float Speed = 0.f;
    bool operator==(const FHyperbeltRecord &Other) const { return Belt == Other.Belt && Speed == Other.Speed; }
};

/** The last Flux speed a player typed in: their new runs start at it. */
USTRUCT()
struct FHyperbeltPlayerSpeed
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    FPlayerInfoHandle Player;
    UPROPERTY(SaveGame)
    float Speed = 0.f;
};

/** Per-belt speeds, stored in the save and sent to clients (the game neither saves nor replicates a belt's speed). */
UCLASS()
class HYPERBELT_API AHyperbeltSubsystem : public AModSubsystem, public IFGSaveInterface
{
    GENERATED_BODY()
  public:
    AHyperbeltSubsystem();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual void BeginPlay() override;
    virtual bool ShouldSave_Implementation() const override { return true; }
    virtual void PreSaveGame_Implementation(int32 SaveVersion, int32 GameVersion) override;

    /** Server: gives every Hyperbelt in the world its speed, from its record or its class. */
    void Sync();
    /** Server: sets a whole run of connected Flux belts and lifts to PerMinute. */
    void SetRunSpeed(AFGBuildableConveyorBase *Belt, float PerMinute);
    /** Server: Player's new runs start at PerMinute from now on. */
    void Remember(const FPlayerInfoHandle &Player, float PerMinute);
    /** Server: gives a belt or lift just built, or placed by a blueprint, its speed on the next tick: the game connects it and notes who built it first. */
    void Queue(class AFGBuildable *Built);
    /** Server: the pieces a belt was split into (or merged into) keep its speed. */
    void Inherit(const AFGBuildableConveyorBase *From, AFGBuildableConveyorBase *To);

  private:
    UFUNCTION()
    void OnBuilt(class AFGBuildable *Buildable);
    UFUNCTION()
    void OnRep_Speeds();
    UFUNCTION()
    void OnRep_Shown();
    /** Server: a Hyperbelt session setting changed; takes effect 0.25 s after a burst of changes ends. */
    void OnSetting(FString Id, FVariant Value);
    FTimerHandle SyncTimer;
    void Place(AFGBuildableConveyorBase *Belt);
    void PlaceQueued();
    TArray<TWeakObjectPtr<AFGBuildableConveyorBase>> Queued;
    float NewRunSpeed(const FPlayerInfoHandle &Player) const;
#if HYPERBELT_SELFTEST
    friend struct FHyperbeltSelfTest;
    FTimerHandle TestTimer;
#endif
    float *Find(const AFGBuildableConveyorBase *Belt);
    void Record(AFGBuildableConveyorBase *Belt, float Speed);

    UPROPERTY(SaveGame)
    TArray<FHyperbeltRecord> Records;
    // ponytail: clients get the first MaxShown records whose speed differs from their class's (the engine refuses to
    // replicate an array past 2,048 elements). Past that a client draws the rest at their tier's speed; the server
    // still moves items correctly. Send the records in chunks over the remote call object if big multiplayer saves
    // need every belt exact.
    UPROPERTY(ReplicatedUsing = OnRep_Shown)
    TArray<FHyperbeltRecord> Shown;
    /** Clients: the speeds OnRep_Shown last set from Shown, so the next change only touches belts that differ. */
    TMap<TWeakObjectPtr<AFGBuildableConveyorBase>, float> AppliedShown;
    int32 Publish();
    /** Each tier's speed in items a minute, for clients (the host reads the save's settings). */
    UPROPERTY(ReplicatedUsing = OnRep_Speeds)
    TArray<float> TierSpeeds;
    /** Speed a new Flux run starts at (cm/s): the last its builder typed in. A piece built onto a run takes the run's. */
    UPROPERTY(SaveGame)
    TArray<FHyperbeltPlayerSpeed> PlayerSpeeds;
    /** The same for a player who has typed none, or whom the game can't identify. Saves up to 0.12.3 hold the last anyone typed. */
    UPROPERTY(SaveGame)
    float FluxSpeed = 0.f;
    TMap<const AFGBuildableConveyorBase *, int32> Index; // Records by belt
};

/** Carries a client's typed Flux speed to the server. */
UCLASS(NotBlueprintable)
class HYPERBELT_API UHyperbeltRemoteCallObject : public UFGRemoteCallObject
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    UFUNCTION(Server, Reliable)
    void Server_SetSpeed(class AFGBuildableConveyorBase *Belt, float PerMinute);

  private:
    UPROPERTY(Replicated)
    bool mForceNetField_UHyperbeltRemoteCallObject = false;
};

/** The Flux speed window, in Slate with the look of Teleport Logistics' windows. mInteractObject is the belt or lift. */
UCLASS()
class HYPERBELT_API UHyperbeltSpeedWidget : public UFGInteractWidget
{
    GENERATED_BODY()
  public:
    UHyperbeltSpeedWidget(const FObjectInitializer &ObjectInitializer);
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual FReply NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual void OnEscapePressed_Implementation() override;
    virtual void ReleaseSlateResources(bool ReleaseChildren) override;

  private:
    FReply Apply();
    FReply Close();
    TSharedPtr<class SBox> ContentRoot;
    TSharedPtr<class SEditableTextBox> Field;
    UPROPERTY(Transient)
    FSlateBrush PlateBrush;
    bool bClosing = false;
};
