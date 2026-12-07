// Throwaway test mod: no new belts, recipes or assets. It rewrites mSpeed on the
// class defaults of the six vanilla belts, so the game's own conveyor code runs
// them at speeds it was never tuned for and we can see where items go missing.
// V2 adds a hook that splits the chain's tick into sub-steps so no item moves more
// than one slot per call, to see whether that stops the loss.
#include <atomic>

#include "Buildables/FGBuildableConveyorBelt.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FGConveyorChainActor.h"
#include "FGFactoryConnectionComponent.h"
#include "FGFactoryTickSettings.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogBeltSpeedV2, Log, All);

// Tuning knobs, values 7 to 9 in the override file.
// Furthest an item may move per sub-step, in cm. Loss was seen somewhere between 69 and 137.
static float GMaxStepDistance = 100.f;
// 1 = the hook also pulls items onto the belt after every sub-step (the game pulls once per frame).
// Off by default: in 0.0.5 it made throughput worse and items invisible (offset meaning guessed wrong).
static bool GExtraPulls = false;
// The game's own factory-tick sub-stepping (UFGFactoryTickSettings), as a tick rate in Hz. 0 leaves the
// game's values alone. 600 Hz means every factory tick covers at most 1/600 s, for the whole factory.
static float GFactoryTickHz = 600.f;

static void ApplyBeltSpeeds()
{
    // Items per minute for Mk.1 .. Mk.6. Override without a rebuild by putting up to six
    // numbers (space, comma or newline separated) in FactoryGame/Configs/BeltSpeedV2.txt.
    float PerMinute[6] = {2400, 4800, 9600, 15000, 24000, 30000};
    const FString Override = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Configs/BeltSpeedV2.txt"));
    FString Text;
    if (FFileHelper::LoadFileToString(Text, *Override))
    {
        TArray<FString> Parts;
        Text.ParseIntoArrayWS(Parts, TEXT(","));
        for (int32 i = 0; i < 6 && i < Parts.Num(); ++i)
        {
            if (const float Value = FCString::Atof(*Parts[i]); Value > 0.f) PerMinute[i] = Value;
        }
        if (Parts.Num() > 6 && FCString::Atof(*Parts[6]) > 0.f) GMaxStepDistance = FCString::Atof(*Parts[6]);
        if (Parts.Num() > 7) GExtraPulls = FCString::Atoi(*Parts[7]) != 0;
        if (Parts.Num() > 8) GFactoryTickHz = FCString::Atof(*Parts[8]);
    }
    UE_LOG(LogBeltSpeedV2, Display, TEXT("Override file %s: %s"), *Override, Text.IsEmpty() ? TEXT("not used") : TEXT("read"));
    UE_LOG(LogBeltSpeedV2, Display, TEXT("Step distance %.0f cm, extra pulls %s"), GMaxStepDistance, GExtraPulls ? TEXT("on") : TEXT("off"));

    UFGFactoryTickSettings* Tick = GetMutableDefault<UFGFactoryTickSettings>();
    static const float VanillaMaxDelta = Tick->mMaxFactoryDeltaTime;
    static const int32 VanillaMaxSubsteps = Tick->mMaxSubsteps;
    if (GFactoryTickHz > 0.f)
    {
        Tick->mMaxFactoryDeltaTime = 1.f / GFactoryTickHz;
        // ponytail: 32 sub-steps covers 600 Hz down to about 19 fps; below that the game clamps the delta.
        Tick->mMaxSubsteps = 32;
    }
    UE_LOG(LogBeltSpeedV2, Display, TEXT("Factory tick: game default max delta %.5f s, max substeps %d; now %.5f s, %d"),
           VanillaMaxDelta, VanillaMaxSubsteps, Tick->mMaxFactoryDeltaTime, Tick->mMaxSubsteps);

    const FFloatProperty* Speed = FindFProperty<FFloatProperty>(AFGBuildableConveyorBase::StaticClass(), TEXT("mSpeed"));
    for (int32 i = 0; i < 6; ++i)
    {
        const int32 Mk = i + 1;
        const FString Path = FString::Printf(
            TEXT("/Game/FactoryGame/Buildable/Factory/ConveyorBeltMk%d/Build_ConveyorBeltMk%d.Build_ConveyorBeltMk%d_C"), Mk, Mk, Mk);
        UClass* Class = LoadClass<AFGBuildableConveyorBelt>(nullptr, *Path);
        if (!Speed || !Class)
        {
            UE_LOG(LogBeltSpeedV2, Error, TEXT("Mk.%d: could not load %s (or mSpeed property missing)"), Mk, *Path);
            continue;
        }
        // One item per ITEM_SPACING (120 cm), so items/min * 120 / 60 = cm/s.
        const float NewSpeed = PerMinute[i] * AFGBuildableConveyorBase::ITEM_SPACING / 60.f;
        // Keep the class loaded: an unreferenced Blueprint class is garbage collected between
        // worlds and comes back with its vanilla speed (seen in the first test log).
        Class->AddToRoot();
        UObject* Defaults = Class->GetDefaultObject();
        const float OldSpeed = Speed->GetPropertyValue_InContainer(Defaults);
        Speed->SetPropertyValue_InContainer(Defaults, NewSpeed);
        UE_LOG(LogBeltSpeedV2, Display, TEXT("Mk.%d: %.0f -> %.0f cm/s (%.0f items/min)"), Mk, OldSpeed, NewSpeed, PerMinute[i]);
    }
}

// Fastest vanilla belt (Mk.6). Chains at or below this are left exactly as the game runs them.
static constexpr float VanillaMaxSpeed = 2400.f;

