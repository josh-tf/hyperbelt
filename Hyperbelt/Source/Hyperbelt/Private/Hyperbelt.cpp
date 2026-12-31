// Hyperbelt: six tiers of belt and lift whose speeds are settings, and the Flux, whose speed is typed into each run.
//
// Why it works (research/feasibility.md for the tests, research/belt-only-ticks.md for the design):
//  - The game's conveyor chain loses items once an item moves more than one slot (120 cm) per tick, and the
//    building at a belt's end takes at most one item per tick. So fast belts need more, smaller ticks.
//  - Only the fast belts and the buildings at their ends get them: on the server, fast chains skip the
//    game's factory tick and run right after it in small rounds (the fast pass). The rest of the factory
//    keeps the game's own tick rate.
#include "Hyperbelt.h"
#include "HyperCosts.h"

#include "Buildables/FGBuildableAttachmentMerger.h"
#include "Buildables/FGBuildableConveyorAttachment.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Buildables/FGBuildableConveyorBase.h"
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "FGHUD.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "SessionSettings/SessionSettingsManager.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UObjectArray.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "FGCharacterPlayer.h"
#include "FGPlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Subsystem/SubsystemActorManager.h"
#include "UI/FGGameUI.h"
#include "Buildables/FGBuildableFactory.h"
#include "Buildables/FGBuildableConveyorLift.h"
#include "Buildables/FGBuildableMergerPriority.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "Engine/GameInstance.h"
#include "Configuration/ConfigManager.h"
#include "Configuration/Properties/ConfigPropertyBool.h"
#include "Configuration/Properties/ConfigPropertySection.h"
#include "Configuration/Properties/WidgetExtension/CP_Section.h"
#include "Brushes/SlateImageBrush.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGBlueprintSubsystem.h"
#include "FGBuildableSubsystem.h"
#include "FGConveyorItem.h"
#include "FGInputLibrary.h"
#include "FGBuildEffectActor.h"
#include "FGConveyorChainActor.h"
#include "FGFactoryConnectionComponent.h"
#include "FGFactoryTickSettings.h"
#include "FGResearchTree.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Internationalization/StringTableRegistry.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "Hologram/FGConveyorLiftHologram.h"
#include "SessionSettings/SessionSetting.h"
#include "Settings/FGUserSetting.h"
#include "Settings/FGUserSettingApplyType.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include <atomic>
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#elif PLATFORM_LINUX
#include <dlfcn.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogHyperbelt, Log, All);
// Text that make-assets.py puts in assets. Python can only give an asset fixed English or a string table entry,
// so it names these, and they are translated with the rest.
class FHyperbeltModule : public FDefaultGameModuleImpl
{
    virtual void StartupModule() override
    {
        LOCTABLE_NEW("Hyperbelt", "Hyperbelt");
        LOCTABLE_SETSTRING("Hyperbelt", "ResearchTree", "Hyperbelt");
        LOCTABLE_SETSTRING("Hyperbelt", "ResearchTreeBefore", "Conveyor belts and lifts far faster than Mk.6.");
        LOCTABLE_SETSTRING("Hyperbelt", "ResearchTreeAfter", "Conveyor belts and lifts far faster than Mk.6. Speeds are set per save under Mod Savegame Settings in the pause menu.");
    }
    virtual void ShutdownModule() override { FStringTableRegistry::Get().UnregisterStringTable("Hyperbelt"); }
};
IMPLEMENT_MODULE(FHyperbeltModule, Hyperbelt)

// Friend of AFGConveyorLiftHologram (Config/AccessTransformers.ini): its height cap is a private, non-reflected field.
class FHyperliftHeight
{
public:
    static void SetMaximum(AFGConveyorLiftHologram *Hologram, float Height) { Hologram->mMaximumHeight = Height; }
};

// Friend of AFGBuildEffectActor (Config/AccessTransformers.ini): the step that picks a part's build effect materials is private.
// For a material with swap data of its own, which ours need (GiveMaterialsBuildEffects), the game sets the bare vanilla
// effect material, so ours materialised in the vanilla look and then changed. This gives each mesh its own instance of
// that effect material with our colours and textures on it, as the game does itself when the swap data is inherited.
class FHyperbeltBuildEffect
{
public:
    static void Hook()
    {
        SUBSCRIBE_METHOD(AFGBuildEffectActor::ResolveMaterial, [](auto &Scope, AFGBuildEffectActor *Effect, UMeshComponent *Mesh,
                                                                  const TArray<UMaterialInterface *> &Overrides) {
            const TArray<UMaterialInterface *> Before = Mesh ? Mesh->GetMaterials() : TArray<UMaterialInterface *>();
            Scope(Effect, Mesh, Overrides);
            for (int32 Slot = 0; Slot < Before.Num(); ++Slot)
            {
                auto *Ours = Cast<UMaterialInstance>(Before[Slot]);
                const auto *Swap = Ours && Ours->GetPathName().StartsWith(TEXT("/Hyperbelt/")) ? Ours->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>() : nullptr;
                if (!Swap || !Swap->mBuildEffect)
                    continue;
                UMaterialInstanceDynamic *Material = UMaterialInstanceDynamic::Create(Swap->mBuildEffect, Effect);
                Material->CopyParameterOverrides(Ours);
                Mesh->SetMaterial(Slot, Material);
            }
        });
    }
};

