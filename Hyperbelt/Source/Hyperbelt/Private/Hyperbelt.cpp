// Hyperbelt: three tiers of belt and lift whose speeds are settings.
//
// Why it works (see docs/feasibility.md for the tests):
//  - The game's conveyor chain loses items once an item moves more than one slot (120 cm) per
//    tick, and puts at most one item per tick onto a belt. Both are fine if the factory ticks
//    often enough, and the game can already do that: UFGFactoryTickSettings sub-steps the whole
//    factory tick. We raise that rate to match the fastest Hyperbelt that is built in the world.
//  - As a safety net, a hook splits the chain's own tick so an item never moves more than
//    100 cm per call, so nothing is lost while the tick rate catches up.
#include "Hyperbelt.h"

#include "Buildables/FGBuildableConveyorBase.h"
#include "Buildables/FGBuildableConveyorLift.h"
#include "Engine/StaticMesh.h"
#include "InstanceData.h"
#include "Materials/MaterialInterface.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGConveyorChainActor.h"
#include "FGFactoryTickSettings.h"
#include "FGResearchTree.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "SessionSettings/SessionSetting.h"
#include "SessionSettings/SessionSettingsManager.h"
#include "Settings/FGUserSetting.h"
#include "Settings/FGUserSettingApplyType.h"
#include "TimerManager.h"
#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogHyperbelt, Log, All);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hyperbelt)

