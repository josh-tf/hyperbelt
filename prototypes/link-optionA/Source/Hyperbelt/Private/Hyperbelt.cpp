#include "Hyperbelt.h"
#include "Buildables/FGBuildableConveyorBase.h"
#include "Buildables/FGBuildableStorage.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "FGFactoryConnectionComponent.h"
#include "FGInventoryComponent.h"
#include "FGSchematicManager.h"
#include "Hologram/FGFactoryHologram.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogHyperbelt, Log, All);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hyperbelt)

namespace
{
constexpr int32 Capacity = 1000;     // items the link holds
constexpr double ReachCm = 1000;     // how far a port looks for a building to connect to
constexpr double ReportSeconds = 5;

/** Items per minute. Default 30,000; override with one number in FactoryGame/Configs/Hyperbelt.txt. */
double ItemsPerMinute()
{
    static const double Rate = [] {
        FString Text;
        const double Read = FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir() / TEXT("Configs/Hyperbelt.txt")))
                                ? FCString::Atod(*Text) : 0;
        return Read > 0 ? Read : 30000.0;
    }();
    return Rate;
}
} // namespace

AHyperbeltLink::AHyperbeltLink()
{
    mHologramClass = AFGFactoryHologram::StaticClass();
    mPowerConsumption = 0;
    // Transport must run every factory tick, not at the reduced rate idle machines get.
    mIsTickRateManaged = false;
    mFactoryTickFunction.TickInterval = 0;
    mFactoryTickFunction.bCanEverTick = true;
    mHasFactory_GrabOutput = mHasFactory_PeekOutput = true;

    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    auto *Box = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Box"));
    Box->SetupAttachment(RootComponent);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (Cube.Succeeded())
        Box->SetStaticMesh(Cube.Object);
    Box->SetRelativeLocation(FVector(0, 0, 50));
    Box->SetRelativeScale3D(FVector(2, 1, 1)); // 2 m long, 1 m wide and high
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetMobility(EComponentMobility::Static);

    const auto Port = [this](const TCHAR *Name, EFactoryConnectionDirection Direction, double X, double Yaw) {
        auto *Connection = CreateDefaultSubobject<UFGFactoryConnectionComponent>(Name);
        Connection->SetupAttachment(RootComponent);
        Connection->SetDirection(Direction);
        Connection->SetRelativeLocation(FVector(X, 0, 100));
        Connection->SetRelativeRotation(FRotator(0, Yaw, 0));
        Connection->SetForwardPeekAndGrabToBuildable(true);
        return Connection;
    };
    In = Port(TEXT("Input0"), EFactoryConnectionDirection::FCD_INPUT, -100, 180);
    Out = Port(TEXT("Output0"), EFactoryConnectionDirection::FCD_OUTPUT, 100, 0);
}

void AHyperbeltLink::BeginPlay()
{
    Super::BeginPlay();
    for (const FHyperbeltRun &Run : Queue)
        Queued += Run.Count;
    if (HasAuthority())
        GetWorldTimerManager().SetTimer(ConnectTimer, this, &AHyperbeltLink::TryConnect, 1.0f, true, 0.2f);
}

void AHyperbeltLink::EndPlay(const EEndPlayReason::Type Reason)
{
    GetWorldTimerManager().ClearTimer(ConnectTimer);
    for (UFGFactoryConnectionComponent *Connection : {In.Get(), Out.Get()})
        if (Connection && Connection->IsConnected())
            Connection->ClearConnection();
    Super::EndPlay(Reason);
}

void AHyperbeltLink::TryConnect()
{
    Connect(In, EFactoryConnectionDirection::FCD_OUTPUT);
    Connect(Out, EFactoryConnectionDirection::FCD_INPUT);
}