namespace
{
constexpr int32 Tiers = 6;
// The tiers, then the Flux (assets numbered Mk7): each run of Flux belts carries the speed typed into it.
constexpr int32 Kinds = Tiers + 1;
// Session setting ids: the values are stored in each save.
FString SpeedKey(int32 Tier) { return FString::Printf(TEXT("Hyperbelt.SpeedMk%d"), Tier + 1); }
const TCHAR *const KeepKey = TEXT("Hyperbelt.KeepPlacedSpeed");
// Mk.1 is "vanilla plus": twice a vanilla Mk.6, slow enough to need no extra factory ticks above 45 fps.
// Mk.1 to Mk.3 keep their 0.9 defaults: a save that never moved a slider stores no value and takes these.
constexpr float DefaultSpeeds[Tiers] = {2400.f, 10000.f, 30000.f, 60000.f, 90000.f, 120000.f};
constexpr float MinSpeed = 1200.f, MaxSpeed = 120000.f, FluxMaxSpeed = 240000.f; // the Flux goes past the tiers' sliders
// This save's settings, as last applied.
const TCHAR *const CostsKey = TEXT("Hyperbelt.Costs"); // session setting: HyperCosts.h
float CurrentSpeeds[Tiers] = {2400.f, 10000.f, 30000.f, 60000.f, 90000.f, 120000.f};
bool bKeepPlaced = false;
// Most per-belt speeds sent to clients: the engine refuses to replicate an array past 2,048 elements.
constexpr int32 MaxShown = 2000;
// Every Hyperbelt and Hyperlift class, to its kind (0 = Mk.1 .. Tiers = Flux).
TMap<const UClass *, int32> HyperClasses;
bool IsFlux(const UClass *Class)
{
    const int32 *Kind = HyperClasses.Find(Class);
    return Kind && *Kind == Tiers;
}
// One item per ITEM_SPACING (120 cm), so items/min * 120 / 60 = cm/s.
float ToSpeed(float PerMinute, float Max = MaxSpeed)
{
    return FMath::Clamp(FMath::RoundToFloat(PerMinute / 100.f) * 100.f, MinSpeed, Max) * AFGBuildableConveyorBase::ITEM_SPACING / 60.f;
}
float ToPerMinute(float Speed) { return Speed / AFGBuildableConveyorBase::ITEM_SPACING * 60.f; }
// A typed speed, unset if the text isn't one. A dot or comma with exactly three digits after it is a thousands separator, as those
// differ by language; one other is the decimal point.
TOptional<double> ParseRate(const FString &Text)
{
    FString Kept, Number;
    for (const TCHAR Char : Text)
        if (!FChar::IsWhitespace(Char) && !FString(TEXT("\u00A0\u2007\u2009\u202F'\u2019")).Contains(FString::Chr(Char)))
            Kept.AppendChar(Char);
    const auto Digit = [&Kept](int32 At) { return At < Kept.Len() && Kept[At] >= '0' && Kept[At] <= '9'; };
    const auto Separator = [&Kept](int32 At) { return At < Kept.Len() && (Kept[At] == '.' || Kept[At] == ','); };
    bool bDigits = false, bPoint = false;
    for (int32 At = 0; At < Kept.Len(); ++At)
    {
        if (Digit(At))
        {
            Number.AppendChar(Kept[At]);
            bDigits = true;
        }
        else if (!Separator(At))
            return {};
        else if (!(Digit(At + 1) && Digit(At + 2) && Digit(At + 3) && (At + 4 == Kept.Len() || Separator(At + 4))))
        {
            if (bPoint)
                return {};
            Number.AppendChar('.');
            bPoint = true;
        }
    }
    return bDigits ? TOptional<double>(FMath::RoundToDouble(FCString::Atod(*Number))) : TOptional<double>();
}
float ClassSpeed(const AFGBuildableConveyorBase *Belt) { return Belt->GetClass()->GetDefaultObject<AFGBuildableConveyorBase>()->GetSpeed(); }
// The Flux belt or lift joined to a belt's end, if any.
AFGBuildableConveyorBase *JoinedFlux(const UFGFactoryConnectionComponent *End)
{
    const UFGFactoryConnectionComponent *Other = End ? End->GetConnection() : nullptr;
    auto *Next = Other ? Cast<AFGBuildableConveyorBase>(Other->GetOuterBuildable()) : nullptr;
    return Next && IsFlux(Next->GetClass()) ? Next : nullptr;
}
FText KindName(bool bLift, int32 Kind)
{
    const FText Part = bLift ? NSLOCTEXT("Hyperbelt", "Lift", "Hyperlift") : NSLOCTEXT("Hyperbelt", "Belt", "Hyperbelt");
    return Kind < Tiers ? FText::Format(NSLOCTEXT("Hyperbelt", "TierName", "{0} Mk.{1}"), Part, Kind + 1)
                        : FText::Format(NSLOCTEXT("Hyperbelt", "FluxName", "{0} Flux"), Part);
}
void ApplySpeeds(const float (&PerMinute)[Tiers]);
// Fastest vanilla belt (Mk.6), cm/s. Chains at or below this are left exactly as the game runs them.
constexpr float VanillaMaxSpeed = 2400.f;
// Furthest an item may move per chain sub-step, cm. Loss was measured somewhere between 69 and 137.
constexpr float MaxStepDistance = 100.f;

float SettingValue(const FVariant &Value, const FString &Key, float Default)
{
    switch (Value.GetType())
    {
    case EVariantTypes::Float: return Value.GetValue<float>();
    case EVariantTypes::Double: return float(Value.GetValue<double>());
    case EVariantTypes::Int32: return float(Value.GetValue<int32>());
    case EVariantTypes::Bool: return Value.GetValue<bool>() ? 1.f : 0.f;
    default: UE_LOG(LogHyperbelt, Warning, TEXT("%s has an unexpected value type; using the default"), *Key);
    }
    return Default;
}

// A setting from the game mode's options, where SML keeps the save's session settings
// ("?SessionSettings=Id=Value,Id=Value"). Missing (older saves, main menu) means the default.
float SettingFromOptions(const FString &Options, const FString &Key, float Default)
{
    const FString Prefix = Key + TEXT("=");
    TArray<FString> Entries;
    UGameplayStatics::ParseOption(Options, USessionSettingsManager::SessionSettingsOption).ParseIntoArray(Entries, TEXT(","));
    for (const FString &Entry : Entries)
        if (Entry.StartsWith(Prefix))
            return SettingValue(USessionSettingsManager::StringToVariant(Entry.RightChop(Prefix.Len())), Key, Default);
    return Default;
}

// Gives each Hyperlift class its own parts list: a copy of the Mk.6's with that tier's bottom housing, tube section and
// top housing (scripts/make-lift.py: the Mk.6's own parts with the tier's lights), so the lift and its build preview show the tier's model.
void GiveLiftsTheirParts()
{
    const auto *PartsProperty = FindFProperty<FObjectProperty>(AFGBuildableConveyorLift::StaticClass(), TEXT("mConveyorLiftSparesDataCDO"));
    for (int32 Tier = 1; Tier <= Kinds; ++Tier)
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

// The build effect copies only the parameters an instance sets itself (CopyParameterOverrides), not those it inherits, so
// without its parent's ours lost its normal map and settings while it materialised. Read from the game's own parent at
// runtime: the copies in the modding project are older, and their spline offsets stop pipes and belts bending.
// Each value is the one the instance already inherits, so its normal look does not change.
template <typename ValueType>
void AddMissing(TArray<ValueType> &Ours, const TArray<ValueType> &Parents)
{
    for (const ValueType &Value : Parents)
        if (!Ours.ContainsByPredicate([&Value](const ValueType &Own) { return Own.ParameterInfo == Value.ParameterInfo; }))
            Ours.Add(Value);
}

void CopyParentOverrides(UMaterialInterface *Material)
{
    auto *Ours = Cast<UMaterialInstance>(Material);
    const auto *Parent = Ours ? Cast<UMaterialInstance>(Ours->Parent.Get()) : nullptr;
    if (!Parent)
        return;
    AddMissing(Ours->ScalarParameterValues, Parent->ScalarParameterValues);
    AddMissing(Ours->VectorParameterValues, Parent->VectorParameterValues);
    AddMissing(Ours->DoubleVectorParameterValues, Parent->DoubleVectorParameterValues);
    AddMissing(Ours->TextureParameterValues, Parent->TextureParameterValues);
}

// The build effect swaps each material for the one its UFGBuildEffectMaterialSwapAssetData names. Material instances
// don't inherit that from their parent, so without it our belts and lifts play their build effect as a checkerboard.
// Each of ours gets a copy of its vanilla parent's; the belt lights' parent is a master material, so they take the
// Mk.6 belt frame's. The lift's tube and lights are children of the storage shelf's material (scripts/make-assets.py), so
// they take the Mk.6 lift tube's.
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
    UMaterialInterface *LiftTube = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorLiftMk6/Material/MI_ConveyorLiftMid_Mk6.MI_ConveyorLiftMid_Mk6"));
    for (int32 Tier = 1; Tier <= Kinds; ++Tier)
        for (const TCHAR *Name : {TEXT("HyperbeltFrame"), TEXT("HyperbeltStrip"), TEXT("Hyperbelt"), TEXT("Hyperlift"),
                                  TEXT("HyperliftMid"), TEXT("HyperliftHousing")})
        {
            const FString Path = FString::Printf(TEXT("/Hyperbelt/MI_%sMk%d.MI_%sMk%d"), Name, Tier, Name, Tier);
            UMaterialInterface *Material = LoadObject<UMaterialInterface>(nullptr, *Path);
            if (!Material || Material->GetAssetUserData<UFGBuildEffectMaterialSwapAssetData>())
                continue;
            UFGBuildEffectMaterialSwapAssetData *Swap =
                SwapOf(FCString::Strcmp(Name, TEXT("Hyperlift")) == 0 || FCString::Strcmp(Name, TEXT("HyperliftMid")) == 0 ? LiftTube : Material);
            if (!Swap)
                Swap = SwapOf(BeltFrame);
            if (!Swap)
            {
                UE_LOG(LogHyperbelt, Warning, TEXT("%s has no build effect to copy"), *Path);
                continue;
            }
            CopyParentOverrides(Material);
            Material->AddToRoot();
            Material->AddAssetUserData(DuplicateObject(Swap, Material));
        }
}

void CopyProperty(UClass *Owner, const TCHAR *Name, const UObject *From, UObject *To)
{
    if (const FProperty *Property = Owner->FindPropertyByName(Name))
        Property->CopyCompleteValue_InContainer(To, From);
}

// A buildable's sparse data names its build effect (the belts' own starts at once). It is private to the vanilla package,
// so our cooked Blueprints lose it and the game plays its default effect, which waits about 3 s before a belt appears.
void GiveBuildEffect(UClass *Buildable)
{
    UObject *Defaults = Buildable->GetDefaultObject();
    const UObject *Vanilla = Buildable->GetSuperClass()->GetDefaultObject();
    // The vanilla lift has none either.
    if (CastChecked<AFGBuildable>(Defaults)->GetBuildableSparseData() || !CastChecked<AFGBuildable>(Vanilla)->GetBuildableSparseData())
        return;
    CopyProperty(AFGBuildable::StaticClass(), TEXT("mBuildableSparseDataCDO"), Vanilla, Defaults);
    // New belts copy only the properties on a list made when the class loaded, while this one was still empty.
    if (auto *Blueprint = Cast<UBlueprintGeneratedClass>(Buildable))
        Blueprint->UpdateCustomPropertyListForPostConstruction();
}

void SetText(UObject *Object, const TCHAR *Name, const FText &Value)
{
    if (const auto *Property = FindFProperty<FTextProperty>(Object->GetClass(), Name))
        Property->SetPropertyValue_InContainer(Object, Value);
}

// Fastest Hyperbelt chain (cm/s) that ticked since the world module last looked.
std::atomic<float> FastestSeen{0.f};

// Debugging a player's frame rate, from the game console (open it with the ` key):
//   Hyperbelt.Stats 1            logs what Hyperbelt costs this machine every 10 s (LogHyperbelt in FactoryGame.log)
//   Hyperbelt.ClientMaxSteps N   most belt steps a joined player's machine runs per belt chain per frame (default 256).
//                                Lower saves frame rate; items on fast belts may then jump or flicker until the host's
//                                next update corrects them. Display only: the host still moves every item.
int32 StatsEnabled = 0;
FAutoConsoleVariableRef StatsVariable(TEXT("Hyperbelt.Stats"), StatsEnabled, TEXT("1: log what Hyperbelt costs this machine every 10 s."));
int32 ClientMaxSteps = 256;
FAutoConsoleVariableRef ClientMaxStepsVariable(TEXT("Hyperbelt.ClientMaxSteps"), ClientMaxSteps,
                                               TEXT("Most belt steps a joined player's machine runs per chain per frame (256). Display only."));
// Joined players' belt work since the last stats line; chains tick on worker threads.
std::atomic<int64> ClientChains{0}, ClientSteps{0}, ClientIdleSkipped{0};
std::atomic<uint64> ClientCycles{0};
bool LogClientStats(float)
{
    static double LastLog = FPlatformTime::Seconds();
    static uint64 LastFrame = GFrameCounter;
    const double Now = FPlatformTime::Seconds();
    const uint64 Frames = FMath::Max<uint64>(GFrameCounter - LastFrame, 1);
    const int64 Chains = ClientChains.exchange(0), Steps = ClientSteps.exchange(0), Skipped = ClientIdleSkipped.exchange(0);
    const uint64 Cycles = ClientCycles.exchange(0);
    if (StatsEnabled)
        UE_LOG(LogHyperbelt, Display,
               TEXT("Stats, last %.0f s at %.0f fps: as a joined player, %.1f fast belt chains, %.1f steps and %.1f idle steps skipped per frame, "
                    "%.3f ms of belt work per frame (all threads); step cap %d. Fast pass (host): see its own line every minute."),
               Now - LastLog, Frames / (Now - LastLog), double(Chains) / Frames, double(Steps) / Frames, double(Skipped) / Frames,
               FPlatformTime::ToMilliseconds64(Cycles) / Frames, ClientMaxSteps);
    LastLog = Now;
    LastFrame = GFrameCounter;
    return true;
}

// A belt's speed lives on the belt and, copied, on its segments of the chain that moves its items. This sets the
// belt's; UpdateChains then copies it to the segments of every chain touched, once per chain however many of its
// belts changed (a save's worth of belts used to scan its chain once per belt). Game thread only.
TSet<AFGConveyorChainActor *> TouchedChains;
void SetBeltSpeed(AFGBuildableConveyorBase *Belt, float Speed)
{
    static const FFloatProperty *Property = FindFProperty<FFloatProperty>(AFGBuildableConveyorBase::StaticClass(), TEXT("mSpeed"));
    if (!Property)
        return;
    Property->SetPropertyValue_InContainer(Belt, Speed);
    if (AFGConveyorChainActor *Chain = Belt->GetConveyorChainActor())
        TouchedChains.Add(Chain);
}
// The game builds a chain whose belts share one speed to run as such (HasVariableSpeedBelts false). If a speed change
// gives it several, the server has the game rebuild it from its belts, the same rebuild a belt built onto a chain gets,
// which moves its items back to the belts and builds a chain that knows its speeds differ.
// Chains to rebuild, done after the factory tick (RebuildChains). Destroying one straight from a build, split or merge
// callback left the game ticking a freed chain in 0.10.0: the game may still be building it or hold it in a tick group.
TSet<TWeakObjectPtr<AFGConveyorChainActor>> RebuildLater;
void UpdateChains(UWorld *)
{
    for (AFGConveyorChainActor *Chain : TouchedChains)
    {
        if (!IsValid(Chain))
            continue;
        float First = -1.f;
        bool bMixed = false;
        for (FConveyorChainSplineSegment &Segment : const_cast<TArray<FConveyorChainSplineSegment> &>(Chain->GetChainSegments()))
        {
            if (IsValid(Segment.ConveyorBase))
                Segment.SetSpeed(Segment.ConveyorBase->GetSpeed());
            bMixed |= First >= 0.f && Segment.Speed != First;
            if (First < 0.f)
                First = Segment.Speed;
        }
        if (bMixed && !Chain->HasVariableSpeedBelts() && Chain->HasAuthority())
            RebuildLater.Add(Chain);
    }
    TouchedChains.Reset();
}

// The speed an unrecorded belt already has of its own, 0 for none: a blueprint keeps it (ApplySpeeds marks mSpeed as saved).
// Blueprint files are shared between players, so it is held to what the speed box allows.
float OwnSpeed(const AFGBuildableConveyorBase *Belt)
{
    const float Speed = Belt->GetSpeed();
    return FMath::IsFinite(Speed) && Speed != ClassSpeed(Belt) ? ToSpeed(ToPerMinute(Speed), FluxMaxSpeed) : 0.f;
}

AHyperbeltSubsystem *SpeedStore(const UObject *Context)
{
    UWorld *World = Context ? Context->GetWorld() : nullptr;
    USubsystemActorManager *Manager = World ? World->GetSubsystem<USubsystemActorManager>() : nullptr;
    return Manager ? Manager->GetSubsystemActor<AHyperbeltSubsystem>() : nullptr;
}

float ChainSpeed(AFGConveyorChainActor *Chain)
{
    // Called for every chain, vanilla ones too, on every sub-step: a chain whose belts share one speed needs one look.
    if (!Chain->HasVariableSpeedBelts() && Chain->GetChainSegments().Num())
        return Chain->GetChainSegments()[0].Speed;
    float Speed = 0.f;
    for (const FConveyorChainSplineSegment &Segment : Chain->GetChainSegments())
        Speed = FMath::Max(Speed, Segment.Speed);
    return Speed;
}

// What changes on a chain when anything happens on it: an item entering (tail), leaving (lead), or the front moving.
struct FChainState
{
    int32 Lead = INDEX_NONE, Tail = INDEX_NONE;
    float Front = 0.f, Back = 0.f; // Back: the last item's offset, so items still closing up on a stopped front count as moving
    bool operator==(const FChainState &) const = default;
};
FChainState StateOf(AFGConveyorChainActor *Chain)
{
    static const FIntProperty *LeadProperty = FindFProperty<FIntProperty>(AFGConveyorChainActor::StaticClass(), TEXT("mLeadItemIndex"));
    static const FIntProperty *TailProperty = FindFProperty<FIntProperty>(AFGConveyorChainActor::StaticClass(), TEXT("mTailItemIndex"));
    FChainState State;
    if (!LeadProperty || !TailProperty)
        return {INDEX_NONE, INDEX_NONE, -1.f}; // never matches a real state, so nothing is ever skipped
    State.Lead = LeadProperty->GetPropertyValue_InContainer(Chain);
    State.Tail = TailProperty->GetPropertyValue_InContainer(Chain);
    if (State.Lead != INDEX_NONE)
        if (const FConveyorBeltItem *Item = Chain->GetItemForIndex(State.Lead))
            State.Front = Item->Offset;
    if (State.Tail != INDEX_NONE)
        if (const FConveyorBeltItem *Item = Chain->GetItemForIndex(State.Tail))
            State.Back = Item->Offset;
    return State;
}

// The fast pass (research/belt-only-ticks.md). On the server, fast chains skip the game's factory tick and are ticked
// right after it instead, in K small rounds, each followed by the buildings at their ends taking one item. The
// rest of the factory keeps the game's own tick rate, so the cost follows the number of fast belts, not factory size.
// Fast chains the game tried to tick this frame, once per sub-step. Chains tick on worker threads, so each thread
// keeps its own list (a shared lock was 5% of a stressed server's time); the fast pass reads them all once the
// game's parallel tick is done. The lock only guards the list of lists.
// ponytail: a list's memory stays with its thread for good; the game's worker threads live as long as the game.
FCriticalSection PendingLock;
TArray<TArray<AFGConveyorChainActor *> *> PendingLists;
thread_local TArray<AFGConveyorChainActor *> *PendingHere = nullptr;
thread_local bool bInFastPass = false;
// The game's sub-step counters, which the chain tick reads (first sub-step, last sub-step). Exported by the game but
// private, so found by name. Null if not found: the pass still works, chain upkeep just runs every round.
uint8 *CurrentSubStep = nullptr, *CurrentSubStepMax = nullptr;
// Stats for the log, server only.
int32 PassChains = 0, PassSinks = 0, PassRounds = 0, PassTicks = 0, Skipped = 0;
uint64 PassCycles = 0, StepCycles = 0; // all of the pass, and the part spent in the game's own ticks
uint32 PassFrames = 0;
// Belt time a capped frame could not step (seconds), made up by later frames' spare rounds. Game thread only.
float Carry = 0.f;
// A 240,000/min Flux needs 160 rounds a frame on a 30 Hz dedicated server; 256 covers that down to about 19 fps.
constexpr int32 MaxRounds = 256;
// The most time the pass may take in one frame. A factory with thousands of busy fast belts needed 800,000 steps a frame, 0.4 s on
// the game thread: 1 to 3 fps, with the belts far behind anyway. Past this the belts with the most steps get fewer, so the fastest
// slow down first, and nothing is lost: no item moves further per step.
double MaxPassMs = 25.0; // not constexpr: the self-test sets it to 0
// What a step has cost lately (ms); the first frame's is a guess.
double StepMs = 0.0005;
int32 PassCapped = 0; // frames the limit held back, for the log
constexpr float MaxCarry = 0.5f; // ponytail: past half a second behind (fps stuck below the cap), belts deliver less

// Lets the pass call a building's input pull, which the game keeps protected. Adds nothing to the base class.
struct FFactoryInput : AFGBuildableFactory
{
    void Collect()
    {
        // The gate the game's own Factory_Tick has before the same call: standby, or no power for a building that runs on it. Factory_HasPower
        // alone is false for storage and anything else that needs none.
        if (IsProductionPaused() || (RunsOnPower() && !Factory_HasPower()))
            return;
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
    // The game's own call goes ahead untouched for vanilla speeds, and on the server for any chain that moves less
    // than a step this frame (a Mk.1 above about 48 fps): the game's parallel tick moves it, and the buildings on its
    // ends take what arrives in their own tick, at most one item a step either way.
    if (Speed <= VanillaMaxSpeed || (Chain->HasAuthority() && !bInFastPass && Speed * DeltaTime <= MaxStepDistance))
        return;
    if (Chain->HasAuthority() && !bInFastPass)
    {
        // Leave it to the fast pass.
        if (!PendingHere)
        {
            PendingHere = new TArray<AFGConveyorChainActor *>;
            FScopeLock Lock(&PendingLock);
            PendingLists.Add(PendingHere);
        }
        PendingHere->Add(Chain);
        Scope.Cancel();
        return;
    }
    // Clients (moving items for display) and the fast pass at very low fps: never move an item more than
    // MaxStepDistance per call, which is where the game's chain starts losing items.
    const bool bClient = !Chain->HasAuthority();
    const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Speed * DeltaTime / MaxStepDistance), 1, bClient ? FMath::Max(ClientMaxSteps, 1) : MaxRounds);
    if (Steps == 1)
        return;
    const uint64 Start = bClient ? FPlatformTime::Cycles64() : 0;
    // Calling the scope runs the game's original tick and marks it done, so it is not run again.
    // On a client, an idle chain (empty, or backed up: nothing entered, left or moved at the front in the first step) skips
    // its other steps, as the server's fast pass does. Every chain in view paid them all before, 40 a frame for a
    // 120,000/min belt at 60 fps, which cost players joining a server most of their frame rate.
    const FChainState Before = bClient ? StateOf(Chain) : FChainState{};
    Scope(Chain, DeltaTime / Steps);
    int32 Ran = 1;
    if (!bClient || Before.Front < 0.f || StateOf(Chain) != Before) // Front < 0: the chain's fields were not found, never skip
        for (; Ran < Steps; ++Ran)
            Scope(Chain, DeltaTime / Steps);
    if (bClient)
    {
        ClientChains.fetch_add(1, std::memory_order_relaxed);
        ClientSteps.fetch_add(Ran, std::memory_order_relaxed);
        ClientIdleSkipped.fetch_add(Steps - Ran, std::memory_order_relaxed);
        ClientCycles.fetch_add(FPlatformTime::Cycles64() - Start, std::memory_order_relaxed);
    }
}

