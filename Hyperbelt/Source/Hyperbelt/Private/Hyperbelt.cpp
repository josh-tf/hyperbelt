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
#include "Configuration/ConfigManager.h"
#include "Configuration/Properties/ConfigPropertyFloat.h"
#include "Configuration/Properties/ConfigPropertySection.h"
#include "Configuration/Properties/WidgetExtension/CP_Float.h"
#include "Configuration/Properties/WidgetExtension/CP_Section.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "FGConveyorChainActor.h"
#include "FGFactoryTickSettings.h"
#include "FGResearchTree.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogHyperbelt, Log, All);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hyperbelt)

namespace
{
constexpr int32 Tiers = 3;
const TCHAR *const SpeedKeys[Tiers] = {TEXT("SpeedMk1"), TEXT("SpeedMk2"), TEXT("SpeedMk3")};
// Mk.1 is "vanilla plus": twice a vanilla Mk.6, slow enough to need no extra factory ticks above 45 fps.
constexpr float DefaultSpeeds[Tiers] = {2400.f, 10000.f, 30000.f};
constexpr float MinSpeed = 1200.f, MaxSpeed = 120000.f;
// Fastest vanilla belt (Mk.6), cm/s. Chains at or below this are left exactly as the game runs them.
constexpr float VanillaMaxSpeed = 2400.f;
// Furthest an item may move per chain sub-step, cm. Loss was measured somewhere between 69 and 137.
constexpr float MaxStepDistance = 100.f;

FConfigId ConfigId()
{
    return FConfigId{TEXT("Hyperbelt"), FString()};
}

template <typename PropertyType> PropertyType *Setting(const UGameInstance *Instance, const TCHAR *Key)
{
    auto *Manager = Instance ? Instance->GetSubsystem<UConfigManager>() : nullptr;
    auto *Section = Manager ? Manager->GetConfigurationRootSection(ConfigId()) : nullptr;
    auto *Found = Section ? Section->SectionProperties.Find(Key) : nullptr;
    return Found ? Cast<PropertyType>(*Found) : nullptr;
}

// SML only implements the settings widgets on its Blueprint property classes (same as Teleport Logistics).
template <typename PropertyType> UClass *WidgetClass(const TCHAR *Name)
{
    static ConstructorHelpers::FClassFinder<PropertyType> Found(
        *(FString(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/")) + Name));
    return Found.Succeeded() ? Found.Class.Get() : PropertyType::StaticClass();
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

// Sets the game's factory tick so a belt carrying PerMinute gets one tick per item; 0 restores the game's values.
void SetFactoryTick(float PerMinute)
{
    UFGFactoryTickSettings *Tick = GetMutableDefault<UFGFactoryTickSettings>();
    static const float VanillaMaxDelta = Tick->mMaxFactoryDeltaTime;
    static const int32 VanillaMaxSubsteps = Tick->mMaxSubsteps;
    // Plus 10% so a slightly long tick does not cost throughput.
    const float WantedHz = PerMinute / 60.f * 1.1f;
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
        AFGConveyorChainActor *None = nullptr;
        SampledChain.compare_exchange_strong(None, Chain);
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
    // Calling the scope runs the game's original tick and marks it done, so it is not run again.
    for (int32 i = 0; i < Capped; ++i)
        Scope(Chain, DeltaTime / Capped);
}
} // namespace

UHyperbeltConfig::UHyperbeltConfig()
{
    ConfigId = ::ConfigId();
    DisplayName = NSLOCTEXT("Hyperbelt", "ConfigName", "Hyperbelt");
    Description = NSLOCTEXT("Hyperbelt", "ConfigDescription",
                            "PERFORMANCE: while a Hyperbelt faster than about 3,600 items per minute is built, the game "
                            "simulates your whole factory more often, which lowers frame rate, more so in large "
                            "factories. 30,000 items per minute simulates the factory 550 times a second; 120,000 needs "
                            "2,200. If your frame rate drops, lower the speed of the tiers you have built.\n\nChanges "
                            "apply the next time a save is loaded. In multiplayer the host's settings count.");
    const auto Make = [this](const TCHAR *Name, UClass *Native, UClass *Concrete) {
        return CreateDefaultSubobject(Name, Native, Concrete, true, false);
    };
    auto *Section = Cast<UConfigPropertySection>(Make(TEXT("RootSection"), UConfigPropertySection::StaticClass(),
                                                      WidgetClass<UConfigPropertySection>(TEXT("BP_ConfigPropertySection"))));
    if (auto *Layout = Cast<UCP_Section>(Section))
        Layout->WidgetType = ECP_SectionWidgetType::CPS_Vertical;
    UClass *const FloatClass = WidgetClass<UConfigPropertyFloat>(TEXT("BP_ConfigPropertyFloat"));
    const auto Slider = [&](const TCHAR *Key, float Min, float Max, float Default, const FText &Name, const FText &Tip) {
        auto *Property = Cast<UConfigPropertyFloat>(Make(Key, UConfigPropertyFloat::StaticClass(), FloatClass));
        Property->DisplayName = Name;
        Property->Tooltip = Tip;
        if (auto *Widget = Cast<UCP_Float>(Property))
        {
            Widget->WidgetType = ECP_FloatWidgetType::CPF_Slider;
            Widget->MinValue = Min;
            Widget->MaxValue = Max;
        }
        Property->DefaultValue = Property->Value = Default;
        Section->SectionProperties.Add(Key, Property);
    };
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
        Slider(SpeedKeys[Tier], MinSpeed, MaxSpeed, DefaultSpeeds[Tier],
               FText::Format(NSLOCTEXT("Hyperbelt", "SpeedName", "Mk.{0} belt and lift speed (items per minute)"), Tier + 1),
               NSLOCTEXT("Hyperbelt", "SpeedTip",
                         "How many items this tier carries per minute, rounded to the nearest 100. Performance: free up to "
                         "about 3,600. Above that, once you build this tier, the whole factory simulates more often, "
                         "which costs frame rate. Tested at 30,000; 120,000 is experimental."));
    RootSection = Section;
}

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
    ModConfigurations.Add(UHyperbeltConfig::StaticClass());
}

void UHyperbeltGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    Super::DispatchLifecycleEvent(Phase);
    if (Phase != ELifecyclePhase::INITIALIZATION)
        return;
    Apply();
    // Again before every world, so a changed setting takes effect on the next save load and
    // every belt spawned in that world copies the new speed.
    FWorldDelegates::OnPreWorldInitialization.AddWeakLambda(this, [this](UWorld *, const UWorld::InitializationValues) { Apply(); });
#if !WITH_EDITOR
    SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_Tick, &SubStepChainTick);
#endif
}

void UHyperbeltGameInstanceModule::Apply()
{
    const UGameInstance *Instance = GetGameInstance();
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
        const auto *Slider = Setting<UConfigPropertyFloat>(Instance, SpeedKeys[Tier]);
        const float PerMinute =
            FMath::Clamp(FMath::RoundToFloat((Slider ? Slider->Value : DefaultSpeeds[Tier]) / 100.f) * 100.f, MinSpeed, MaxSpeed);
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
                                                             "Speed is set under Mods > Hyperbelt."),
                              FText::AsNumber(FMath::RoundToInt(PerMinute)), Part.Use);
            UObject *Defaults = Buildable->GetDefaultObject();
            SpeedProperty->SetPropertyValue_InContainer(Defaults, Speed);
            SetText(Defaults, TEXT("mDisplayName"), Name);
            SetText(Defaults, TEXT("mDescription"), Description);
            Descriptor->GetDefaultObject<UHyperbeltDescriptor>()->Setup(Buildable, Vanilla ? Vanilla->GetDefaultObject() : nullptr,
                                                                        Name, Description, Tier + 1);
            Recipe->GetDefaultObject<UHyperbeltRecipe>()->Setup(Descriptor, Build[Tier]);
            Unlock->Add(Recipe);
        }
    }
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
            const float PerMinute = FastestSeen.exchange(0.f) / AFGBuildableConveyorBase::ITEM_SPACING * 60.f;
            SetFactoryTick(PerMinute);
            // Every 5 s while a fast belt runs: what the factory tick actually reaches. A belt moves at most one
            // item per tick, so measured ticks x 60 is the real ceiling in items per minute.
            static uint64 LastFrame = GFrameCounter;
            static int32 Seconds = 0;
            const int32 Ticks = SampledTicks.exchange(0);
            SampledChain = nullptr;
            const uint64 Frames = GFrameCounter - LastFrame;
            LastFrame = GFrameCounter;
            if (PerMinute > 0.f && ++Seconds % 5 == 0)
                UE_LOG(LogHyperbelt, Display, TEXT("Last second: %d factory ticks (ceiling %d items/min, fastest belt set to %.0f), %llu frames"),
                       Ticks, Ticks * 60, PerMinute, Frames);
        }),
        1.0f, true);
}