namespace
{
constexpr int32 Tiers = 3;
// Session setting ids: the values are stored in each save.
const TCHAR *const SpeedKeys[Tiers] = {TEXT("Hyperbelt.SpeedMk1"), TEXT("Hyperbelt.SpeedMk2"), TEXT("Hyperbelt.SpeedMk3")};
// Mk.1 is "vanilla plus": twice a vanilla Mk.6, slow enough to need no extra factory ticks above 45 fps.
constexpr float DefaultSpeeds[Tiers] = {2400.f, 10000.f, 30000.f};
constexpr float MinSpeed = 1200.f, MaxSpeed = 120000.f;
// Fastest vanilla belt (Mk.6), cm/s. Chains at or below this are left exactly as the game runs them.
constexpr float VanillaMaxSpeed = 2400.f;
// Furthest an item may move per chain sub-step, cm. Loss was measured somewhere between 69 and 137.
constexpr float MaxStepDistance = 100.f;

// A tier's speed from the game mode's options, where SML keeps the save's session settings
// ("?SessionSettings=Id=Value,Id=Value"). Missing (older saves, main menu) means the default.
float SpeedFromOptions(const FString &Options, int32 Tier)
{
    const FString Prefix = FString(SpeedKeys[Tier]) + TEXT("=");
    TArray<FString> Entries;
    UGameplayStatics::ParseOption(Options, USessionSettingsManager::SessionSettingsOption).ParseIntoArray(Entries, TEXT(","));
    for (const FString &Entry : Entries)
        if (Entry.StartsWith(Prefix))
        {
            const FVariant Value = USessionSettingsManager::StringToVariant(Entry.RightChop(Prefix.Len()));
            switch (Value.GetType())
            {
            case EVariantTypes::Float: return Value.GetValue<float>();
            case EVariantTypes::Double: return float(Value.GetValue<double>());
            case EVariantTypes::Int32: return float(Value.GetValue<int32>());
            default: UE_LOG(LogHyperbelt, Warning, TEXT("%s has an unexpected value type; using the default"), SpeedKeys[Tier]);
            }
        }
    return DefaultSpeeds[Tier];
}

// Per Hyperlift class: vanilla lift material -> that tier's recoloured copy (scripts/make-assets.py).
TMap<const UClass *, TMap<const UMaterialInterface *, UMaterialInterface *>> LiftMaterials;
// Per Hyperlift class: collars and rails added around every tube section. Unit-sized; fitted to each section's bounds.
TMap<const UClass *, UStaticMesh *> LiftTrims;
// The vanilla Mk.6 tube material: a lift section using it is a tube section (full or half height).
const UMaterialInterface *VanillaTube = nullptr;

// Adds Lift's tier trim around each tube section, and swaps the vanilla materials for the tier's.
void DressLift(const UClass *LiftClass, TArray<FInstanceData> &Instances)
{
    const auto *Swaps = LiftMaterials.Find(LiftClass);
    UStaticMesh *const *Trim = LiftTrims.Find(LiftClass);
    const int32 Vanilla = Instances.Num();
    for (int32 Index = 0; Index < Vanilla; ++Index)
    {
        FInstanceData &Instance = Instances[Index];
        if (!Instance.StaticMesh)
            continue;
        // ponytail: one-off description of a real lift's parts (the build box only has placeholder meshes); remove once trim fits.
        static TSet<const UStaticMesh *> Described;
        if (!Described.Contains(Instance.StaticMesh))
        {
            Described.Add(Instance.StaticMesh);
            FString Materials;
            for (const FStaticMaterial &Slot : Instance.StaticMesh->GetStaticMaterials())
                Materials += GetNameSafe(Slot.MaterialInterface) + TEXT(" ");
            UE_LOG(LogHyperbelt, Display, TEXT("Lift part %s: box %s, materials %s"), *Instance.StaticMesh->GetName(),
                   *Instance.StaticMesh->GetBoundingBox().ToString(), *Materials);
        }
        bool Tube = false;
        const TArray<FStaticMaterial> &Slots = Instance.StaticMesh->GetStaticMaterials();
        for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
        {
            const UMaterialInterface *Current = Instance.OverridenMaterials.IsValidIndex(Slot) && Instance.OverridenMaterials[Slot]
                                                    ? Instance.OverridenMaterials[Slot].Get()
                                                    : Slots[Slot].MaterialInterface.Get();
            Tube |= Current == VanillaTube;
            if (UMaterialInterface *const *Ours = Swaps ? Swaps->Find(Current) : nullptr)
            {
                if (Instance.OverridenMaterials.Num() <= Slot)
                    Instance.OverridenMaterials.SetNum(Slot + 1);
                Instance.OverridenMaterials[Slot] = *Ours;
            }
        }
        if (!Tube || !Trim)
            continue;
        // The trim spans X/Y -0.5..0.5 and Z 0..1: stretch it over the section's box, which runs up local Z.
        const FBox Box = Instance.StaticMesh->GetBoundingBox();
        const FVector Size = Box.GetSize();
        if (Size.Z < Size.X || Size.Z < Size.Y)
        {
            static bool Logged = false;
            UE_CLOG(!Logged, LogHyperbelt, Warning, TEXT("Lift section %s is not upright (%s); no trim"), *Instance.StaticMesh->GetName(),
                    *Size.ToString());
            Logged = true;
            continue;
        }
        FInstanceData Added = Instance; // same paint data and mobility as the section it wraps
        Added.StaticMesh = *Trim;
        Added.OverridenMaterials.Reset();
        Added.CollisionProfileName = TEXT("NoCollision");
        Added.bUseBatchedCollision = false;
        Added.RelativeTransform =
            FTransform(FQuat::Identity, FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z), Size) * Instance.RelativeTransform;
        Instances.Add(Added);
    }
}

// ponytail: one-off survey of the real lift's parts (the build box only has placeholder meshes), for modelling
// per-tier lifts that fit. Remove once those models exist.
void DescribeLift(const TCHAR *Path)
{
    const UClass *Lift = LoadClass<AFGBuildableConveyorLift>(nullptr, Path);
    const auto *DataProperty = FindFProperty<FObjectProperty>(AFGBuildableConveyorLift::StaticClass(), TEXT("mConveyorLiftSparesDataCDO"));
    const UObject *Data = Lift && DataProperty ? DataProperty->GetObjectPropertyValue_InContainer(Lift->GetDefaultObject()) : nullptr;
    UE_LOG(LogHyperbelt, Display, TEXT("Lift survey %s: parts object %s"), Path, *GetPathNameSafe(Data));
    if (!Data)
        return;
    for (TFieldIterator<FProperty> It(Data->GetClass()); It; ++It)
    {
        if (const auto *Float = CastField<FFloatProperty>(*It))
            UE_LOG(LogHyperbelt, Display, TEXT("  %s = %.2f"), *It->GetName(), Float->GetPropertyValue_InContainer(Data));
        const auto *Object = CastField<FObjectPropertyBase>(*It);
        const auto *Mesh = Object ? Cast<UStaticMesh>(Object->GetObjectPropertyValue_InContainer(Data)) : nullptr;
        if (!Mesh)
            continue;
        FString Materials;
        for (const FStaticMaterial &Slot : Mesh->GetStaticMaterials())
            Materials += GetNameSafe(Slot.MaterialInterface) + TEXT(" ");
        UE_LOG(LogHyperbelt, Display, TEXT("  %s = %s: box %s, %d vertices, materials %s"), *It->GetName(), *Mesh->GetName(),
               *Mesh->GetBoundingBox().ToString(), Mesh->GetNumVertices(0), *Materials);
    }
}