// Game thread, after the factory tick and the fast pass, so no chain is mid-tick or queued for the pass.
void RebuildChains(AFGBuildableSubsystem *Buildables, float, ELevelTick)
{
    for (const TWeakObjectPtr<AFGConveyorChainActor> &Weak : RebuildLater)
        if (AFGConveyorChainActor *Chain = Weak.Get(); Chain && Chain->HasActorBegunPlay() && !Chain->HasVariableSpeedBelts())
            Buildables->ForceDestroyChainActor(Chain);
    RebuildLater.Reset();
}

// Runs on the game thread after the game's factory tick, which has finished all its parallel work by then.
void FastPass(AFGBuildableSubsystem *, float DeltaTime, ELevelTick TickType)
{
    // Kept from frame to frame so its memory is reused. Game thread only.
    static TSet<AFGConveyorChainActor *> Pending;
    Pending.Reset();
    {
        FScopeLock Lock(&PendingLock);
        for (TArray<AFGConveyorChainActor *> *List : PendingLists)
        {
            Pending.Append(*List);
            List->Reset();
        }
    }
    if (Pending.IsEmpty() || TickType == LEVELTICK_ViewportsOnly) // the game skips its factory tick for ViewportsOnly too
    {
        Carry = 0.f;
        return;
    }
    const uint64 Start = FPlatformTime::Cycles64();
    // The same clamp the game applies to its own factory tick, so belts stay in step with the machines.
    const UFGFactoryTickSettings *Settings = GetDefault<UFGFactoryTickSettings>();
    DeltaTime = FMath::Min(DeltaTime, Settings->mMaxFactoryDeltaTime * Settings->mMaxSubsteps);

    static const FObjectPropertyBase *StartProperty = FindFProperty<FObjectPropertyBase>(AFGConveyorChainActor::StaticClass(), TEXT("mConnection0"));
    static const FObjectPropertyBase *EndProperty = FindFProperty<FObjectPropertyBase>(AFGConveyorChainActor::StaticClass(), TEXT("mConnection1"));
    // What a chain's start or end is joined to.
    const auto Beyond = [](const FObjectPropertyBase *Property, const AFGConveyorChainActor *Chain) -> AFGBuildable * {
        const auto *Own = Property ? Cast<UFGFactoryConnectionComponent>(Property->GetObjectPropertyValue_InContainer(Chain)) : nullptr;
        const UFGFactoryConnectionComponent *Other = Own ? Own->GetConnection() : nullptr;
        return Other ? Other->GetOuterBuildable() : nullptr;
    };
    const auto MergerOrNull = [](AFGBuildable *B) { return B && (B->IsA<AFGBuildableAttachmentMerger>() || B->IsA<AFGBuildableMergerPriority>()) ? B : nullptr; };
    struct FFast
    {
        AActor *Actor; // a chain, or what takes items off one's end: a machine, storage, splitter or merger
        float Speed;         // cm/s; an end building takes its fastest chain's, a merger all its chains' together
        enum { Chain, Attachment, Factory } Kind;
        int32 Ticks = 0; // steps scheduled this frame
        int32 Full = 0;  // steps it gets this frame when it isn't idle: what its speed needs, or StepCap
        float Time = 0.f; // of one step
        // Idle: nothing on the chain entered, left or moved at the front all last frame (empty, or backed up). It then
        // gets one probe step, in the first round, and only if that step changes something runs its other steps, right
        // away. An end building is idle while every chain feeding it is; it then steps only with a woken chain.
        bool bIdle = false;
        FChainState Was;
        bool bMoved = false; // it differed from Was after some step this frame, even if it ends the frame looking the same
        int32 Sink = INDEX_NONE;
        // The mergers at a chain's start and end. A merger holds one item, so on its own steps alone it was often still full when the next
        // belt's item came, or empty when the belt after it had room: belts set to just the rate needed lost 3 %. Each also gets a try
        // after every step of a chain on it, which costs next to nothing when it is full.
        AFGBuildable *Mergers[2] = {};
    };
    static TArray<FFast> Fast;
    static TMap<AFGBuildable *, int32> SinkAt; // end building -> its entry in Fast
    // Each fast chain's state at the end of its last fast frame, and whether it had changed. Swapped frame to frame,
    // so chains that stopped being fast drop out.
    static TMap<AFGConveyorChainActor *, TPair<FChainState, bool>> LastStates, NowStates;
    Fast.Reset();
    SinkAt.Reset();
    float Fastest = 0.f;
    for (AFGConveyorChainActor *Chain : Pending)
    {
        const float Speed = ChainSpeed(Chain);
        Fastest = FMath::Max(Fastest, Speed);
        const int32 At = Fast.Add({Chain, Speed, FFast::Chain});
        if (const TPair<FChainState, bool> *Seen = LastStates.Find(Chain))
        {
            Fast[At].Was = Seen->Key;
            Fast[At].bIdle = Seen->Value;
        }
        AFGBuildable *Sink = Beyond(EndProperty, Chain);
        Fast[At].Mergers[0] = MergerOrNull(Beyond(StartProperty, Chain));
        Fast[At].Mergers[1] = MergerOrNull(Sink);
        // A belt at the end is another chain, which pulls for itself when it ticks.
        if (!Sink || Sink->IsA<AFGBuildableConveyorBase>())
            continue;
        if (const int32 *SinkEntry = SinkAt.Find(Sink))
        {
            // A merger passes one item a step whichever belt it came from, so it needs its inputs' steps added up: at its fastest
            // input's, two 90,000 belts merged came out at 111,000. A machine takes from every belt each step.
            float &Into = Fast[*SinkEntry].Speed;
            Into = Fast[*SinkEntry].Kind == FFast::Attachment ? Into + Speed : FMath::Max(Into, Speed);
            Fast[*SinkEntry].bIdle &= Fast[At].bIdle;
            Fast[At].Sink = *SinkEntry;
        }
        else if (Sink->IsA<AFGBuildableConveyorAttachment>() || Sink->IsA<AFGBuildableFactory>())
        {
            Fast[At].Sink = Fast.Add({Sink, Speed, Sink->IsA<AFGBuildableConveyorAttachment>() ? FFast::Attachment : FFast::Factory});
            Fast[Fast[At].Sink].bIdle = Fast[At].bIdle;
            SinkAt.Add(Sink, Fast[At].Sink);
        }
    }
    float Seen = FastestSeen.load(std::memory_order_relaxed);
    while (Fastest > Seen && !FastestSeen.compare_exchange_weak(Seen, Fastest, std::memory_order_relaxed)) {}

    // At most MaxRounds rounds of at most MaxStepDistance each. A frame that needs more (a 240k Flux below about
    // 19 fps, a hitch) steps what it can and carries the rest, so throughput averages out at the setting.
    const float Budget = DeltaTime + Carry;
    const int32 Rounds = FMath::Clamp(FMath::CeilToInt32(Fastest * Budget / MaxStepDistance), 1, MaxRounds);
    const float Simulated = FMath::Min(Budget, Rounds * MaxStepDistance / FMath::Max(Fastest, 1.f));
    Carry = FMath::Min(Budget - Simulated, MaxCarry);
    // Each chain and end building only gets the steps its own speed needs, spread evenly over the rounds, so a
    // 10,000 belt next to a 240,000 Flux steps 7 times a frame, not 160. Same time step for all of a chain's steps.
    int32 Ticks = 0, Needed = 0;
    static TArray<int32> Wants; // how many entries that aren't idle need this many steps
    Wants.Reset();
    Wants.SetNumZeroed(Rounds + 1);
    for (FFast &Entry : Fast)
    {
        Needed += Entry.Full = FMath::Clamp(FMath::CeilToInt32(Entry.Speed * Simulated / MaxStepDistance), 1, Rounds);
        Entry.Time = Simulated / Entry.Full;
        ++Wants[Entry.bIdle ? 0 : Entry.Full];
    }
    // The most steps an entry may have for all of them to fit in MaxPassMs: raised one at a time while there is room.
    const double Room = MaxPassMs / StepMs;
    int32 StepCap = 0;
    int64 Planned = 0;
    for (int32 Above = Fast.Num() - Wants[0]; StepCap < Rounds && Above > 0 && (StepCap == 0 || Planned + Above <= Room); Above -= Wants[StepCap])
    {
        Planned += Above;
        ++StepCap;
    }
    StepCap = FMath::Max(StepCap, 1);
    bool bCapped = false;
    for (FFast &Entry : Fast)
    {
        bCapped |= !Entry.bIdle && Entry.Full > StepCap;
        Entry.Full = FMath::Min(Entry.Full, StepCap); // an idle one too: it may wake
        Ticks += Entry.Ticks = !Entry.bIdle ? Entry.Full : Entry.Kind == FFast::Chain ? 1 : 0;
    }
    if (bCapped)
    {
        ++PassCapped;
        Carry = 0.f; // there is no spare time to make it up in
    }
    // Step k of an entry with N steps falls in round ceil((k + 1) * Rounds / N) - 1. Bucketed by round in entry order
    // (a counting sort), so a round costs only the steps due in it, and a building still steps right after the chain
    // that feeds it. Rounds x entries before: 300,000 checks a frame for 2,000 belts beside a 240,000 Flux.
    static TArray<int32> RoundStart, Fill;
    static TArray<TPair<int32, int32>> Due; // entry, its step
    const auto RoundOf = [Rounds](const FFast &Entry, int32 Step) { return Entry.bIdle ? 0 : ((Step + 1) * Rounds + Entry.Ticks - 1) / Entry.Ticks - 1; };
    RoundStart.Reset();
    RoundStart.SetNumZeroed(Rounds + 1);
    for (const FFast &Entry : Fast)
        for (int32 Step = 0; Step < Entry.Ticks; ++Step)
            ++RoundStart[RoundOf(Entry, Step) + 1];
    for (int32 Round = 1; Round <= Rounds; ++Round)
        RoundStart[Round] += RoundStart[Round - 1]; // RoundStart[r] is where round r's steps start
    Fill = RoundStart;
    Due.SetNumUninitialized(Ticks);
    for (int32 At = 0; At < Fast.Num(); ++At)
        for (int32 Step = 0; Step < Fast[At].Ticks; ++Step)
            Due[Fill[RoundOf(Fast[At], Step)]++] = {At, Step};
    const uint8 SavedStep = CurrentSubStep ? *CurrentSubStep : 0, SavedMax = CurrentSubStepMax ? *CurrentSubStepMax : 0;
    // One step of an entry: what a vanilla sub-step sees, with per-frame upkeep on the entry's first and last step only.
    const auto Run = [](const FFast &Entry, int32 Step) {
        const float Time = Entry.Time;
        if (CurrentSubStep)
        {
            *CurrentSubStep = uint8(FMath::Min(Step, 255));
            *CurrentSubStepMax = uint8(FMath::Min(Entry.Full - 1, 255));
        }
        switch (Entry.Kind)
        {
        // Moves the items and pulls from whatever feeds the chain, all in the game's own code.
        case FFast::Chain:
            static_cast<AFGConveyorChainActor *>(Entry.Actor)->Factory_Tick(Time);
            for (AFGBuildable *Merger : Entry.Mergers)
                if (IsValid(Merger))
                    Merger->Factory_Tick(0.f); // no time: its own steps count that
            break;
        // The chain only offers the item at its very end, so each building takes one per step.
        case FFast::Attachment: static_cast<AFGBuildable *>(Entry.Actor)->Factory_Tick(Time); break; // splitters and mergers move items in their tick
        case FFast::Factory: static_cast<FFactoryInput *>(static_cast<AFGBuildableFactory *>(Entry.Actor))->Collect(); break; // input only, no production time
        }
    };
    int32 Ran = 0;
    const uint64 StepStart = FPlatformTime::Cycles64();
    bInFastPass = true;
    for (int32 Round = 0; Round < Rounds; ++Round)
        for (int32 Next = RoundStart[Round]; Next < RoundStart[Round + 1]; ++Next)
        {
            FFast &Entry = Fast[Due[Next].Key];
            if (!IsValid(Entry.Actor))
                continue;
            Run(Entry, Due[Next].Value);
            ++Ran;
            if (Entry.Kind == FFast::Chain && !Entry.bMoved)
                Entry.bMoved = StateOf(static_cast<AFGConveyorChainActor *>(Entry.Actor)) != Entry.Was;
            if (!Entry.bIdle || !Entry.bMoved)
                continue;
            // Woken: its other steps now, each followed by an idle end building's, which has no steps of its own.
            const FFast *Sink = Entry.Sink != INDEX_NONE && Fast[Entry.Sink].bIdle && IsValid(Fast[Entry.Sink].Actor) ? &Fast[Entry.Sink] : nullptr;
            for (int32 Step = 0; Step < Entry.Full; ++Step)
            {
                if (Step > 0)
                    Run(Entry, Step);
                if (Sink)
                    Run(*Sink, FMath::Min(Step, Sink->Full - 1));
            }
            Ran += Entry.Full - 1 + (Sink ? Entry.Full : 0);
        }
    bInFastPass = false;
    const uint64 Stepped = FPlatformTime::Cycles64() - StepStart;
    StepCycles += Stepped;
    if (Ran > 0) // eased, so one odd frame doesn't swing the limit
        StepMs = FMath::Clamp(FMath::Lerp(StepMs, FPlatformTime::ToMilliseconds64(Stepped) / Ran, 0.2), 0.00005, 0.05);
    NowStates.Reset();
    for (const FFast &Entry : Fast)
        if (Entry.Kind == FFast::Chain && IsValid(Entry.Actor))
        {
            const FChainState State = StateOf(static_cast<AFGConveyorChainActor *>(Entry.Actor));
            // A chain seen for the first time is never idle: Was holds nothing to compare with. Nor is one that moved during the frame: a
            // short belt after a merger can pass items on and still end every frame empty. Taken for idle, it got all its steps in the
            // first round, before the merger's, and passed one item a frame.
            NowStates.Add(static_cast<AFGConveyorChainActor *>(Entry.Actor), {State, LastStates.Contains(static_cast<AFGConveyorChainActor *>(Entry.Actor)) && !Entry.bMoved && State == Entry.Was});
        }
    Swap(LastStates, NowStates);
    if (CurrentSubStep)
    {
        *CurrentSubStep = SavedStep;
        *CurrentSubStepMax = SavedMax;
    }
    const int32 SinkCount = SinkAt.Num();
    PassTicks += Ran;
    Skipped += FMath::Max(Needed - Ran, 0);
    PassChains += Fast.Num() - SinkCount;
    PassSinks += SinkCount;
    PassRounds += Rounds;
    PassCycles += FPlatformTime::Cycles64() - Start;
    ++PassFrames;
    // Every minute while a fast belt runs: what the fast pass costs, for performance reports.
    static double LastLog = FPlatformTime::Seconds();
    static uint64 LastFrame = GFrameCounter;
    const double Now = FPlatformTime::Seconds();
    if (Now - LastLog < 60.0)
        return;
    const float Seconds = float(Now - LastLog);
    const uint64 Frames = GFrameCounter - LastFrame;
    UE_LOG(LogHyperbelt, Display,
           TEXT("Fast pass, last %.0f s: fastest belt %.0f items/min, %.1f chains, %.1f end buildings, %.1f rounds and %.1f steps per frame (%.1f more skipped as idle); "
                "%.3f ms per frame, %.3f of it in belt and building ticks (%llu frames, %.0f fps); %d frames at the %.0f ms limit"),
           Seconds, FastestSeen.exchange(0.f) / AFGBuildableConveyorBase::ITEM_SPACING * 60.f, float(PassChains) / PassFrames,
           float(PassSinks) / PassFrames, float(PassRounds) / PassFrames, float(PassTicks) / PassFrames, float(Skipped) / PassFrames, FPlatformTime::ToMilliseconds64(PassCycles) / PassFrames, FPlatformTime::ToMilliseconds64(StepCycles) / PassFrames, Frames,
           Frames / Seconds, PassCapped, MaxPassMs);
    LastLog = Now;
    LastFrame = GFrameCounter;
    PassChains = PassSinks = PassRounds = PassTicks = Skipped = PassCapped = 0;
    PassCycles = StepCycles = 0;
    PassFrames = 0;
}
// The belt a use or look-at hook was called for. These functions come from IFGUseableInterface, and the hook lands on
// the small stub the interface's function table points at, which runs before `this` is moved back from the interface
// part of the belt to the belt itself. So the pointer a handler receives is that interface part; a pointer that is
// not a live object is stepped back by the interface's offset. The game's own function still takes the one received.
template <typename T> T *Real(T *Received)
{
    const int32 Index = GUObjectArray.ObjectToIndex(Received); // any number when Received is not an object
    const FUObjectItem *Item = Index >= 0 ? GUObjectArray.IndexToObject(Index) : nullptr;
    if (Item && Item->GetObject() == Received)
        return Received;
    static const PTRINT Offset = [] {
        const AFGBuildableConveyorBase *Sample = GetDefault<AFGBuildableConveyorBelt>();
        return PTRINT(static_cast<const IFGUseableInterface *>(Sample)) - PTRINT(Sample);
    }();
    T *Belt = reinterpret_cast<T *>(PTRINT(Received) - Offset);
    static bool bLogged = false;
    if (!bLogged)
        UE_LOG(LogHyperbelt, Verbose, TEXT("Use hooks receive the interface pointer; stepping back %d bytes"), int32(Offset));
    bLogged = true;
    return Belt;
}

