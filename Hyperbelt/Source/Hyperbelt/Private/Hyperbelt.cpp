// Hyperbelt: one belt and one lift whose speed is a setting.
//
// Why it works (see docs/feasibility.md for the tests):
//  - The game's conveyor chain loses items once an item moves more than one slot (120 cm) per
//    tick, and puts at most one item per tick onto a belt. Both are fine if the factory ticks
//    often enough, and the game can already do that: UFGFactoryTickSettings sub-steps the whole
//    factory tick. We raise that rate to match the belt speed.
//  - As a safety net, a hook splits the chain's own tick so an item never moves more than
//    100 cm per call. If the fast tick is off or capped, throughput drops but nothing is lost.
#include "Hyperbelt.h"

#include "Buildables/FGBuildableConveyorBase.h"
#include "Configuration/ConfigManager.h"
#include "Configuration/Properties/ConfigPropertyBool.h"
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

DEFINE_LOG_CATEGORY_STATIC(LogHyperbelt, Log, All);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hyperbelt)

namespace
{
const TCHAR *SpeedKey = TEXT("ItemsPerMinute");
const TCHAR *FastTickKey = TEXT("FastFactoryTick");
const TCHAR *TickLimitKey = TEXT("FactoryTickLimit");
// Default is "vanilla plus": twice a Mk.6, slow enough to need no extra factory ticks above 45 fps.
constexpr float DefaultSpeed = 2400.f, MinSpeed = 1200.f, MaxSpeed = 120000.f;
// The limit defaults to its maximum so the speed slider works alone; players lower it to protect frame rate.
constexpr float DefaultTickLimit = 2400.f, MinTickLimit = 100.f, MaxTickLimit = 2400.f;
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

void SubStepChainTick(TCallScope<void (*)(AFGConveyorChainActor *, float)> &Scope, AFGConveyorChainActor *Chain,
                      float DeltaTime)
{
    float Speed = 0.f;
    for (const FConveyorChainSplineSegment &Segment : Chain->GetChainSegments())
        Speed = FMath::Max(Speed, Segment.Speed);
    const int32 Steps = Speed > VanillaMaxSpeed ? FMath::CeilToInt32(Speed * DeltaTime / MaxStepDistance) : 1;
    if (Steps <= 1)
        return; // the game's own call goes ahead untouched
    // ponytail: capped at 64 sub-steps; only reached with the fast tick off at very low fps.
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
                            "PERFORMANCE: the default speed costs nothing. Raising it makes the game simulate your whole "
                            "factory more often, which lowers frame rate, more so in large factories. 30,000 items per "
                            "minute simulates the factory 550 times a second; 120,000 needs 2,200. If your frame rate "
                            "drops, lower the speed or the factory tick limit.\n\nChanges apply the next time a save is "
                            "loaded. In multiplayer the host's settings count.");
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
    Slider(SpeedKey, MinSpeed, MaxSpeed, DefaultSpeed, NSLOCTEXT("Hyperbelt", "SpeedName", "Belt and lift speed (items per minute)"),
           NSLOCTEXT("Hyperbelt", "SpeedTip",
                     "How many items a Hyperbelt or Hyperlift carries per minute, rounded to the nearest 100. "
                     "Performance: the default costs nothing. Above about 3,600 the whole factory simulates more often, "
                     "which costs frame rate. Tested at 30,000; 120,000 is experimental."));
    Slider(TickLimitKey, MinTickLimit, MaxTickLimit, DefaultTickLimit,
           NSLOCTEXT("Hyperbelt", "TickLimitName", "Factory tick limit (ticks per second)"),
           NSLOCTEXT("Hyperbelt", "TickLimitTip",
                     "A belt needs one factory tick per item: 30,000 items per minute needs 500 ticks per second. "
                     "Performance: lower this if your frame rate suffers. Belts then carry at most 60 times this value "
                     "per minute and never lose items."));
    auto *FastTick = Cast<UConfigPropertyBool>(Make(FastTickKey, UConfigPropertyBool::StaticClass(),
                                                    WidgetClass<UConfigPropertyBool>(TEXT("BP_ConfigPropertyBool"))));
    FastTick->DisplayName = NSLOCTEXT("Hyperbelt", "FastTickName", "Faster factory tick");
    FastTick->Tooltip = NSLOCTEXT("Hyperbelt", "FastTickTip",
                                  "Lets the game simulate the factory several times per frame so belts reach their full "
                                  "speed. Performance: turn this off to remove all extra cost. Nothing is lost, but each "
                                  "belt then carries about one item per frame.");
    FastTick->DefaultValue = FastTick->Value = true;
    Section->SectionProperties.Add(FastTickKey, FastTick);
    RootSection = Section;
}