void LoadLiftMaterials()
{
    const TPair<const TCHAR *, const TCHAR *> Kinds[] = {
        {TEXT("Mid"), TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorLiftMk6/Material/MI_ConveyorLiftMid_Mk6.MI_ConveyorLiftMid_Mk6")},
        {TEXT("End"), TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorLiftMk1/Material/MI_ConveyorLift.MI_ConveyorLift")},
    };
    for (int32 Tier = 1; Tier <= Tiers; ++Tier)
    {
        const UClass *Lift = LoadClass<AFGBuildableConveyorLift>(
            nullptr, *FString::Printf(TEXT("/Hyperbelt/Build_HyperliftMk%d.Build_HyperliftMk%d_C"), Tier, Tier));
        for (const auto &[Kind, VanillaPath] : Kinds)
        {
            auto *Vanilla = LoadObject<UMaterialInterface>(nullptr, VanillaPath);
            auto *Ours = LoadObject<UMaterialInterface>(
                nullptr, *FString::Printf(TEXT("/Hyperbelt/MI_Hyperlift%sMk%d.MI_Hyperlift%sMk%d"), Kind, Tier, Kind, Tier));
            if (!Lift || !Vanilla || !Ours)
            {
                UE_LOG(LogHyperbelt, Warning, TEXT("Hyperlift Mk.%d keeps the vanilla %s material"), Tier, Kind);
                continue;
            }
            Ours->AddToRoot();
            LiftMaterials.FindOrAdd(Lift).Add(Vanilla, Ours);
            if (Kind == Kinds[0].Key)
                VanillaTube = Vanilla;
        }
        if (UStaticMesh *Trim = LoadObject<UStaticMesh>(
                nullptr, *FString::Printf(TEXT("/Hyperbelt/SM_HyperliftTrimMk%d.SM_HyperliftTrimMk%d"), Tier, Tier));
            Trim && Lift)
        {
            Trim->AddToRoot();
            LiftTrims.Add(Lift, Trim);
        }
        else
            UE_LOG(LogHyperbelt, Warning, TEXT("Hyperlift Mk.%d has no trim"), Tier);
    }
}

void CopyProperty(UClass *Owner, const TCHAR *Name, const UObject *From, UObject *To)
{
    if (const FProperty *Property = Owner->FindPropertyByName(Name))
        Property->CopyCompleteValue_InContainer(To, From);
}

void SetText(UObject *Object, const TCHAR *Name, const FText &Value)
{
    if (const auto *Property = FindFProperty<FTextProperty>(Object->GetClass(), Name))
        Property->SetPropertyValue_InContainer(Object, Value);
}

// Fastest Hyperbelt chain (cm/s) that ticked since the world module last looked.
std::atomic<float> FastestSeen{0.f};
// One fast chain is sampled each second to measure how often the factory really ticks.
std::atomic<AFGConveyorChainActor *> SampledChain{nullptr};
std::atomic<int32> SampledTicks{0};
// Only chains at least this fast (cm/s; last second's fastest) are sampled, so the log describes the fastest belt.
std::atomic<float> SampleFrom{0.f}, SampledSpeed{0.f};
// ponytail: diagnostics for the ~5% shortfall at 30,000 (0.5.1); remove once it is understood.
// Items entering and leaving the sampled chain, with sums of the entry arguments in 1/100 cm and 1/100 ms.
std::atomic<int32> Enqueued{0}, Grabbed{0}, GrabFailed{0}, SplitTicks{0};
std::atomic<int64> OffsetSum{0}, DebtSum{0}, SpaceSum{0};
std::atomic<int32> OffsetMax{0}, SpaceMin{INT32_MAX};

// Sets the game's factory tick so the fastest belt moves under MaxStepDistance per tick (so the chain hook below
// does not have to split it: split ticks lost ~5% at 30,000); 0 restores the game's values.
void SetFactoryTick(float PerMinute)
{
    UFGFactoryTickSettings *Tick = GetMutableDefault<UFGFactoryTickSettings>();
    static const float VanillaMaxDelta = Tick->mMaxFactoryDeltaTime;
    static const int32 VanillaMaxSubsteps = Tick->mMaxSubsteps;
    // cm/s over 95% of the step limit, so slightly long ticks stay under it too.
    const float WantedHz = PerMinute * AFGBuildableConveyorBase::ITEM_SPACING / 60.f / (MaxStepDistance * 0.95f);
    const bool bFaster = WantedHz > 0.f && 1.f / WantedHz < VanillaMaxDelta;
    const float Delta = bFaster ? 1.f / WantedHz : VanillaMaxDelta;
    // Enough sub-steps to hold the rate down to 15 fps; below that the game clamps the delta.
    const int32 Substeps = bFaster ? FMath::Clamp(FMath::CeilToInt32(WantedHz / 15.f), VanillaMaxSubsteps, 256) : VanillaMaxSubsteps;
    if (Tick->mMaxFactoryDeltaTime == Delta && Tick->mMaxSubsteps == Substeps)
        return;
    Tick->mMaxFactoryDeltaTime = Delta;
    Tick->mMaxSubsteps = Substeps;
    UE_LOG(LogHyperbelt, Display, TEXT("Fastest Hyperbelt in use: %.0f items/min. Factory tick: game default %.5f s x%d, now %.5f s x%d"),
           PerMinute, VanillaMaxDelta, VanillaMaxSubsteps, Delta, Substeps);
}

void SubStepChainTick(TCallScope<void (*)(AFGConveyorChainActor *, float)> &Scope, AFGConveyorChainActor *Chain,
                      float DeltaTime)
{
    float Speed = 0.f;
    for (const FConveyorChainSplineSegment &Segment : Chain->GetChainSegments())
        Speed = FMath::Max(Speed, Segment.Speed);
    if (Speed > VanillaMaxSpeed)
    {
        // Count this chain's ticks if it is the one being sampled this second (see the world module's timer).
        if (SampledChain.load(std::memory_order_relaxed) == Chain)
            SampledTicks.fetch_add(1, std::memory_order_relaxed);
        // Chains tick on worker threads, so raise the shared maximum with a compare-exchange.
        float Seen = FastestSeen.load(std::memory_order_relaxed);
        while (Speed > Seen && !FastestSeen.compare_exchange_weak(Seen, Speed, std::memory_order_relaxed))
        {
        }
    }
    const int32 Steps = Speed > VanillaMaxSpeed ? FMath::CeilToInt32(Speed * DeltaTime / MaxStepDistance) : 1;
    if (Steps <= 1)
        return; // the game's own call goes ahead untouched
    // ponytail: capped at 64 sub-steps; only reached before the tick rate has caught up, at very low fps.
    const int32 Capped = FMath::Min(Steps, 64);
    if (Chain == SampledChain.load(std::memory_order_relaxed))
        SplitTicks.fetch_add(1, std::memory_order_relaxed);
    // Calling the scope runs the game's original tick and marks it done, so it is not run again.
    for (int32 i = 0; i < Capped; ++i)
        Scope(Chain, DeltaTime / Capped);
}
} // namespace

void UHyperbeltDescriptor::Setup(UClass *Buildable, const UObject *Vanilla, const FText &Name, const FText &Description,
                                 int32 Tier)
{
    mBuildableClass = Buildable;
    mUseDisplayNameAndDescription = true;
    mDisplayName = Name;
    mDescription = Description;
    if (!Vanilla)
        return;
    // Sit next to the vanilla Mk.6 in the build menu. Icons come from the Blueprint (scripts/make-assets.py).
    for (const TCHAR *Property : {TEXT("mCategory"), TEXT("mSubCategories"), TEXT("mMenuPriority")})
        CopyProperty(UFGItemDescriptor::StaticClass(), Property, Vanilla, this);
    mMenuPriority += Tier;
}

UHyperbeltRecipe::UHyperbeltRecipe()
{
    mManufactoringDuration = 1;
    mProducedIn.Add(TSoftClassPtr<UObject>(
        FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
}
UHyperbeltSchematic::UHyperbeltSchematic()
{
    mType = ESchematicType::EST_MAM;
    mTimeToComplete = 3.f;
    mUnlocks.Add(CreateDefaultSubobject<UHyperbeltUnlock>(TEXT("Recipes")));
}
void UHyperbeltSchematic::Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *Icon)
{
    mDisplayName = Name;
    mDescription = Description;
    mCost = Cost;
    mSmallSchematicIcon = Icon;
    mSchematicIcon.SetResourceObject(Icon);
    mSchematicIcon.ImageSize = FVector2D(256.f, 256.f);
}

UHyperbeltGameInstanceModule::UHyperbeltGameInstanceModule()
{
    bRootModule = true;
}

void UHyperbeltGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::INITIALIZATION)
        // One slider per tier under pause menu > Session Settings (and on the new game screen); SML stores them in the save.
        // Registered by Super below.
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
        {
            auto *Setting = NewObject<USMLSessionSetting>(this, *FString::Printf(TEXT("SpeedMk%d"), Tier + 1));
            Setting->StrId = SpeedKeys[Tier];
            Setting->DisplayName = FText::Format(NSLOCTEXT("Hyperbelt", "SpeedName", "Mk.{0} belt and lift speed (items per minute)"), Tier + 1);
            Setting->ToolTip = NSLOCTEXT("Hyperbelt", "SpeedTip",
                                         "How many items this tier carries per minute in this save, rounded to the nearest 100. Applies "
                                         "the next time this save is loaded (save, then load it from the pause menu).\n\nPerformance: free "
                                         "up to about 3,600. Above that, once you build this tier, the whole factory simulates more often, "
                                         "which costs frame rate. Tested at 30,000; 120,000 is experimental.");
            Setting->WidgetsToCreate = {FSettingsWidgetLocationDescriptor(UHyperbeltSettingsCategory::StaticClass(),
                                                                          UHyperbeltSettingsCategory::StaticClass(), nullptr, float(Tier))};
            Setting->ApplyType = UFGUserSettingApplyType::StaticClass();
            auto *Slider = NewObject<UFGUserSetting_Slider>(Setting);
            Slider->MinValue = Slider->MinDisplayValue = MinSpeed;
            Slider->MaxValue = Slider->MaxDisplayValue = MaxSpeed;
            Slider->MaxFractionalDigits = 0;
            Slider->DefaultSliderValue = DefaultSpeeds[Tier];
            Setting->ValueSelector = Slider;
            SessionSettings.Add(Setting);
        }
    Super::DispatchLifecycleEvent(Phase);
    if (Phase != ELifecyclePhase::INITIALIZATION)
        return;
    Apply(DefaultSpeeds, nullptr);
    // Every time a world's game mode starts (the server's, so the host's values count in multiplayer): read this
    // save's speeds before its belts start moving.
    FGameModeEvents::GameModeInitializedEvent.AddWeakLambda(this, [this](AGameModeBase *GameMode) {
        float PerMinute[Tiers];
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
            PerMinute[Tier] = SpeedFromOptions(GameMode->OptionsString, Tier);
        Apply(PerMinute, GameMode->GetWorld());
    });
#if !WITH_EDITOR
    // Lifts draw as lightweight instances built from this list: give each tier its colour and trim.
    LoadLiftMaterials();
    DescribeLift(TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorLiftMk6/Build_ConveyorLiftMk6.Build_ConveyorLiftMk6_C"));
    DescribeLift(TEXT("/Hyperbelt/Build_HyperliftMk1.Build_HyperliftMk1_C"));
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableConveyorLift::GetActorLightweightInstanceData_Implementation,
                             GetMutableDefault<AFGBuildableConveyorLift>(), [](auto &Scope, const AFGBuildableConveyorLift *Lift) {
                                 if (!LiftMaterials.Contains(Lift->GetClass()) && !LiftTrims.Contains(Lift->GetClass()))
                                     return;
                                 TArray<FInstanceData> Instances = Scope(Lift);
                                 DressLift(Lift->GetClass(), Instances);
                                 Scope.Override(Instances);
                             });
    SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_Tick, &SubStepChainTick);
    SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_EnqueueItem,
                     [](auto &Scope, AFGConveyorChainActor *Chain, const FInventoryItem &, float InitialOffset, float TimeDebt) {
                         // Sample the first chain this second that takes an item in and is as fast as last second's fastest.
                         float Speed = 0.f;
                         for (const FConveyorChainSplineSegment &Segment : Chain->GetChainSegments())
                             Speed = FMath::Max(Speed, Segment.Speed);
                         AFGConveyorChainActor *None = nullptr;
                         if (Speed > VanillaMaxSpeed && Speed >= SampleFrom.load(std::memory_order_relaxed) &&
                             SampledChain.compare_exchange_strong(None, Chain))
                             SampledSpeed = Speed;
                         if (Chain != SampledChain.load(std::memory_order_relaxed))
                             return;
                         const int32 Space = FMath::RoundToInt32(Chain->GetCachedAvailableSpace_Threadsafe() * 100.f);
                         const int32 Offset = FMath::RoundToInt32(InitialOffset * 100.f);
                         Enqueued.fetch_add(1, std::memory_order_relaxed);
                         OffsetSum.fetch_add(Offset, std::memory_order_relaxed);
                         DebtSum.fetch_add(FMath::RoundToInt64(TimeDebt * 100000.f), std::memory_order_relaxed);
                         SpaceSum.fetch_add(Space, std::memory_order_relaxed);
                         int32 Seen = OffsetMax.load(std::memory_order_relaxed);
                         while (Offset > Seen && !OffsetMax.compare_exchange_weak(Seen, Offset)) {}
                         Seen = SpaceMin.load(std::memory_order_relaxed);
                         while (Space < Seen && !SpaceMin.compare_exchange_weak(Seen, Space)) {}
                     });
    SUBSCRIBE_METHOD_AFTER(AFGConveyorChainActor::Factory_GrabOutput,
                           [](bool Result, AFGConveyorChainActor *Chain, FInventoryItem &, TSubclassOf<UFGItemDescriptor>) {
                               if (Chain == SampledChain.load(std::memory_order_relaxed))
                                   (Result ? Grabbed : GrabFailed).fetch_add(1, std::memory_order_relaxed);
                           });