// A Flux is always "usable" (its speed box), so items can't be picked off it by hand. The game's own check never runs
// for one: on a belt it reports "empty" or an item to pick up, and the prompt follows that.
void FluxUseState(TCallScope<void (*)(AFGBuildableConveyorBase *, AFGCharacterPlayer *, const FVector &, UPrimitiveComponent *, FUseState &)> &Scope,
                  AFGBuildableConveyorBase *Received, AFGCharacterPlayer *, const FVector &, UPrimitiveComponent *, FUseState &State)
{
    if (!IsFlux(Real(Received)->GetClass()))
        return;
    Scope.Cancel();
    State.SetUseState(UFGUseState_Valid::StaticClass());
}

void LookAtText(TCallScope<FText (*)(const AFGBuildableConveyorBase *, AFGCharacterPlayer *, const FUseState &)> &Scope,
                const AFGBuildableConveyorBase *Received, AFGCharacterPlayer *By, const FUseState &State)
{
    const AFGBuildableConveyorBase *Self = Real(Received);
    const int32 *Kind = HyperClasses.Find(Self->GetClass());
    if (!Kind)
        return;
    const FText Name = KindName(Self->IsA<AFGBuildableConveyorLift>(), *Kind);
    const FText Rate = FText::AsNumber(FMath::RoundToInt(ToPerMinute(Self->GetSpeed())));
    if (*Kind == Tiers)
    {
        // The game's function has to run first: for an FText return SML copies the result over the caller's storage,
        // which only that function constructs (overriding without it crashed in FText::operator=). Asked as an empty
        // belt, the one state it reads no item data for.
        FUseState Empty;
        Empty.SetUseState(UFGUseState_ConveyorBeltEmpty::StaticClass());
        Scope(Received, By, Empty);
        // The stock building prompt ("Press [E] to configure ..."), with the player's bound Use key drawn in, as Teleport
        // Logistics shows it. The key only lays out at the start of the text, so the speed goes on a line after it.
        const FText Prompt = Self->AFGBuildable::GetLookAtDecription_Implementation(By, State);
        Scope.Override(Prompt.IsEmpty()
                           ? FText::Format(NSLOCTEXT("Hyperbelt", "LookAtFlux", "Set speed: {0}, {1} per minute"), Name, Rate)
                           : FText::Format(NSLOCTEXT("Hyperbelt", "LookAtFluxPrompt", "{0}\n{1} per minute"), Prompt, Rate));
        return;
    }
    // The game's own text when an item is under the crosshair; ours on bare belt.
    if (Scope(Received, By, State).IsEmpty())
        Scope.Override(FText::Format(NSLOCTEXT("Hyperbelt", "LookAt", "{0}: {1} per minute"), Name, Rate));
}

void FluxUse(TCallScope<void (*)(AFGBuildableConveyorBase *, AFGCharacterPlayer *, const FUseState &)> &Scope, AFGBuildableConveyorBase *Received,
             AFGCharacterPlayer *By, const FUseState &State)
{
    AFGBuildableConveyorBase *Self = Real(Received);
    if (!IsFlux(Self->GetClass()))
        return;
    Scope.Cancel();
    // Straight to the HUD, the call the game makes for any building with a window. Not AFGBuildable's own OnUse: in
    // game that opened nothing for a Flux.
    AFGPlayerController *Player = By && By->IsLocallyControlled() ? Cast<AFGPlayerController>(By->GetController()) : nullptr;
    AFGHUD *HUD = Player ? Cast<AFGHUD>(Player->GetHUD()) : nullptr;
    UE_LOG(LogHyperbelt, Verbose, TEXT("Use on %s: %s"), *Self->GetName(), HUD ? TEXT("opening the speed window") : TEXT("no local HUD"));
    if (HUD)
        HUD->OpenInteractUI(UHyperbeltSpeedWidget::StaticClass(), Self);
}
// The shared Hyper build menu tab. Hyperbelt, Hyperpipes and Hyperspawner each define one and each takes the first of
// these that is loaded, so every installed mod lands in the same tab. Keep this list the same in all three mods.
constexpr float HyperTabPriority = 3.5f;  // between Logistics (3) and Organization (4)
const TCHAR *const HyperTabKey = TEXT("HyperTab");
UClass *HyperTab()
{
    for (const TCHAR *Path : {TEXT("/Script/Hyperbelt.HyperbeltHyperCategory"), TEXT("/Script/Hyperpipes.HyperpipesHyperCategory"),
                              TEXT("/Script/Hyperspawner.HyperspawnerHyperCategory")})
        if (UClass *Tab = FindObject<UClass>(nullptr, Path))
            return Tab;
    return UHyperbeltHyperCategory::StaticClass();
}
UConfigPropertyBool *HyperTabSetting(const UGameInstance *Instance)
{
    auto *Manager = Instance ? Instance->GetSubsystem<UConfigManager>() : nullptr;
    auto *Root = Manager ? Manager->GetConfigurationRootSection(FConfigId{TEXT("Hyperbelt"), FString()}) : nullptr;
    auto *Found = Root ? Root->SectionProperties.Find(HyperTabKey) : nullptr;
    return Found ? Cast<UConfigPropertyBool>(*Found) : nullptr;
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
    // Then into Hyperbelt's own section, placed after the vanilla one it was copied from.
    if (Buildable && !mSubCategories.IsEmpty() && mSubCategories[0])
    {
        UClass *Ours = Buildable->IsChildOf<AFGBuildableConveyorLift>() ? UHyperliftSubCategory::StaticClass() : UHyperbeltSubCategory::StaticClass();
        UHyperbeltSubCategory::Follow(Ours, mSubCategories[0]);
        mSubCategories = {Ours};
    }
    InlineCategory = mCategory;
}
void UHyperbeltDescriptor::PlaceInMenu(bool InHyperTab)
{
    if (InlineCategory)
        mCategory = InHyperTab ? HyperTab() : InlineCategory.Get();
}

UHyperbeltSubCategory::UHyperbeltSubCategory()
{
    mDisplayName = NSLOCTEXT("Hyperbelt", "SectionBelts", "Hyperbelts");
}
UHyperliftSubCategory::UHyperliftSubCategory()
{
    mDisplayName = NSLOCTEXT("Hyperbelt", "SectionLifts", "Hyperlifts");
}
void UHyperbeltSubCategory::Follow(UClass *Ours, TSubclassOf<UFGCategory> Vanilla)
{
    // The menu sorts sections by priority, lowest first. A hair above the vanilla section puts ours straight after it.
    // ponytail: assumes no vanilla section sits within 0.01 of another; read the next one's priority if that changes.
    Ours->GetDefaultObject<UHyperbeltSubCategory>()->mMenuPriority = Vanilla.GetDefaultObject()->GetMenuPriorityFromInstance() + 0.01f;
}
void UHyperbeltSubCategory::Place(UClass *Ours, bool InHyperTab, float InTab)
{
    static TMap<UClass *, float> Inline;  // Follow's priority, kept for switching back
    float &Priority = Ours->GetDefaultObject<UHyperbeltSubCategory>()->mMenuPriority;
    float &Kept = Inline.FindOrAdd(Ours, Priority);
    Priority = InHyperTab ? InTab : Kept;
}

