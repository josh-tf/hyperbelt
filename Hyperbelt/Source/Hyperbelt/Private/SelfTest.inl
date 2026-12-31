// In-game checks, compiled only into scripts/self-test.sh builds (HYPERBELT_SELFTEST=1). On a fresh dedicated server, about 5 s after
// the world starts: checks typed text, what clients are sent and what a sink and a container at a Flux belt's end take, then builds Flux belts for two made-up players, puts them in a blueprint and places it, and logs "SELFTEST pass/FAIL"
// lines, ending with "SELFTEST done". On a save made after that and loaded again, checks what each player typed came back, ending with
// "SELFTEST loaded". Never ship it.
#include "Buildables/FGBuildableStorage.h"
#include "FGGameState.h"
#include "FGInventoryComponent.h"
#include "FGResourceSinkSubsystem.h"

struct FHyperbeltSelfTest
{
    static void Check(bool bPass, const FString &What) { UE_LOG(LogHyperbelt, Display, TEXT("SELFTEST %s: %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What); }
    static void Runs(const AFGBuildableConveyorBase *Belt, float Want, const TCHAR *What)
    {
        const float Is = Belt ? ToPerMinute(Belt->GetSpeed()) : -1.f;
        Check(FMath::IsNearlyEqual(Is, Want, 1.f), FString::Printf(TEXT("%s: %.0f a minute (want %.0f)"), What, Is, Want));
    }
    /** The game only makes handles for players who joined: this lays one out by hand (service, index into its player table). */
    static FPlayerInfoHandle Player(int32 Number)
    {
        struct { uint8 Service; int32 Index; } Raw{1, Number};
        static_assert(sizeof(Raw) == sizeof(FPlayerInfoHandle));
        FPlayerInfoHandle Handle;
        FMemory::Memcpy(&Handle, &Raw, sizeof(Raw));
        return Handle;
    }
    /** An 8 m Flux belt, connected and marked with its builder after the "constructed" event, as the build gun does. */
    static AFGBuildableConveyorBelt *Belt(UWorld *World, const FVector &At, const FPlayerInfoHandle &By, AFGBuildableConveyorBelt *After = nullptr)
    {
        UClass *Class = LoadClass<AFGBuildableConveyorBelt>(nullptr, TEXT("/Hyperbelt/Build_HyperbeltMk7.Build_HyperbeltMk7_C"));
        const FTransform T(FRotator::ZeroRotator, At);
        auto *Out = Class ? Cast<AFGBuildableConveyorBelt>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Class, T)) : nullptr;
        if (!Out)
            return nullptr;
        const FVector Along(800, 0, 0);
        *Out->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Along), FSplinePointData(Along, Along)};
        Out->FinishSpawning(T);
        Out->GetConnection0()->SetDirection(EFactoryConnectionDirection::FCD_INPUT);
        Out->GetConnection1()->SetDirection(EFactoryConnectionDirection::FCD_OUTPUT);
        if (After)
            Out->GetConnection0()->SetConnection(After->GetConnection1());
        Out->BuiltBy = By;
        return Out;
    }
    static void Later(AHyperbeltSubsystem *Store, TFunction<void()> Then)
    {
        FTimerHandle Timer;
        Store->GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Store, MoveTemp(Then)), 1.f, false);
    }
    template <typename T> static T &Field(UClass *Class, UClass *Owner, const TCHAR *Name)
    {
        return *FindFProperty<FProperty>(Owner, Name)->ContainerPtrToValuePtr<T>(Class->GetDefaultObject());
    }
    /** Changes Mk.1's costs and name and clears its unlocks, as a ContentLib patch does (bPatch), then checks they are still so. */
    static void Patched(bool bPatch, const TCHAR *When)
    {
        UClass *Recipe = LoadClass<UFGRecipe>(nullptr, TEXT("/Hyperbelt/Recipe_HyperliftMk1.Recipe_HyperliftMk1_C"));
        UClass *Node = LoadClass<UFGSchematic>(nullptr, TEXT("/Hyperbelt/Research_HyperbeltMk1.Research_HyperbeltMk1_C"));
        auto &Build = Field<TArray<FItemAmount>>(Recipe, UFGRecipe::StaticClass(), TEXT("mIngredients"));
        auto &Cost = Field<TArray<FItemAmount>>(Node, UFGSchematic::StaticClass(), TEXT("mCost"));
        auto &Unlocks = Field<TArray<TObjectPtr<UFGUnlock>>>(Node, UFGSchematic::StaticClass(), TEXT("mUnlocks"));
        auto &Name = Field<FText>(Node, UFGSchematic::StaticClass(), TEXT("mDisplayName"));
        if (bPatch)
        {
            Check(Build.Num() == 1 && Build[0].Amount == 4 && Cost.Num() == 3 && Unlocks.Num() == 1, TEXT("Mk.1 has its own costs and unlock"));
            Build[0].Amount = 77;
            Cost.SetNum(1);
            Cost[0].Amount = 7;
            Unlocks.Reset();
            Name = FText::FromString(TEXT("Patched"));
            float PerMinute[Tiers];
            FMemory::Memcpy(PerMinute, CurrentSpeeds, sizeof(PerMinute));
            PerMinute[0] = 3000.f;
            ApplySpeeds(PerMinute);
            UClass *Belt = LoadClass<AFGBuildableConveyorBase>(nullptr, TEXT("/Hyperbelt/Build_HyperliftMk1.Build_HyperliftMk1_C"));
            const FString Info = UFGSchematic::GetSchematicDescription(Node).ToString();
            Check(FMath::IsNearlyEqual(ToPerMinute(Belt->GetDefaultObject<AFGBuildableConveyorBase>()->GetSpeed()), 3000.f, 1.f) && Info.Contains(TEXT("3,000")),
                  TEXT("a changed speed still reaches the class and the research's description: ") + Info);
            PerMinute[0] = DefaultSpeeds[0];
            ApplySpeeds(PerMinute);
        }
        Check(Build.Num() == 1 && Build[0].Amount == 77, FString::Printf(TEXT("%s: patched build cost kept"), When));
        Check(Cost.Num() == 1 && Cost[0].Amount == 7, FString::Printf(TEXT("%s: patched research cost kept"), When));
        Check(Unlocks.IsEmpty() && Name.ToString() == TEXT("Patched"), FString::Printf(TEXT("%s: patched unlocks and name kept"), When));
    }
    static void Run(AHyperbeltSubsystem *Store)
    {
        const FPlayerInfoHandle A = Player(101), B = Player(102);
        if (Store->PlayerSpeeds.Num())
        {
            Patched(false, TEXT("loaded")); // the same process: GameModeInitializedEvent has applied the save's speeds since
            Check(FMath::IsNearlyEqual(ToPerMinute(Store->NewRunSpeed(A)), 6000.f, 1.f), TEXT("loaded: player A's last speed"));
            Check(FMath::IsNearlyEqual(ToPerMinute(Store->NewRunSpeed(B)), 240000.f, 1.f), TEXT("loaded: player B's last speed"));
            int32 Slow = 0, Fast = 0, Other = 0;
            for (TActorIterator<AFGBuildableConveyorBase> It(Store->GetWorld()); It; ++It)
                if (IsFlux(It->GetClass()))
                {
                    const int32 Rate = FMath::RoundToInt(ToPerMinute(It->GetSpeed()));
                    ++(Rate == 6000 ? Slow : Rate == 240000 ? Fast : Other);
                }
            Check(Slow == 5 && Fast == 3 && Other == 3, FString::Printf(TEXT("loaded: %d belts at 6,000, %d at 240,000, %d at others (want 5, 3, 3)"), Slow, Fast, Other));
            UE_LOG(LogHyperbelt, Display, TEXT("SELFTEST loaded"));
            return;
        }
        Patched(true, TEXT("speeds applied again"));
        HyperCosts::Test(Store->GetWorld(), CostsKey, 21, [](bool bPass, const FString &What) { Check(bPass, What); });
        Rates();
        Published(Store, [=] { Ends(Store, [=] { Speeds(Store); }); });
    }
    /** What the speed window makes of typed text (-1: not a speed). */
    static void Rates()
    {
        const TPair<const TCHAR *, double> Cases[] = {
            {TEXT("2400"), 2400}, {TEXT("7.5"), 8}, {TEXT("7,4"), 7}, {TEXT("1,200"), 1200}, {TEXT("1.200"), 1200}, {TEXT("1 200"), 1200},
            {TEXT("1\u00A0200"), 1200}, {TEXT("1\u202F200"), 1200}, {TEXT("1\u2019200"), 1200}, {TEXT("1'200"), 1200}, {TEXT("240.000"), 240000},
            {TEXT("1,200.5"), 1201}, {TEXT("1.234.567"), 1234567}, {TEXT("1.2345"), 1}, {TEXT("-5"), -1}, {TEXT("1.2.3"), -1}, {TEXT("12e3"), -1},
            {TEXT("."), -1}, {TEXT(""), -1}};
        for (const auto &[Typed, Want] : Cases)
        {
            const double Is = ParseRate(Typed).Get(-1);
            Check(Is == Want, FString::Printf(TEXT("typed \"%s\" is %.0f (want %.0f)"), Typed, Is, Want));
        }
    }
    /** Clients are sent the belts that don't run at their class's speed, and no Flux at the default. */
    static void Published(AHyperbeltSubsystem *Store, TFunction<void()> Then)
    {
        TArray<AFGBuildableConveyorBelt *> Belts;
        for (int32 Number = 0; Number < 4; ++Number)
            Belts.Add(Belt(Store->GetWorld(), FVector(0, -1000 * Number, 60000), Player(103)));
        Store->SetRunSpeed(Belts[3], 77700.f);
        Later(Store, [=] {
            Runs(Belts[0], 2400, TEXT("default Flux"));
            Check(Store->Records.Num() == 4 && Store->Shown.Num() == 1 && Store->Shown[0].Belt == Belts[3],
                  FString::Printf(TEXT("3 default Fluxes and one typed: %d records, %d sent to clients (want 4, 1)"), Store->Records.Num(), Store->Shown.Num()));
            for (AFGBuildableConveyorBelt *Each : Belts)
                Each->Destroy();
            Then();
        });
    }
    /** A vanilla building at the end of a 24,000 Flux belt out of a container of iron plates. */
    struct FFed
    {
        AFGBuildableStorage *From = nullptr;
        AFGBuildableFactory *To = nullptr;
        AFGBuildableConveyorBelt *Line = nullptr;
        int32 Put = 0;
        int32 Taken() const { return Put - Count(From); }
        static UClass *Plate() { return LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/Parts/IronPlate/Desc_IronPlate.Desc_IronPlate_C")); }
        static int32 Count(AFGBuildableStorage *Box) { return Box->GetStorageInventory()->GetNumItems(Plate()); }
        static AFGBuildableFactory *Build(UWorld *World, const TCHAR *Asset, const FVector &At)
        {
            UClass *Class = LoadClass<AFGBuildableFactory>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Buildable/Factory/%s/Build_%s.Build_%s_C"), Asset, Asset, Asset));
            auto *Out = Cast<AFGBuildableFactory>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Class, FTransform(At)));
            Out->FinishSpawning(FTransform(At));
            return Out;
        }
        static UFGFactoryConnectionComponent *Port(AFGBuildableFactory *Of, EFactoryConnectionDirection Way)
        {
            TArray<UFGFactoryConnectionComponent *> Ports;
            Of->GetComponents(Ports);
            UFGFactoryConnectionComponent **Found = Ports.FindByPredicate([Way](const UFGFactoryConnectionComponent *Each) { return Each->GetDirection() == Way; });
            return Found ? *Found : nullptr;
        }
        FFed(AHyperbeltSubsystem *Store, const TCHAR *Asset, const FVector &At)
        {
            From = Cast<AFGBuildableStorage>(Build(Store->GetWorld(), TEXT("StorageContainerMk1"), At));
            From->GetStorageInventory()->AddStack(FInventoryStack(4800, Plate()), true);
            Put = Count(From);
            To = Build(Store->GetWorld(), Asset, At + FVector(3000, 0, 0));
            Line = Belt(Store->GetWorld(), At + FVector(1000, 0, 0), Player(103));
            Line->GetConnection0()->SetConnection(Port(From, EFactoryConnectionDirection::FCD_OUTPUT));
            Line->GetConnection1()->SetConnection(Port(To, EFactoryConnectionDirection::FCD_INPUT));
            Store->SetRunSpeed(Line, 24000.f);
        }
        void Remove() const
        {
            Line->Destroy();
            From->Destroy();
            To->Destroy();
        }
    };
    /** What a building at a fast belt's end takes: nothing without power or on standby, as in the vanilla tick; one that needs no power always does. */
    static void Ends(AHyperbeltSubsystem *Store, TFunction<void()> Then)
    {
        auto *State = Store->GetWorld()->GetGameState<AFGGameState>();
        State->SetCheatNoPower(false);
        const auto Points = [Store] { return AFGResourceSinkSubsystem::Get(Store->GetWorld())->GetNumTotalPoints(EResourceSinkTrack::RST_Default); };
        const int64 Before = Points();
        const FFed Sink(Store, TEXT("ResourceSink"), FVector(0, 10000, 60000)), Box(Store, TEXT("StorageContainerMk1"), FVector(0, 15000, 60000));
        // The belt itself holds 7. The game's own tick takes at most 60 a second, so 200 needs the fast pass.
        const auto Nothing = [=](const TCHAR *What) {
            const int64 Scored = Points() - Before;
            Check(Sink.Put == 4800 && Sink.Taken() > 0 && Sink.Taken() < 20 && Scored == 0,
                  FString::Printf(TEXT("sink %s: %d of %d plates left the container, %lld points (want only what fits the belt, 0)"), What, Sink.Taken(), Sink.Put, Scored));
        };
        Later(Store, [=] {
            Check(!Sink.To->HasPower() && !Sink.To->IsProductionPaused(), TEXT("the sink has no power and is not on standby"));
            Nothing(TEXT("without power"));
            const int32 Filled = FFed::Count(Cast<AFGBuildableStorage>(Box.To));
            Check(!Box.To->HasPower() && Filled > 200, FString::Printf(TEXT("container at a Flux belt's end took %d in a second (want over 200)"), Filled));
            Sink.To->SetIsProductionPaused(true);
            State->SetCheatNoPower(true);
            Later(Store, [=] {
                Check(Sink.To->HasPower() && Sink.To->IsProductionPaused(), TEXT("the sink has power and is on standby"));
                Nothing(TEXT("on standby"));
                Sink.To->SetIsProductionPaused(false);
                Later(Store, [=] {
                    Sink.To->SetIsProductionPaused(true); // the game books points in batches, so stop it and let them all arrive
                    Later(Store, [=] {
                        const int64 Scored = Points() - Before;
                        Check(Sink.Taken() > 200 && Scored % 6 == 0 && Scored / 6 <= Sink.Taken() && Scored / 6 > Sink.Taken() - 20,
                              FString::Printf(TEXT("sink switched on for a second: %d plates left the container, %lld points (want over 200, and 6 for each not on the belt)"), Sink.Taken(), Scored));
                        State->SetCheatNoPower(false);
                        Sink.Remove();
                        // No time for the fast pass: every belt still gets one step a frame, so it slows down and loses nothing.
                        const double Limit = MaxPassMs;
                        MaxPassMs = 0.0;
                        const int32 Had = FFed::Count(Cast<AFGBuildableStorage>(Box.To));
                        Later(Store, [=] {
                            MaxPassMs = Limit;
                            const int32 Now = FFed::Count(Cast<AFGBuildableStorage>(Box.To)), OnBelt = Box.Taken() - Now;
                            Check(Now > Had && Now - Had < 100 && OnBelt >= 0 && OnBelt < 20,
                                  FString::Printf(TEXT("out of time, the belt delivered %d in a second (want 1 to 99), %d plates on it (want 0 to 19)"), Now - Had, OnBelt));
                            Box.Remove();
                            Then();
                        });
                    });
                });
            });
        });
    }
    static void Speeds(AHyperbeltSubsystem *Store)
    {
        const FPlayerInfoHandle A = Player(101), B = Player(102), C = Player(103);
        UWorld *World = Store->GetWorld();
        const FVector At(0, 0, 60000);
        const auto Row = [At](int32 Number) { return At + FVector(0, 1000 * Number, 0); };
        // Two players type a speed, then each builds.
        Store->Remember(A, 6000.f);
        Store->Remember(B, 240000.f);
        AFGBuildableConveyorBelt *ByA = Belt(World, Row(0), A), *ByB = Belt(World, Row(1), B), *ByC = Belt(World, Row(2), C);
        // B builds onto A's run.
        AFGBuildableConveyorBelt *Joined = Belt(World, Row(0) + FVector(800, 0, 0), B, ByA);
        Later(Store, [=] {
            Runs(ByA, 6000, TEXT("player A's new run"));
            Runs(ByB, 240000, TEXT("player B's new run"));
            Runs(ByC, 2400, TEXT("new run of a player who never typed a speed"));
            Check(Joined && JoinedFlux(Joined->GetConnection0()) == ByA, TEXT("B's belt is joined to A's"));
            Runs(Joined, 6000, TEXT("player B's belt on A's run"));
            // A blueprint of A's run, B's, one typed to 77,700 and one at exactly 2,400, the Flux class's own speed.
            AFGBuildableConveyorBelt *Typed = Belt(World, Row(3), A);
            Store->SetRunSpeed(Typed, 77700.f);
            auto *Blueprints = AFGBlueprintSubsystem::Get(World);
            FBlueprintRecord Record;
            Record.BlueprintName = TEXT("HyperbeltSelfTest");
            FBlueprintHeader Header = Blueprints->WriteBlueprintToArchive(Record, FTransform(At), {ByA, Joined, ByB, Typed, ByC}, FIntVector(4, 4, 4));
            Blueprints->EnumerateBlueprints(); // or the game doesn't know the file it just wrote
            UFGBlueprintDescriptor *Descriptor = Blueprints->CreateBlueprintDescriptor(Record, Header);
            TArray<AFGBuildable *> Placed;
            Blueprints->LoadStoredBlueprint(Descriptor, FTransform(At + FVector(0, 20000, 0)), Placed);
            AFGBuildableConveyorBelt *Old = Belt(World, Row(6), B);
            Check(Placed.Num() == 5, FString::Printf(TEXT("blueprint placed %d belts (want 5)"), Placed.Num()));
            TArray<TWeakObjectPtr<AFGBuildableConveyorBase>> Belts;
            for (AFGBuildable *Buildable : Placed)
                Belts.Add(Cast<AFGBuildableConveyorBase>(Buildable));
            Later(Store, [=] {
                TArray<int32> Rates;
                for (const auto &Each : Belts)
                    Rates.Add(Each.IsValid() ? FMath::RoundToInt(ToPerMinute(Each->GetSpeed())) : -1);
                Rates.Sort();
                Check(Rates == TArray<int32>{2400, 6000, 6000, 77700, 240000},
                      TEXT("blueprint speeds: ") + FString::JoinBy(Rates, TEXT(", "), [](int32 Rate) { return FString::FromInt(Rate); }));
                Runs(Old, 240000, TEXT("player B's next new run"));
                // One belt redrawn, as when a splitter goes on its end.
                AFGBuildableConveyorBelt *Redrawn = AFGBuildableConveyorBelt::Respline(Typed, TArray<FSplinePointData>(Typed->GetSplinePointData()));
                Later(Store, [=] {
                    Runs(Redrawn, 77700, TEXT("redrawn belt"));
                    Store->SetRunSpeed(ByC, 6000.f);
                    Runs(ByC, 6000, TEXT("typed speed"));
                    UE_LOG(LogHyperbelt, Display, TEXT("SELFTEST done"));
                });
            });
        });
    }
};
