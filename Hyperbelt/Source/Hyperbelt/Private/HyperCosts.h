#pragma once
// The per-save costs setting: Standard, Early game or Free. Hyperbelt, Hyperpipes, Hypermachines and Hyperdrones each have this same
// file, so a change here goes in all four. Include it in one .cpp only: its state is that file's own.
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "FGInventoryComponent.h"
#include "FGRecipe.h"
#include "FGResearchManager.h"
#include "GameFramework/GameStateBase.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "SessionSettings/SessionSetting.h"
#include "SessionSettings/SessionSettingsManager.h"
#include "Settings/FGUserSetting.h"
#include "Settings/FGUserSettingApplyType.h"

namespace
{
namespace HyperCosts
{
enum : int32 { Standard, EarlyGame, Free, Choices };
struct FCost
{
    UClass *Class; // a recipe or a research; the caller keeps it loaded
    TArray<FItemAmount> Early, Normal;
};
TArray<FCost> Costs;
int32 Applied = Standard;

// What a recipe or research costs, on its class.
TArray<FItemAmount> &Live(UClass *Class)
{
    const bool bRecipe = Class->IsChildOf<UFGRecipe>();
    const FArrayProperty *Field = FindFProperty<FArrayProperty>(bRecipe ? UFGRecipe::StaticClass() : UFGSchematic::StaticClass(), bRecipe ? TEXT("mIngredients") : TEXT("mCost"));
    check(Field);
    return *Field->ContainerPtrToValuePtr<TArray<FItemAmount>>(Class->GetDefaultObject());
}

// The garbage collector doesn't see the lists in Costs, and unloads parts nothing else uses yet.
const TArray<FItemAmount> &Keep(const TArray<FItemAmount> &List)
{
    for (const FItemAmount &Item : List)
        if (UClass *Part = Item.ItemClass)
            Part->AddToRoot();
    return List;
}

void Add(UClass *Class, const TArray<FItemAmount> &Early) { Costs.Add({Class, Keep(Early), {}}); }

void Apply(int32 Choice)
{
    Choice = FMath::Clamp(Choice, int32(Standard), int32(Free));
    if (Choice == Applied)
        return;
    for (FCost &Cost : Costs)
    {
        TArray<FItemAmount> &Now = Live(Cost.Class);
        // Standard is whatever it cost until now: ours, or another mod's change to it (a ContentLib patch).
        if (Applied == Standard)
            Cost.Normal = Keep(Now);
        Now = Choice == Standard ? Cost.Normal : Choice == EarlyGame ? Cost.Early : TArray<FItemAmount>();
    }
    Applied = Choice;
}

// The setting's value in this world. SML keeps it in the save and sends it to every player, so host and clients both read it here.
void Sync(const UWorld *World, const FString &Key)
{
    const auto *Settings = World ? World->GetSubsystem<USessionSettingsManager>() : nullptr;
    const UFGUserSettingApplyType *Setting = Settings ? Settings->FindUserSetting(Key) : nullptr;
    if (!Setting)
        return;
    const FVariant Value = Setting->GetAppliedValue();
    Apply(Value.GetType() == EVariantTypes::Int32 ? Value.GetValue<int32>() : int32(Standard));
}

// The setting itself, for the module's SessionSettings. Call before Super's INITIALIZATION, which registers them.
USMLSessionSetting *Create(UGameInstanceModule *Module, const FString &Key, TSubclassOf<UFGUserSettingCategory> Heading, float Order, const FText &Name, const FText &Tip,
                           const FText (&Names)[Choices])
{
    auto *Setting = NewObject<USMLSessionSetting>(Module, TEXT("Costs"));
    Setting->StrId = Key;
    Setting->DisplayName = Name;
    Setting->ToolTip = Tip;
    Setting->WidgetsToCreate = {FSettingsWidgetLocationDescriptor(Heading, Heading, nullptr, Order)};
    Setting->ApplyType = UFGUserSettingApplyType::StaticClass();
    auto *Selector = NewObject<UFGUserSetting_IntSelector>(Setting);
    Selector->IntegerSelectionValues.Reset(); // a new one comes with the game's graphics quality choices
    for (int32 Choice = 0; Choice < Choices; ++Choice)
    {
        FIntegerSelection &Item = Selector->IntegerSelectionValues.AddDefaulted_GetRef();
        Item.Name = Names[Choice];
        Item.Value = Choice;
    }
    Setting->ValueSelector = Selector;
    // ponytail: read four times a second rather than on a change. A client has no event for the host's value arriving, and the read
    // is one lookup that does nothing until the value differs.
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(Module, [Module, Key](float) {
        const UGameInstance *Game = Module->GetGameInstance();
        Sync(Game ? Game->GetWorld() : nullptr, Key);
        return true;
    }), .25f);
    return Setting;
}

// Self-test builds only: each choice through the setting, read back the way the game reads costs, then Standard again.
inline void Test(UWorld *World, const FString &Key, int32 Want, TFunctionRef<void(bool, const FString &)> Check)
{
    const auto Read = [World](UClass *Class) {
        return Class->IsChildOf<UFGRecipe>() ? UFGRecipe::GetIngredients(World, Class) : UFGSchematic::GetCost(Class);
    };
    const auto Same = [](const TArray<FItemAmount> &A, const TArray<FItemAmount> &B) {
        bool bSame = A.Num() == B.Num();
        for (int32 I = 0; bSame && I < A.Num(); ++I)
            bSame = A[I].ItemClass == B[I].ItemClass && A[I].Amount == B[I].Amount;
        return bSame;
    };
    const auto Choose = [&](int32 Choice) {
        World->GetSubsystem<USessionSettingsManager>()->ForceSetOptionValue(Key, FVariant(Choice), World);
        Sync(World, Key);
    };
    // Researches the MAM says someone with empty pockets can pay for.
    auto *Pockets = NewObject<UFGInventoryComponent>(World->GetGameState());
    Pockets->SetDefaultSize(1); // the game asserts on an inventory with no slots
    Pockets->Resize(1);
    const auto Affordable = [&] {
        int32 Count = 0;
        for (const FCost &Cost : Costs)
            Count += Cost.Class->IsChildOf<UFGSchematic>() && AFGResearchManager::Get(World)->CanAffordResearch(Pockets, Cost.Class);
        return Count;
    };
    Choose(Standard);
    const int32 PaidFor = Affordable();
    int32 Researches = 0;
    for (const FCost &Cost : Costs)
        Researches += Cost.Class->IsChildOf<UFGSchematic>();
    TArray<TArray<FItemAmount>> Before;
    int32 Priced = 0, Early = 0, Late = 0, None = 0, Back = 0;
    for (const FCost &Cost : Costs)
        Priced += Before.Add_GetRef(Read(Cost.Class)).Num() > 0;
    Choose(EarlyGame);
    // Parts made only from Tier 7 on that Standard asks for, bar Alclad, casings and heat sinks, which the last early tiers use.
    const TCHAR *const TooLate[] = {TEXT("ComputerSuper"), TEXT("MotorLightweight"), TEXT("ModularFrameFused"), TEXT("ModularFrameLightweight"), TEXT("CoolingSystem"),
                                    TEXT("FicsiteMesh"), TEXT("TimeCrystal"), TEXT("QuantumOscillator"), TEXT("SAMFluctuator"), TEXT("DarkMatter"),
                                    TEXT("PressureConversionCube"), TEXT("TemporalProcessor"), TEXT("SingularityCell")};
    for (int32 I = 0; I < Costs.Num(); ++I)
    {
        const TArray<FItemAmount> Now = Read(Costs[I].Class);
        Early += Now.Num() > 0 && Same(Now, Costs[I].Early) && !Same(Now, Before[I]);
        for (const FItemAmount &Item : Now)
            for (const TCHAR *Part : TooLate) // an item that was unloaded crashes here
                Late += Item.ItemClass->GetName() == FString::Printf(TEXT("Desc_%s_C"), Part);
    }
    Choose(Free);
    for (const FCost &Cost : Costs)
        None += Read(Cost.Class).IsEmpty();
    const int32 Given = Affordable();
    Choose(Standard);
    for (int32 I = 0; I < Costs.Num(); ++I)
        Back += Same(Read(Costs[I].Class), Before[I]);
    const int32 All = Costs.Num();
    Check(All == Want && Priced == All, FString::Printf(TEXT("costs: %d recipes and researches (want %d), %d with a standard cost"), All, Want, Priced));
    Check(Early == All && !Late, FString::Printf(TEXT("costs: %d of %d change to early game parts, %d late ones among them"), Early, All, Late));
    Check(None == All, FString::Printf(TEXT("costs: %d of %d free"), None, All));
    Check(!PaidFor && Given == Researches, FString::Printf(TEXT("costs: with nothing to pay with, %d of %d researches on Standard, %d on Free"), PaidFor, Researches, Given));
    Check(Back == All, FString::Printf(TEXT("costs: %d of %d back to standard"), Back, All));
}
} // namespace HyperCosts
} // namespace