UHyperbeltHyperCategory::UHyperbeltHyperCategory()
{
    mDisplayName = NSLOCTEXT("Hyperbelt", "HyperTab", "Hyper");
    mMenuPriority = HyperTabPriority;
    if (auto *Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Hyperbelt/Icons/T_HyperCategory_128.T_HyperCategory_128"), nullptr, LOAD_NoWarn))
        mCategoryIcon = FSlateImageBrush(Texture, FVector2D(128, 128));
}

UHyperbeltConfig::UHyperbeltConfig()
{
    ConfigId = FConfigId{TEXT("Hyperbelt"), FString()};
    DisplayName = NSLOCTEXT("Hyperbelt", "ConfigName", "Hyperbelt");
    Description = NSLOCTEXT("Hyperbelt", "ConfigDescription", "Your own game's preferences; they change nothing for other players.");
    // SML only draws its Blueprint property classes (the native ones draw an empty panel), as Teleport Logistics found.
    static ConstructorHelpers::FClassFinder<UConfigPropertySection> SectionClass(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/BP_ConfigPropertySection"));
    static ConstructorHelpers::FClassFinder<UConfigPropertyBool> BoolClass(TEXT("/SML/Interface/UI/Menu/Mods/ConfigProperties/BP_ConfigPropertyBool"));
    auto *Section = Cast<UConfigPropertySection>(CreateDefaultSubobject(TEXT("RootSection"), UConfigPropertySection::StaticClass(),
                                                                         SectionClass.Succeeded() ? SectionClass.Class.Get() : UConfigPropertySection::StaticClass(), true, false));
    if (auto *Layout = Cast<UCP_Section>(Section))
        Layout->WidgetType = ECP_SectionWidgetType::CPS_Vertical;
    // Owned by the section, not by this: SML copies only what the section owns, and a setting finds its way to SML's save
    // through its owners. As this config's own subobject it changed for the session but was never saved.
    auto *Tab = NewObject<UConfigPropertyBool>(Section, BoolClass.Succeeded() ? BoolClass.Class.Get() : UConfigPropertyBool::StaticClass(),
                                               TEXT("HyperTab"), Section->GetMaskedFlags(RF_PropagateToSubObjects));
    Tab->DisplayName = NSLOCTEXT("Hyperbelt", "HyperTabName", "Show in the Hyper build menu tab");
    Tab->Tooltip = NSLOCTEXT("Hyperbelt", "HyperTabTip",
                             "Off: Hyperbelts and Hyperlifts sit in the Logistics tab, each just after the vanilla belts or lifts.\n\nOn: they "
                             "move to their own Hyper tab, which the other Hyper mods share when installed.");
    Tab->DefaultValue = Tab->Value = false;
    Section->SectionProperties.Add(HyperTabKey, Tab);
    RootSection = Section;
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
void UHyperbeltGameInstanceModule::PlaceInMenu()
{
    const UConfigPropertyBool *Setting = HyperTabSetting(GetGameInstance());
    const bool InTab = Setting && Setting->Value;
    for (TObjectIterator<UClass> It; It; ++It)
        if (It->IsChildOf<UHyperbeltDescriptor>())
            It->GetDefaultObject<UHyperbeltDescriptor>()->PlaceInMenu(InTab);
    // Section order in the Hyper tab: Hyperbelts, Hyperlifts, then Hyperpipes (3) and Hyperspawner's Spawners (4).
    UHyperbeltSubCategory::Place(UHyperbeltSubCategory::StaticClass(), InTab, 1.f);
    UHyperbeltSubCategory::Place(UHyperliftSubCategory::StaticClass(), InTab, 2.f);
    UE_LOG(LogHyperbelt, Display, TEXT("Build menu: %s (tab %s)"), InTab ? TEXT("Hyper tab") : TEXT("inline"), *GetNameSafe(HyperTab()));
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
    RemoteCallObjects.Add(UHyperbeltRemoteCallObject::StaticClass());
    ModConfigurations.Add(UHyperbeltConfig::StaticClass());
}

void UHyperbeltGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Costs go on in this first phase, before ContentLib's recipe and schematic patches (its Blueprint module applies them in
        // this same phase, and SML runs C++ modules first). Any later and ours would overwrite them.
        ApplySpeeds(DefaultSpeeds);
    }
    if (Phase == ELifecyclePhase::INITIALIZATION)
    {
        // One slider per tier under pause menu > Mod Savegame Settings (and on the new game screen); SML stores them in the save.
        // Registered by Super below.
        auto *Keep = NewObject<USMLSessionSetting>(this, TEXT("KeepPlacedSpeed"));
        Keep->StrId = KeepKey;
        Keep->DisplayName = NSLOCTEXT("Hyperbelt", "KeepName", "Belts keep the speed they were placed with");
        Keep->ToolTip = NSLOCTEXT("Hyperbelt", "KeepTip",
                                  "Off: changing a tier's speed changes every belt and lift of that tier.\n\nOn: each belt and lift keeps the "
                                  "speed its tier had when it was built, and a changed speed only applies to ones built afterwards. Belts "
                                  "already built keep the speed they have when this is turned on.");
        Keep->WidgetsToCreate = {FSettingsWidgetLocationDescriptor(UHyperbeltSettingsCategory::StaticClass(),
                                                                   UHyperbeltSettingsCategory::StaticClass(), nullptr, float(Tiers))};
        Keep->ApplyType = UFGUserSettingApplyType::StaticClass();
        Keep->ValueSelector = NewObject<UFGUserSetting_CheckBox>(Keep);
        SessionSettings.Add(Keep);
        SessionSettings.Add(HyperCosts::Create(this, CostsKey, UHyperbeltSettingsCategory::StaticClass(), float(Tiers + 1),
            NSLOCTEXT("Hyperbelt", "CostsName", "Research and build costs"),
            NSLOCTEXT("Hyperbelt", "CostsTip", "What this mod's research and buildings cost in this save. Applies straight away.\n\nStandard: the normal costs.\n\nEarly game: "
                                "parts you can make much sooner.\n\nFree: no parts needed. Research is still done in order.\n\nDismantling gives "
                                "back what a building costs at the time, not what you paid."),
            {NSLOCTEXT("Hyperbelt", "CostsStandard", "Standard"), NSLOCTEXT("Hyperbelt", "CostsEarly", "Early game"), NSLOCTEXT("Hyperbelt", "CostsFree", "Free")}));
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
        {
            auto *Setting = NewObject<USMLSessionSetting>(this, *FString::Printf(TEXT("SpeedMk%d"), Tier + 1));
            Setting->StrId = SpeedKey(Tier);
            Setting->DisplayName = FText::Format(NSLOCTEXT("Hyperbelt", "SpeedName", "Mk.{0} belt and lift speed (items per minute)"), Tier + 1);
            Setting->ToolTip = NSLOCTEXT("Hyperbelt", "SpeedTip",
                                         "How many items this tier carries per minute in this save, rounded to the nearest 100. Applies "
                                         "straight away, or only to belts built afterwards while belts keep the speed they were placed with."
                                         "\n\nPerformance: free "
                                         "at vanilla speeds. Faster belts cost the host a little CPU per belt, more the faster they run; the rest "
                                         "of the factory is unaffected. Tested up to 120,000.");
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
    }
    Super::DispatchLifecycleEvent(Phase);
    if (Phase == ELifecyclePhase::POST_INITIALIZATION)
    {
        // Every mod's tab class exists by now, so HyperTab() picks the same one in all three.
        if (auto *Tab = HyperTabSetting(GetGameInstance()))
            Tab->OnPropertyValueChanged.AddUniqueDynamic(this, &UHyperbeltGameInstanceModule::PlaceInMenu);
        PlaceInMenu();
    }
    if (Phase != ELifecyclePhase::INITIALIZATION)
        return;
    // Every time a world's game mode starts (the server's; clients get the host's values from AHyperbeltSubsystem):
    // read this save's speeds before its belts start moving.
    FGameModeEvents::GameModeInitializedEvent.AddWeakLambda(this, [](AGameModeBase *GameMode) {
        float PerMinute[Tiers];
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
            PerMinute[Tier] = SettingFromOptions(GameMode->OptionsString, SpeedKey(Tier), DefaultSpeeds[Tier]);
        bKeepPlaced = SettingFromOptions(GameMode->OptionsString, KeepKey, 0.f) != 0.f;
        ApplySpeeds(PerMinute);
        UE_LOG(LogHyperbelt, Display, TEXT("Belts keep the speed they were placed with: %s"), bKeepPlaced ? TEXT("on") : TEXT("off"));
        // Belts a save spawned before this ran took the old speed from the class. AHyperbeltSubsystem::Sync follows
        // at BeginPlay with the belts that carry their own.
        for (TActorIterator<AFGBuildableConveyorBase> It(GameMode->GetWorld()); It; ++It)
            if (HyperClasses.Contains(It->GetClass()))
                SetBeltSpeed(*It, ClassSpeed(*It));
        UpdateChains(GameMode->GetWorld());
    });
#if !WITH_EDITOR
    GiveLiftsTheirParts();
    GiveMaterialsBuildEffects();
    if (!IsRunningDedicatedServer())
        FHyperbeltBuildEffect::Hook();
    FindSubStepCounters();
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&LogClientStats), 10.f);
    SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_Tick, &ChainTick);
    // Hyperlifts go up to 1000 m instead of the game's ~48 m. Vanilla lifts keep their cap.
    SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGConveyorLiftHologram::BeginPlay, GetMutableDefault<AFGConveyorLiftHologram>(), [](AFGConveyorLiftHologram *Hologram) {
        if (HyperClasses.Contains(Hologram->GetBuildClass()))
            FHyperliftHeight::SetMaximum(Hologram, 100000.f);
    });
    SUBSCRIBE_METHOD_AFTER(AFGBuildableSubsystem::TickFactory, &FastPass);
    SUBSCRIBE_METHOD_AFTER(AFGBuildableSubsystem::TickFactory, &RebuildChains);
    // Looking at a Hyperbelt shows its speed; using a Flux opens its speed box. Belts and lifts share these functions.
    AFGBuildableConveyorBase *Sample = GetMutableDefault<AFGBuildableConveyorBelt>();
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableConveyorBase::UpdateUseState_Implementation, Sample, &FluxUseState);
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableConveyorBase::GetLookAtDecription_Implementation, Sample, &LookAtText);
    SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableConveyorBase::OnUse_Implementation, Sample, &FluxUse);
    // A belt cut in two by a splitter or merger (or joined back up) is a new belt: it keeps the old one's speed.
    SUBSCRIBE_METHOD_AFTER(AFGBuildableConveyorBelt::Split, [](const TArray<AFGBuildableConveyorBelt *> &Pieces, AFGBuildableConveyorBelt *From, float, bool) {
        for (AFGBuildableConveyorBelt *Piece : Pieces)
            if (AHyperbeltSubsystem *Store = SpeedStore(Piece))
                Store->Inherit(From, Piece);
    });
    SUBSCRIBE_METHOD_AFTER(AFGBuildableConveyorBelt::Merge, [](AFGBuildableConveyorBelt *const &Merged, TArray<AFGBuildableConveyorBelt *> From) {
        if (AHyperbeltSubsystem *Store = From.Num() ? SpeedStore(Merged) : nullptr)
            Store->Inherit(From[0], Merged);
    });
    SUBSCRIBE_METHOD_AFTER(AFGBuildableConveyorLift::Split, [](const TArray<AFGBuildableConveyorLift *> &Pieces, AFGBuildableConveyorLift *From, float) {
        for (AFGBuildableConveyorLift *Piece : Pieces)
            if (AHyperbeltSubsystem *Store = SpeedStore(Piece))
                Store->Inherit(From, Piece);
    });
    // So is one the game redraws when a splitter or merger is put on its end or taken off.
    SUBSCRIBE_METHOD_AFTER(AFGBuildableConveyorBelt::Respline, [](AFGBuildableConveyorBelt *const &Redrawn, AFGBuildableConveyorBelt *From, const TArray<FSplinePointData> &) {
        if (AHyperbeltSubsystem *Store = Redrawn != From ? SpeedStore(Redrawn) : nullptr)
            Store->Inherit(From, Redrawn);
    });
    // The game's "constructed" event doesn't fire for what a blueprint places, or loads into the designer.
    SUBSCRIBE_METHOD_AFTER(AFGBlueprintSubsystem::LoadStoredBlueprint,
                           [](AFGBlueprintSubsystem *Self, UFGBlueprintDescriptor *, const FTransform &, TArray<AFGBuildable *> &Spawned, bool bPreviewWorld,
                              AFGBuildableBlueprintDesigner *, APawn *, AFGBlueprintProxy *, const TFunction<void(AFGBuildable *, int32)> &, const TFunction<void()> &) {
                               if (AHyperbeltSubsystem *Store = bPreviewWorld ? nullptr : SpeedStore(Self))
                                   for (AFGBuildable *Buildable : Spawned)
                                       Store->Queue(Buildable);
                           });
    SUBSCRIBE_METHOD_AFTER(AFGBuildableConveyorLift::Merge, [](AFGBuildableConveyorLift *const &Merged, TArray<AFGBuildableConveyorLift *> From) {
        if (AHyperbeltSubsystem *Store = From.Num() ? SpeedStore(Merged) : nullptr)
            Store->Inherit(From[0], Merged);
    });
#endif
}