void UHyperbeltDescriptor::Setup(UClass *Buildable, const UObject *Vanilla, const FText &Name, const FText &Description)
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
    mMenuPriority += 1;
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
UHyperbeltBeltRecipe::UHyperbeltBeltRecipe()
{
    mProduct.Add(FItemAmount(UHyperbeltBeltDescriptor::StaticClass(), 1));
}
UHyperbeltLiftRecipe::UHyperbeltLiftRecipe()
{
    mProduct.Add(FItemAmount(UHyperbeltLiftDescriptor::StaticClass(), 1));
}
UHyperbeltUnlock::UHyperbeltUnlock()
{
    mRecipes = {UHyperbeltBeltRecipe::StaticClass(), UHyperbeltLiftRecipe::StaticClass()};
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
    const auto *SpeedSetting = Setting<UConfigPropertyFloat>(Instance, SpeedKey);
    const auto *LimitSetting = Setting<UConfigPropertyFloat>(Instance, TickLimitKey);
    const auto *FastSetting = Setting<UConfigPropertyBool>(Instance, FastTickKey);
    const float PerMinute =
        FMath::Clamp(FMath::RoundToFloat((SpeedSetting ? SpeedSetting->Value : DefaultSpeed) / 100.f) * 100.f, MinSpeed, MaxSpeed);
    const float TickLimit = FMath::Clamp(LimitSetting ? LimitSetting->Value : DefaultTickLimit, MinTickLimit, MaxTickLimit);
    const bool bFastTick = FastSetting ? FastSetting->Value : true;

    // One item per ITEM_SPACING (120 cm), so items/min * 120 / 60 = cm/s.
    const float Speed = PerMinute * AFGBuildableConveyorBase::ITEM_SPACING / 60.f;
    const FFloatProperty *SpeedProperty = FindFProperty<FFloatProperty>(AFGBuildableConveyorBase::StaticClass(), TEXT("mSpeed"));
    const FText Rate = FText::AsNumber(FMath::RoundToInt(PerMinute));
    struct FPart
    {
        const TCHAR *Buildable, *VanillaDescriptor;
        UHyperbeltDescriptor *Descriptor;
        FText Name, Description;
    };
    const FPart Parts[] = {
        {TEXT("/Hyperbelt/Build_Hyperbelt.Build_Hyperbelt_C"),
         TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorBeltMk6/Desc_ConveyorBeltMk6.Desc_ConveyorBeltMk6_C"),
         GetMutableDefault<UHyperbeltBeltDescriptor>(), NSLOCTEXT("Hyperbelt", "BeltName", "Hyperbelt"),
         FText::Format(NSLOCTEXT("Hyperbelt", "BeltInfo",
                                 "Transports up to {0} resources per minute. Used to move resources between buildings.\n"
                                 "Speed is set under Mods > Hyperbelt."), Rate)},
        {TEXT("/Hyperbelt/Build_Hyperlift.Build_Hyperlift_C"),
         TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorLiftMk6/Desc_ConveyorLiftMk6.Desc_ConveyorLiftMk6_C"),
         GetMutableDefault<UHyperbeltLiftDescriptor>(), NSLOCTEXT("Hyperbelt", "LiftName", "Hyperlift"),
         FText::Format(NSLOCTEXT("Hyperbelt", "LiftInfo",
                                 "Transports up to {0} resources per minute. Used to move resources between floors.\n"
                                 "Speed is set under Mods > Hyperbelt."), Rate)},
    };
    for (const FPart &Part : Parts)
    {
        UClass *Buildable = LoadClass<AFGBuildableConveyorBase>(nullptr, Part.Buildable);
        UClass *Vanilla = LoadClass<UFGItemDescriptor>(nullptr, Part.VanillaDescriptor);
        if (!Buildable || !SpeedProperty)
        {
            UE_LOG(LogHyperbelt, Error, TEXT("Could not load %s; that part of Hyperbelt will not be buildable"), Part.Buildable);
            continue;
        }
        // Keep the class loaded: an unreferenced Blueprint class is garbage collected between
        // worlds and would come back with its vanilla speed.
        Buildable->AddToRoot();
        UObject *Defaults = Buildable->GetDefaultObject();
        SpeedProperty->SetPropertyValue_InContainer(Defaults, Speed);
        SetText(Defaults, TEXT("mDisplayName"), Part.Name);
        SetText(Defaults, TEXT("mDescription"), Part.Description);
        Part.Descriptor->Setup(Buildable, Vanilla ? Vanilla->GetDefaultObject() : nullptr, Part.Name, Part.Description);
    }

    UFGFactoryTickSettings *Tick = GetMutableDefault<UFGFactoryTickSettings>();
    static const float VanillaMaxDelta = Tick->mMaxFactoryDeltaTime;
    static const int32 VanillaMaxSubsteps = Tick->mMaxSubsteps;
    // One tick per item, plus 10% so a slightly long tick does not cost throughput.
    const float WantedHz = FMath::Min(PerMinute / 60.f * 1.1f, TickLimit);
    if (bFastTick && 1.f / WantedHz < VanillaMaxDelta)
    {
        Tick->mMaxFactoryDeltaTime = 1.f / WantedHz;
        // Enough sub-steps to hold the rate down to 15 fps; below that the game clamps the delta.
        Tick->mMaxSubsteps = FMath::Clamp(FMath::CeilToInt32(WantedHz / 15.f), VanillaMaxSubsteps, 256);
    }
    else
    {
        Tick->mMaxFactoryDeltaTime = VanillaMaxDelta;
        Tick->mMaxSubsteps = VanillaMaxSubsteps;
    }
    UE_LOG(LogHyperbelt, Display,
           TEXT("Speed %.0f items/min (%.0f cm/s). Factory tick: game default %.5f s x%d, now %.5f s x%d (fast tick %s, limit %.0f Hz)"),
           PerMinute, Speed, VanillaMaxDelta, VanillaMaxSubsteps, Tick->mMaxFactoryDeltaTime, Tick->mMaxSubsteps,
           bFastTick ? TEXT("on") : TEXT("off"), TickLimit);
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
}
