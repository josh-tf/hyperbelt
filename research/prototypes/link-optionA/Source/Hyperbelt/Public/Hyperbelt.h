#pragma once
#include "CoreMinimal.h"
#include "Buildables/FGBuildableFactory.h"
#include "FGBuildCategory.h"
#include "FGBuildSubCategory.h"
#include "FGFactoryConnectionComponent.h"
#include "FGRecipe.h"
#include "FGSchematic.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hyperbelt.generated.h"

/** A run of identical items in the link's queue. Item state is not kept (prototype). */
USTRUCT()
struct FHyperbeltRun
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    TSubclassOf<UFGItemDescriptor> Item;
    UPROPERTY(SaveGame)
    int32 Count = 0;
};

/**
 * Prototype link: takes items from the building behind it and delivers them to the building in
 * front at a fixed rate, with no conveyor chain involved. This variant waits to be pulled from,
 * the way the game's buildings pull from belts.
 */
UCLASS()
class HYPERBELT_API AHyperbeltLink : public AFGBuildableFactory
{
    GENERATED_BODY()
  public:
    AHyperbeltLink();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Factory_Tick(float Dt) override;
    virtual uint8 MaxNumGrab(float Dt) const override;
    virtual void GetDismantleRefund_Implementation(TArray<FInventoryStack> &Refund, bool NoBuildCost) const override;

  protected:
    virtual bool Factory_PeekOutput_Implementation(const UFGFactoryConnectionComponent *Connection,
                                                   TArray<FInventoryItem> &Items,
                                                   TSubclassOf<UFGItemDescriptor> Type) const override;
    virtual bool Factory_GrabOutput_Implementation(UFGFactoryConnectionComponent *Connection, FInventoryItem &Item,
                                                   float &OffsetBeyond, TSubclassOf<UFGItemDescriptor> Type) override;
    /** True: put items straight into the target's inventory instead of waiting for it to pull. */
    bool bPush = false;

  private:
    void TryConnect();
    void Connect(UFGFactoryConnectionComponent *Mine, EFactoryConnectionDirection Wanted);
    int32 TakeFront(int32 Max, TSubclassOf<UFGItemDescriptor> &Item); // caller holds Lock

    UPROPERTY()
    TObjectPtr<UFGFactoryConnectionComponent> In;
    UPROPERTY()
    TObjectPtr<UFGFactoryConnectionComponent> Out;
    UPROPERTY(SaveGame)
    TArray<FHyperbeltRun> Queue;
    int32 Queued = 0;
    /** Whole and fractional items we are allowed to hand over; the fraction carries between ticks. */
    double Budget = 0;
    // Factory ticks run on worker threads, and the target pulls from us on its own tick.
    mutable FCriticalSection Lock;
    FTimerHandle ConnectTimer;
    // Log counters for the test, reset every report.
    double StatTime = 0;
    int32 StatIn = 0, StatPulled = 0, StatPushed = 0, StatTicks = 0;
    mutable int32 StatMaxGrabCalls = 0;
};

UCLASS()
class HYPERBELT_API AHyperbeltLinkPush : public AHyperbeltLink
{
    GENERATED_BODY()
  public:
    AHyperbeltLinkPush() { bPush = true; }
};

UCLASS()
class HYPERBELT_API UHyperbeltCategory : public UFGBuildCategory
{
    GENERATED_BODY()
  public:
    UHyperbeltCategory();
};
UCLASS()
class HYPERBELT_API UHyperbeltSubCategory : public UFGBuildSubCategory
{
    GENERATED_BODY()
  public:
    UHyperbeltSubCategory();
};
UCLASS()
class HYPERBELT_API UHyperbeltLinkDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    UHyperbeltLinkDescriptor();
};
UCLASS()
class HYPERBELT_API UHyperbeltLinkPushDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    UHyperbeltLinkPushDescriptor();
};
UCLASS()
class HYPERBELT_API UHyperbeltLinkRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltLinkRecipe();
};
UCLASS()
class HYPERBELT_API UHyperbeltLinkPushRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperbeltLinkPushRecipe();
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
class HYPERBELT_API UHyperbeltWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperbeltWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;

  private:
    FTimerHandle UnlockTimer;
};
