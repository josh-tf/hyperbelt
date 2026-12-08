// Hyperbelt: three tiers of belt and lift whose speeds are settings.
//
// Why it works (research/feasibility.md for the tests, research/belt-only-ticks.md for the design):
//  - The game's conveyor chain loses items once an item moves more than one slot (120 cm) per tick, and the
//    building at a belt's end takes at most one item per tick. So fast belts need more, smaller ticks.
//  - Only the fast belts and the buildings at their ends get them: on the server, fast chains skip the
//    game's factory tick and run right after it in small rounds (the fast pass). The rest of the factory
//    keeps the game's own tick rate.
#include "Hyperbelt.h"

#include "Buildables/FGBuildableConveyorAttachment.h"
#include "Buildables/FGBuildableConveyorBase.h"
#include "Buildables/FGBuildableFactory.h"
#include "Buildables/FGBuildableConveyorLift.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGBuildableSubsystem.h"
#include "FGBuildEffectActor.h"
#include "FGConveyorChainActor.h"
#include "FGFactoryConnectionComponent.h"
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
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#elif PLATFORM_LINUX
#include <dlfcn.h>
#endif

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

// Gives each Hyperlift class its own parts list: a copy of the Mk.6's with that tier's bottom housing, tube section and
// top housing (scripts/make-lift.py: the Mk.6's own parts with the tier's lights), so the lift and its build preview show the tier's model.
void GiveLiftsTheirParts()
{
    const auto *PartsProperty = FindFProperty<FObjectProperty>(AFGBuildableConveyorLift::StaticClass(), TEXT("mConveyorLiftSparesDataCDO"));
    for (int32 Tier = 1; Tier <= Tiers; ++Tier)
    {
        UClass *Lift = LoadClass<AFGBuildableConveyorLift>(
            nullptr, *FString::Printf(TEXT("/Hyperbelt/Build_HyperliftMk%d.Build_HyperliftMk%d_C"), Tier, Tier));
        UObject *Defaults = Lift ? Lift->GetDefaultObject() : nullptr;
        UObject *Vanilla = Defaults && PartsProperty ? PartsProperty->GetObjectPropertyValue_InContainer(Defaults) : nullptr;
        if (!Vanilla)
        {
            UE_LOG(LogHyperbelt, Warning, TEXT("Hyperlift Mk.%d keeps the vanilla model: no parts list"), Tier);
            continue;
        }
        UObject *Parts = DuplicateObject(Vanilla, GetTransientPackage(), *FString::Printf(TEXT("HyperliftPartsMk%d"), Tier));
        Parts->AddToRoot();
        bool Complete = true;
        for (const auto &[Field, Part] : {TPair<const TCHAR *, const TCHAR *>{TEXT("mBottomMesh"), TEXT("Bottom")},
                                          {TEXT("mMidMesh"), TEXT("Mid")}, {TEXT("mHalfMidMesh"), TEXT("Mid")}, {TEXT("mTopMesh"), TEXT("Top")}})
        {
            const auto *Property = FindFProperty<FObjectPropertyBase>(Parts->GetClass(), Field);
            UStaticMesh *Mesh = LoadObject<UStaticMesh>(
                nullptr, *FString::Printf(TEXT("/Hyperbelt/SM_Hyperlift%sMk%d.SM_Hyperlift%sMk%d"), Part, Tier, Part, Tier));
            if (!Property || !Mesh)
            {
                Complete = false;
                break;
            }
            Mesh->AddToRoot();
            Property->SetObjectPropertyValue_InContainer(Parts, Mesh);
        }
        if (!Complete)
        {
            UE_LOG(LogHyperbelt, Warning, TEXT("Hyperlift Mk.%d keeps the vanilla model: its parts did not load"), Tier);
            continue;
        }
        PartsProperty->SetObjectPropertyValue_InContainer(Defaults, Parts);
    }
}

