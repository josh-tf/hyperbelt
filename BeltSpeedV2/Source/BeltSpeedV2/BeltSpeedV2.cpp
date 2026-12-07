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
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogBeltSpeedV2, Log, All);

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
    }
    UE_LOG(LogBeltSpeedV2, Display, TEXT("Override file %s: %s"), *Override, Text.IsEmpty() ? TEXT("not used") : TEXT("read"));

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
// Furthest an item may move per sub-step, in cm. Below ITEM_SPACING (120) with some margin.
static constexpr float MaxStepDistance = 100.f;

static float ChainSpeed(AFGConveyorChainActor* Chain)
{
    float Speed = 0.f;
    for (const FConveyorChainSplineSegment& Segment : Chain->GetChainSegments()) Speed = FMath::Max(Speed, Segment.Speed);
    return Speed;
}

// Diagnostics for fast chains only, logged about once a second: where items enter and leave.
static std::atomic<int32> GFrames{0}, GSubSteps{0}, GEnqueued{0}, GEnqueuedInTick{0}, GGrabbed{0};
static std::atomic<double> GNextLog{0.0};
static thread_local bool GInChainTick = false;

static void LogCounters()
{
    const double Now = FPlatformTime::Seconds();
    double Next = GNextLog.load();
    if (Now < Next || !GNextLog.compare_exchange_strong(Next, Now + 1.0)) return;
    const int32 Frames = GFrames.exchange(0), SubSteps = GSubSteps.exchange(0), Enqueued = GEnqueued.exchange(0);
    const int32 InTick = GEnqueuedInTick.exchange(0), Grabbed = GGrabbed.exchange(0);
    if (Enqueued == 0 && Grabbed == 0) return;
    UE_LOG(LogBeltSpeedV2, Display, TEXT("Last second, fast chains: ticks=%d substeps=%d enqueued=%d (inside chain tick %d) grabbed=%d"),
           Frames, SubSteps, Enqueued, InTick, Grabbed);
}

static void SubStepChainTick(TCallScope<void (*)(AFGConveyorChainActor*, float)>& Scope, AFGConveyorChainActor* Chain, float DeltaTime)
{
    const float Speed = ChainSpeed(Chain);
    const int32 Steps = Speed > VanillaMaxSpeed ? FMath::CeilToInt32(Speed * DeltaTime / MaxStepDistance) : 1;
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
    for (int32 i = 0; i < Capped; ++i) Scope(Chain, DeltaTime / Capped);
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
