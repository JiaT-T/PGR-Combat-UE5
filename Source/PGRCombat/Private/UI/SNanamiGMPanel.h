#pragma once

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Widgets/SCompoundWidget.h"

class ATrainingPlayerController;
class UCombatComponent;
class UNanamiOrbComponent;
class UNanamiFormComponent;
class SVerticalBox;
enum class ENanamiOrbColor : uint8;

class SNanamiGMPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SNanamiGMPanel) {}
        SLATE_ARGUMENT(ATrainingPlayerController*, Controller)
        SLATE_EVENT(FSimpleDelegate, OnClose)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event) override;
    virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override;
    virtual void Tick(const FGeometry&, double, float) override;

private:
    void BuildFormControls();
    void Report(bool bSuccess, const FString& Message);
    FReply PlaySkill(FName Action);
    FReply PlayHit(int32 Id);
    FReply ChangeHealth(bool bHeal);
    FReply ChangeOrb(ENanamiOrbColor Color, int32 Delta);
    TSharedRef<SWidget> OrbControls(ENanamiOrbColor Color);

    FSimpleDelegate OnClose;
    TWeakObjectPtr<ATrainingPlayerController> Controller;
    TWeakObjectPtr<UCombatComponent> Combat;
    TWeakObjectPtr<UNanamiOrbComponent> Orbs;
    TWeakObjectPtr<UNanamiFormComponent> Form;
    TSharedPtr<SVerticalBox> Skills;
    TSharedPtr<SVerticalBox> Hits;
    int32 DamageAmount = 500;
    bool bAxe = false;
    FText Feedback;
    FLinearColor FeedbackColor;
};
#endif