// The build effect swaps each material for the one its UFGBuildEffectMaterialSwapAssetData names. Material instances
// don't inherit that from their parent, so without it our belts and lifts play their build effect as a checkerboard.
// Each of ours gets a copy of its vanilla parent's; the belt lights' parent is a master material, so they take the
// Mk.6 belt frame's.
void GiveMaterialsBuildEffects()
{
    auto SwapOf = [](UMaterialInterface *Material) -> UFGBuildEffectMaterialSwapAssetData * {
        for (; Material; Material = Cast<UMaterialInstance>(Material) ? Cast<UMaterialInstance>(Material)->Parent.Get() : nullptr)
            if (auto *Swap = Material->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>())
                return Swap;
        return nullptr;
    };
    UMaterialInterface *BeltFrame = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorBeltMk6/Material/MI_ConveyorBelt_Mk6_01.MI_ConveyorBelt_Mk6_01"));
    for (int32 Tier = 1; Tier <= Tiers; ++Tier)
        for (const TCHAR *Name : {TEXT("HyperbeltFrame"), TEXT("HyperbeltStrip"), TEXT("Hyperbelt"), TEXT("Hyperlift"),
                                  TEXT("HyperliftMid"), TEXT("HyperliftHousing")})
        {
            const FString Path = FString::Printf(TEXT("/Hyperbelt/MI_%sMk%d.MI_%sMk%d"), Name, Tier, Name, Tier);
            UMaterialInterface *Material = LoadObject<UMaterialInterface>(nullptr, *Path);
            if (!Material || Material->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>())
                continue;
            UFGBuildEffectMaterialSwapAssetData *Swap = SwapOf(Material);
            if (!Swap)
                Swap = SwapOf(BeltFrame);
            if (!Swap)
            {
                UE_LOG(LogHyperbelt, Warning, TEXT("%s has no build effect to copy"), *Path);
                continue;
            }
            Material->AddToRoot();
            Material->AddAssetUserData(DuplicateObject(Swap, Material));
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

float ChainSpeed(AFGConveyorChainActor *Chain)
{
    float Speed = 0.f;
    for (const FConveyorChainSplineSegment &Segment : Chain->GetChainSegments())
        Speed = FMath::Max(Speed, Segment.Speed);
    return Speed;
}

// The fast pass (research/belt-only-ticks.md). On the server, fast chains skip the game's factory tick and are ticked
// right after it instead, in K small rounds, each followed by the buildings at their ends taking one item. The
// rest of the factory keeps the game's own tick rate, so the cost follows the number of fast belts, not factory size.
FCriticalSection PendingLock;
TArray<AFGConveyorChainActor *> PendingChains; // fast chains the game tried to tick this frame
thread_local bool bInFastPass = false;
// The game's sub-step counters, which the chain tick reads (first sub-step, last sub-step). Exported by the game but
// private, so found by name. Null if not found: the pass still works, chain upkeep just runs every round.
uint8 *CurrentSubStep = nullptr, *CurrentSubStepMax = nullptr;
// Stats for the log, server only.
int32 PassChains = 0, PassSinks = 0, PassRounds = 0;
uint64 PassCycles = 0;
uint32 PassFrames = 0;
// Belt time a capped frame could not step (seconds), made up by later frames' spare rounds. Game thread only.
float Carry = 0.f;
constexpr int32 MaxRounds = 64;
constexpr float MaxCarry = 0.5f; // ponytail: past half a second behind (fps stuck below the cap), belts deliver less

// Lets the pass call a building's input pull, which the game keeps protected. Adds nothing to the base class.
struct FFactoryInput : AFGBuildableFactory
{
    void Collect()
    {
        // Blueprint overrides need the event; native classes get the direct virtual call. Game thread only.
        static TMap<const UClass *, bool> UsesBlueprint;
        const UClass *Class = GetClass();
        bool *Blueprint = UsesBlueprint.Find(Class);
        if (!Blueprint)
        {
            const UFunction *Function = Class->FindFunctionByName(TEXT("Factory_CollectInput"));
            Blueprint = &UsesBlueprint.Add(Class, Function && !Function->HasAnyFunctionFlags(FUNC_Native));
        }
        if (*Blueprint)
            Factory_CollectInput();
        else
            Factory_CollectInput_Implementation();
    }
};

void FindSubStepCounters()
{
#if PLATFORM_WINDOWS
    HMODULE Game = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&AFGBuildableSubsystem::StaticClass), &Game))
    {
        CurrentSubStep = reinterpret_cast<uint8 *>(GetProcAddress(Game, "?mCurrentSubStep@AFGBuildableSubsystem@@0EA"));
        CurrentSubStepMax = reinterpret_cast<uint8 *>(GetProcAddress(Game, "?mCurrentSubStepMax@AFGBuildableSubsystem@@0EA"));
    }