#endif
}

void UHyperbeltGameInstanceModule::Apply(const float (&Wanted)[Tiers], UWorld *World)
{
    TMap<UClass *, float> Speeds; // each Hyperbelt class's new speed, for belts that already exist
    const FFloatProperty *SpeedProperty = FindFProperty<FFloatProperty>(AFGBuildableConveyorBase::StaticClass(), TEXT("mSpeed"));
    const auto Items = [](std::initializer_list<TPair<const TCHAR *, int32>> List) {
        TArray<FItemAmount> Result;
        for (const auto &Entry : List)
            Result.Add(FItemAmount(LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Resource/Parts/%s/Desc_%s.Desc_%s_C"),
                                                                                      Entry.Key, Entry.Key, Entry.Key)),
                                   Entry.Value));
        return Result;
    };
    // ponytail: first-pass costs, tuned by feel. Research is paid once in the MAM; Build is per piece of belt or lift.
    const TArray<FItemAmount> Research[Tiers] = {
        Items({{TEXT("IronPlateReinforced"), 100}, {TEXT("Rotor"), 50}, {TEXT("Cable"), 200}}),
        Items({{TEXT("Motor"), 50}, {TEXT("AluminumCasing"), 100}, {TEXT("Computer"), 25}}),
        Items({{TEXT("MotorLightweight"), 25}, {TEXT("ComputerSuper"), 10}, {TEXT("ModularFrameFused"), 50}}),
    };
    const TArray<FItemAmount> Build[Tiers] = {
        Items({{TEXT("SteelPlateReinforced"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}, {TEXT("AluminumCasing"), 1}}),
    };
    struct FPart
    {
        const TCHAR *Asset, *Vanilla;
        FText Name, Use;
    };
    const FPart Parts[] = {
        {TEXT("Hyperbelt"), TEXT("ConveyorBeltMk6/Desc_ConveyorBeltMk6"), NSLOCTEXT("Hyperbelt", "BeltName", "Hyperbelt Mk.{0}"),
         NSLOCTEXT("Hyperbelt", "BeltUse", "Used to move resources between buildings.")},
        {TEXT("Hyperlift"), TEXT("ConveyorLiftMk6/Desc_ConveyorLiftMk6"), NSLOCTEXT("Hyperbelt", "LiftName", "Hyperlift Mk.{0}"),
         NSLOCTEXT("Hyperbelt", "LiftUse", "Used to move resources between floors.")},
    };
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
    {
        const float PerMinute = FMath::Clamp(FMath::RoundToFloat(Wanted[Tier] / 100.f) * 100.f, MinSpeed, MaxSpeed);
        // One item per ITEM_SPACING (120 cm), so items/min * 120 / 60 = cm/s.
        const float Speed = PerMinute * AFGBuildableConveyorBase::ITEM_SPACING / 60.f;
        UE_LOG(LogHyperbelt, Display, TEXT("Mk.%d: %.0f items/min (%.0f cm/s)"), Tier + 1, PerMinute, Speed);
        UClass *Schematic =
            LoadClass<UHyperbeltSchematic>(nullptr, *FString::Printf(TEXT("/Hyperbelt/Research_HyperbeltMk%d.Research_HyperbeltMk%d_C"), Tier + 1, Tier + 1));
        auto *Unlock = Schematic ? Cast<UHyperbeltUnlock>(UFGSchematic::GetUnlocks(Schematic)[0]) : nullptr;
        if (Schematic)
        {
            Schematic->AddToRoot();
            Schematic->GetDefaultObject<UHyperbeltSchematic>()->Setup(
                FText::Format(NSLOCTEXT("Hyperbelt", "ResearchName", "Hyperbelt Mk.{0}"), Tier + 1),
                FText::Format(NSLOCTEXT("Hyperbelt", "ResearchInfo", "Unlocks the Hyperbelt Mk.{0} and Hyperlift Mk.{0}: up to {1} resources per minute."),
                              Tier + 1, FText::AsNumber(FMath::RoundToInt(PerMinute))),
                Research[Tier],
                LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Hyperbelt/Icons/Icon_HyperbeltMk%d.Icon_HyperbeltMk%d"), Tier + 1, Tier + 1)));
        }
        for (const FPart &Part : Parts)
        {
            const auto Path = [&](const TCHAR *Prefix) {
                return FString::Printf(TEXT("/Hyperbelt/%s_%sMk%d.%s_%sMk%d_C"), Prefix, Part.Asset, Tier + 1, Prefix, Part.Asset, Tier + 1);
            };
            UClass *Buildable = LoadClass<AFGBuildableConveyorBase>(nullptr, *Path(TEXT("Build")));
            UClass *Descriptor = LoadClass<UHyperbeltDescriptor>(nullptr, *Path(TEXT("Desc")));
            UClass *Recipe = LoadClass<UHyperbeltRecipe>(nullptr, *Path(TEXT("Recipe")));
            UClass *Vanilla = LoadClass<UFGItemDescriptor>(
                nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Buildable/Factory/%s.%s_C"), Part.Vanilla,
                                          *FPaths::GetCleanFilename(Part.Vanilla)));
            if (!Buildable || !Descriptor || !Recipe || !SpeedProperty || !Unlock)
            {
                UE_LOG(LogHyperbelt, Error, TEXT("Could not load %s Mk.%d; it will not be buildable"), Part.Asset, Tier + 1);
                continue;
            }
            // Keep the classes loaded: an unreferenced Blueprint class is garbage collected between
            // worlds and would come back with its vanilla speed.
            for (UClass *Class : {Buildable, Descriptor, Recipe})
                Class->AddToRoot();
            const FText Name = FText::Format(Part.Name, Tier + 1);
            const FText Description =
                FText::Format(NSLOCTEXT("Hyperbelt", "Info", "Transports up to {0} resources per minute. {1}\n"
                                                             "Speed is set per save under Session Settings in the pause menu."),
                              FText::AsNumber(FMath::RoundToInt(PerMinute)), Part.Use);
            UObject *Defaults = Buildable->GetDefaultObject();
            SpeedProperty->SetPropertyValue_InContainer(Defaults, Speed);
            Speeds.Add(Buildable, Speed);
            SetText(Defaults, TEXT("mDisplayName"), Name);
            SetText(Defaults, TEXT("mDescription"), Description);
            Descriptor->GetDefaultObject<UHyperbeltDescriptor>()->Setup(Buildable, Vanilla ? Vanilla->GetDefaultObject() : nullptr,
                                                                        Name, Description, Tier + 1);
            Recipe->GetDefaultObject<UHyperbeltRecipe>()->Setup(Descriptor, Build[Tier]);
            Unlock->Add(Recipe);
        }
    }
    // Belts a save spawned before this ran took the old speed from the class.
    if (World && SpeedProperty)
        for (TActorIterator<AFGBuildableConveyorBase> It(World); It; ++It)
            if (const float *Speed = Speeds.Find(It->GetClass()))
                SpeedProperty->SetPropertyValue_InContainer(*It, *Speed);
    // Back to the game's own tick rate until a fast Hyperbelt is seen running in the new world.
    FastestSeen = 0.f;
    SetFactoryTick(0.f);
}

