// In-game checks, compiled only into scripts/self-test.sh builds (HYPERBELT_SELFTEST=1). On a fresh dedicated server, about 5 s after
// the world starts: builds Flux belts for two made-up players, puts them in a blueprint and places it, and logs "SELFTEST pass/FAIL"
// lines, ending with "SELFTEST done". On a save made after that and loaded again, checks what each player typed came back, ending with
// "SELFTEST loaded". Never ship it.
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
    static void Run(AHyperbeltSubsystem *Store)
    {
        const FPlayerInfoHandle A = Player(101), B = Player(102), C = Player(103);
        if (Store->PlayerSpeeds.Num())
        {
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
