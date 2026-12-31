// The window by keyboard: Tab goes round its controls and stays in it, and Shift+Tab goes back.
#if WITH_DEV_AUTOMATION_TESTS
#include "Hyperbelt.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SWindow.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHyperbeltKeyboardTest, "Hyperbelt.Window.Keyboard", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHyperbeltKeyboardTest::RunTest(const FString &)
{
    UWorld *World = nullptr;
    for (const FWorldContext &Each : GEngine->GetWorldContexts())
        World = World ? World : Each.World();
    TStrongObjectPtr<UHyperbeltSpeedWidget> W(NewObject<UHyperbeltSpeedWidget>(World));
    W->Initialize();
    const TSharedRef<SWidget> Slate = W->TakeWidget();
    auto &App = FSlateApplication::Get();
    const auto Window = SNew(SWindow).ClientSize(FVector2D(1600, 1100))[Slate];
    App.AddWindow(Window);
    App.Tick();
    App.SetKeyboardFocus(Slate);
    const auto Press = [&](FKey Key, bool bShift = false) {
        const FModifierKeysState Held(bShift, false, false, false, false, false, false, false, false);
        App.ProcessKeyDownEvent(FKeyEvent(Key, Held, 0, false, 0, 0));
        App.ProcessKeyUpEvent(FKeyEvent(Key, Held, 0, false, 0, 0));
        App.Tick();
        return App.GetKeyboardFocusedWidget();
    };
    const TSharedPtr<SWidget> First = Press(EKeys::Tab);
    TestTrue(TEXT("Tab goes into the window"), First && First != Slate);
    TArray<TSharedPtr<SWidget>> Order = {First};
    FString Kinds;
    for (TSharedPtr<SWidget> At = Press(EKeys::Tab); At && At != First && Order.Num() < 500; At = Press(EKeys::Tab))
        Order.Add(At);
    int32 Buttons = 0;
    for (const auto &Each : Order)
    {
        const FName Type = Each ? Each->GetType() : NAME_None;
        Kinds += Type.ToString() + TEXT(" ");
        Buttons += Type == TEXT("SHyperbeltButton");
        TestTrue(TEXT("Tab stops only where the focus shows"), Type == TEXT("SHyperbeltButton") || Type == TEXT("SEditableText") || Type == TEXT("SHyperbeltSlider"));
    }
    TestTrue(TEXT("Several buttons"), Buttons > 2);
    TestTrue(TEXT("Tab comes round to the first"), App.GetKeyboardFocusedWidget() == First);
    TestTrue(TEXT("Shift+Tab goes back to the last"), Press(EKeys::Tab, true) == Order.Last());
    UE_LOG(LogTemp, Display, TEXT("KEYBOARD Hyperbelt %d stops: %s"), Order.Num(), *Kinds);
    for (const auto &Each : Order)
        if (Each && Each->GetType() == TEXT("SHyperbeltButton"))
        {
            int32 Clicks = 0;
            StaticCastSharedPtr<SButton>(Each)->SetOnClicked(FOnClicked::CreateLambda([&Clicks] {
                ++Clicks;
                return FReply::Handled();
            }));
            App.SetKeyboardFocus(Each, EFocusCause::Navigation);
            Press(EKeys::Enter);
            TestEqual(TEXT("Enter presses the button once"), Clicks, 1);
            App.SetKeyboardFocus(Each, EFocusCause::Navigation);
            Press(EKeys::SpaceBar);
            TestEqual(TEXT("Space presses the button once"), Clicks, 2);
            StaticCastSharedPtr<SButton>(Each)->SetOnClicked(FOnClicked());
            break;
        }
    App.RequestDestroyWindow(Window);
    App.Tick();
    return true;
}
#endif