namespace
{
// Applies each tier's speed (items/min), and the descriptions that quote it, to the classes. Names, costs, unlocks and menu
// places are set by the first call only, at startup: this runs again for every world and speed change, and by then other mods
// (ContentLib's recipe and schematic patches) may have changed them. Belts already in a world are the caller's business.
void ApplySpeeds(const float (&Wanted)[Tiers])
{
    FFloatProperty *SpeedProperty = FindFProperty<FFloatProperty>(AFGBuildableConveyorBase::StaticClass(), TEXT("mSpeed"));
    // The game saves no speed for a belt. Saves have our records, but a blueprint holds only what the belts themselves save.
    if (SpeedProperty)
        SpeedProperty->SetPropertyFlags(CPF_SaveGame);
    const auto Items = [](std::initializer_list<TPair<const TCHAR *, int32>> List) {
        TArray<FItemAmount> Result;
        for (const auto &Entry : List)
        {
            UClass *Item = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Resource/Parts/%s/Desc_%s.Desc_%s_C"),
                                                                                  Entry.Key, Entry.Key, Entry.Key));
            if (Item)
                Result.Add(FItemAmount(Item, Entry.Value));
            else
                UE_LOG(LogHyperbelt, Error, TEXT("No such item: %s; left out of a Hyperbelt cost"), Entry.Key);
        }
        return Result;
    };
    // Placed against vanilla belts: Mk.1 (2,400/min) after Mk.5 (Alclad), Mk.2 alongside Tier 8, Mk.3 past Mk.6 (Ficsite, Time Crystal),
    // Mk.4 to Mk.6 and the Flux on Tier 9's SAM, dark matter and singularity parts.
    // Research is paid once in the MAM; Build is per belt piece, and lifts cost double, as in vanilla.
    const TArray<FItemAmount> Research[Kinds] = {
        Items({{TEXT("AluminumPlate"), 100}, {TEXT("AluminumCasing"), 100}, {TEXT("Computer"), 50}}),
        Items({{TEXT("ComputerSuper"), 50}, {TEXT("MotorLightweight"), 50}, {TEXT("ModularFrameFused"), 50}}),
        Items({{TEXT("FicsiteMesh"), 100}, {TEXT("TimeCrystal"), 50}, {TEXT("QuantumOscillator"), 25}}),
        Items({{TEXT("SAMFluctuator"), 100}, {TEXT("TimeCrystal"), 100}, {TEXT("CoolingSystem"), 50}}),
        Items({{TEXT("DarkMatter"), 100}, {TEXT("PressureConversionCube"), 25}, {TEXT("TemporalProcessor"), 25}}),
        Items({{TEXT("SingularityCell"), 50}, {TEXT("TemporalProcessor"), 50}, {TEXT("ModularFrameFused"), 100}}),
        Items({{TEXT("TimeCrystal"), 200}, {TEXT("DarkMatter"), 100}, {TEXT("QuantumOscillator"), 50}}),
    };
    const TArray<FItemAmount> Build[Kinds] = {
        Items({{TEXT("AluminumPlate"), 2}}),
        Items({{TEXT("AluminumPlate"), 2}, {TEXT("AluminumPlateReinforced"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("TimeCrystal"), 1}, {TEXT("AluminumPlateReinforced"), 1}}),
        Items({{TEXT("FicsiteMesh"), 1}, {TEXT("TimeCrystal"), 1}, {TEXT("SAMFluctuator"), 1}}),
        Items({{TEXT("FicsiteMesh"), 2}, {TEXT("TimeCrystal"), 1}, {TEXT("DarkMatter"), 1}}),
        Items({{TEXT("FicsiteMesh"), 2}, {TEXT("TimeCrystal"), 2}, {TEXT("SingularityCell"), 1}}),
        Items({{TEXT("FicsiteMesh"), 2}, {TEXT("TimeCrystal"), 2}, {TEXT("SAMFluctuator"), 2}}),
    };
    // The Early game choice of the costs setting (HyperCosts.h): Mk.1 to Mk.4 build for what the vanilla
    // Mk.2 to Mk.5 belts do.
    const TArray<FItemAmount> EarlyResearch[Kinds] = {
        Items({{TEXT("IronPlateReinforced"), 50}}),
        Items({{TEXT("SteelPlate"), 100}}),
        Items({{TEXT("SteelPlateReinforced"), 50}}),
        Items({{TEXT("AluminumPlate"), 100}}),
        Items({{TEXT("AluminumPlate"), 200}}),
        Items({{TEXT("AluminumPlate"), 200}, {TEXT("AluminumPlateReinforced"), 50}}),
        Items({{TEXT("AluminumPlate"), 200}, {TEXT("AluminumPlateReinforced"), 50}}),
    };
    const TArray<FItemAmount> EarlyBuild[Kinds] = {
        Items({{TEXT("IronPlateReinforced"), 1}}),
        Items({{TEXT("SteelPlate"), 1}}),
        Items({{TEXT("SteelPlateReinforced"), 1}}),
        Items({{TEXT("AluminumPlate"), 1}}),
        Items({{TEXT("AluminumPlate"), 2}}),
        Items({{TEXT("AluminumPlate"), 2}, {TEXT("AluminumPlateReinforced"), 1}}),
        Items({{TEXT("AluminumPlate"), 2}, {TEXT("AluminumPlateReinforced"), 1}}),
    };
    struct FPart
    {
        const TCHAR *Asset, *Vanilla;
        bool bLift;
        FText Use;
        int32 CostScale;
    };
    const FPart Parts[] = {
        {TEXT("Hyperbelt"), TEXT("ConveyorBeltMk6/Desc_ConveyorBeltMk6"), false,
         NSLOCTEXT("Hyperbelt", "BeltUse", "Used to move resources between buildings."), 1},
        {TEXT("Hyperlift"), TEXT("ConveyorLiftMk6/Desc_ConveyorLiftMk6"), true,
         NSLOCTEXT("Hyperbelt", "LiftUse", "Used to move resources between floors."), 2},
    };
    const bool bFirst = HyperClasses.IsEmpty();
    for (int32 Kind = 0; Kind < Kinds; ++Kind)
    {
        const bool bFlux = Kind == Tiers;
        // A new Flux starts at Mk.1's default until a speed is typed in (AHyperbeltSubsystem::Place). Its class sits a hair above
        // that: only a speed other than the class's is written to a blueprint, and a run typed at exactly 2,400 has to be.
        const float Speed = bFlux ? ToSpeed(DefaultSpeeds[0]) + .1f : ToSpeed(Wanted[Kind]);
        const float PerMinute = bFlux ? FluxMaxSpeed : ToPerMinute(Speed);
        if (!bFlux)
        {
            CurrentSpeeds[Kind] = PerMinute;
            UE_LOG(LogHyperbelt, Display, TEXT("Mk.%d: %.0f items/min (%.0f cm/s)"), Kind + 1, PerMinute, Speed);
        }
        UClass *Schematic =
            LoadClass<UHyperbeltSchematic>(nullptr, *FString::Printf(TEXT("/Hyperbelt/Research_HyperbeltMk%d.Research_HyperbeltMk%d_C"), Kind + 1, Kind + 1));
        auto *Unlock = bFirst && Schematic ? Cast<UHyperbeltUnlock>(UFGSchematic::GetUnlocks(Schematic)[0]) : nullptr;
        if (Schematic)
        {
            Schematic->AddToRoot();
            const FText Info =
                FText::Format(bFlux ? NSLOCTEXT("Hyperbelt", "ResearchFlux",
                                                "Unlocks the {0} and {1}: each run takes the speed you type into it, up to {2} resources per minute.")
                                    : NSLOCTEXT("Hyperbelt", "ResearchInfo", "Unlocks the {0} and {1}: up to {2} resources per minute."),
                              KindName(false, Kind), KindName(true, Kind), FText::AsNumber(FMath::RoundToInt(PerMinute)));
            auto *Node = Schematic->GetDefaultObject<UHyperbeltSchematic>();
            if (bFirst)
                HyperCosts::Add(Schematic, EarlyResearch[Kind]);
            if (bFirst)
                Node->Setup(KindName(false, Kind), Info, Research[Kind],
                            LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Hyperbelt/Icons/Icon_HyperbeltMk%d.Icon_HyperbeltMk%d"), Kind + 1, Kind + 1)));
            else
                Node->SetDescription(Info);
        }
        for (const FPart &Part : Parts)
        {
            const auto Path = [&](const TCHAR *Prefix) {
                return FString::Printf(TEXT("/Hyperbelt/%s_%sMk%d.%s_%sMk%d_C"), Prefix, Part.Asset, Kind + 1, Prefix, Part.Asset, Kind + 1);
            };
            UClass *Buildable = LoadClass<AFGBuildableConveyorBase>(nullptr, *Path(TEXT("Build")));
            UClass *Descriptor = LoadClass<UHyperbeltDescriptor>(nullptr, *Path(TEXT("Desc")));
            UClass *Recipe = LoadClass<UHyperbeltRecipe>(nullptr, *Path(TEXT("Recipe")));
            UClass *Vanilla = LoadClass<UFGItemDescriptor>(
                nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Buildable/Factory/%s.%s_C"), Part.Vanilla,
                                          *FPaths::GetCleanFilename(Part.Vanilla)));
            const FText Name = KindName(Part.bLift, Kind);
            if (!Buildable || !Descriptor || !Recipe || !SpeedProperty || (bFirst && !Unlock))
            {
                UE_LOG(LogHyperbelt, Error, TEXT("Could not load %s; it will not be buildable"), *Name.ToString());
                continue;
            }
            // Keep the classes loaded: an unreferenced Blueprint class is garbage collected between
            // worlds and would come back with its vanilla speed.
            for (UClass *Class : {Buildable, Descriptor, Recipe})
                Class->AddToRoot();
            const FText Description =
                FText::Format(bFlux ? NSLOCTEXT("Hyperbelt", "InfoFlux", "Transports up to {0} resources per minute. {1}\n"
                                                                         "Use a placed one to type in the speed of its whole run.")
                                    : NSLOCTEXT("Hyperbelt", "Info", "Transports up to {0} resources per minute. {1}\n"
                                                                     "Speed is set per save under Mod Savegame Settings in the pause menu."),
                              FText::AsNumber(FMath::RoundToInt(PerMinute)), Part.Use);
            UObject *Defaults = Buildable->GetDefaultObject();
            GiveBuildEffect(Buildable);
            SpeedProperty->SetPropertyValue_InContainer(Defaults, Speed);
            HyperClasses.Add(Buildable, Kind);
            if (bFlux)
            {
                if (const auto *Window = FindFProperty<FSoftClassProperty>(AFGBuildable::StaticClass(), TEXT("mInteractWidgetSoftClass")))
                    Window->SetPropertyValue_InContainer(Defaults, FSoftObjectPtr(UHyperbeltSpeedWidget::StaticClass()));
                if (const auto *Usable = FindFProperty<FBoolProperty>(AFGBuildable::StaticClass(), TEXT("mIsUseable")))
                    Usable->SetPropertyValue_InContainer(Defaults, true);
            }
            SetText(Defaults, TEXT("mDescription"), Description);
            if (!bFirst)
            {
                Descriptor->GetDefaultObject<UHyperbeltDescriptor>()->SetDescription(Description);
                continue;
            }
            SetText(Defaults, TEXT("mDisplayName"), Name);
            Descriptor->GetDefaultObject<UHyperbeltDescriptor>()->Setup(Buildable, Vanilla ? Vanilla->GetDefaultObject() : nullptr,
                                                                        Name, Description, Kind + 1);
            TArray<FItemAmount> Cost = Build[Kind], Early = EarlyBuild[Kind];
            for (TArray<FItemAmount> *List : {&Cost, &Early})
                for (FItemAmount &Item : *List)
                    Item.Amount *= Part.CostScale;
            HyperCosts::Add(Recipe, Early);
            Recipe->GetDefaultObject<UHyperbeltRecipe>()->Setup(Descriptor, Cost);
            Unlock->Add(Recipe);
        }
    }
    FastestSeen = 0.f;
}
} // namespace

#if HYPERBELT_SELFTEST
#include "SelfTest.inl"
#endif

AHyperbeltSubsystem::AHyperbeltSubsystem()
{
    ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
}

void AHyperbeltSubsystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHyperbeltSubsystem, Shown);
    DOREPLIFETIME(AHyperbeltSubsystem, TierSpeeds);
}

void AHyperbeltSubsystem::BeginPlay()
{
    Super::BeginPlay();
    if (!HasAuthority())
        return;
    if (AFGBuildableSubsystem *Buildables = AFGBuildableSubsystem::Get(GetWorld()))
        Buildables->BuildableConstructedGlobalDelegate.AddDynamic(this, &AHyperbeltSubsystem::OnBuilt);
    if (USessionSettingsManager *Settings = GetWorld()->GetSubsystem<USessionSettingsManager>())
    {
        const FOnOptionUpdated Changed = FOnOptionUpdated::CreateUObject(this, &AHyperbeltSubsystem::OnSetting);
        Settings->SubscribeToOptionUpdate(KeepKey, Changed);
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
            Settings->SubscribeToOptionUpdate(SpeedKey(Tier), Changed);
    }
    Sync();
#if HYPERBELT_SELFTEST
    GetWorldTimerManager().SetTimer(TestTimer, FTimerDelegate::CreateWeakLambda(this, [this] { FHyperbeltSelfTest::Run(this); }), 5.f, false);
#endif
}