#elif PLATFORM_LINUX
    CurrentSubStep = static_cast<uint8 *>(dlsym(RTLD_DEFAULT, "_ZN21AFGBuildableSubsystem15mCurrentSubStepE"));
    CurrentSubStepMax = static_cast<uint8 *>(dlsym(RTLD_DEFAULT, "_ZN21AFGBuildableSubsystem18mCurrentSubStepMaxE"));
#endif
    if (!CurrentSubStep || !CurrentSubStepMax)
    {
        CurrentSubStep = CurrentSubStepMax = nullptr;
        UE_LOG(LogHyperbelt, Warning, TEXT("Factory sub-step counters not found; fast belts still work"));
    }
}

void ChainTick(TCallScope<void (*)(AFGConveyorChainActor *, float)> &Scope, AFGConveyorChainActor *Chain, float DeltaTime)
{
    const float Speed = ChainSpeed(Chain);
    if (Speed <= VanillaMaxSpeed)
        return; // the game's own call goes ahead untouched
    if (Chain->HasAuthority() && !bInFastPass)
    {
        // Leave it to the fast pass. Chains tick on worker threads, hence the lock.
        FScopeLock Lock(&PendingLock);
        PendingChains.AddUnique(Chain);
        Scope.Cancel();
        return;
    }
    // Clients (moving items for display) and the fast pass at very low fps: never move an item more than
    // MaxStepDistance per call, which is where the game's chain starts losing items.
    const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Speed * DeltaTime / MaxStepDistance), 1, MaxRounds);
    if (Steps == 1)
        return;
    // Calling the scope runs the game's original tick and marks it done, so it is not run again.
    for (int32 i = 0; i < Steps; ++i)
        Scope(Chain, DeltaTime / Steps);
}

