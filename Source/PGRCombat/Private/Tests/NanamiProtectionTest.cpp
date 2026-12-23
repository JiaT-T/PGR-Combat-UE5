#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Combat/NanamiProtection.h"
#include "Motion/CombatMotionComponent.h"
#include "Training/NanamiDefenseComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

namespace NanamiProtection
{
    // A fresh player, no autonomous attacks. Damage enters the standard
    // OnTakeAnyDamage path while real montages, shield and hit reactions run.
    struct FProbe
    {
        FAutomationTestBase& Test;
        UWorld* World = AutomationCommon::GetAnyGameWorld();
        APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
        ACharacter* Player = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
        UCombatComponent* Combat = Player ? Player->FindComponentByClass<UCombatComponent>() : nullptr;
        UNanamiFormComponent* Form = Player ? Player->FindComponentByClass<UNanamiFormComponent>() : nullptr;
        UNanamiOrbComponent* Orbs = Player ? Player->FindComponentByClass<UNanamiOrbComponent>() : nullptr;
        UCombatMotionComponent* Motion = Player ? Player->FindComponentByClass<UCombatMotionComponent>() : nullptr;
        int32 Stage = 0;
        double At = 0.;
        bool bFailed = false;

        explicit FProbe(FAutomationTestBase& InTest) : Test(InTest) {}
        void Check(bool bOK, const TCHAR* Label)
        {
            FString Detail = FString::Printf(TEXT("PROTECTION %d %s action=%s pos=%.3f hp=%.2f shield=%.2f react=%d"),
                Stage, Label, *Combat->GetActiveActionId().ToString(), Motion->GetActionMontagePosition(),
                Combat->GetCurrentLife(), Form->GetFormShield(), Combat->IsReacting());
            if (bOK) Test.AddInfo(Detail);
            else { Test.AddError(Detail); bFailed = true; }
        }
        void Hit(float Incoming, float ExpectedLoss, bool bStagger = false, FName Response = NAME_None)
        {
            const float Before = Combat->GetCurrentLife() + Form->GetFormShield();
            const int64 Instance = Combat->GetActiveInstanceId();
            UGameplayStatics::ApplyDamage(Player, Incoming, nullptr, PC, nullptr);
            const float Lost = Before - Combat->GetCurrentLife() - Form->GetFormShield();
            Check(FMath::IsNearlyEqual(Lost, ExpectedLoss, .02f) && Combat->IsReacting() == bStagger &&
                (Response.IsNone() ? (bStagger || Instance == Combat->GetActiveInstanceId()) :
                    (Combat->GetActiveInstanceId() > Instance && Combat->GetActiveActionId() == Response)),
                *FString::Printf(TEXT("incoming=%.0f lost=%.2f expected=%.2f"), Incoming, Lost, ExpectedLoss));
        }
        bool Tick()
        {
            const double Now = World->GetTimeSeconds();
            if (Now - At > 12.) { Check(false, TEXT("Timeout")); return true; }
            const FName Action = Combat->GetActiveActionId();
            const bool bIdle = Action.IsNone() && !Combat->IsReacting();
            using C = ECombatCommand;
            using P = ECombatInputPhase;
            switch (Stage)
            {
                case 0:
                    if (!bIdle || Now - At < .35) return false;
                    Combat->SubmitInput(C::RedOrb, P::Pressed);
                    break;
                case 1:
                    if (Action != TEXT("Attack11")) return false;
                    Hit(100.f, 0.f, false, TEXT("Attack40"));
                    Hit(100.f, 0.f);
                    Check(Orbs->GetOrbState().Stars == 1, TEXT("Guard crystal"));
                    break;
                case 2:
                    if (Action != TEXT("Attack12"))
                    {
                        Combat->SubmitInput(C::RedOrb, P::Pressed);
                        return false;
                    }
                    Check(Orbs->HasCrystalProtection(), TEXT("Crystal spent"));
                    Hit(100.f, 50.f);
                    break;
                case 3:
                    if (!bIdle || Orbs->HasCrystalProtection()) return false;
                    Form->AddStarlight(100.f);
                    Form->PressYellow();
                    Form->ReleaseYellow();
                    break;
                case 4:
                    if (Action != TEXT("YellowSwordToAxe")) return false;
                    Hit(500.f, 100.f);
                    Hit(20000.f, 4000.f);
                    Check(Form->GetFormShield() == 0.f, TEXT("Shield broke during armor"));
                    break;
                case 5:
                    if (!bIdle) return false;
                    Combat->SubmitInput(C::BasicAttack, P::Pressed);
                    Combat->SubmitInput(C::BasicAttack, P::Released);
                    break;
                case 6:
                    if (Action != TEXT("Attack61") || Motion->GetActionMontagePosition() < .4f) return false;
                    Check(Form->IsEnhancedAxeAction(Combat->GetActiveInstanceId()), TEXT("Enhanced after payment"));
                    Hit(500.f, 200.f);
                    Combat->InterruptActiveAction();
                    Check(!Combat->GetActiveInstanceId(), TEXT("Player interrupt still allowed"));
                    Hit(100.f, 100.f, true);
                    break;
                case 7:
                    if (!bIdle) return false;
                    Form->AddStarlight(100.f);
                    Combat->SubmitInput(C::BasicAttack, P::Held);
                    break;
                case 8:
                    if (Action != TEXT("Attack42") || Motion->GetActionMontagePosition() < .8f) return false;
                    Hit(50000.f, 0.f);
                    break;
                case 9:
                    if (!bIdle) return false;
                    Combat->SubmitInput(C::BasicAttack, P::Pressed);
                    Combat->SubmitInput(C::BasicAttack, P::Released);
                    break;
                case 10:
                    if (Action != TEXT("Attack61")) return false;
                    Check(!Form->IsEnhancedAxeAction(Combat->GetActiveInstanceId()), TEXT("Unfunded basic"));
                    Hit(100.f, 100.f, true);
                    break;
                case 11:
                    if (!bIdle) return false;
                    Form->PressYellow();
                    Form->ReleaseYellow();
                    break;
                case 12:
                    if (Action != TEXT("YellowAxeToSword")) return false;
                    Hit(100.f, 100.f);
                    break;
                case 13:
                    if (!bIdle) return false;
                    Form->AddStarlight(100.f);
                    Form->PressYellow();
                    break;
                case 14:
                    if (Motion->GetCurrentActionSection() != TEXT("Attack44")) return false;
                    Hit(15000.f, 4500.f);
                    break;
                case 15:
                    if (Motion->GetCurrentActionSection() != TEXT("Attack47")) return false;
                    Hit(100.f, 30.f);
                    Form->ReleaseYellow();
                    break;
                case 16:
                    if (Motion->GetCurrentActionSection() != TEXT("Attack48")) return false;
                    Hit(500.f, 100.f);
                    Hit(100000.f, Combat->GetCurrentLife() + Form->GetFormShield(), true);
                    Check(Combat->GetCurrentLife() == 0.f, TEXT("Death overrides armor"));
                    break;
                default:
                    if (!bIdle) return false;
                    Check(Combat->GetCurrentLife() == Combat->GetMaxLife(), TEXT("Respawn"));
                    Hit(100.f, 100.f, true);
                    return true;
            }
            ++Stage;
            At = Now;
            return bFailed;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiProtectionTest, "PGR.Nanami.Protection",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FNanamiProtectionTest::RunTest(const FString&)
{
    using namespace NanamiProtection;
    for (const auto& Window : {TPair<FName, int32>(TEXT("Attack61"), 35), TPair<FName, int32>(TEXT("Attack62"), 40),
        TPair<FName, int32>(TEXT("Attack63"), 40), TPair<FName, int32>(TEXT("Attack64"), 45)})
    {
        TestTrue(TEXT("Enhanced only, remove frame excluded"),
            Resolve(Window.Key, (Window.Value - 1) / 20.f, true).Reduction == 60 &&
            !Resolve(Window.Key, Window.Value / 20.f, true).bArmored && !Resolve(Window.Key, .1f, false).bArmored);
    }
    TestTrue(TEXT("Guard state 26 from entry to clear"),
        !Resolve(TEXT("Attack40"), .2f, false).bInvincible &&
        Resolve(TEXT("Attack40"), .25f, false).bInvincible &&
        Resolve(TEXT("Attack40"), .60f, false).bInvincible &&
        !Resolve(TEXT("Attack40"), .65f, false).bInvincible);
    TestTrue(TEXT("Heavy remove frame excluded"), Resolve(TEXT("Attack42"), 2.95f, false).bInvincible &&
        !Resolve(TEXT("Attack42"), 3.f, false).bInvincible);
    auto Runner = MakeShared<FProbe>(*this);
    if (!Runner->Combat || !Runner->Form || !Runner->Orbs || !Runner->Motion)
    {
        AddError(TEXT("Missing Nanami in game world"));
        return false;
    }
    UNanamiDefenseComponent::Attach(*Runner->Player);
    Runner->At = Runner->World->GetTimeSeconds();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Runner]() { return Runner->Tick(); }));
    return true;
}
#endif