static float ChainSpeed(AFGConveyorChainActor* Chain)
{
    float Speed = 0.f;
    for (const FConveyorChainSplineSegment& Segment : Chain->GetChainSegments()) Speed = FMath::Max(Speed, Segment.Speed);
    return Speed;
}

// Diagnostics for fast chains only, logged about once a second: where items enter and leave.
static std::atomic<int32> GFrames{0}, GSubSteps{0}, GEnqueued{0}, GEnqueuedInTick{0}, GGrabbed{0}, GExtra{0};
static std::atomic<double> GNextLog{0.0};
static thread_local bool GInChainTick = false;

static void LogCounters()
{
    const double Now = FPlatformTime::Seconds();
    double Next = GNextLog.load();
    if (Now < Next || !GNextLog.compare_exchange_strong(Next, Now + 1.0)) return;
    const int32 Frames = GFrames.exchange(0), SubSteps = GSubSteps.exchange(0), Enqueued = GEnqueued.exchange(0);
    const int32 InTick = GEnqueuedInTick.exchange(0), Grabbed = GGrabbed.exchange(0), Extra = GExtra.exchange(0);
    if (Enqueued == 0 && Grabbed == 0) return;
    UE_LOG(LogBeltSpeedV2, Display, TEXT("Last second, fast chains: ticks=%d substeps=%d enqueued=%d (inside chain tick %d, by extra pulls %d) grabbed=%d"),
           Frames, SubSteps, Enqueued, InTick, Extra, Grabbed);
}

// The game's tick puts at most one item per frame onto a chain (measured: enqueued == frames).
// After each sub-step, pull more from whatever feeds the chain while there is a free slot.
// Inferred from the headers, not verified: initialOffset is the new item's distance from the belt
// start, so placing it one ITEM_SPACING behind the newest item keeps the belt exactly full.
static void PullOntoChain(AFGConveyorChainActor* Chain)
{
    static const FObjectPropertyBase* InputProperty =
        FindFProperty<FObjectPropertyBase>(AFGConveyorChainActor::StaticClass(), TEXT("mConnection0"));
    UFGFactoryConnectionComponent* Input =
        InputProperty ? Cast<UFGFactoryConnectionComponent>(InputProperty->GetObjectPropertyValue_InContainer(Chain)) : nullptr;
    if (!Input || !Input->IsConnected()) return;
    for (int32 i = 0; i < 8; ++i)
    {
        const float Space = Chain->GetAvailableSpace();
        if (Space <= AFGBuildableConveyorBase::ITEM_SPACING) return;
        FInventoryItem Item;
        float OffsetBeyond = 0.f;
        if (!Input->Factory_GrabOutput(Item, OffsetBeyond)) return;
        Chain->Factory_EnqueueItem(Item, Space - AFGBuildableConveyorBase::ITEM_SPACING);
        GExtra++;
    }
}

static void SubStepChainTick(TCallScope<void (*)(AFGConveyorChainActor*, float)>& Scope, AFGConveyorChainActor* Chain, float DeltaTime)
{
    const float Speed = ChainSpeed(Chain);
    const int32 Steps = Speed > VanillaMaxSpeed ? FMath::CeilToInt32(Speed * DeltaTime / GMaxStepDistance) : 1;
    if (Steps <= 1) return; // the game's own call goes ahead untouched
    // ponytail: capped at 64 sub-steps (30k/min below ~10 fps moves further per step); raise if low fps matters.
    const int32 Capped = FMath::Min(Steps, 64);
    static std::atomic<bool> Logged{false};
    if (!Logged.exchange(true))
    {
        UE_LOG(LogBeltSpeedV2, Display, TEXT("Sub-stepping active: chain speed %.0f cm/s, dt %.4f s, %d steps"), Speed, DeltaTime, Capped);
    }
    GFrames++;
    GSubSteps += Capped;
    // Each call runs the game's original tick with a slice of the frame. Calling the scope
    // also marks the original as done, so it is not run again with the full DeltaTime.
    GInChainTick = true;
    for (int32 i = 0; i < Capped; ++i)
    {
        Scope(Chain, DeltaTime / Capped);
        if (GExtraPulls) PullOntoChain(Chain);
    }
    GInChainTick = false;
    LogCounters();
}

class FBeltSpeedV2Module : public FDefaultGameModuleImpl
{
  public:
    virtual void StartupModule() override
    {
        // Before any world spawns belts, so every belt instance copies the new default.
        FWorldDelegates::OnPreWorldInitialization.AddLambda(
            [](UWorld*, const UWorld::InitializationValues) { ApplyBeltSpeeds(); });
#if !WITH_EDITOR
        SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_Tick, &SubStepChainTick);
        SUBSCRIBE_METHOD(AFGConveyorChainActor::Factory_EnqueueItem,
            [](auto& Scope, AFGConveyorChainActor* Chain, const FInventoryItem& Item, float InitialOffset, float TimeDebt) {
                if (ChainSpeed(Chain) <= VanillaMaxSpeed) return;
                GEnqueued++;
                if (GInChainTick) GEnqueuedInTick++;
            });
        SUBSCRIBE_METHOD_AFTER(AFGConveyorChainActor::Factory_GrabOutput,
            [](const bool& bGrabbed, AFGConveyorChainActor* Chain, FInventoryItem& Item, TSubclassOf<UFGItemDescriptor> Type) {
                if (bGrabbed && ChainSpeed(Chain) > VanillaMaxSpeed) GGrabbed++;
            });
#endif
    }
};
IMPLEMENT_MODULE(FBeltSpeedV2Module, BeltSpeedV2)