// Runs on the game thread after the game's factory tick, which has finished all its parallel work by then.
void FastPass(AFGBuildableSubsystem *, float DeltaTime, ELevelTick TickType)
{
    TArray<AFGConveyorChainActor *> Chains;
    {
        FScopeLock Lock(&PendingLock);
        Swap(Chains, PendingChains);
    }
    if (Chains.IsEmpty() || TickType == LEVELTICK_ViewportsOnly) // the game skips its factory tick for ViewportsOnly too
    {
        Carry = 0.f;
        return;
    }
    const uint64 Start = FPlatformTime::Cycles64();
    // The same clamp the game applies to its own factory tick, so belts stay in step with the machines.
    const UFGFactoryTickSettings *Settings = GetDefault<UFGFactoryTickSettings>();
    DeltaTime = FMath::Min(DeltaTime, Settings->mMaxFactoryDeltaTime * Settings->mMaxSubsteps);

    static const FObjectPropertyBase *EndProperty = FindFProperty<FObjectPropertyBase>(AFGConveyorChainActor::StaticClass(), TEXT("mConnection1"));
    float Fastest = 0.f;
    TArray<AFGBuildable *> Sinks; // what takes items off each chain's end: a machine, storage, splitter or merger
    for (AFGConveyorChainActor *Chain : Chains)
    {
        Fastest = FMath::Max(Fastest, ChainSpeed(Chain));
        const auto *End = EndProperty ? Cast<UFGFactoryConnectionComponent>(EndProperty->GetObjectPropertyValue_InContainer(Chain)) : nullptr;
        const UFGFactoryConnectionComponent *Next = End ? End->GetConnection() : nullptr;
        AFGBuildable *Sink = Next ? Next->GetOuterBuildable() : nullptr;
        // A belt at the end is another chain, which pulls for itself when it ticks.
        if (Sink && !Sink->IsA<AFGBuildableConveyorBase>())
            Sinks.AddUnique(Sink);
    }
    float Seen = FastestSeen.load(std::memory_order_relaxed);
    while (Fastest > Seen && !FastestSeen.compare_exchange_weak(Seen, Fastest, std::memory_order_relaxed)) {}

    // At most MaxRounds rounds of at most MaxStepDistance each. A frame that needs more (a 120k belt below about
    // 37 fps, a hitch) steps what it can and carries the rest, so throughput averages out at the setting.
    const float Budget = DeltaTime + Carry;
    const int32 Rounds = FMath::Clamp(FMath::CeilToInt32(Fastest * Budget / MaxStepDistance), 1, MaxRounds);
    const float Simulated = FMath::Min(Budget, Rounds * MaxStepDistance / FMath::Max(Fastest, 1.f));
    Carry = FMath::Min(Budget - Simulated, MaxCarry);
    const float Step = Simulated / Rounds;
    const uint8 SavedStep = CurrentSubStep ? *CurrentSubStep : 0, SavedMax = CurrentSubStepMax ? *CurrentSubStepMax : 0;
    bInFastPass = true;
    for (int32 Round = 0; Round < Rounds; ++Round)
    {
        // What a vanilla sub-step sees: per-frame chain upkeep runs on the first round and the last only.
        if (CurrentSubStep)
        {
            *CurrentSubStep = uint8(FMath::Min(Round, 255));
            *CurrentSubStepMax = uint8(FMath::Min(Rounds - 1, 255));
        }
        // Moves the items and pulls from whatever feeds the chain, all in the game's own code.
        for (AFGConveyorChainActor *Chain : Chains)
            if (IsValid(Chain))
                Chain->Factory_Tick(Step);
        // The chain only offers the item at its very end, so each building takes one per round.
        for (AFGBuildable *Sink : Sinks)
        {
            if (!IsValid(Sink))
                continue;
            if (Sink->IsA<AFGBuildableConveyorAttachment>())
                Sink->Factory_Tick(Step); // splitters and mergers move items in their tick
            else if (Sink->IsA<AFGBuildableFactory>())
                static_cast<FFactoryInput *>(static_cast<AFGBuildableFactory *>(Sink))->Collect(); // input only, no production time
        }
    }
    bInFastPass = false;
    if (CurrentSubStep)
    {
        *CurrentSubStep = SavedStep;
        *CurrentSubStepMax = SavedMax;
    }
    PassChains += Chains.Num();
    PassSinks += Sinks.Num();
    PassRounds += Rounds;
    PassCycles += FPlatformTime::Cycles64() - Start;
    ++PassFrames;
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
                                         "at vanilla speeds. Faster belts cost the host a little CPU per belt, more the faster they run; the rest "
                                         "of the factory is unaffected. Tested at 30,000; 120,000 is experimental.");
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
    GiveLiftsTheirParts();
    GiveMaterialsBuildEffects();
    FindSubStepCounters();
    SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_Tick, &ChainTick);
    SUBSCRIBE_METHOD_AFTER(AFGBuildableSubsystem::TickFactory, &FastPass);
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
    // Placed against vanilla belts: Mk.1 (2,400/min) after Mk.5 (Alclad), Mk.2 alongside Tier 8, Mk.3 past Mk.6 (Ficsite, Time Crystal).
    // Research is paid once in the MAM; Build is per belt piece, and lifts cost double, as in vanilla.
    const TArray<FItemAmount> Research[Tiers] = {
        Items({{TEXT("AluminumPlate"), 100}, {TEXT("AluminumCasing"), 100}, {TEXT("Computer"), 50}}),
        Items({{TEXT("ComputerSuper"), 50}, {TEXT("MotorLightweight"), 50}, {TEXT("ModularFrameFused"), 50}}),
        Items({{TEXT("FicsiteMesh"), 100}, {TEXT("TimeCrystal"), 50}, {TEXT("QuantumOscillator"), 25}}),
    };
    const TArray<FItemAmount> Build[Tiers] = {
        Items({{TEXT("AluminumPlate"), 2}}),
        Items({{TEXT("AluminumPlate"), 2}, {TEXT("AluminumPlateReinforced"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("TimeCrystal"), 1}, {TEXT("AluminumPlateReinforced"), 1}}),
    };
    struct FPart
    {
        const TCHAR *Asset, *Vanilla;
        FText Name, Use;
        int32 CostScale;
    };
    const FPart Parts[] = {
        {TEXT("Hyperbelt"), TEXT("ConveyorBeltMk6/Desc_ConveyorBeltMk6"), NSLOCTEXT("Hyperbelt", "BeltName", "Hyperbelt Mk.{0}"),
         NSLOCTEXT("Hyperbelt", "BeltUse", "Used to move resources between buildings."), 1},
        {TEXT("Hyperlift"), TEXT("ConveyorLiftMk6/Desc_ConveyorLiftMk6"), NSLOCTEXT("Hyperbelt", "LiftName", "Hyperlift Mk.{0}"),
         NSLOCTEXT("Hyperbelt", "LiftUse", "Used to move resources between floors."), 2},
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
            TArray<FItemAmount> Cost = Build[Tier];
            for (FItemAmount &Item : Cost)
                Item.Amount *= Part.CostScale;
            Recipe->GetDefaultObject<UHyperbeltRecipe>()->Setup(Descriptor, Cost);
            Unlock->Add(Recipe);
        }
    }
    // Belts a save spawned before this ran took the old speed from the class.
    if (World && SpeedProperty)
        for (TActorIterator<AFGBuildableConveyorBase> It(World); It; ++It)
            if (const float *Speed = Speeds.Find(It->GetClass()))
                SpeedProperty->SetPropertyValue_InContainer(*It, *Speed);
    FastestSeen = 0.f;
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
    // Every 5 s while a fast belt runs: what the fast pass costs, for performance reports.
    World->GetTimerManager().SetTimer(
        TickTimer, FTimerDelegate::CreateLambda([] {
            static uint64 LastFrame = GFrameCounter;
            const uint64 Frames = GFrameCounter - LastFrame;
            const float Fastest = FastestSeen.exchange(0.f);
            if (PassFrames > 0 && Fastest > 0.f)
                UE_LOG(LogHyperbelt, Display,
                       TEXT("Fast pass, last 5 s: fastest belt %.0f items/min, %.1f chains, %.1f end buildings, %.1f rounds per frame; "
                            "%.3f ms per frame (%llu frames, %.0f fps)"),
                       Fastest / AFGBuildableConveyorBase::ITEM_SPACING * 60.f, float(PassChains) / PassFrames, float(PassSinks) / PassFrames,
                       float(PassRounds) / PassFrames, FPlatformTime::ToMilliseconds64(PassCycles) / PassFrames, Frames, Frames / 5.f);
            LastFrame = GFrameCounter;
            PassChains = PassSinks = PassRounds = 0;
            PassCycles = 0;
            PassFrames = 0;
        }),
        5.0f, true);
}