// ponytail: scans every buildable once a second while a port is unconnected. Fine for a test
// save; the real mod should snap in the hologram like a belt does.
void AHyperbeltLink::Connect(UFGFactoryConnectionComponent *Mine, EFactoryConnectionDirection Wanted)
{
    if (!Mine || Mine->IsConnected())
        return;
    const FVector At = Mine->GetComponentLocation();
    UFGFactoryConnectionComponent *Best = nullptr;
    double BestDistance = ReachCm;
    for (TActorIterator<AFGBuildable> It(GetWorld()); It; ++It)
    {
        // Belts need chain bookkeeping we do not do; the prototype only joins buildings.
        if (*It == this || It->IsA<AFGBuildableConveyorBase>() || It->IsA<AHyperbeltLink>() ||
            FVector::Dist(It->GetActorLocation(), At) > ReachCm + 3000)
            continue;
        TInlineComponentArray<UFGFactoryConnectionComponent *> Theirs(*It);
        for (UFGFactoryConnectionComponent *Other : Theirs)
        {
            const double Distance = FVector::Dist(Other->GetComponentLocation(), At);
            if (!Other->IsConnected() && Other->GetDirection() == Wanted && Distance < BestDistance)
            {
                Best = Other;
                BestDistance = Distance;
            }
        }
    }
    if (!Best)
        return;
    Mine->SetConnection(Best);
    UE_LOG(LogHyperbelt, Display, TEXT("%s: %s connected to %s.%s at %.0f cm, inventory %s"), *GetName(),
           *Mine->GetName(), *Best->GetOwner()->GetName(), *Best->GetName(), BestDistance,
           Best->GetInventory() ? TEXT("yes") : TEXT("no"));
}

int32 AHyperbeltLink::TakeFront(int32 Max, TSubclassOf<UFGItemDescriptor> &Item)
{
    if (Queue.IsEmpty() || Max <= 0)
        return 0;
    Item = Queue[0].Item;
    const int32 Taken = FMath::Min(Max, Queue[0].Count);
    Queue[0].Count -= Taken;
    Queued -= Taken;
    if (Queue[0].Count == 0)
        Queue.RemoveAt(0);
    return Taken;
}

void AHyperbeltLink::Factory_Tick(float Dt)
{
    if (!HasAuthority())
        return;
    const double PerSecond = ItemsPerMinute() / 60.0;
    int32 Space;
    {
        FScopeLock Guard(&Lock);
        // Up to a quarter second of unused allowance carries over, so a hitch does not cost throughput.
        Budget = FMath::Min(Budget + PerSecond * Dt, FMath::Max(1.0, PerSecond * 0.25));
        Space = Capacity - Queued;
    }

    // Take in as much as fits. Never hold our lock while calling into another building.
    TArray<TSubclassOf<UFGItemDescriptor>> Grabbed;
    if (In->IsConnected())
    {
        FInventoryItem Item;
        float Offset = 0;
        while (Grabbed.Num() < Space && In->Factory_GrabOutput(Item, Offset))
            Grabbed.Add(Item.GetItemClass());
    }

    int32 Pushed = 0;
    {
        FScopeLock Guard(&Lock);
        for (const TSubclassOf<UFGItemDescriptor> &Class : Grabbed)
        {
            if (Queue.IsEmpty() || Queue.Last().Item != Class)
                Queue.Add({Class, 0});
            ++Queue.Last().Count;
        }
        Queued += Grabbed.Num();

        if (bPush && Out->IsConnected())
        {
            UFGFactoryConnectionComponent *Target = Out->GetConnection();
            UFGInventoryComponent *Inventory = Target->GetInventory();
            if (!Inventory)
                if (auto *Storage = Cast<AFGBuildableStorage>(Target->GetOwner()))
                    Inventory = Storage->GetStorageInventory();
            // ponytail: writes another building's inventory from our tick thread. Fine for
            // containers in a test; the real mod needs the game's own hand-over path or a check
            // per building type (machines filter by recipe).
            while (Inventory && Budget >= 1 && Queued > 0)
            {
                const TSubclassOf<UFGItemDescriptor> Class = Queue[0].Item;
                const int32 Want = FMath::Min(static_cast<int32>(Budget), Queue[0].Count);
                const int32 Added = Inventory->AddStack(FInventoryStack(Want, Class), true);
                if (Added > 0)
                {
                    TSubclassOf<UFGItemDescriptor> Unused;
                    TakeFront(Added, Unused);
                    Budget -= Added;
                    Pushed += Added;
                }
                if (Added < Want)
                    break; // target is full
            }
        }

        StatIn += Grabbed.Num();
        StatPushed += Pushed;
        ++StatTicks;
        StatTime += Dt;
        if (StatTime >= ReportSeconds)
        {
            if (StatIn || StatPulled || StatPushed || Queued)
                UE_LOG(LogHyperbelt, Display,
                       TEXT("%s (%s): %.1fs, %d ticks, in %d, pulled out %d, pushed out %d, queued %d, MaxNumGrab asked %d times, out rate %.0f/min"),
                       *GetName(), bPush ? TEXT("push") : TEXT("pull"), StatTime, StatTicks, StatIn, StatPulled,
                       StatPushed, Queued, StatMaxGrabCalls, (StatPulled + StatPushed) * 60.0 / StatTime);
            StatTime = 0;
            StatIn = StatPulled = StatPushed = StatTicks = StatMaxGrabCalls = 0;
        }
    }
}