void AHyperbeltSubsystem::OnSetting(FString Id, FVariant Value)
{
    if (Id == KeepKey)
        bKeepPlaced = SettingValue(Value, Id, 0.f) != 0.f;
    for (int32 Tier = 0; Tier < Tiers; ++Tier)
        if (Id == SpeedKey(Tier))
            CurrentSpeeds[Tier] = SettingValue(Value, Id, CurrentSpeeds[Tier]);
    // A dragged slider reports many values a second: each change restarts the timer, so a burst syncs once.
    GetWorldTimerManager().SetTimer(SyncTimer, FTimerDelegate::CreateWeakLambda(this, [this] {
        float PerMinute[Tiers];
        FMemory::Memcpy(PerMinute, CurrentSpeeds, sizeof(PerMinute));
        ApplySpeeds(PerMinute);
        Sync();
    }), 0.25f, false);
}

void AHyperbeltSubsystem::PreSaveGame_Implementation(int32, int32)
{
    Records.RemoveAll([](const FHyperbeltRecord &Record) { return !IsValid(Record.Belt); });
    Index.Reset();
}

void AHyperbeltSubsystem::Sync()
{
    TierSpeeds = TArray<float>(CurrentSpeeds, Tiers);
    // With "keep speed as placed" off, only a Flux carries its own speed.
    Records.RemoveAll([](const FHyperbeltRecord &Record) { return !IsValid(Record.Belt) || (!bKeepPlaced && !IsFlux(Record.Belt->GetClass())); });
    Index.Reset();
    for (TActorIterator<AFGBuildableConveyorBase> It(GetWorld()); It; ++It)
        Place(*It);
    UpdateChains(GetWorld());
    const int32 Differ = Publish();
    UE_LOG(LogHyperbelt, Display, TEXT("%d belts and lifts carry their own speed"), Records.Num());
    if (Differ > MaxShown)
        UE_LOG(LogHyperbelt, Warning, TEXT("%d belts run at a speed other than their tier's; clients are sent the first %d and draw the rest at their tier's speed"),
               Differ, MaxShown);
}

// Clients draw every belt at its class speed, so they are sent only the records that differ from it, up to MaxShown.
// By more than 1 cm/s: the Flux class sits 0.1 above the default speed, and every default Flux would take a place.
// Returns how many differ.
int32 AHyperbeltSubsystem::Publish()
{
    TArray<FHyperbeltRecord> Now;
    int32 Differ = 0;
    for (const FHyperbeltRecord &Record : Records)
        if (IsValid(Record.Belt) && !FMath::IsNearlyEqual(Record.Speed, ClassSpeed(Record.Belt), 1.f) && Differ++ < MaxShown)
            Now.Add(Record);
    if (Now != Shown)
        Shown = MoveTemp(Now);
    return Differ;
}

float *AHyperbeltSubsystem::Find(const AFGBuildableConveyorBase *Belt)
{
    if (Index.IsEmpty() && Records.Num())
        for (int32 i = 0; i < Records.Num(); ++i)
            Index.Add(Records[i].Belt, i);
    const int32 *At = Index.Find(Belt);
    // A destroyed belt's address can be handed to a new one, so the record must still name this belt.
    return At && Records[*At].Belt == Belt ? &Records[*At].Speed : nullptr;
}

void AHyperbeltSubsystem::Record(AFGBuildableConveyorBase *Belt, float Speed)
{
    if (float *Known = Find(Belt))
        *Known = Speed;
    else
    {
        FHyperbeltRecord New;
        New.Belt = Belt;
        New.Speed = Speed;
        Index.Add(Belt, Records.Add(New));
    }
}

float AHyperbeltSubsystem::NewRunSpeed(const FPlayerInfoHandle &Player) const
{
    for (const FHyperbeltPlayerSpeed &Entry : PlayerSpeeds)
        if (Entry.Player.IsSameAccount(Player))
            return Entry.Speed;
    return FluxSpeed > 0.f ? FluxSpeed : ToSpeed(DefaultSpeeds[0]);
}

void AHyperbeltSubsystem::Remember(const FPlayerInfoHandle &Player, float PerMinute)
{
    if (!HasAuthority() || !FMath::IsFinite(PerMinute))
        return;
    const float Speed = ToSpeed(PerMinute, FluxMaxSpeed);
    if (!Player.IsValid())
    {
        FluxSpeed = Speed;
        return;
    }
    FHyperbeltPlayerSpeed *Entry = PlayerSpeeds.FindByPredicate([&](const FHyperbeltPlayerSpeed &Known) { return Known.Player.IsSameAccount(Player); });
    if (!Entry)
        Entry = &PlayerSpeeds.AddDefaulted_GetRef();
    Entry->Player = Player;
    Entry->Speed = Speed;
}

// A belt with a record runs at it. One without gets one if it is a Flux, or while tier belts keep their placed speed.
void AHyperbeltSubsystem::Place(AFGBuildableConveyorBase *Belt)
{
    if (!HyperClasses.Contains(Belt->GetClass()))
        return;
    const float *Known = Find(Belt);
    float Speed = Known ? *Known : ClassSpeed(Belt);
    if (!Known && IsFlux(Belt->GetClass()))
    {
        // One from a blueprint brings its own speed. A piece built onto a run takes the run's; a new run starts at its builder's last.
        Speed = OwnSpeed(Belt);
        for (const UFGFactoryConnectionComponent *End : {Belt->GetConnection0(), Belt->GetConnection1()})
            if (const AFGBuildableConveyorBase *Next = Speed > 0.f ? nullptr : JoinedFlux(End))
            {
                const float *Run = Find(Next);
                Speed = Run ? *Run : OwnSpeed(Next); // Next may be from the same blueprint, still waiting its turn
            }
        if (Speed <= 0.f)
            Speed = NewRunSpeed(Belt->BuiltBy);
        Record(Belt, Speed);
    }
    else if (!Known && bKeepPlaced)
    {
        // What it runs at now, or ran at in the blueprint: the class may already have a speed changed in the same apply.
        if (const float Own = OwnSpeed(Belt); Own > 0.f)
            Speed = Own;
        Record(Belt, Speed);
    }
    SetBeltSpeed(Belt, Speed);
}

void AHyperbeltSubsystem::OnBuilt(AFGBuildable *Buildable)
{
    Queue(Buildable);
}

void AHyperbeltSubsystem::Queue(AFGBuildable *Built)
{
    auto *Belt = Cast<AFGBuildableConveyorBase>(Built);
    if (!HasAuthority() || !Belt || !HyperClasses.Contains(Belt->GetClass()))
        return;
    if (Queued.IsEmpty())
        GetWorldTimerManager().SetTimerForNextTick(this, &AHyperbeltSubsystem::PlaceQueued);
    Queued.Add(Belt);
}

void AHyperbeltSubsystem::PlaceQueued()
{
    for (const TWeakObjectPtr<AFGBuildableConveyorBase> &Belt : Queued)
        if (Belt.IsValid())
            Place(Belt.Get());
    Queued.Reset();
    UpdateChains(GetWorld());
    Publish(); // walks every record, so once for a whole blueprint
}

void AHyperbeltSubsystem::Inherit(const AFGBuildableConveyorBase *From, AFGBuildableConveyorBase *To)
{
    if (!HasAuthority() || !To || !HyperClasses.Contains(To->GetClass()))
        return;
    if (const float *Known = Find(From)) // From may be destroyed by now: only its address is used
    {
        const float Speed = *Known;
        Record(To, Speed);
        SetBeltSpeed(To, Speed);
    }
    else
        Place(To);
    UpdateChains(GetWorld());
    Publish();
}

void AHyperbeltSubsystem::SetRunSpeed(AFGBuildableConveyorBase *Belt, float PerMinute)
{
    if (!HasAuthority() || !IsValid(Belt) || !IsFlux(Belt->GetClass()) || !FMath::IsFinite(PerMinute))
        return;
    const float Speed = ToSpeed(PerMinute, FluxMaxSpeed);
    // The run: every Flux belt and lift joined end to end with this one. Splitters, mergers and machines end it.
    TArray<AFGBuildableConveyorBase *> Run{Belt};
    TSet<AFGBuildableConveyorBase *> Seen{Belt};
    for (int32 i = 0; i < Run.Num(); ++i)
    {
        Record(Run[i], Speed);
        SetBeltSpeed(Run[i], Speed);
        for (const UFGFactoryConnectionComponent *End : {Run[i]->GetConnection0(), Run[i]->GetConnection1()})
            if (AFGBuildableConveyorBase *Next = JoinedFlux(End); Next && !Seen.Contains(Next))
            {
                Seen.Add(Next);
                Run.Add(Next);
            }
    }
    UpdateChains(GetWorld());
    Publish();
    UE_LOG(LogHyperbelt, Display, TEXT("Flux run of %d set to %.0f items/min"), Run.Num(), ToPerMinute(Speed));
}

// Clients: the host's tier speeds onto the classes, then every belt its own speed.
void AHyperbeltSubsystem::OnRep_Speeds()
{
    if (TierSpeeds.Num() == Tiers)
    {
        float PerMinute[Tiers];
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
            PerMinute[Tier] = TierSpeeds[Tier];
        ApplySpeeds(PerMinute);
    }
    // A tier speed changed (rare: a slider), so every belt not in Shown takes its class's new speed; Shown then goes on top.
    for (TActorIterator<AFGBuildableConveyorBase> It(GetWorld()); It; ++It)
        if (HyperClasses.Contains(It->GetClass()))
            SetBeltSpeed(*It, ClassSpeed(*It));
    AppliedShown.Reset();
    OnRep_Shown();
}

// Clients: every belt in Shown its own speed. Runs again whenever a belt in Shown comes into range, which can be often
// while flying over a big base, so only belts whose speed changed are touched (it walked every conveyor before).
void AHyperbeltSubsystem::OnRep_Shown()
{
    TMap<TWeakObjectPtr<AFGBuildableConveyorBase>, float> Now;
    Now.Reserve(Shown.Num());
    for (const FHyperbeltRecord &Record : Shown)
        if (Record.Belt)
            Now.Add(Record.Belt, Record.Speed);
    for (const TPair<TWeakObjectPtr<AFGBuildableConveyorBase>, float> &Was : AppliedShown)
        if (AFGBuildableConveyorBase *Belt = Was.Key.Get(); Belt && !Now.Contains(Was.Key))
            SetBeltSpeed(Belt, ClassSpeed(Belt)); // dropped from Shown: back to its tier's speed
    for (const TPair<TWeakObjectPtr<AFGBuildableConveyorBase>, float> &Is : Now)
        if (const float *Was = AppliedShown.Find(Is.Key); !Was || *Was != Is.Value)
            if (AFGBuildableConveyorBase *Belt = Is.Key.Get()) // null once dismantled, before garbage collection
                SetBeltSpeed(Belt, Is.Value);
    AppliedShown = MoveTemp(Now);
    UpdateChains(GetWorld());
}

void UHyperbeltRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UHyperbeltRemoteCallObject, mForceNetField_UHyperbeltRemoteCallObject);
}

void UHyperbeltRemoteCallObject::Server_SetSpeed_Implementation(AFGBuildableConveyorBase *Belt, float PerMinute)
{
    AHyperbeltSubsystem *Store = SpeedStore(this);
    if (!Store || !IsValid(Belt) || !IsFlux(Belt->GetClass()))
        return;
    // The handle the game marks what this player builds with (AFGBuildable::BuiltBy).
    const AFGCharacterPlayer *Player = GetOwnerPlayerCharacter();
    Store->Remember(Player ? Player->GetPlayerInfoHandle() : FPlayerInfoHandle(), PerMinute);
    Store->SetRunSpeed(Belt, PerMinute);
}

