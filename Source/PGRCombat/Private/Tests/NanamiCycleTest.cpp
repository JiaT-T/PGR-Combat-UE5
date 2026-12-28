#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Combat/NanamiResourceRules.h"
#include "Motion/CombatMotionComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Camera/TrainingPlayerController.h"
#include "Training/NanamiTrainingTarget.h"
#include "Training/GardenerOpponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "UI/NanamiAbilityWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"

namespace NanamiCycle
{
    // Fresh world per test. Thunder/Burn use player input only, with -NanamiOrbSeed=1 for a reproducible 5/3 opening.
    struct FScenario
    {
        FAutomationTestBase& Test;
        UWorld* World = AutomationCommon::GetAnyGameWorld();
        APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
        ACharacter* Pawn = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
        UCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<UCombatComponent>() : nullptr;
        UNanamiFormComponent* Form = Pawn ? Pawn->FindComponentByClass<UNanamiFormComponent>() : nullptr;
        UNanamiOrbComponent* Orbs = Pawn ? Pawn->FindComponentByClass<UNanamiOrbComponent>() : nullptr;
        UCombatMotionComponent* Motion = Pawn ? Pawn->FindComponentByClass<UCombatMotionComponent>() : nullptr;
        TArray<TFunction<bool()>> Steps;
        int32 Index = 0;
        double At = 0.0;
        double LastKey = -10.0;
        bool bDown = false;
        bool bFailed = false;
        int64 PreviousId = 0;
        int32 PreCastStock = 0;
        FString Proof;
        int32 VideoFrame = 0;
        bool bSequence = false;
        bool bWatchRoute = false;
        bool bCheckTransfer = false;
        ANanamiTrainingTarget* Target() const
        {
            return CastChecked<ATrainingPlayerController>(PC)->GetTrainingTarget();
        }
        void Capture(const TCHAR* Label)
        {
            if (!bSequence && !Proof.IsEmpty()) FScreenshotRequest::RequestScreenshot(Proof / (FString(Label) + TEXT(".png")), true, false);
        }
        double Now() const { return World->GetTimeSeconds(); }
        double Age() const { return Now() - At; }
        FName Action() const { return Combat->GetActiveActionId(); }
        int64 Id() const { return Combat->GetActiveInstanceId(); }
        float Star() const { return Form->GetStarlight(); }
        int32 SP() const { return Combat->GetUltimateSP(); }
        int32 Charge() const { return Form->GetOverload(); }
        bool Axe() const { return Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe; }
        FNanamiOrbState Balls() const { return Orbs->GetOrbState(); }
        void Key(FKey K, bool Down)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Down ? IE_Pressed : IE_Released, Down ? 1.f : 0.f));
        }

        explicit FScenario(FAutomationTestBase& InTest) : Test(InTest)
        {
            if (!World || !Combat || !Form || !Motion || !Orbs)
            {
                Test.AddError(TEXT("Missing Nanami in game world"));
                bFailed = true;
                return;
            }
            FParse::Value(FCommandLine::Get(), TEXT("PGRProof="), Proof);
            bSequence = !Proof.IsEmpty() && FParse::Param(FCommandLine::Get(), TEXT("PGRSequence"));
            At = Now();
            Delay(.35);
        }

        void Check(bool Ok, const TCHAR* What)
        {
            const FString S = FString::Printf(TEXT("CYCLE step=%d %s t=%.3f action=%s id=%lld pos=%.3f star=%.1f ov=%d sp=%d r=%d b=%d flags=%d%d matrix=%d units=%d stacks=%d bonus=%d"),
                Index, What, Now(), *Action().ToString(), Id(), Motion->GetActionMontagePosition(), Star(), Charge(), SP(),
                Balls().RedStock, Balls().BlueStock, Balls().bRedFollowUp, Balls().bBlueFollowUp, Balls().bRedTriplePing,
                Form->GetHoldUnits(), Form->GetPendingAxeUltimateStacks(), Form->GetResourceBonusPercent(Id()));
            if (Ok) Test.AddInfo(S);
            else { Test.AddError(S); bFailed = true; }
        }
        void Do(TFunction<void()> F)
        {
            Steps.Add([F = MoveTemp(F)]() { F(); return true; });
        }
        void Delay(double Seconds) { Steps.Add([this, Seconds]() { return Age() >= Seconds; }); }
        void Idle() { Steps.Add([this]() { return Action().IsNone(); }); }
        bool Tick()
        {
            if (bFailed || !Steps.IsValidIndex(Index)) return true;
            if (bSequence)
                FScreenshotRequest::RequestScreenshot(Proof / FString::Printf(TEXT("frame%05d.png"), VideoFrame++), true, false);
            if (Age() > 13.) { Check(false, TEXT("Timed out")); return true; }
            if (Steps[Index]()) { ++Index; At = Now(); }
            return bFailed || !Steps.IsValidIndex(Index);
        }
        void Tap(FKey K, FName Want)
        {
            Do([this]() { PreviousId = Id(); LastKey = -10.; bDown = false; });
            Steps.Add([this, K, Want]() {
                if (bDown) { Key(K, false); bDown = false; }
                if (Id() != PreviousId && Action() == Want) return true;
                if (Now() >= LastKey + .14) { Key(K, true); bDown = true; LastKey = Now(); }
                if (Age() > 5.) { Check(false, *FString::Printf(TEXT("Expected %s"), *Want.ToString())); return true; }
                return false;
            });
        }
        void Hold(FKey K, FName Want)
        {
            Do([this, K]() { PreviousId = Id(); Key(K, true); });
            Steps.Add([this, Want]() { return Action() == Want && PreviousId != Id(); });
        }
        void Release(FKey K) { Do([this, K]() { Key(K, false); }); }
        void Fund()
        {
            Do([this]() {
                Check(Star() == 0 && SP() == 0 && Balls().RedStock == 5 && Balls().BlueStock == 3, TEXT("Fresh entry"));
                if (bWatchRoute) Capture(TEXT("entry"));
            });
            Tap(EKeys::One, TEXT("Attack11"));
            Do([this]() { Check(Balls().RedStock == 5 && Balls().bRedFollowUp && !Balls().bBlueFollowUp && !SP(), TEXT("Free opening")); });
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() { Check(Star() == 50 && SP() == 12 && Balls().RedStock == 2 && Balls().bBlueFollowUp && Balls().bRedFollowUp, TEXT("SS direct")); });
            Tap(EKeys::Two, TEXT("Attack22"));
            Do([this]() { Check(Star() == 100 && SP() == 24 && !Balls().BlueStock && !Balls().bBlueFollowUp && !Balls().bRedFollowUp, TEXT("Alternate once")); });
            Idle();
        }
        void EnterAxe(int32 Expected)
        {
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Do([this, Expected]() { Check(Axe() && SP() == Expected && Star() == 100 && FMath::IsNearlyEqual(Form->GetFormShield(), .3f * Combat->GetMaxLife()), TEXT("Tap switch")); });
            Idle();
        }
        void Four(int32 Initial, int32 Fourth)
        {
            for (int32 I = 0; I < 4; ++I)
            {
                Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack6%d"), I + 1)));
                Do([this, I]() { Check(Form->IsEnhancedAxeAction(Id()), TEXT("Axe qualified")); });
                Steps.Add([this, I, Initial, Fourth]() {
                    const int32 Energy[] = {4,12,22,34};
                    const int32 Stars[] = {90,65,35,0};
                    const int32 Overload[] = {30,105,195,300};
                    if (Star() > Stars[I]) return false;
                    Check(Star() == Stars[I] && Charge() == Overload[I] && SP() == FMath::Min(80, Initial + Energy[I] + (I == 3 ? Fourth : 0)), TEXT("Axe paid"));
                    return true;
                });
            }
            Idle();
        }
        void Heavy(int32 Amount, int32 Stacks, int32 Bonus, int32 Energy)
        {
            Hold(EKeys::J, TEXT("Attack42"));
            Release(EKeys::J);
            Do([this, Amount, Energy]() { Check(Star() == 0 && Charge() == Amount && SP() == Energy && !Form->GetPendingAxeUltimateStacks(), TEXT("Heavy merged")); });
            Steps.Add([this, Stacks, Bonus]() {
                if (Charge()) return false;
                Check(Action() == TEXT("Attack42") && Motion->GetActionMontagePosition() >= .74f &&
                    Form->GetPendingAxeUltimateStacks() == Stacks && Form->GetResourceBonusPercent(Id()) == Bonus &&
                    Balls().bBlueTriplePing && Balls().bRedTriplePing, TEXT("Heavy marker"));
                return true;
            });
            Idle();
        }
        void Ultimate(int32 Skill, int32 ExpectedStar, int32 ExpectedBonus)
        {
            const bool IsAxe = Skill == 130836;
            const bool Burn = Skill == 130839;
            if (Form->HasWeapon512326())
                Do([this]() { PreCastStock = Balls().RedStock + Balls().BlueStock; });
            Tap(EKeys::R, IsAxe ? TEXT("Attack52") : TEXT("Attack51"));
            Do([this, Skill, ExpectedStar, ExpectedBonus, Burn]() {
                if (Form->HasWeapon512326())
                    Check(Balls().RedStock + Balls().BlueStock == FMath::Min(16, PreCastStock + 2),
                        TEXT("Weapon award is applied once per cast"));
                const int32 Count = Burn && Target() ? Target()->GetStatus().Heat.Stacks() : 0;
                const int32 Bonus = Burn && !Target() ? 0 : ExpectedBonus;
                Check(Form->GetUltimateSkillId() == Skill && !SP() && Star() == ExpectedStar && Form->GetResourceBonusPercent(Id(), Count) == Bonus
                    && !Form->GetPendingAxeUltimateStacks() && Form->HasBlazingEmblem() == Burn, TEXT("Ultimate locked"));
            });
            Steps.Add([this, Burn, IsAxe, Captured=false, SawReturn=false]() mutable {
                const float Pos = Motion->GetActionMontagePosition();
                const float End = IsAxe ? 5.f : 6.6f;
                if (Pos >= (IsAxe ? 4.55f : 6.25f) + .02f && Pos < End - .01f)
                {
                    SawReturn = true;
                    Check(!Form->HasBlazingEmblem() && Form->GetFieldCast() != Id(), TEXT("190802 before 190801"));
                }
                if (Form->GetFieldCast() != Id() || !Form->HasUltimateField())
                {
                    if (Age() >= 2.1 && !Captured) { Capture(TEXT("cinematic")); Captured = true; }
                    return false;
                }
                Check(SawReturn && Pos >= End - .001f && Pos < End + .15f, TEXT("Field starts at CastTime"));
                Check(Form->IsBurningField() == Burn && (!Burn || Form->HasEmberEmblem()) && !Form->HasBlazingEmblem(), TEXT("Field"));
                return true;
            });
            if (bWatchRoute) WatchStatus(Burn);
            if (bCheckTransfer) WatchTransfer();
            Idle();
            Do([this]() { Check(!Axe() && !Form->GetFormShield() && !Form->GetUltimateSkillId(), TEXT("Sword return")); });
        }

        void ThunderCast()
        {
            Fund();
            EnterAxe(39);
            Four(39, 16);
            Heavy(300, 4, 160, 80);
            Ultimate(130836, 100, 100);
        }
        void Thunder()
        {
            ThunderCast();
            EnterAxe(0);
            Four(0, 0);
            Do([this]() { Check(SP() == 34 && !Star() && Charge() == 300, TEXT("Second rotation without one-shot awards")); });
        }
        void BurnCast(bool bFar = false)
        {
            Fund();
            if (bFar)
            {
                // Place the opponent outside the damaging cylinder but inside
                // 13083111, then leave all subsequent displacement to combat.
                Do([this]() {
                    auto* Enemy = Target() ? Target()->GetGardener() : nullptr;
                    if (!IsValid(Enemy)) { Check(false, TEXT("Gather requires a gardener")); return; }
                    FVector Spot = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 1160.
                        + Pawn->GetActorRightVector() * 240.;
                    Spot.Z = Enemy->GetActorLocation().Z;
                    Enemy->SetActorLocation(Spot);
                });
                Delay(.8);
            }
            Hold(EKeys::Three, TEXT("YellowHold"));
            Do([this]() { Check(SP() == 39 && Star() == 100 && Axe(), TEXT("Hold switch")); });
            Steps.Add([this, Middle = false, Second = false, Pressed = false, Last = 0]() mutable {
                const int32 Units = Form->GetHoldUnits();
                const FName Section = Motion->GetCurrentActionSection();
                if (Units < Last || Units > 20 || Star() != 100 - 5 * Units || SP() != FMath::Min(80, 39 + 3 * Units))
                {
                    Check(false, TEXT("Hold payment sequence")); return true;
                }
                if (Last != Units && Units == 4) Capture(TEXT("accumulate"));
                if (Last != Units && Units == 16) Capture(TEXT("full"));
                Last = Units;
                if (Section == TEXT("Attack45") || Section == TEXT("Attack46"))
                {
                    if (!Middle) Check(Units == 10 && Form->HasBlazingEmblem(), TEXT("Midpoint"));
                    Middle = true;
                    if (Units != 10) Check(false, TEXT("Charge during gap"));
                }
                if (Section == TEXT("Attack47")) Second = true;
                if (Pressed) { Key(EKeys::R, false); Pressed = false; }
                if (Section == TEXT("Attack47") && Units == 15 && !Pressed) { Key(EKeys::R, true); Pressed = true; }
                if (Section == TEXT("Attack48"))
                {
                    Check(Middle && Second && Units == 20 && !Axe() && Form->HasBlazingEmblem() && Balls().bBlueTriplePing &&
                        Form->GetResourceBonusPercent(Id()) == 260, TEXT("Full separation"));
                    return true;
                }
                if (Action() != TEXT("YellowHold")) Check(false, TEXT("Hold was interrupted"));
                return false;
            });
            Release(EKeys::Three);
            Idle();
            Ultimate(130839, 100, 64);
        }
        void Burn()
        {
            BurnCast();
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() >= 2; });
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(SP() == 12 + Form->GetHoldUnits() * 3 && Star() == 100 - 5 * Form->GetHoldUnits(),
                TEXT("Ultimate restores only separation")); });
        }
        void CheckAffixFade(bool bBurn, bool bExpected)
        {
            if (!Target()->GetGardener() || !FApp::CanEverRender()) return;
            TArray<UUserWidget*> Widgets;
            UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UNanamiAbilityWidget::StaticClass(), false);
            if (Widgets.Num() != 1) { Check(false, TEXT("One active battle HUD")); return; }
            const UWidget* Thunder = Widgets[0]->GetWidgetFromName(TEXT("EnemyThunderFade"));
            const UWidget* Fire = Widgets[0]->GetWidgetFromName(TEXT("EnemyFireFade"));
            Check(Thunder && Fire && Thunder->IsVisible() == (bExpected && !bBurn) &&
                Fire->IsVisible() == (bExpected && bBurn) && !Target()->GetStatus().Special.IsActive(),
                TEXT("FadeEffect follows only the active element in the normal row"));
        }

        void WatchStatus(bool bBurn)
        {
            Do([this, bBurn]() {
                if (!Target()) { Check(false, TEXT("Needs training opponent")); return; }
                const auto& S = Target()->GetStatus();
                Check(S.Heat.Stacks() == (bBurn ? 20 : 0) && S.Heat.IsBurning() == bBurn &&
                    S.ArmorLeft > 0.f && (bBurn ? S.FireLeft : S.ThunderLeft) > 0.f && !SP(), TEXT("Route and debuffs"));
                Capture(TEXT("field"));
            });
            Steps.Add([this,bBurn,Hits=-1,Lost=-1,Shot=false,BurnShot=0]() mutable {
                if (Hits < 0) { Hits = Target()->GetHitCount(); Lost = Target()->GetLostHealth(); }
                if (bBurn && !Proof.IsEmpty() && !bSequence)
                {
                    // The last 190873 refresh (f129) expires before the f132 field.
                    static constexpr double Times[] = { .06, .35, 1.2, 9.4, 9.75, 10.1 };
                    static const TCHAR* const Labels[] = { TEXT("release"), TEXT("flame"), TEXT("loop"), TEXT("last"), TEXT("tail"), TEXT("off") };
                    if (BurnShot < UE_ARRAY_COUNT(Times) && Age() >= Times[BurnShot])
                    {
                        const auto& Heat = Target()->GetStatus().Heat;
                        Check(Heat.IsBurning() == (BurnShot < 5), TEXT("Burn FX interval"));
                        if (BurnShot == 4)
                            Check(Target()->GetBurnHits() == 9 && Heat.Remaining() > 0.f && Heat.Remaining() < .03f,
                                TEXT("Nine pulses before expiry"));
                        if (BurnShot == 5)
                            Check(Target()->GetBurnHits() == 10 && Heat.Remaining() == 0.f && !Heat.Stacks(),
                                TEXT("Final pulse clears accumulation and FX"));
                        Capture(Labels[BurnShot++]);
                    }
                }
                if (!Shot && Age() >= 4.)
                {
                    Shot = true;
                    Capture(TEXT("mid"));
                    const auto& Live = Target()->GetStatus();
                    if (Form->HasWeapon512326())
                        Check((bBurn ? Live.FireLeft : Live.ThunderLeft) > 6.9 &&
                            !(bBurn ? Live.ThunderLeft : Live.FireLeft) && Live.ArmorLeft > 0.,
                            TEXT("Weapon refreshes only the field element"));
                    else
                        Check(!Live.ThunderLeft && !Live.FireLeft && Live.ArmorLeft > 0.,
                            TEXT("Field refreshes class skill only"));
                }
                if (Age() < 12.15) return false;
                const auto& S = Target()->GetStatus();
                Check(!Form->HasUltimateField() && !S.Heat.Stacks() && !S.Heat.IsBurning() && !SP() &&
                    Target()->GetHitCount() == Hits && Target()->GetLostHealth() > Lost &&
                    Target()->GetFieldHits() == 12 && Target()->GetBurnHits() == (bBurn ? 10 : 0),
                    TEXT("All periodic damage without basic attack credit"));
                Capture(TEXT("expired"));
                return true;
            });
            Delay(4.5);
            Do([this]() {
                const auto& S = Target()->GetStatus();
                Check(!S.ArmorLeft && !Form->HasEmberEmblem(), TEXT("Class skill and emblem expired"));
                Check(bool(S.FireLeft || S.ThunderLeft) == Form->HasWeapon512326(), TEXT("Weapon tail isolated"));
                Capture(TEXT("clean"));
            });
            if (Form->HasWeapon512326())
            {
                Steps.Add([this, bBurn]() {
                    const auto& S = Target()->GetStatus();
                    return (bBurn ? S.FireLeft : S.ThunderLeft) < .65;
                });
                Do([this,bBurn]() {
                    CheckAffixFade(bBurn, true);
                    Capture(TEXT("affix-expiring"));
                });
                Delay(.85);
                Do([this,bBurn]() {
                    CheckAffixFade(bBurn, false);
                    Check(!Target()->GetStatus().FireLeft && !Target()->GetStatus().ThunderLeft,
                        TEXT("Weapon resistance expires after final field pulse"));
                });
            }
            Delay(.2);
        }
        void StatusThunder() { bWatchRoute = true; ThunderCast(); }
        void StatusBurn() { bWatchRoute = true; BurnCast(); }
        void GatherBurn() { bWatchRoute = true; BurnCast(true); }

        // Preset-only fixtures. Test a short hold and a deliberately out-of-range receiver.
        void ShortHold(bool bMiss)
        {
            Do([this,bMiss]() {
                Check(Target() && Star() == 100, TEXT("Needs full-star preset and target"));
                if (bMiss && Target()) Target()->SetActorLocation(Pawn->GetActorLocation() + FVector(16000.,0.,0.));
            });
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() >= 4; });
            Release(EKeys::Three);
            Idle();
            Do([this,bMiss]() {
                const int32 N = bMiss ? 0 : (Form->HasSSS() ? 8 : 4);
                Check(Form->GetHoldUnits() == 4 && Target()->GetStatus().Heat.Stacks() == N &&
                    !Target()->GetStatus().Heat.IsBurning(), TEXT("One deposit per in-range payment"));
                Combat->SetUltimateSP(80);
            });
            Ultimate(130839, Form->HasSSS() ? 100 : 80, !bMiss && Form->HasSSS() ? 16 : 0);
            Do([this,bMiss]() {
                Check(Target()->GetStatus().Heat.IsBurning() == !bMiss && Target()->GetFieldHits() == (bMiss ? 0 : FMath::FloorToInt(Now() - Form->GetFieldStart()) + 1),
                    TEXT("Empty ignition and field radius"));
                Target()->Place(*Pawn);
                Check(!Target()->GetStatus().Heat.Stacks() && !Target()->GetStatus().ArmorLeft &&
                    !Target()->GetStatus().FireLeft, TEXT("Manual placement cleared status"));
            });
            Delay(1.1);
            Do([this]() { Check(Target()->GetFieldHits() == 1 && !Target()->GetBurnHits(), TEXT("No field backfill")); });
        }
        void StatusPartial() { ShortHold(false); }
        void StatusMiss() { ShortHold(true); }
        void StatusTransfer() { bCheckTransfer = true; BurnCast(); }
        void WatchTransfer()
        {
            Steps.Add([this]() { return Target()->IsDefeated(); });
            Steps.Add([this]() { return !Target()->IsDefeated(); });
            Do([this]() {
                const auto& S = Target()->GetStatus();
                Capture(TEXT("inherited"));
                Check(S.Heat.IsBurning() && S.Heat.Stacks() == 20 && S.Heat.Remaining() < .95f &&
                    !S.FireLeft && !S.ArmorLeft && !Target()->GetHitCount(), TEXT("Only the remaining burn transfers"));
            });
            Delay(1.2);
            Do([this]() { Capture(TEXT("inheritedLoop")); Check(Target()->GetBurnHits() > 0 && !SP(), TEXT("Inherited burn deals damage")); });
        }
        void Rank()
        {
            const int32 First = Form && Form->HasSS() ? 15 : 0;
            const int32 Extra = Form && Form->HasSSS() ? 16 : 0;
            EnterAxe(First);
            Four(First, Extra);
            Do([this, First, Extra]() { Check(SP() == 34 + First + Extra && !Star() && Charge() == 300, TEXT("Uncapped rank rewards")); });
            Heavy(300, Extra ? 4 : 0, Extra ? 160 : 60, FMath::Min(80, 64 + First + Extra));
        }
        void Split()
        {
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() == 4; });
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(Star() == 80 && SP() == 39 && Form->HasBlazingEmblem() && Balls().bRedTriplePing, TEXT("Four payments")); });
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() == 6; });
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(Star() == 50 && SP() == 57, TEXT("No repeated switches or separation awards")); });
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Motion->GetCurrentActionSection() == TEXT("Attack48"); });
            Do([this]() { Check(Star() == 0 && SP() == 80 && Form->GetHoldUnits() == 10 && !Form->IsFirstSeparation() && Form->GetResourceBonusPercent(Id()) == (Target() ? 60 : 160), TEXT("Fifty uses second burst and only a contact spends the bonus")); });
            Release(EKeys::Three);
            Idle();
        }
        void ShortRoute()
        {
            Do([this]() { Form->ConsumeStarlight(50); });
            Hold(EKeys::Three, TEXT("YellowHold"));
            Do([this]() {
                Check(Motion->GetCurrentActionSection() == TEXT("Attack46") &&
                    Star() == 50 && SP() == 15 && !Form->GetHoldUnits(), TEXT("130833 enters without backfill"));
                Capture(TEXT("half"));
            });
            Steps.Add([this]() { return Motion->GetCurrentActionSection() == TEXT("Attack47"); });
            Steps.Add([this]() { return Motion->GetCurrentActionSection() == TEXT("Attack48"); });
            Do([this]() {
                Check(!Form->IsFirstSeparation() && Form->GetHoldUnits() == 10 && !Star() && SP() == 57 &&
                    Form->GetResourceBonusPercent(Id()) == 160, TEXT("Ten payments and one separation"));
                Capture(TEXT("separation"));
            });
            Release(EKeys::Three);
            Idle();
        }
        void Separation()
        {
            Hold(EKeys::Three, TEXT("YellowHold"));
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(SP() == 27 && Star() == 100 && Target() && Target()->GetHitCount(),
                TEXT("Zero payments can still grant SP")); });
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() == 4; });
            Release(EKeys::Three);
            Do([this]() {
                Check(Form->GetResourceBonusPercent(Id()) == 100 && SP() == 39, TEXT("Fuel bonus still ready"));
                PreCastStock = Target()->GetHitCount();
            });
            Steps.Add([this]() { return Target()->GetHitCount() > PreCastStock; });
            Do([this]() { Check(Form->GetResourceBonusPercent(Id()) == 60, TEXT("First contact spent fuel bonus")); });
            Idle();
        }
        void MatrixBoundary()
        {
            Do([this]() { Check(Orbs->TryGrantMatrixPing(), TEXT("Matrix grant")); });
            Steps.Add([this]() { return Orbs->GetMatrixCooldown() <= 2.2f; });
            Tap(EKeys::One, TEXT("Attack11"));
            Do([this]() { Check(Balls().bRedTriplePing, TEXT("Still live during opener")); });
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() {
                Check(Balls().RedStock == 2 && SP() == 12 && !Balls().bRedTriplePing &&
                    Orbs->GetMatrixCooldown() > 0.f, TEXT("Expired before follow-up, pay three"));
            });
            Idle();
        }
        void WeaponStock()
        {
            Do([this]() {
                Orbs->SetTrainingStock(ENanamiOrbColor::Blue, 4);
                Check(Balls().RedStock == 5 && Balls().BlueStock == 4 && Form->HasWeapon512326(),
                    TEXT("Weapon fixture"));
                Combat->SetUltimateSP(80);
            });
            Tap(EKeys::R, TEXT("Attack51"));
            Do([this]() { Check(Balls().RedStock == 6 && Balls().BlueStock == 5,
                TEXT("Second weapon ball changes color at multiple of three")); });
            Idle();
            Do([this]() {
                Orbs->SetTrainingStock(ENanamiOrbColor::Red, 10);
                Combat->SetUltimateSP(80);
            });
            Tap(EKeys::R, TEXT("Attack51"));
            Do([this]() { Check(Balls().RedStock == 10 && Balls().BlueStock == 6, TEXT("One space, one grant")); });
            Idle();
        }
        void MatrixRefresh()
        {
            Do([this]() {
                Check(Orbs->TryGrantMatrixPing(), TEXT("Grant ready"));
                Combat->SetUltimateSP(80);
            });
            Delay(4.);
            Tap(EKeys::R, TEXT("Attack51"));
            // 11s after the grant, 7s after refresh. Cancel in the recovery window.
            Delay(7.);
            Do([this]() { Check(Balls().bBlueTriplePing && Balls().bRedTriplePing, TEXT("Live grant refreshed by ultimate")); });
            Tap(EKeys::One, TEXT("Attack11"));
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() {
                Orbs->RefreshMatrixPing();
                Check(Balls().RedStock == 4 && !Balls().bBlueTriplePing && !Balls().bRedTriplePing, TEXT("Spent grant stays spent"));
            });
            Idle();
        }
        void Matrix()
        {
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() == 10; });
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(Star() == 50 && SP() == 57 && Balls().bRedTriplePing, TEXT("Ready matrix")); });
            Tap(EKeys::One, TEXT("Attack11"));
            Do([this]() { Check(Balls().RedStock == 5 && Balls().bRedTriplePing, TEXT("Opening keeps matrix")); });
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() { Check(Balls().RedStock == 4 && !Balls().bBlueTriplePing && !Balls().bRedTriplePing && SP() == 69 && Star() == 100, TEXT("One stock triple")); });
            Tap(EKeys::Two, TEXT("Attack22"));
            Do([this]() { Check(!Balls().BlueStock && SP() == 80 && !Balls().bBlueFollowUp && !Balls().bRedFollowUp, TEXT("One shared grant")); });
            Idle();
        }

        void LowStock()
        {
            // seed 17 → red 1, blue 7. seed 9 → red 2, blue 6. seed 36 → red 0, blue 8.
            Tap(EKeys::One, TEXT("Attack11"));
            Do([this]() {
                PreviousId = Balls().RedStock;
                Check(PreviousId <= 2 && !Star() && !SP() && Balls().bRedFollowUp == (PreviousId > 0), TEXT("Sparse opening"));
            });
            Steps.Add([this, Last = -1., Held = false, Seen = int64(0)]() mutable {
                if (!Seen) Seen = Id();
                if (Held) { Key(EKeys::One, false); Held = false; }
                if (Id() && Id() != Seen)
                {
                    const int32 Count = 8 - Balls().BlueStock;
                    const bool ExpectedSS = Form->HasSS() && Count > 0;
                    Check(Action() == (Count ? FName(TEXT("Attack12")) : FName(TEXT("Attack11"))) && !Balls().RedStock &&
                        Balls().bRedFollowUp == ExpectedSS && Balls().bBlueFollowUp == ExpectedSS && Star() == 10 * Count &&
                        SP() == (Count == 2 ? 7 : Count == 1 ? 3 : 0), TEXT("Low stock result"));
                    return true;
                }
                if (Now() >= Last + .15) { Key(EKeys::One, true); Held = true; Last = Now(); }
                return false;
            });
            Tap(EKeys::One, TEXT("Attack11"));
            Delay(3.3);
            Do([this]() { Check(!Balls().bRedFollowUp && !Balls().bBlueFollowUp && !Balls().RedStock, TEXT("No phantom follow-up")); });
            Idle();
            Do([this]() { Key(EKeys::Three, true); });
            Delay(.45);
            Release(EKeys::Three);
            Delay(.5);
            Do([this]() { Check(!Axe() && Action().IsNone() && Star() < 50 && !Form->HasBlazingEmblem(), TEXT("Underfunded hold denied")); });
            Do([this]() { Key(EKeys::Three, true); });
            Release(EKeys::Three);
            Delay(.25);
            Do([this]() { Check(!Axe() && Action().IsNone(), TEXT("Underfunded tap denied")); });
        }
        void FullHeavy()
        {
            EnterAxe(15);
            Heavy(150, 2, 180, 45);
            Tap(EKeys::Three, TEXT("YellowAxeToSword"));
            Do([this]() { Check(!Axe() && !Form->GetPendingAxeUltimateStacks() && !Form->GetFormShield(), TEXT("Disassembly clears stacks")); });
            Idle();
            Tap(EKeys::One, TEXT("Attack11"));
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() { Check(Star() == 50 && SP() == 57 && Balls().RedStock == 4, TEXT("Heavy matrix applies once")); });
            Idle();
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Motion->GetCurrentActionSection() == TEXT("Attack48"); });
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(SP() == 80 && Form->HasBlazingEmblem(), TEXT("Ready to wait for expiry")); });
            Delay(6.0);
            Do([this]() { Check(!Form->HasBlazingEmblem(), TEXT("Expired before cast")); });
            Ultimate(130837, 100, 0);
        }
        void Overflow()
        {
            EnterAxe(15);
            Four(15, 16);
            // Boundary setup only. Existing 300, externally restored 100 and +50 must cap before the marker.
            Do([this]() { Form->AddStarlight(100.f); });
            Heavy(300, 4, 210, 80);
            Ultimate(130836, 100, 100);
        }
        void RepeatUltimate()
        {
            Do([this]() { Form->ConsumeStarlight(100.f); Combat->SetUltimateSP(80); });
            Ultimate(130837, 100, 0);
            Do([this]() { Form->ConsumeStarlight(70.f); Combat->SetUltimateSP(80); });
            Ultimate(130837, 30, 0);
            Do([this]() { Check(!Balls().bRedTriplePing && !Balls().bBlueTriplePing, TEXT("No matrix created by ultimate")); });
        }
        void Dodge()
        {
            Steps.Add([this, Last = -2., Down = false, Seen = int64(0), Starts = 0, Depleted = -1.]() mutable {
                if (Down) { Key(EKeys::LeftShift, false); Down = false; }
                if (Id() && Id() != Seen)
                {
                    Seen = Id();
                    ++Starts;
                    if (Depleted >= 0.)
                    {
                        Check(Now() - Depleted >= 1.96 && Now() - Depleted < 3.6 && Combat->GetDodgeDisplayFraction() < .02f,
                            TEXT("Partial recovery permits dodge"));
                        return true;
                    }
                    if (Combat->IsDodgeDisplayDepleted())
                    {
                        Check(Starts >= 4 && Starts <= 7 && Combat->GetDodgeDisplayFraction() == 0.f, TEXT("Depleted"));
                        Depleted = Now();
                    }
                }
                if (Depleted >= 0. && Now() - Depleted < 1.92 && !Combat->IsDodgeDisplayDepleted())
                    Check(false, TEXT("Depleted lock ended early"));
                if (Now() - Last > .07) { Key(EKeys::LeftShift, true); Down = true; Last = Now(); }
                return false;
            });
            Idle();
            Delay(2.4);
            Do([this]() { Check(Combat->GetDodgeDisplayFraction() > 0 && !Combat->IsDodgeDisplayDepleted(), TEXT("Recovery continues")); });
        }

        // Controlled damage fixture. No enemy, target selection or hit detection is assumed.
        void SimulateBasicHit()
        {
            AActor* Receiver = World->SpawnActor<AActor>();
            if (!Receiver) { Check(false, TEXT("Spawn receiver")); return; }
            Receiver->SetCanBeDamaged(true);
            UGameplayStatics::ApplyDamage(Receiver, 5.f, PC, Pawn, nullptr);
            Receiver->Destroy();
        }
        void Hit()
        {
            Tap(EKeys::J, TEXT("Attack01"));
            Delay(1.7);
            Do([this]() { Check(!SP() && Balls().RedStock + Balls().BlueStock == 8, TEXT("Empty swing")); });
            Idle();
            Tap(EKeys::J, TEXT("Attack01"));
            Do([this]() { SimulateBasicHit(); SimulateBasicHit(); Check(SP() == 1, TEXT("SP once per instance")); });
            Delay(1.68);
            Do([this]() { Check(Balls().RedStock + Balls().BlueStock == 8, TEXT("Isolated hit ages out")); });
            Idle();
            Tap(EKeys::J, TEXT("Attack01"));
            Do([this]() { SimulateBasicHit(); });
            Delay(.92);
            Do([this]() { SimulateBasicHit(); });
            Delay(.69);
            Do([this]() { Check(Balls().RedStock + Balls().BlueStock == 9 && SP() == 2, TEXT("Sustained hit +1")); });
            Delay(1.55);
            Do([this]() { Check(Balls().RedStock + Balls().BlueStock == 9, TEXT("Stopped hitting")); });
            Idle();
            Do([this]() {
                Orbs->SetTrainingStock(ENanamiOrbColor::Red, 16);
                Check(Balls().RedStock + Balls().BlueStock == 16, TEXT("Capacity fixture")); });
            Tap(EKeys::J, TEXT("Attack01"));
            Do([this]() { SimulateBasicHit(); });
            Delay(.9);
            Do([this]() { SimulateBasicHit(); });
            Delay(.8);
            Do([this]() { Check(Balls().RedStock + Balls().BlueStock == 16 && SP() == 3, TEXT("No overflow")); });
        }
        void Shield()
        {
            EnterAxe(15);
            Do([this]() {
                const float Max = Combat->GetMaxLife();
                UGameplayStatics::ApplyDamage(Pawn, 200.f, nullptr, nullptr, nullptr);
                Check(Combat->GetCurrentLife() == Max && FMath::IsNearlyEqual(Form->GetFormShield(), .3f * Max - 200.f, .01f), TEXT("Shield absorbs"));
                UGameplayStatics::ApplyDamage(Pawn, .3f * Max, nullptr, nullptr, nullptr);
                Check(Combat->GetCurrentLife() == Max - 200.f && !Form->GetFormShield(), TEXT("Shield overflow"));
            });
            Tap(EKeys::Three, TEXT("YellowAxeToSword"));
            Do([this]() { Check(!Form->GetFormShield() && !Axe(), TEXT("Shield removed")); });
        }

        void Guard()
        {
            Tap(EKeys::One, TEXT("Attack11"));
            Do([this]() {
                Check(!Orbs->TryGuardContact(nullptr) && !Orbs->TryGuardContact(Pawn) && Balls().Stars == 0, TEXT("No invented guard"));
                AActor* Source = World->SpawnActor<AActor>();
                const int64 Opener = Id();
                UGameplayStatics::ApplyDamage(Pawn, 100.f, nullptr, Source, nullptr);
                Check(Action() == TEXT("Attack40") && Id() != Opener &&
                    FMath::IsNearlyEqual(Motion->GetActionMontagePosition(), .25f), TEXT("130824 enters at frame 5"));
                UGameplayStatics::ApplyDamage(Pawn, 100.f, nullptr, Source, nullptr);
                Check(Combat->GetCurrentLife() == Combat->GetMaxLife() && Balls().Stars == 1 && !Orbs->TryGuardContact(Source), TEXT("External guard once"));
                Source->Destroy();
            });
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() {
                Check(!Balls().Stars && Orbs->HasCrystalProtection() && Balls().bBlueFollowUp && Form->GetResourceBonusPercent(Id()) == 60,
                    TEXT("Crystal consumed without losing SS"));
                UGameplayStatics::ApplyDamage(Pawn, 100.f, nullptr, nullptr, nullptr);
                Check(Combat->GetCurrentLife() == Combat->GetMaxLife() - 50.f, TEXT("Crystal protection"));
            });
            Delay(1.3);
            Do([this]() { Check(!Orbs->HasCrystalProtection(), TEXT("Crystal protection ended")); });
            Idle();
            Delay(.35);
            Tap(EKeys::Two, TEXT("Attack21"));
            Do([this]() { Check(Orbs->TryGuardContact(Pawn, 13082404) && Action() == TEXT("Attack40") && Balls().Stars == 2, TEXT("Identified mark shockwave grants two")); });
            Tap(EKeys::Two, TEXT("Attack22"));
            Do([this]() { Check(Balls().Stars == 1 && !Balls().BlueStock && Balls().bBlueFollowUp && Balls().bRedFollowUp,
                TEXT("One crystal per ping and empty blue")); });
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() { Check(!Balls().Stars && !Balls().RedStock && !Balls().bBlueFollowUp && !Balls().bRedFollowUp, TEXT("Last crystal")); });
            Idle();
            Tap(EKeys::Two, TEXT("Attack21"));
            Delay(.62);
            Do([this]() { Check(!Orbs->TryGuardContact(Pawn, 13082404) && !Balls().Stars, TEXT("Late guard denied")); });
        }
        void GuardBranch()
        {
            // Actual blue opener places a mark. The incoming hit consumes that mark instead of
            // creating a second pulse, and the opener's scheduled callbacks cannot start a new attack.
            Do([this]() { Check(Target() != nullptr, TEXT("Training opponent present")); });
            Tap(EKeys::Two, TEXT("Attack21"));
            Steps.Add([this]() { return Target()->HasActiveMark(); });
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, 100.f, nullptr, Target(), nullptr);
                Check(Action() == TEXT("Attack40") && Balls().Stars == 1, TEXT("Blue guard at a marked attacker"));
            });
            Delay(.46);
            Do([this]() {
                Check(Target()->GetHitCount() == 2 && !Target()->HasActiveMark() && SP() == 0,
                    TEXT("Only the original blue and forced mark landed"));
            });
            Tap(EKeys::J, TEXT("Attack01"));
            Idle();
            Tap(EKeys::One, TEXT("Attack11"));
            Do([this]() {
                PreCastStock = Target()->GetHitCount();
                Check(Orbs->TryGuardContact(Pawn, 13082404) && Action() == TEXT("Attack40") && Balls().Stars == 2,
                    TEXT("13082404 response caps crystals"));
            });
            Delay(.28);
            Do([this]() {
                Check(Target()->GetHitCount() == PreCastStock && Action() == TEXT("Attack40"),
                    TEXT("Shockwave does not reflect or retain the opener"));
                Check(Combat->TryCancelForMovement() && !Id(), TEXT("Movement takes over guard recovery"));
            });
        }
        void Expiry()
        {
            Hold(EKeys::Three, TEXT("YellowHold"));
            Steps.Add([this]() { return Form->GetHoldUnits() == 2; });
            Release(EKeys::Three);
            Idle();
            Do([this]() { Check(Balls().bRedTriplePing && Form->HasBlazingEmblem(), TEXT("Grant on separation")); });
            Delay(6.8);
            Do([this]() {
                Check(!Balls().bRedTriplePing && !Balls().bBlueTriplePing && !Form->HasBlazingEmblem(), TEXT("Matrix and blazing timeout"));
                Orbs->TryGrantMatrixPing();
                Check(!Balls().bRedTriplePing, TEXT("Matrix cooldown"));
            });
            Delay(2.);
            Do([this]() { Orbs->TryGrantMatrixPing(); Check(Balls().bRedTriplePing, TEXT("Matrix ready again")); });
        }
        void HoldCap()
        {
            // Remove rank-only SP from the fixture to make every five-star debit observable below the 80 cap.
            Hold(EKeys::Three, TEXT("YellowHold"));
            Do([this]() { Check(Form->GetRank() == ENanamiRank::S && SP() == 0, TEXT("S energy baseline")); });
            Steps.Add([this]() {
                if (Motion->GetCurrentActionSection() == TEXT("Attack48"))
                {
                    Check(SP() == 72 && Form->GetHoldUnits() == 20 && !Star(), TEXT("60 earned plus 12 for separation")); return true;
                }
                if (SP() != 3 * Form->GetHoldUnits()) Check(false, TEXT("SP diverged from paid units"));
                return false;
            });
            Release(EKeys::Three);
            Idle();
        }
        // These scenarios use the live montage cursor instead of elapsed wall time:
        // the same check must hold across render rates and hit stop.
        void AtCursor(FName Current, float Time, TFunction<void()> Function)
        {
            Steps.Add([this, Current, Time, Fn = MoveTemp(Function)]() {
                if (Motion->GetActionMontagePosition() + UE_KINDA_SMALL_NUMBER < Time) return false;
                Check(Action() == Current, TEXT("Expected source before cancellation"));
                Fn();
                return true;
            });
        }

        void DefensePriority()
        {
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            AtCursor(TEXT("YellowSwordToAxe"), 1.04f, [this]() {
                Combat->SetUltimateSP(80);
                const auto Press = [this](ECombatCommand C) { return Combat->SubmitInput(C, ECombatInputPhase::Pressed); };
                Check(Press(ECombatCommand::Ultimate) == ECombatInputResult::Buffered &&
                    Combat->SubmitInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed, Pawn->GetActorForwardVector()) == ECombatInputResult::Buffered &&
                    Press(ECombatCommand::Ultimate) == ECombatInputResult::Rejected &&
                    Press(ECombatCommand::BasicAttack) == ECombatInputResult::Rejected &&
                    Press(ECombatCommand::BlueOrb) == ECombatInputResult::Rejected &&
                    !Combat->TryCancelForMovement() && SP() == 80 && Combat->GetDodgeDisplayFraction() == 1.f,
                    TEXT("Dodge survives competing inputs without spending early"));
            });
            Steps.Add([this]() { return Action() == TEXT("DodgeTravel"); });
            Do([this]() {
                Check(SP() == 80 && Star() == 100 && Balls().BlueStock == 3 && Combat->GetDodgeDisplayFraction() < .8f,
                    TEXT("Only the committed dodge was paid"));
            });
            Idle();
            Tap(EKeys::J, TEXT("Attack61"));
        }

        void GuardRetiresInput()
        {
            Tap(EKeys::One, TEXT("Attack11"));
            AtCursor(TEXT("Attack11"), .35f, [this]() {
                Check(Combat->SubmitInput(ECombatCommand::RedOrb, ECombatInputPhase::Pressed) == ECombatInputResult::Buffered,
                    TEXT("Follow-up buffered inside the guard interval"));
                AActor* Source = World->SpawnActor<AActor>();
                UGameplayStatics::ApplyDamage(Pawn, 100.f, nullptr, Source, nullptr);
                UGameplayStatics::ApplyDamage(Pawn, 100.f, nullptr, Source, nullptr);
                Check(Action() == TEXT("Attack40") && Balls().Stars == 1 &&
                    Combat->GetCurrentLife() == Combat->GetMaxLife(), TEXT("One guard wins both contacts"));
                Source->Destroy();
            });
            Idle();
            Do([this]() {
                Check(!SP() && Star() == 0.f && Balls().RedStock == 5 && Balls().Stars == 1,
                    TEXT("No stale follow-up on guard recovery"));
            });
        }

        void SmashClock()
        {
            Do([this]() { Form->AddStarlight(100.f); });
            EnterAxe(15);
            Hold(EKeys::J, TEXT("Attack42"));
            Release(EKeys::J);
            const auto Start = MakeShared<double>(0.);
            AtCursor(TEXT("Attack42"), 1.f, [this, Start]() {
                Check(Target() && Target()->GetGardener(), TEXT("Smash timing requires a gardener"));
                *Start = Now() - Motion->GetActionMontagePosition();
                if (Target()) PreCastStock = Target()->GetHitCount();
            });
            AtCursor(TEXT("Attack42"), 2.1f, [this, Start]() {
                const double Stop = Now() - *Start - Motion->GetActionMontagePosition();
                const int32 Hits = Target()->GetHitCount() - PreCastStock;
                UE_LOG(LogTemp, Display, TEXT("CONTACT observed smash delay=%.5f hits=%d"), Stop, Hits);
                Check(Hits == 3 && FMath::Abs(Stop - .15) < .007,
                    TEXT("Contact delay matches both launcher stops regardless of display rate"));
            });
            Tap(EKeys::LeftShift, TEXT("DodgeBack"));
            AtCursor(TEXT("DodgeBack"), .20f, [this]() {
                Check(Combat->IsDodging(), TEXT("Following dodge owns its playback rate"));
            });
        }

        void BlueGather()
        {
            Tap(EKeys::One, TEXT("Attack11"));
            Tap(EKeys::One, TEXT("Attack12"));
            Tap(EKeys::Two, TEXT("Attack22"));
            AtCursor(TEXT("Attack22"), .23f, [this]() {
                auto* Enemy = Target() ? Target()->GetGardener() : nullptr;
                if (!IsValid(Enemy)) { Check(false, TEXT("Blue test needs gardener")); return; }
                FVector Spot = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 460.
                    + Pawn->GetActorRightVector() * 240.;
                Spot.Z = Enemy->GetActorLocation().Z;
                Enemy->SetActorLocation(Spot);
                Capture(TEXT("blue-start"));
            });
            AtCursor(TEXT("Attack22"), .54f, [this]() {
                const FVector Offset = Target()->GetGardener()->Feet() - Pawn->GetActorLocation();
                const double Lateral = FMath::Abs(FVector::DotProduct(Offset, Pawn->GetActorRightVector()));
                Check(Lateral < 85. && Star() == 100 && SP() == 24, TEXT("190839 pulls towards fixed disk without extra rewards"));
                Capture(TEXT("blue-pull"));
            });
            Idle();
        }

        void ChainBoundaries()
        {
            using W = ECombatChainWindow;
            Tap(EKeys::J, TEXT("Attack01"));
            AtCursor(TEXT("Attack01"), .14f, [this]() {
                Check(Motion->GetBasicFollowUpWindow() == W::Buffer && !Combat->TryCancelForMovement(),
                    TEXT("First light accepts early input without movement"));
                Check(Combat->SubmitInput(ECombatCommand::BasicAttack, ECombatInputPhase::Pressed) == ECombatInputResult::Buffered,
                    TEXT("One early press is enough"));
            });
            Steps.Add([this]() { return Action() == TEXT("Attack02"); });
            AtCursor(TEXT("Attack02"), .11f, [this]() {
                Check(Motion->GetBasicFollowUpWindow() == W::Closed, TEXT("Outside 0.3 s buffer"));
            });
            AtCursor(TEXT("Attack02"), .34f, [this]() {
                Check(Motion->GetBasicFollowUpWindow() == W::Buffer, TEXT("Inside second buffer"));
            });
            AtCursor(TEXT("Attack02"), .5f, [this]() {
                Check(Motion->GetBasicFollowUpWindow() == W::Chain && Motion->IsMoveCancelWindowOpen(),
                    TEXT("Second chain and move open at 0.50"));
            });
            AtCursor(TEXT("Attack02"), .8f, [this]() {
                Check(Combat->CanRestartBasicAttack(), TEXT("At 0.80 continuation expires"));
            });
            Tap(EKeys::J, TEXT("Attack01"));
            Do([this]() { Check(Combat->SubmitInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed)
                == ECombatInputResult::Started, TEXT("Dodge can interrupt an opening light")); });
            AtCursor(TEXT("DodgeBack"), .3f, [this]() {
                Check(Motion->GetBasicFollowUpWindow() == W::Buffer && !Combat->TryCancelForMovement(),
                    TEXT("Sword dodge buffers before recovery"));
            });
            Tap(EKeys::J, TEXT("Attack01"));
            Tap(EKeys::J, TEXT("Attack02"));
            Tap(EKeys::J, TEXT("Attack03"));
            Tap(EKeys::J, TEXT("Attack04"));
            AtCursor(TEXT("Attack04"), 1.40f, [this]() {
                Check(!Combat->TryCancelForMovement(), TEXT("Fourth protected until cast ends"));
            });
            AtCursor(TEXT("Attack04"), 1.5f, [this]() {
                Check(Combat->TryCancelForMovement() && !Id(), TEXT("Fourth move at 1.5"));
            });
        }

        void SwordRecovery()
        {
            // A single late press must restart immediately. Retrying until
            // Attack01 plays could hide a wrong continuation on the first press.
            const auto Restart = [this](FName ActionId, float End) {
                AtCursor(ActionId, End, [this]() {
                    const int64 Previous = Id();
                    Check(Combat->CanRestartBasicAttack(), TEXT("Sword continuation expired"));
                    const auto Result = Combat->SubmitInput(ECombatCommand::BasicAttack, ECombatInputPhase::Pressed);
                    Check(Result == ECombatInputResult::Started && Id() != Previous && Action() == TEXT("Attack01"),
                        TEXT("One recovery press restarts at Attack01"));
                });
            };
            Tap(EKeys::J, TEXT("Attack01"));
            Restart(TEXT("Attack01"), .60f);
            Tap(EKeys::J, TEXT("Attack02"));
            Restart(TEXT("Attack02"), .80f);
            Tap(EKeys::J, TEXT("Attack02"));
            Tap(EKeys::J, TEXT("Attack03"));
            Restart(TEXT("Attack03"), 2.f);
        }

        void AxeDodgeResume()
        {
            Do([this]() { Form->AddStarlight(100.f); });
            EnterAxe(15);
            Tap(EKeys::J, TEXT("Attack61"));
            AtCursor(TEXT("Attack61"), .12f, [this]() {
                Check(Combat->SubmitInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed) == ECombatInputResult::Started &&
                    Form->GetAxeDodgeFollowUp() == TEXT("Attack61") && Star() == 100, TEXT("Before 190856 repeat first"));
            });
            Tap(EKeys::J, TEXT("Attack61"));
            AtCursor(TEXT("Attack61"), .36f, [this]() {
                Check(Star() == 90 && Charge() == 30 && SP() == 19, TEXT("Only completed first paid"));
                Check(Combat->SubmitInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed) == ECombatInputResult::Started &&
                    Form->GetAxeDodgeFollowUp() == TEXT("Attack62"), TEXT("After 190856 retain second"));
            });
            Tap(EKeys::J, TEXT("Attack62"));
            AtCursor(TEXT("Attack62"), .95f, [this]() {
                Check(Star() == 65 && Charge() == 105 && SP() == 27, TEXT("Second paid once"));
                Check(Combat->SubmitInput(ECombatCommand::Dodge, ECombatInputPhase::Pressed) == ECombatInputResult::Started &&
                    Form->GetAxeDodgeFollowUp() == TEXT("Attack63"), TEXT("Second to third stored"));
            });
            Delay(2.1);
            Do([this]() { Check(Form->GetAxeDodgeFollowUp().IsNone(), TEXT("190853 expires")); });
            Tap(EKeys::J, TEXT("Attack61"));
        }

        void OrbWindows()
        {
            using W = ECombatChainWindow;
            Tap(EKeys::One, TEXT("Attack11"));
            AtCursor(TEXT("Attack11"), .22f, [this]() {
                Check(Motion->GetChainWindow() == W::Closed &&
                    Combat->SubmitInput(ECombatCommand::BlueOrb, ECombatInputPhase::Pressed) == ECombatInputResult::Rejected,
                    TEXT("Too early to alternate colors"));
            });
            AtCursor(TEXT("Attack11"), .36f, [this]() {
                Check(Motion->GetChainWindow() == W::Buffer &&
                    Combat->SubmitInput(ECombatCommand::BlueOrb, ECombatInputPhase::Pressed) == ECombatInputResult::Buffered,
                    TEXT("Blue retained once within 0.2"));
            });
            Steps.Add([this]() { return Action() == TEXT("Attack21"); });
            AtCursor(TEXT("Attack21"), .36f, [this]() {
                Check(Combat->SubmitInput(ECombatCommand::BlueOrb, ECombatInputPhase::Pressed) == ECombatInputResult::Buffered &&
                    Balls().BlueStock == 3 && Star() == 0, TEXT("Pending follow-up does not pay"));
            });
            Steps.Add([this]() { return Action() == TEXT("Attack22"); });
            Do([this]() { Check(Balls().BlueStock == 0 && Star() == 50 && SP() == 12, TEXT("Only committed blue spent")); });
            Tap(EKeys::One, TEXT("Attack12"));
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            AtCursor(TEXT("YellowSwordToAxe"), .91f, [this]() {
                Check(Motion->GetChainWindow(true) == W::Closed && !Combat->TryCancelForMovement(), TEXT("No early switch back"));
            });
            AtCursor(TEXT("YellowSwordToAxe"), 1.04f, [this]() {
                Check(Combat->SubmitInput(ECombatCommand::YellowOrb, ECombatInputPhase::Released) == ECombatInputResult::Buffered,
                    TEXT("Switch back buffered"));
            });
            Steps.Add([this]() { return Action() == TEXT("YellowAxeToSword"); });
            AtCursor(TEXT("YellowAxeToSword"), .60f, [this]() {
                Combat->SetUltimateSP(80);
                Check(Combat->SubmitInput(ECombatCommand::Ultimate, ECombatInputPhase::Pressed) == ECombatInputResult::Buffered &&
                    Combat->SubmitInput(ECombatCommand::BasicAttack, ECombatInputPhase::Pressed) == ECombatInputResult::Rejected &&
                    !Combat->TryCancelForMovement() && SP() == 80, TEXT("Ultimate wins without early debit"));
            });
            Steps.Add([this]() { return Action() == TEXT("Attack51"); });
            AtCursor(TEXT("Attack51"), 6.4f, [this]() {
                Check(!SP() && !Combat->TryCancelForMovement() &&
                    Combat->SubmitInput(ECombatCommand::BasicAttack, ECombatInputPhase::Pressed) == ECombatInputResult::Buffered,
                    TEXT("Ultimate still protected before 6.6"));
            });
            Steps.Add([this]() { return Action() == TEXT("Attack01"); });
        }

        void HeavyRelease()
        {
            Do([this]() { Form->AddStarlight(100.f); });
            EnterAxe(15);
            Tap(EKeys::J, TEXT("Attack61"));
            Tap(EKeys::J, TEXT("Attack62"));
            Tap(EKeys::J, TEXT("Attack63"));
            Do([this]() { Key(EKeys::J, true); });
            AtCursor(TEXT("Attack63"), .58f, [this]() { Key(EKeys::J, false); });
            AtCursor(TEXT("Attack63"), 1.2f, [this]() {
                Check(Star() == 35 && Charge() == 195 && SP() == 37 && Combat->TryCancelForMovement(),
                    TEXT("Released before frame 22, no late smash or ghost tap"));
            });
        }

        void HeavyGate()
        {
            Do([this]() { Form->AddStarlight(100.f); });
            EnterAxe(15);
            Tap(EKeys::J, TEXT("Attack61"));
            Tap(EKeys::J, TEXT("Attack62"));
            Tap(EKeys::J, TEXT("Attack63"));
            Do([this]() { Check(Star() == 65 && Charge() == 105, TEXT("Two reserved attacks paid")); Key(EKeys::J, true); });
            AtCursor(TEXT("Attack63"), 1.03f, [this]() {
                Check(Star() == 35 && Charge() == 195 && !Combat->TryCancelForMovement(),
                    TEXT("Third strike retained until heavy gate at frame 22"));
            });
            Steps.Add([this]() { return Action() == TEXT("Attack42"); });
            Release(EKeys::J);
            AtCursor(TEXT("Attack42"), 1.4f, [this]() {
                Check(!Motion->IsMoveCancelWindowOpen() && Motion->GetDodgeWindow() == ECombatChainWindow::Closed,
                    TEXT("Heavy still committed during ground impact"));
            });
            AtCursor(TEXT("Attack42"), 1.7f, [this]() {
                Check(Motion->IsMoveCancelWindowOpen() && Motion->GetDodgeWindow() == ECombatChainWindow::Chain,
                    TEXT("Heavy recovery at frame 34"));
            });
            Tap(EKeys::J, TEXT("Attack61"));
        }

        void ExitWindows()
        {
            for (const bool First : {true, false})
            {
                Do([this]() { Form->AddStarlight(100.f); });
                Hold(EKeys::Three, TEXT("YellowHold"));
                if (!First) Steps.Add([this]() { return Form->GetHoldUnits() == 12; });
                Release(EKeys::Three);
                Steps.Add([this]() { return Motion->GetCurrentActionSection() == TEXT("Attack48"); });
                Do([this, First]() {
                    Check(Form->IsFirstSeparation() == First && !Axe() && (First ? Form->GetHoldUnits() == 0 : Form->GetHoldUnits() == 12),
                        TEXT("Correct exit without extra fuel ticks"));
                });
                Steps.Add([this, First]() {
                    float Start, End;
                    if (!Motion->GetActionSectionRange(TEXT("Attack48"), Start, End)) return false;
                    if (Motion->GetActionMontagePosition() < Start + .55f) return false;
                    Check(Motion->IsMoveCancelWindowOpen() == First &&
                        Motion->GetUltimateWindow() == (First ? ECombatChainWindow::Chain : ECombatChainWindow::Buffer),
                        TEXT("Short and long separation gates differ"));
                    return true;
                });
                Tap(EKeys::J, TEXT("Attack01"));
                Idle();
            }
        }

        void NoBonusOnCancel()
        {
            EnterAxe(15);
            for (int32 I = 0; I < 3; ++I)
            {
                Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack6%d"), I + 1)));
                Steps.Add([this, I]() { const int32 Values[] = {90,65,35}; return Star() == Values[I]; });
            }
            Tap(EKeys::J, TEXT("Attack64"));
            Tap(EKeys::Three, TEXT("YellowAxeToSword"));
            Do([this]() { Check(Star() == 35 && Charge() == 195 && SP() == 37, TEXT("Abort before fourth marker")); });
            Idle();
            Do([this]() { Form->AddStarlight(65.f); Combat->SetUltimateSP(0); });
            EnterAxe(0);
            for (int32 I = 0; I < 4; ++I)
            {
                Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack6%d"), I + 1)));
                Steps.Add([this, I]() { const int32 Values[] = {90,65,35,0}; return Star() == Values[I]; });
            }
            Do([this]() { Check(SP() == 50 && Charge() == 300, TEXT("First paid fourth still eligible")); });
        }

    };
    using FBuild = void (FScenario::*)();
    bool Run(FAutomationTestBase& Test, FBuild Build)
    {
        TSharedRef<FScenario> Runner = MakeShared<FScenario>(Test);
        if (Runner->bFailed) return false;
        ((*Runner).*Build)();
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Runner]() { return Runner->Tick(); }));
        return true;
    }
}