uint8 AHyperbeltLink::MaxNumGrab(float) const
{
    if (bPush)
        return 0;
    FScopeLock Guard(&Lock);
    ++StatMaxGrabCalls;
    return static_cast<uint8>(FMath::Clamp(FMath::Min(static_cast<int32>(Budget), Queued), 0, 255));
}

bool AHyperbeltLink::Factory_PeekOutput_Implementation(const UFGFactoryConnectionComponent *,
                                                       TArray<FInventoryItem> &Items,
                                                       TSubclassOf<UFGItemDescriptor> Type) const
{
    if (bPush || !HasAuthority())
        return false;
    FScopeLock Guard(&Lock);
    if (Queue.IsEmpty() || Budget < 1 || (Type && Queue[0].Item != Type))
        return false;
    Items.Add(FInventoryItem(Queue[0].Item));
    return true;
}

bool AHyperbeltLink::Factory_GrabOutput_Implementation(UFGFactoryConnectionComponent *, FInventoryItem &Item,
                                                       float &OffsetBeyond, TSubclassOf<UFGItemDescriptor> Type)
{
    if (bPush || !HasAuthority())
        return false;
    FScopeLock Guard(&Lock);
    if (Queue.IsEmpty() || Budget < 1 || (Type && Queue[0].Item != Type))
        return false;
    TSubclassOf<UFGItemDescriptor> Class;
    TakeFront(1, Class);
    Item = FInventoryItem(Class);
    OffsetBeyond = 0;
    Budget -= 1;
    ++StatPulled;
    return true;
}

void AHyperbeltLink::GetDismantleRefund_Implementation(TArray<FInventoryStack> &Refund, bool NoBuildCost) const
{
    Super::GetDismantleRefund_Implementation(Refund, NoBuildCost);
    FScopeLock Guard(&Lock);
    for (const FHyperbeltRun &Run : Queue)
        Refund.Add(FInventoryStack(Run.Count, Run.Item));
}

// ---- Build menu entries, registered in code (same pattern as Teleport Logistics) ----

