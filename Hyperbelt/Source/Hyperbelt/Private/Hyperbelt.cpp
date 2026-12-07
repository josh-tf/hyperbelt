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
#include "FGSchematicManager.h"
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
    // Sit next to the vanilla Mk.6 in the build menu, with its icons until the mod has its own.
    for (const TCHAR *Property : {TEXT("mSmallIcon"), TEXT("mPersistentBigIcon"), TEXT("mCategory"), TEXT("mSubCategories"),
                                  TEXT("mMenuPriority")})
        CopyProperty(UFGItemDescriptor::StaticClass(), Property, Vanilla, this);
    mMenuPriority += Tier;
}

UHyperbeltRecipe::UHyperbeltRecipe()
{
    mManufactoringDuration = 1;
    mProducedIn.Add(TSoftClassPtr<UObject>(
        FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
    // ponytail: placeholder cost; pick a real one with the milestone before release.
    mIngredients.Add(FItemAmount(
        LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/Parts/IronPlate/Desc_IronPlate.Desc_IronPlate_C")), 1));
}
UHyperbeltSchematic::UHyperbeltSchematic()
{
    mType = ESchematicType::EST_Custom;
    mDisplayName = NSLOCTEXT("Hyperbelt", "Schematic", "Hyperbelt");
    mUnlocks.Add(CreateDefaultSubobject<UHyperbeltUnlock>(TEXT("Recipes")));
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
    auto *Unlock = Cast<UHyperbeltUnlock>(UFGSchematic::GetUnlocks(UHyperbeltSchematic::StaticClass())[0]);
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
            Recipe->GetDefaultObject<UHyperbeltRecipe>()->SetProduct(Descriptor);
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
    mSchematics.Add(UHyperbeltSchematic::StaticClass());
}

void UHyperbeltWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    Super::DispatchLifecycleEvent(Phase);
    UWorld *World = GetWorld();
    if (Phase != ELifecyclePhase::POST_INITIALIZATION || !World || World->GetNetMode() == NM_Client)
        return;
    // ponytail: no milestone yet, the recipes are granted as soon as the schematic manager
    // exists. Replace with a real milestone and cost before release.
    World->GetTimerManager().SetTimer(
        UnlockTimer, FTimerDelegate::CreateWeakLambda(this, [this, World] {
            AFGSchematicManager *Manager = AFGSchematicManager::Get(World);
            if (!Manager)
                return;
            if (!Manager->IsSchematicPurchased(UHyperbeltSchematic::StaticClass()))
                Manager->GiveAccessToSchematic(UHyperbeltSchematic::StaticClass(), nullptr);
            World->GetTimerManager().ClearTimer(UnlockTimer);
        }),
        1.0f, true);
    // The factory tick follows the fastest Hyperbelt actually running, so unbuilt fast tiers cost nothing.
    World->GetTimerManager().SetTimer(
        TickTimer, FTimerDelegate::CreateLambda([] { SetFactoryTick(FastestSeen.exchange(0.f) / AFGBuildableConveyorBase::ITEM_SPACING * 60.f); }),
        1.0f, true);
}