#define NANAMI_CYCLE_CASE(Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiCycle##Name, "PGR.Nanami.Cycle." #Name, EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter) \
    bool FNanamiCycle##Name::RunTest(const FString&) { return NanamiCycle::Run(*this, &NanamiCycle::FScenario::Name); }

NANAMI_CYCLE_CASE(Thunder)
NANAMI_CYCLE_CASE(Burn)
NANAMI_CYCLE_CASE(StatusBurn)
NANAMI_CYCLE_CASE(GatherBurn)
NANAMI_CYCLE_CASE(StatusThunder)
NANAMI_CYCLE_CASE(StatusPartial)
NANAMI_CYCLE_CASE(StatusMiss)
NANAMI_CYCLE_CASE(StatusTransfer)
NANAMI_CYCLE_CASE(Rank)
NANAMI_CYCLE_CASE(Split)
NANAMI_CYCLE_CASE(Matrix)
NANAMI_CYCLE_CASE(ShortRoute)
NANAMI_CYCLE_CASE(Separation)
NANAMI_CYCLE_CASE(MatrixRefresh)
NANAMI_CYCLE_CASE(MatrixBoundary)
NANAMI_CYCLE_CASE(WeaponStock)
NANAMI_CYCLE_CASE(LowStock)
NANAMI_CYCLE_CASE(FullHeavy)
NANAMI_CYCLE_CASE(Overflow)
NANAMI_CYCLE_CASE(RepeatUltimate)
NANAMI_CYCLE_CASE(Dodge)
NANAMI_CYCLE_CASE(Hit)
NANAMI_CYCLE_CASE(Shield)
NANAMI_CYCLE_CASE(Guard)
NANAMI_CYCLE_CASE(GuardBranch)
NANAMI_CYCLE_CASE(Expiry)
NANAMI_CYCLE_CASE(HoldCap)
NANAMI_CYCLE_CASE(DefensePriority)
NANAMI_CYCLE_CASE(GuardRetiresInput)
NANAMI_CYCLE_CASE(BlueGather)
NANAMI_CYCLE_CASE(SmashClock)
NANAMI_CYCLE_CASE(ChainBoundaries)
NANAMI_CYCLE_CASE(SwordRecovery)
NANAMI_CYCLE_CASE(AxeDodgeResume)
NANAMI_CYCLE_CASE(HeavyGate)
NANAMI_CYCLE_CASE(OrbWindows)
NANAMI_CYCLE_CASE(HeavyRelease)
NANAMI_CYCLE_CASE(ExitWindows)
NANAMI_CYCLE_CASE(NoBonusOnCancel)
#undef NANAMI_CYCLE_CASE

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiResourceRules, "PGR.Nanami.Resources",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FNanamiResourceRules::RunTest(const FString&)
{
    using namespace NanamiResources;
    int32 RedTotal = 0;
    for (int32 Seed = 0; Seed < 8192; ++Seed)
    {
        FRandomStream Rng(Seed);
        FEntry Entry;
        Entry.Prepare(Rng);
        int32 Count = 0, Triples = 0;
        const auto Grant = [&](int32 Color, int32 Amount) {
            if (Color != 1 && Color != 2) AddError(TEXT("Unexpected color"));
            if (Color == 1) RedTotal += Amount;
            Count += Amount;
            if (Amount == 3) ++Triples;
        };
        for (int32 F = 0; F <= 6; ++F)
        {
            Entry.Advance(F, Rng, Grant);
            if (Count != (F < 5 ? FMath::Min(F + 2, 5) : 8)) AddError(TEXT("Entry order"));
        }
        if (Triples != 1 || Entry.Resolve(199960, 3, Rng) != Entry.Resolve(511005, 3, Rng))
            AddError(TEXT("Third-color mapping"));
    }
    TestTrue(TEXT("Color symmetry"), FMath::Abs(RedTotal - 32768) < 1400);
    FHitChain Hits;
    Hits.Hit(0);
    Hits.Hit(10);
    TestFalse(TEXT("Strictly less than one second"), Hits.Advance(30));
    Hits.Hit(31);
    Hits.Hit(42);
    TestFalse(TEXT("Before check"), Hits.Advance(60));
    TestTrue(TEXT("Hit award"), Hits.Advance(61));
    Hits.Hit(85);
    TestFalse(TEXT("Re-arm on next frame"), Hits.Advance(91));
    TestTrue(TEXT("Hitch keeps only earned award"), Hits.Advance(190));
    TestFalse(TEXT("No stale chain"), Hits.Advance(220));
    FMatrixPing Grant;
    TestTrue(TEXT("Opening"), Grant.Trigger(0));
    TestTrue(TEXT("Expiry boundary"), Grant.CanSpend(199) && !Grant.CanSpend(200));
    Grant.Refresh(200);
    TestFalse(TEXT("Expired ping"), Grant.CanSpend(200));
    TestTrue(TEXT("Cooldown"), !Grant.Trigger(239) && Grant.Trigger(240));
    Grant.Refresh(430);
    TestTrue(TEXT("Refresh"), Grant.CanSpend(629) && !Grant.CanSpend(630));
    FRandomStream Rng(1);
    TestTrue(TEXT("Read stocks twice"), WeaponBall(5, 4, Rng) == 1 && WeaponBall(6, 4, Rng) == 2);
    TestTrue(TEXT("Fuel cadence"), !FuelUnits(1) && FuelUnits(2) == 1 && FuelUnits(28) == 9 && FuelUnits(29) == 10);
    return true;
}
#endif