UHyperbeltCategory::UHyperbeltCategory()
{
    mDisplayName = NSLOCTEXT("Hyperbelt", "Category", "Hyperbelt");
    mMenuPriority = 41;
}
UHyperbeltSubCategory::UHyperbeltSubCategory()
{
    mDisplayName = NSLOCTEXT("Hyperbelt", "SubCategory", "Prototype");
}
UHyperbeltLinkDescriptor::UHyperbeltLinkDescriptor()
{
    mBuildableClass = AHyperbeltLink::StaticClass();
    mCategory = UHyperbeltCategory::StaticClass();
    mSubCategories.Add(UHyperbeltSubCategory::StaticClass());
    mDisplayName = NSLOCTEXT("Hyperbelt", "Pull", "Link (pull)");
    mDescription = NSLOCTEXT("Hyperbelt", "PullInfo", "Prototype. The target building pulls items from the link.");
    mMenuPriority = 10;
}
UHyperbeltLinkPushDescriptor::UHyperbeltLinkPushDescriptor()
{
    mBuildableClass = AHyperbeltLinkPush::StaticClass();
    mCategory = UHyperbeltCategory::StaticClass();
    mSubCategories.Add(UHyperbeltSubCategory::StaticClass());
    mDisplayName = NSLOCTEXT("Hyperbelt", "Push", "Link (push)");
    mDescription = NSLOCTEXT("Hyperbelt", "PushInfo", "Prototype. The link puts items straight into the target building.");
    mMenuPriority = 20;
}
namespace
{
void BuildGunRecipe(TArray<TSoftClassPtr<UObject>> &ProducedIn, TArray<FItemAmount> &Ingredients)
{
    ProducedIn.Add(TSoftClassPtr<UObject>(
        FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
    Ingredients.Add(FItemAmount(
        LoadClass<UFGItemDescriptor>(
            nullptr, TEXT("/Game/FactoryGame/Resource/Parts/IronPlate/Desc_IronPlate.Desc_IronPlate_C")),
        1));
}
} // namespace
UHyperbeltLinkRecipe::UHyperbeltLinkRecipe()
{
    mManufactoringDuration = 1;
    BuildGunRecipe(mProducedIn, mIngredients);
    mProduct.Add(FItemAmount(UHyperbeltLinkDescriptor::StaticClass(), 1));
}
UHyperbeltLinkPushRecipe::UHyperbeltLinkPushRecipe()
{
    mManufactoringDuration = 1;
    BuildGunRecipe(mProducedIn, mIngredients);
    mProduct.Add(FItemAmount(UHyperbeltLinkPushDescriptor::StaticClass(), 1));
}
UHyperbeltUnlock::UHyperbeltUnlock()
{
    mRecipes = {UHyperbeltLinkRecipe::StaticClass(), UHyperbeltLinkPushRecipe::StaticClass()};
}
UHyperbeltSchematic::UHyperbeltSchematic()
{
    mType = ESchematicType::EST_Custom;
    mDisplayName = NSLOCTEXT("Hyperbelt", "Schematic", "Hyperbelt prototype");
    mUnlocks.Add(CreateDefaultSubobject<UHyperbeltUnlock>(TEXT("Recipes")));
}
UHyperbeltWorldModule::UHyperbeltWorldModule()
{
    bRootModule = true;
    mSchematics.Add(UHyperbeltSchematic::StaticClass());
}
void UHyperbeltWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    Super::DispatchLifecycleEvent(Phase);
    UWorld *World = GetWorld();
    if (Phase != ELifecyclePhase::POST_INITIALIZATION || !World || World->GetNetMode() == NM_Client)
        return;
    // Prototype: no milestone to buy. Grant the recipes as soon as the schematic manager exists.
    World->GetTimerManager().SetTimer(
        UnlockTimer, FTimerDelegate::CreateWeakLambda(this, [this, World] {
            AFGSchematicManager *Manager = AFGSchematicManager::Get(World);
            if (!Manager)
                return;
            if (!Manager->IsSchematicPurchased(UHyperbeltSchematic::StaticClass()))
                Manager->GiveAccessToSchematic(UHyperbeltSchematic::StaticClass(), nullptr);
            UE_LOG(LogHyperbelt, Display, TEXT("Prototype recipes unlocked, rate %.0f items/min"), ItemsPerMinute());
            World->GetTimerManager().ClearTimer(UnlockTimer);
        }),
        1.0f, true);
}