UHyperbeltWorldModule::UHyperbeltWorldModule()
{
    bRootModule = true;
}

void UHyperbeltWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Before SML registers this module's content: the MAM tree and its three researches.
        if (UClass *Tree = LoadClass<UFGResearchTree>(nullptr, TEXT("/Hyperbelt/ResearchTree_Hyperbelt.ResearchTree_Hyperbelt_C")))
            mResearchTrees.AddUnique(Tree);
        else
            UE_LOG(LogHyperbelt, Error, TEXT("Could not load the Hyperbelt research tree; nothing can be unlocked"));
        for (int32 Tier = 1; Tier <= Tiers; ++Tier)
            if (UClass *Schematic = LoadClass<UFGSchematic>(
                    nullptr, *FString::Printf(TEXT("/Hyperbelt/Research_HyperbeltMk%d.Research_HyperbeltMk%d_C"), Tier, Tier)))
                mSchematics.AddUnique(Schematic);
    }
    Super::DispatchLifecycleEvent(Phase);
    UWorld *World = GetWorld();
    if (Phase != ELifecyclePhase::POST_INITIALIZATION || !World || World->GetNetMode() == NM_Client)
        return;
    // The factory tick follows the fastest Hyperbelt actually running, so unbuilt fast tiers cost nothing.
    World->GetTimerManager().SetTimer(
        TickTimer, FTimerDelegate::CreateLambda([] {
            const float Fastest = FastestSeen.exchange(0.f);
            SampleFrom = Fastest;
            const float PerMinute = Fastest / AFGBuildableConveyorBase::ITEM_SPACING * 60.f;
            SetFactoryTick(PerMinute);
            // Every 5 s while a fast belt runs: what the factory tick actually reaches. A belt moves at most one
            // item per tick, so measured ticks x 60 is the real ceiling in items per minute.
            static uint64 LastFrame = GFrameCounter;
            static int32 Seconds = 0;
            const int32 Ticks = SampledTicks.exchange(0);
            SampledChain = nullptr;
            const uint64 Frames = GFrameCounter - LastFrame;
            LastFrame = GFrameCounter;
            const int32 Split = SplitTicks.exchange(0);
            const int32 In = Enqueued.exchange(0), Out = Grabbed.exchange(0), OutFailed = GrabFailed.exchange(0);
            const double Per = FMath::Max(In, 1) * 100.0;
            const double Offset = OffsetSum.exchange(0) / Per, Debt = DebtSum.exchange(0) / Per, Space = SpaceSum.exchange(0) / Per;
            const float MaxOffset = OffsetMax.exchange(0) / 100.f, MinSpace = SpaceMin.exchange(INT32_MAX) / 100.f;
            if (PerMinute > 0.f && ++Seconds % 5 == 0)
            {
                UE_LOG(LogHyperbelt, Display, TEXT("Last second: %d factory ticks (ceiling %d items/min, fastest belt set to %.0f), %llu frames"),
                       Ticks, Ticks * 60, PerMinute, Frames);
                UE_LOG(LogHyperbelt, Display,
                       TEXT("  sampled belt (%.0f items/min, %d ticks split): %d in, %d out, %d empty grabs; entry offset avg %.1f max %.1f cm, time debt avg %.3f ms, free space avg %.1f min %.1f cm"),
                       SampledSpeed.load() / AFGBuildableConveyorBase::ITEM_SPACING * 60.f, Split, In, Out, OutFailed, Offset, MaxOffset, Debt, Space, In ? MinSpace : 0.f);
            }
        }),
        1.0f, true);
}