// The window follows Teleport Logistics' (TeleportLogisticsWidget.cpp): same colours, font, buttons, fields and close path.
namespace
{
FLinearColor Hex(const TCHAR *Value) { return FLinearColor(FColor::FromHex(Value)); }
const FLinearColor TextPrimary = Hex(TEXT("E8E8E8")), TextMuted = Hex(TEXT("ADADAD")), FicsitOrange = Hex(TEXT("E8963C"));
const FLinearColor Panel = Hex(TEXT("202021")), PanelRaised = Hex(TEXT("333333"));
// Lighter than the panels, and a darker orange that white text reads on.
const FLinearColor ButtonGrey = Hex(TEXT("414141")), ButtonOrange = Hex(TEXT("8F5015"));
FSlateFontInfo Font(float Size, bool bBold = false)
{
    Size *= .9f;
    // The game's composite font, so its weights and language fallbacks resolve.
    static TStrongObjectPtr<UFont> Family(LoadObject<UFont>(nullptr, TEXT("/Game/FactoryGame/Interface/Font/DescriptionText.DescriptionText")));
    return Family.IsValid() ? FSlateFontInfo(Family.Get(), Size, bBold ? TEXT("Bold") : TEXT("Regular"))
                            : FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
}
TSharedRef<STextBlock> Text(const FText &Value, float Size = 15, FLinearColor Color = TextPrimary, bool bBold = false)
{
    return SNew(STextBlock).Text(Value).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}
/** A button for the keyboard too: the game never draws the focus, and leaves Enter and Space out of its menus. */
class SHyperbeltButton : public SButton
{
  public:
    virtual FReply OnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override
    {
        if (Key.GetKey() != EKeys::Enter && Key.GetKey() != EKeys::SpaceBar)
            return SButton::OnKeyDown(Geometry, Key);
        return Key.IsRepeat() ? FReply::Handled() : ExecuteOnClick();
    }
    virtual int32 OnPaint(const FPaintArgs &Args, const FGeometry &Geometry, const FSlateRect &Culling, FSlateWindowElementList &Out, int32 Layer, const FWidgetStyle &Parent, bool bParentEnabled) const override
    {
        Layer = SButton::OnPaint(Args, Geometry, Culling, Out, Layer, Parent, bParentEnabled);
        // Not after a click.
        if (HasAnyUserFocus().Get(EFocusCause::Cleared) != EFocusCause::Navigation)
            return Layer;
        static const FSlateRoundedBoxBrush Ring(FLinearColor::Transparent, 0.f, FLinearColor::White, 2.f);
        FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(), &Ring, ESlateDrawEffect::None, FLinearColor::Transparent);
        return Layer;
    }
};
// Shades of the button's own colour, its ButtonColorAndOpacity.
const FButtonStyle &ButtonStyle()
{
    static FButtonStyle Style = [] {
        FButtonStyle V;
        V.SetNormal(FSlateColorBrush(FLinearColor::White));
        V.SetHovered(FSlateColorBrush(FLinearColor(1.5f, 1.5f, 1.5f)));
        V.SetPressed(FSlateColorBrush(FLinearColor(2.2f, 2.2f, 2.2f)));
        V.SetDisabled(FSlateColorBrush(FLinearColor(.4f, .4f, .4f)));
        V.SetNormalPadding(FMargin(10, 5));
        V.SetPressedPadding(FMargin(10, 5));
        return V;
    }();
    return Style;
}
const FEditableTextBoxStyle &InputStyle()
{
    static FEditableTextBoxStyle Style = [] {
        auto V = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>(TEXT("NormalEditableTextBox"));
        V.SetFont(Font(22)).SetForegroundColor(TextPrimary).SetFocusedForegroundColor(TextPrimary).SetBackgroundColor(FLinearColor::White).SetPadding(FMargin(12, 8));
        V.SetBackgroundImageNormal(FSlateColorBrush(Hex(TEXT("141414"))));
        V.SetBackgroundImageHovered(FSlateColorBrush(Hex(TEXT("202020"))));
        V.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Hex(TEXT("3A2F22")), 0.f, FicsitOrange, 2.f));
        V.SetBackgroundImageReadOnly(FSlateColorBrush(Hex(TEXT("242424"))));
        return V;
    }();
    return Style;
}
TSharedRef<SWidget> Surface(const TSharedRef<SWidget> &Body, FLinearColor Color = Panel, FMargin Padding = FMargin(12))
{
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"))).BorderBackgroundColor(Color).Padding(Padding)[Body];
}
TSharedRef<SWidget> Action(const FText &Label, TFunction<FReply()> Callback, bool bPrimary = false)
{
    return SNew(SHyperbeltButton)
        .ButtonStyle(&ButtonStyle())
        .ContentPadding(FMargin(10, 5))
        .ButtonColorAndOpacity(bPrimary ? ButtonOrange : ButtonGrey)
        .HAlign(HAlign_Center)
        .OnClicked_Lambda([Callback] { return Callback(); })
            // Shrinks a label that doesn't fit its button (the presets in other languages and at small window widths).
            [SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                 [SNew(STextBlock).Text(Label).Font(Font(14)).ColorAndOpacity(FLinearColor::White)]];
}
// The Use key as the player bound it, named as the game's own prompts do; E if that lookup comes back empty.
FText UseKey(APlayerController *Player)
{
    const FText Key = Player ? UFGInputLibrary::GetInputActionNameAsText(Player, FName(TEXT("PlayerActions_Use"))) : FText();
    return Key.IsEmpty() ? FText::FromString(TEXT("E")) : Key;
}
} // namespace

UHyperbeltSpeedWidget::UHyperbeltSpeedWidget(const FObjectInitializer &ObjectInitializer) : Super(ObjectInitializer)
{
    mSupportsCaching = false;
    mSupportsStacking = false;
    SetIsFocusable(true);
    mUseKeyboard = true;
    mUseMouse = true;
    mCaptureInput = true;
    mDisablePlayerActions = true;
    mDisableBuildGunActions = true;
    mDisablePlayerEquipmentManagement = true;
    mFlushMouseKeysOnOpen = true;
    mDesiredHorizontalAlignment = HAlign_Fill;
    mDesiredVerticalAlignment = VAlign_Fill;
    mDesiredAlignmentSize = FSlateChildSize(ESlateSizeRule::Fill);
}

TSharedRef<SWidget> UHyperbeltSpeedWidget::RebuildWidget()
{
    // Weak: the text below is read every frame, and someone else can dismantle the belt while the window is open.
    const TWeakObjectPtr<AFGBuildableConveyorBase> Belt = Cast<AFGBuildableConveyorBase>(mInteractObject);
    const FText Name = KindName(Belt.IsValid() && Belt->IsA<AFGBuildableConveyorLift>(), Tiers);
    const auto PerMinute = [Belt] { return FMath::RoundToInt(Belt.IsValid() ? ToPerMinute(Belt->GetSpeed()) : DefaultSpeeds[0]); };
    if (auto *Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Hyperbelt/UI/T_HyperbeltUI_Plate.T_HyperbeltUI_Plate")))
    {
        PlateBrush.SetResourceObject(Texture);
        PlateBrush.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
        PlateBrush.DrawAs = ESlateBrushDrawType::Box;
        PlateBrush.Margin = FMargin(.10f);
    }

    const auto TitleBar = Surface(
        SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(16, 0)[Text(Name, 18)] +
            SHorizontalBox::Slot().AutoWidth()[SNew(SBox).ToolTipText(NSLOCTEXT("Hyperbelt", "BoxClose", "Close")).WidthOverride(54).HeightOverride(42)[Action(FText::FromString(TEXT("×")), [this] { return Close(); })]],
        Hex(TEXT("3E3E3E")), FMargin(0));
    // What the run does now; updates when the server's answer arrives.
    const auto Identity = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(NSLOCTEXT("Hyperbelt", "BoxNow", "Current speed"), 16)] +
            SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock)
                                                                         .Font(Font(14, true))
                                                                         .ColorAndOpacity(FicsitOrange)
                                                                         .Text_Lambda([PerMinute] {
                                                                             return FText::Format(NSLOCTEXT("Hyperbelt", "BoxRate", "{0} / MIN"), FText::AsNumber(PerMinute()));
                                                                         })],
        PanelRaised, FMargin(16, 10));
    auto Presets = SNew(SHorizontalBox);
    for (const int32 Preset : {2400, 10000, 30000, 60000, 120000, 240000})
        Presets->AddSlot().FillWidth(1).Padding(0, 0, Preset == 240000 ? 0 : 6, 0)[Action(FText::AsNumber(Preset), [this, Preset] {
            if (Field)
                Field->SetText(FText::FromString(FString::FromInt(Preset)));
            return FReply::Handled();
        })];
    const auto Body = SNew(SVerticalBox) +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Text(NSLOCTEXT("Hyperbelt", "BoxLabel", "SPEED (ITEMS PER MINUTE)"), 12, TextMuted, true)] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[SAssignNew(Field, SEditableTextBox)
                                                                                 .Style(&InputStyle())
                                                                                 .Text(FText::FromString(FString::FromInt(PerMinute())))
                                                                                 .SelectAllTextWhenFocused(true)
                                                                                 // The Use key, still held from opening the window, repeats into the field.
                                                                                 .OnKeyCharHandler_Lambda([](const FGeometry &, const FCharacterEvent &Key) {
                                                                                     return FChar::IsAlpha(Key.GetCharacter()) ? FReply::Handled() : FReply::Unhandled();
                                                                                 })
                                                                                 .OnTextCommitted_Lambda([this](const FText &, ETextCommit::Type Type) {
                                                                                     if (Type == ETextCommit::OnEnter)
                                                                                         Apply();
                                                                                 })] +
                      SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Presets] +
                      SVerticalBox::Slot().AutoHeight()[Text(
                          FText::Format(NSLOCTEXT("Hyperbelt", "BoxHint", "{0} to {1}, rounded to the nearest 100. Sets every Flux belt and lift joined to this one."),
                                        FText::AsNumber(int32(MinSpeed)), FText::AsNumber(int32(FluxMaxSpeed))),
                          12, TextMuted)];
    const auto Plate = SNew(SBorder)
                           .BorderImage(&PlateBrush)
                           .BorderBackgroundColor(FLinearColor(.38f, .38f, .38f, 1.f))
                           // The plate art has a dark band along its bottom edge; content has to clear it.
                           .Padding(FMargin(20, 20, 20, PlateBrush.Margin.Bottom * PlateBrush.ImageSize.Y + 12))[Body];
    const auto Footer = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 14, 0)[SNew(SBox).MinDesiredWidth(140)[Action(NSLOCTEXT("Hyperbelt", "BoxSet", "Set speed"), [this] { return Apply(); }, true)]] +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(FText::Format(NSLOCTEXT("Hyperbelt", "BoxKeys", "Enter to set · {0} or Esc to close"), UseKey(GetOwningPlayer())), 12, TextMuted)] +
            SHorizontalBox::Slot().AutoWidth()[Action(NSLOCTEXT("Hyperbelt", "BoxCancel", "Cancel"), [this] { return Close(); })],
        PanelRaised, FMargin(14, 10));
    const auto Window = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[TitleBar] +
                        SVerticalBox::Slot().AutoHeight()[Surface(SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Identity] +
                                                                      SVerticalBox::Slot().AutoHeight().Padding(0, 8)[Plate] +
                                                                      SVerticalBox::Slot().AutoHeight()[Footer],
                                                                  Panel, FMargin(8))];
    SAssignNew(ContentRoot, SBox)[SNew(SOverlay) + SOverlay::Slot()[Surface(SNullWidget::NullWidget, FLinearColor(0, 0, 0, .38f), FMargin(0))] +
                                  SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(48)[SNew(SBox).WidthOverride(560)[Window]]];
    return ContentRoot.ToSharedRef();
}

void UHyperbeltSpeedWidget::NativeConstruct()
{
    Super::NativeConstruct();
    SetAllNavigationRules(EUINavigationRule::Wrap, NAME_None); // Tab stays in the window
    if (Field)
        FSlateApplication::Get().SetKeyboardFocus(Field);
}

FReply UHyperbeltSpeedWidget::Apply()
{
    const TOptional<double> PerMinute = Field ? ParseRate(Field->GetText().ToString()) : TOptional<double>();
    if (Field && !PerMinute)
    {
        Field->SetError(NSLOCTEXT("Hyperbelt", "BoxNotANumber", "Type a number."));
        FSlateApplication::Get().SetKeyboardFocus(Field);
        return FReply::Handled();
    }
    auto *Player = Cast<AFGPlayerController>(GetOwningPlayer());
    auto *Belt = Cast<AFGBuildableConveyorBase>(mInteractObject);
    auto *Remote = Player && Belt && PerMinute ? Player->GetRemoteCallObjectOfClass<UHyperbeltRemoteCallObject>() : nullptr;
    if (Remote)
        Remote->Server_SetSpeed(Belt, float(*PerMinute));
    return Close();
}

// As Teleport Logistics closes its window: PopWidget is the teardown the game itself uses.
FReply UHyperbeltSpeedWidget::Close()
{
    if (bClosing)
        return FReply::Handled();
    bClosing = true;
    if (auto *Player = GetOwningPlayer())
        if (auto *HUD = Cast<AFGHUD>(Player->GetHUD()))
            if (auto *GameUI = HUD->GetGameUI())
                GameUI->PopWidget(this);
    SetVisibility(ESlateVisibility::Collapsed);
    if (ContentRoot)
        ContentRoot->SetContent(SNullWidget::NullWidget);
    RemoveFromParent();
    return FReply::Handled();
}

FReply UHyperbeltSpeedWidget::NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    // Preview runs before the text field can swallow Escape, or type the Use key (the field drops letters).
    // Not on repeat, so holding the Use press that opened the window doesn't shut it again.
    const FKey Pressed = Key.GetKey();
    if (Pressed == EKeys::Escape)
        return Close();
    if (!Key.IsRepeat() && UFGInputLibrary::GetAbbreviatedKeyName(Pressed).EqualTo(UseKey(GetOwningPlayer())))
        return Close();
    if (Pressed == EKeys::Tab) // the game leaves it out of its menus too
        return FReply::Handled().SetNavigation(Key.IsShiftDown() ? EUINavigation::Previous : EUINavigation::Next, ENavigationGenesis::Keyboard);
    return Super::NativeOnPreviewKeyDown(Geometry, Key);
}

FReply UHyperbeltSpeedWidget::NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    return Key.GetKey() == EKeys::Escape ? Close() : Super::NativeOnKeyDown(Geometry, Key);
}

void UHyperbeltSpeedWidget::OnEscapePressed_Implementation()
{
    Close();
}

void UHyperbeltSpeedWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    ContentRoot.Reset();
    Field.Reset();
}

UHyperbeltWorldModule::UHyperbeltWorldModule()
{
    bRootModule = true;
    ModSubsystems.Add(AHyperbeltSubsystem::StaticClass());
}

void UHyperbeltWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Before SML registers this module's content: the MAM tree and its researches.
        if (UClass *Tree = LoadClass<UFGResearchTree>(nullptr, TEXT("/Hyperbelt/ResearchTree_Hyperbelt.ResearchTree_Hyperbelt_C")))
            mResearchTrees.AddUnique(Tree);
        else
            UE_LOG(LogHyperbelt, Error, TEXT("Could not load the Hyperbelt research tree; nothing can be unlocked"));
        for (int32 Tier = 1; Tier <= Kinds; ++Tier)
            if (UClass *Schematic = LoadClass<UFGSchematic>(
                    nullptr, *FString::Printf(TEXT("/Hyperbelt/Research_HyperbeltMk%d.Research_HyperbeltMk%d_C"), Tier, Tier)))
                mSchematics.AddUnique(Schematic);
    }
    Super::DispatchLifecycleEvent(Phase);
}
