#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWindow.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Audio.h"
#include "AudioDevice.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Components/AudioComponent.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Motion/CombatMotionComponent.h"
#include "Motion/NanamiAnimInstance.h"
#include "Sound/SoundBase.h"
#include "Tests/AutomationCommon.h"
#include "UI/NanamiAbilityWidget.h"
#include "UnrealClient.h"

namespace NanamiPresentation
{
    // Run one scenario in a fresh training world. Proof files are opt-in, never recorded in normal play.
    struct FReplay
    {
        FAutomationTestBase& Test;
        UWorld* World = AutomationCommon::GetAnyGameWorld();
        APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
        ACharacter* Pawn = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
        UCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<UCombatComponent>() : nullptr;
        UNanamiFormComponent* Form = Pawn ? Pawn->FindComponentByClass<UNanamiFormComponent>() : nullptr;
        UCombatMotionComponent* Motion = Pawn ? Pawn->FindComponentByClass<UCombatMotionComponent>() : nullptr;
        UNanamiAnimInstance* Anim = Pawn ? Cast<UNanamiAnimInstance>(Pawn->GetMesh()->GetAnimInstance()) : nullptr;
        UNanamiAbilityWidget* Hud = nullptr;
        UButton* Yellow = nullptr;
        TArray<TFunction<bool()>> Steps;
        FString Proof;
        bool bCaptureFrames = false;
        int32 FrameNumber = 0;
        double At = 0.;
        int32 Index = 0;
        bool Failed = false;
        double PreviousFrame = 0.;
        bool bMeasureSwitch = false;
        TFunction<void()> CheckView;
        double Now() const { return World->GetTimeSeconds(); }
        double Age() const { return Now() - At; }
        FName Action() const { return Combat->GetActiveActionId(); }
        bool Axe() const { return Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe; }
        bool Playing(FName Clip) const { return Anim->bPlayingRunStop && Anim->ActiveRunStop && Anim->ActiveRunStop->GetFName() == Clip; }

        explicit FReplay(FAutomationTestBase& InTest) : Test(InTest)
        {
            if (!Test.TestTrue(TEXT("Playing training pawn"), World && Combat && Form && Motion && Anim))
            {
                Failed = true;
                return;
            }
            FParse::Value(FCommandLine::Get(), TEXT("PGRProof="), Proof);
            bCaptureFrames = !Proof.IsEmpty() && FParse::Param(FCommandLine::Get(), TEXT("PGRSequence"));
            At = Now();
            Wait(.45);
        }
        void Check(bool Condition, const TCHAR* What)
        {
            FString Msg = FString::Printf(TEXT("SHOW step=%d %s t=%.3f action=%s axe=%d star=%.1f shield=%.1f speed=%.2f direction=%.1f clip=%s time=%.3f playing=%d"),
                Index, What, Now(), *Action().ToString(), Axe(), Form->GetStarlight(), Form->GetFormShield(), Anim->GroundSpeed,
                Anim->MoveDirection, *GetNameSafe(Anim->ActiveRunStop), Anim->RunStopTime, Anim->bPlayingRunStop);
            if (Condition) Test.AddInfo(Msg);
            else { Test.AddError(Msg); Failed = true; }
        }
        void Do(TFunction<void()> Func) { Steps.Add([Func = MoveTemp(Func)]() { Func(); return true; }); }
        void Wait(double Time) { Steps.Add([this, Time]() { return Age() >= Time; }); }
        void Idle() { Steps.Add([this]() { return Action().IsNone(); }); }
        void Key(FKey K, bool Down)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, Down ? IE_Pressed : IE_Released, Down ? 1.f : 0.f));
        }
        void Tap(FKey K, FName Expected)
        {
            Steps.Add([this, Expected, K, Last = -1., Down = false]() mutable {
                if (Down) { Key(K, false); Down = false; }
                if (Expected == Action()) return true;
                if (Age() - Last >= .14) { Key(K, true); Last = Age(); Down = true; }
                if (Age() > 5.) Check(false, *FString::Printf(TEXT("Expected %s"), *Expected.ToString()));
                return false;
            });
        }
        void Capture(const TCHAR* Name)
        {
            if (Proof.IsEmpty() || bCaptureFrames) return;
            FScreenshotRequest::RequestScreenshot(Proof / (FString(Name) + TEXT(".png")), true, false);
            UE_LOG(LogTemp, Display, TEXT("SHOW_FRAME %s position=%.4f t=%.4f"), Name, Motion->GetActionMontagePosition(), Now());
        }
        void Shot(const TCHAR* Name) { Do([this, Name]() { Capture(Name); }); }
        void Frame(float Position, const TCHAR* Name)
        {
            Steps.Add([this, Position, Name]() {
                if (Motion->GetActionMontagePosition() < Position - .0001f) return false;
                Capture(Name);
                return true;
            });
        }
        bool Tick()
        {
            if (Failed || !Steps.IsValidIndex(Index)) return true;
            if (CheckView) CheckView();
            if (bCaptureFrames)
            {
                const FString Name = FString::Printf(TEXT("frame%05d.png"), FrameNumber++);
                FScreenshotRequest::RequestScreenshot(Proof / Name, true, false);
            }
            if (bMeasureSwitch)
            {
                const double CurrentFrame = FPlatformTime::Seconds();
                if (PreviousFrame > 0.)
                    UE_LOG(LogTemp, Display, TEXT("SHOW_INTERVAL id=%lld cursor=%.4f dt=%.4f"),
                        Combat->GetActiveInstanceId(), Motion->GetActionMontagePosition(), 1000. * (CurrentFrame - PreviousFrame));
                PreviousFrame = CurrentFrame;
            }
            if (Age() > 14.) { Check(false, TEXT("Timed out")); return true; }
            if (Steps[Index]()) { ++Index; At = Now(); }
            return Failed || !Steps.IsValidIndex(Index);
        }

        float BlendWeight(FName Sequence) const
        {
            float Max = 0.f;
            auto Collect = [&](const TArray<FAnimTickRecord>& Ticks)
            {
                for (const auto& Record : Ticks)
                {
                    if (!Cast<UBlendSpace>(Record.SourceAsset) || !Record.BlendSpace.BlendSampleDataCache) continue;
                    for (const FBlendSampleData& Sample : *Record.BlendSpace.BlendSampleDataCache)
                    {
                        if (Sample.Animation && Sample.Animation->GetFName() == Sequence)
                            Max = FMath::Max(Max, Record.EffectiveBlendWeight * Sample.GetClampedWeight());
                    }
                }
            };
            Collect(Anim->GetUngroupedActivePlayersRead());
            for (const auto& Group : Anim->GetSyncGroupMapRead()) Collect(Group.Value.ActivePlayers);
            return Max;
        }

        void Run(bool InAxe)
        {
            // After the first combo, turn back into the arena to avoid Exb's perimeter.
            const FKey Forward = InAxe ? EKeys::S : EKeys::W;
            Do([this, InAxe, Forward]() { Check(Axe() == InAxe && !Anim->bPlayingRunStop, TEXT("Idle")); Key(Forward, true); });
            Steps.Add([this, Forward]() {
                if (Anim->GroundSpeed < 41.f) return false;
                Check(Anim->GroundSpeed < Pawn->GetCharacterMovement()->GetMaxSpeed(), TEXT("Starting"));
                Key(Forward, false);
                return true;
            });
            Steps.Add([this]() { return Anim->bPlayingRunStop; });
            Wait(.12);
            Do([this, InAxe, Forward]() {
                Check(Playing(InAxe ? TEXT("AxeRunStartEnd01") : TEXT("SwordRunStartEnd01")), TEXT("Short release"));
                Capture(InAxe ? TEXT("axe-short") : TEXT("sword-short"));
                Key(Forward, true);
            });
            Wait(.55);
            Do([this, InAxe, Forward]() {
                const FVector Start = Pawn->GetActorLocation();
                const FVector Direction = Pawn->GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D();
                const float Radius = Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius();
                FHitResult Hit;
                World->LineTraceSingleByChannel(Hit, Start, Start + Direction * (Radius + 110.f), ECC_Pawn,
                    FCollisionQueryParams(NAME_None, false, Pawn));
                UE_LOG(LogTemp, Display, TEXT("SHOW_DRIVE location=%s speed=%.2f input=%s blocking=%s distance=%.1f"),
                    *Start.ToCompactString(), Anim->GroundSpeed, *Direction.ToCompactString(), *GetNameSafe(Hit.GetActor()), Hit.Distance);
                Check(!Anim->bPlayingRunStop && Anim->GroundSpeed > 240.f, TEXT("Run interrupts stop"));
                Capture(InAxe ? TEXT("axe-run") : TEXT("sword-run"));
                Key(Forward, false);
                Key(EKeys::D, true);
            });
            Steps.Add([this, InAxe, Peak = 0.f, Start = 0.f, Turn = 0.f, Left = 0.f, Right = 0.f, Done = false]() mutable {
                if (Age() < .04) Start = Pawn->GetActorRotation().Yaw;
                Peak = FMath::Max(Peak, FMath::Abs(Anim->MoveDirection));
                Turn = FMath::Max(Turn, float(FMath::Abs(FRotator::NormalizeAxis(Pawn->GetActorRotation().Yaw - Start))));
                Left = FMath::Max(Left, BlendWeight(InAxe ? TEXT("AxeRunLeanL") : TEXT("SwordRunLeanL")));
                Right = FMath::Max(Right, BlendWeight(InAxe ? TEXT("AxeRunLeanR") : TEXT("SwordRunLeanR")));
                if (Anim->bPlayingRunStop) Check(false, TEXT("Spurious stop during turn"));
                if (!Done && Age() > .09) { Capture(InAxe ? TEXT("axe-turn") : TEXT("sword-turn")); Done = true; }
                if (Age() < .86) return false;
                UE_LOG(LogTemp, Display, TEXT("SHOW_TURN peak=%.2f yaw=%.2f left=%.4f right=%.4f"), Peak, Turn, Left, Right);
                Check(Anim->GroundSpeed >= 250.f && FMath::Max(Turn, Peak) > 35.f, TEXT("Turn while moving"));
                Check(FMath::Max(Left, Right) > .01f, TEXT("Directional run evaluated"));
                Key(EKeys::D, false);
                return true;
            });
            Steps.Add([this]() { return Anim->bPlayingRunStop; });
            Wait(.18);
            Do([this, InAxe]() {
                Check(Playing(InAxe ? TEXT("AxeStop") : TEXT("SwordStop")), TEXT("Full-speed release"));
                Capture(InAxe ? TEXT("axe-stop") : TEXT("sword-stop"));
            });
            Steps.Add([this, Forward, Start = FVector::ZeroVector, Saved = false]() mutable {
                if (!Saved) { Start = Pawn->GetActorLocation(); Saved = true; }
                if (Anim->bPlayingRunStop) return false;
                Check(FVector::Dist2D(Start, Pawn->GetActorLocation()) < .1 && Action().IsNone()
                    && FMath::IsNearlyEqual(Anim->RunStopTime, Anim->ActiveRunStop->GetPlayLength(), .05f), TEXT("No capsule creep"));
                Key(Forward, true);
                return true;
            });
            Wait(.8);
            Do([this, Forward]() { Key(Forward, false); });
            Steps.Add([this]() { return Anim->bPlayingRunStop; });
            Tap(EKeys::J, InAxe ? TEXT("Attack61") : TEXT("Attack01"));
            Wait(.12);
            Do([this]() { Check(!Anim->bPlayingRunStop, TEXT("Attack interrupts stop")); });
            Idle();
        }

        void Move()
        {
            Run(false);
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Run(true);
        }
        void Rest()
        {
            // Automation discovery can outlast the opening transition. Start the same graph again
            // for this isolated preview only, with the actual command line and equipped assets.
            Do([this]() {
                Pawn->GetMesh()->InitAnim(true);
                Anim = Cast<UNanamiAnimInstance>(Pawn->GetMesh()->GetAnimInstance());
                if (!Anim) { Test.AddError(TEXT("Missing equipped graph")); Failed = true; }
            });
            Steps.Add([this]() { return Playing(TEXT("SwordStandChange")); });
            Wait(1.5);
            Shot(TEXT("stand-change"));
            Steps.Add([this]() { return Playing(TEXT("SwordStandRest")); });
            Wait(1.5);
            Shot(TEXT("stand-rest"));
            Wait(2.1);
            Do([this]() {
                Check(Playing(TEXT("SwordStandRest")) && Anim->RunStopTime < .8f, TEXT("Rest loop"));
                Key(EKeys::W, true);
            });
            Wait(.33);
            Do([this]() {
                Check(!Anim->bPlayingRunStop && Anim->GroundSpeed > 80.f, TEXT("Rest interrupt"));
                Key(EKeys::W, false);
            });
            Wait(5.);
            Do([this]() { Check(!Anim->bPlayingRunStop, TEXT("Stay in combat after movement")); });
        }
        void RestAttack()
        {
            Steps.Add([this]() { return Playing(TEXT("SwordStandRest")); });
            Tap(EKeys::J, TEXT("Attack01"));
            Wait(.1);
            Do([this]() { Check(!Anim->bPlayingRunStop, TEXT("Active skill interrupts rest")); });
        }
        void Stand()
        {
            Wait(8.);
            Do([this]() { Check(!Anim->bPlayingRunStop, TEXT("No rest by default")); });
        }

        void Switch()
        {
            bMeasureSwitch = FParse::Param(FCommandLine::Get(), TEXT("PGRAuditSwitch")) && Proof.IsEmpty();
            Shot(TEXT("idle"));
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Frame(.20f, TEXT("switch1"));
            Frame(.55f, TEXT("switch2"));
            Frame(1.12f, TEXT("leap"));
            Frame(1.33f, TEXT("landing"));
            Idle();
            Wait(.45);
            Do([this]() { Check(Axe() && Form->GetFormShield() > 0, TEXT("Switch with shield")); });
            Shot(TEXT("axe"));
            Tap(EKeys::Three, TEXT("YellowAxeToSword"));
            Frame(.35f, TEXT("return"));
            Idle();
            Wait(.25);
            Do([this]() { Check(!Axe() && !Form->GetFormShield(), TEXT("Return to sword")); });
            Shot(TEXT("sword"));
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Check(Axe(), TEXT("Second switch")); });
        }

        // NullRHI exercises the delegates. Pointer also checks hit geometry and capture in the real widget tree.
        bool bUseSlate = false;
        void Pointer()
        {
            Check(FSlateApplication::IsInitialized(), TEXT("Pointer test needs Slate"));
            bUseSlate = true;
            HudInput();
        }
        void YellowInput(bool bDown)
        {
            if (!Yellow || Failed) return;
            if (!bUseSlate)
            {
                if (bDown) Yellow->OnPressed.Broadcast();
                else Yellow->OnReleased.Broadcast();
                return;
            }
            FSlateApplication& Slate = FSlateApplication::Get();
            const FGeometry& Geometry = Yellow->GetCachedGeometry();
            const FVector2D Pt = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f);
            auto Slot = Yellow->GetCachedWidget();
            auto Windows = Slate.GetInteractiveTopLevelWindows();
            const FWidgetPath Path = Slate.LocateWindowUnderMouse(Pt, Windows, false, 0);
            const bool Hit = Slot && Path.IsValid() && Path.ContainsWidget(Slot.Get());
            UE_LOG(LogTemp, Display, TEXT("SHOW_HIT x=%.2f y=%.2f w=%.2f h=%.2f windows=%d leaf=%s button=%d down=%d"),
                Pt.X, Pt.Y, Geometry.GetLocalSize().X, Geometry.GetLocalSize().Y, Windows.Num(),
                Path.IsValid() ? *Path.GetLastWidget()->GetTypeAsString() : TEXT("None"), Hit, bDown);
            Check(Hit, TEXT("Actual center in yellow hit path"));
            if (!Hit) return;
            TSet<FKey> Buttons;
            if (bDown) Buttons.Add(EKeys::LeftMouseButton);
            const bool bBefore = Yellow->IsPressed();
            TSet<FKey> Held;
            if (!bDown) Held.Add(EKeys::LeftMouseButton);
            const FPointerEvent Move(0, Pt, Pt - FVector2D(1., 0.), Held, EKeys::Invalid, 0.f, FModifierKeysState());
            Slate.RoutePointerMoveEvent(Path, Move, false);
            const FPointerEvent Mouse(0, Pt, Pt, Buttons, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
            const FReply Reply = bDown ? Slate.RoutePointerDownEvent(Path, Mouse) : Slate.RoutePointerUpEvent(Path, Mouse);
            UE_LOG(LogTemp, Display, TEXT("SHOW_POINTER focusable=%d down=%d before=%d pressed=%d handled=%d cursor=%d capture=%d focused=%d"),
                Yellow->GetIsFocusable(), bDown, bBefore, Yellow->IsPressed(), Reply.IsEventHandled(), PC->bShowMouseCursor, Slot->HasMouseCapture(), Slot->HasKeyboardFocus());
            Check(Reply.IsEventHandled() && PC->bShowMouseCursor && bBefore != bDown && Yellow->IsPressed() == bDown &&
                !Slot->HasKeyboardFocus(), TEXT("Left mouse routed with Alt held"));
        }
        void HudTap()
        {
            Do([this]() { YellowInput(true); });
            Wait(.04);
            Do([this]() { YellowInput(false); });
        }
        void FindHud()
        {
            TArray<UUserWidget*> Widgets;
            UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UNanamiAbilityWidget::StaticClass(), false);
            Hud = Widgets.Num() == 1 ? Cast<UNanamiAbilityWidget>(Widgets[0]) : nullptr;
            Check(Hud != nullptr, TEXT("One player HUD"));
        }

        // Read the live widget tree after the combat delegates have fired.
        void CheckBars(int32 SP, float Life, float Shield, bool bDelta)
        {
            const auto* Panel = Hud->GetWidgetFromName(TEXT("PlayerVitals"));
            Check(Panel && Panel->GetVisibility() == ESlateVisibility::HitTestInvisible, TEXT("Vitals pass pointer through"));
            auto Fill = [this](FName Name, float Expected)
            {
                const UWidget* Image = Hud->GetWidgetFromName(Name);
                Check(Image && Image->IsVisible() == (Expected > 0.f) &&
                    (Expected == 0.f || FMath::IsNearlyEqual(float(Image->GetRenderTransform().Scale.X), Expected, .001f)), *Name.ToString());
            };
            const float Capacity = FMath::Max(1.f, Life + Shield);
            const int32 Cost = Combat->GetUltimateSPCost();
            Check(FMath::IsNearlyEqual(Combat->GetCurrentLife() / Combat->GetMaxLife(), Life, .001f) &&
                FMath::IsNearlyEqual(Form->GetFormShield() / Combat->GetMaxLife(), Shield, .001f) &&
                Combat->GetUltimateSP() == SP, TEXT("Settled life, shield and SP"));
            Fill(TEXT("HealthAmount"), Life / Capacity);
            Fill(TEXT("FormShieldAmount"), Shield / Capacity);
            Fill(TEXT("EnergyAmount"), float(SP) / Cost);
            const auto* Delta = Hud->GetWidgetFromName(TEXT("HealthDelta"));
            const auto* Button = Hud->GetWidgetFromName(TEXT("UltimateButton"));
            const auto* Label = Cast<UTextBlock>(Hud->GetWidgetFromName(TEXT("HealthValue")));
            Check(Delta && Delta->IsVisible() == bDelta, TEXT("Health feedback"));
            Check(Button && Button->IsVisible() == (SP >= Cost) && Button->GetIsEnabled() == (SP >= Cost), TEXT("SP and button agree"));
            Check(Label && Label->GetText().ToString() == FString::Printf(TEXT("%d/%d"),
                FMath::CeilToInt(Combat->GetCurrentLife()), FMath::CeilToInt(Combat->GetMaxLife())), TEXT("Live HP digits"));
        }
        void Vitals()
        {
            Do([this]() { FindHud(); });
            Do([this]() { CheckBars(0, 1, 0, false); });
            Shot(TEXT("spawn"));
            Tap(EKeys::One, TEXT("Attack11"));
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() { CheckBars(12, 1, 0, false); });
            Tap(EKeys::Two, TEXT("Attack22"));
            Do([this]() { CheckBars(24, 1, 0, false); });
            Idle();
            Shot(TEXT("orbs"));
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { CheckBars(39, 1, .30f, false); });
            Shot(TEXT("guard"));
            if (!bCaptureFrames && !Proof.IsEmpty())
            {
                Do([this]() { Key(EKeys::Equals, true); Key(EKeys::Equals, false); });
                Wait(.18);
                Shot(TEXT("panel"));
                Do([this]() { Key(EKeys::Equals, true); Key(EKeys::Equals, false); });
            }
            Wait(.45);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .16f, nullptr, nullptr, nullptr);
                CheckBars(39, 1, .14f, false);
            });
            Shot(TEXT("absorbed"));
            Wait(.53);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .46f, nullptr, nullptr, nullptr);
                CheckBars(39, .68f, 0, true);
            });
            Shot(TEXT("broken"));
            Wait(.19);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .48f, nullptr, nullptr, nullptr);
                CheckBars(39, .20f, 0, true);
                Check(Hud->GetWidgetFromName(TEXT("HealthDelta"))->GetRenderTransform().Scale.X > .48f, TEXT("Consecutive damage keeps tail"));
            });
            Shot(TEXT("damage"));
            Wait(.32);
            Shot(TEXT("trail"));
            Wait(.43);
            Do([this]() { CheckBars(39, .20f, 0, false); });
            Shot(TEXT("low"));
            Wait(.65);
            Do([this]() {
                Combat->RestoreLife(Combat->GetMaxLife() * .54f);
                CheckBars(39, .74f, 0, true);
            });
            Shot(TEXT("heal"));
            Wait(.65);
            Do([this]() {
                Combat->SetUltimateSP(Combat->GetUltimateSPCost() - 1);
                CheckBars(79, .74f, 0, false);
            });
            Wait(.45);
            Shot(TEXT("threshold"));
            Do([this]() {
                Combat->AddUltimateSP(1);
                CheckBars(80, .74f, 0, false);
            });
            Wait(.84);
            Shot(TEXT("ready"));
            Wait(.56);
            Tap(EKeys::R, TEXT("Attack52"));
            Do([this]() {
                Check(!Hud->IsVisible() && !Combat->GetUltimateSP(), TEXT("SP spent at cinematic start"));
                Combat->RestoreLife(Combat->GetMaxLife());
            });
            Frame(.6f, TEXT("hidden"));
            Do([this]() { Motion->StopAction(); });
            Idle();
            Wait(.2);
            Do([this]() { Check(Hud->IsVisible(), TEXT("HUD restored")); CheckBars(0, 1, 0, false); });
            Shot(TEXT("restored"));
            Wait(.64);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife(), nullptr, nullptr, nullptr);
                CheckBars(0, 0, 0, true);
                Combat->RestoreLife(Combat->GetMaxLife() * 2.f);
                CheckBars(0, 1, 0, true);
            });
            Wait(.65);
            Do([this]() { CheckBars(0, 1, 0, false); });
        }
        void HudInput()
        {
            Do([this]() {
                if (bUseSlate) Key(EKeys::LeftAlt, true);
                FindHud();
                Yellow = Hud ? Cast<UButton>(Hud->GetWidgetFromName(TEXT("RuntimeYellowOrbButton"))) : nullptr;
                Check(Yellow && Yellow->OnPressed.IsBound() && Yellow->OnReleased.IsBound(), TEXT("Yellow button bound"));
            });
            Do([this]() {
                const auto* Vitals = Hud->GetWidgetFromName(TEXT("PlayerVitals"));
                Check(Vitals && Vitals->IsVisible() == !FParse::Param(FCommandLine::Get(), TEXT("NoNanamiVitals")), TEXT("Vitals default and opt-out"));
                Check(Hud->GetWidgetFromName(TEXT("YellowOrbAlternate"))->GetRenderOpacity() < .6f && !Form->CanStartYellowHold(), TEXT("Yellow low"));
            });
            Shot(TEXT("zero"));
            HudTap();
            Wait(.2);
            Do([this]() {
                Check(!Axe() && Action().IsNone(), TEXT("No free switch"));
                Form->AddStarlight(100.f);
                Check(Hud->GetWidgetFromName(TEXT("YellowOrbAlternate"))->GetRenderOpacity() > .95f, TEXT("Yellow ready"));
                YellowInput(true);
                Form->ReleaseYellow();
                Check(Action().IsNone(), TEXT("Keyboard release cannot end HUD gesture"));
                Form->CancelYellow();
                YellowInput(false);
                Check(Action().IsNone(), TEXT("Canceled HUD press does not switch"));
                Form->PressYellow();
                YellowInput(true);
                YellowInput(false);
                Check(Action().IsNone(), TEXT("HUD release cannot end keyboard gesture"));
                Form->CancelYellow();
            });
            HudTap();
            Steps.Add([this]() { return Action() == TEXT("YellowSwordToAxe"); });
            Idle();
            Wait(.25);
            Do([this]() {
                Check(Hud->GetWidgetFromName(TEXT("YellowOrbIcon"))->IsVisible() &&
                    !Hud->GetWidgetFromName(TEXT("YellowOrbAlternate"))->IsVisible(), TEXT("Axe offers sword"));
                Check(Axe() && Hud->GetWidgetFromName(TEXT("RedOrbIcon"))->GetRenderOpacity() < .6f &&
                    Hud->GetWidgetFromName(TEXT("BlueOrbIcon"))->GetRenderOpacity() < .6f, TEXT("Unavailable in axe"));
                Combat->SetUltimateSP(40);
                Capture(TEXT("shield"));
            });
            Wait(.15);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .15f, nullptr, nullptr, nullptr);
                if (!FParse::Param(FCommandLine::Get(), TEXT("NoNanamiVitals")))
                {
                    const auto* Shield = Hud->GetWidgetFromName(TEXT("FormShieldAmount"));
                    Check(Shield && Shield->IsVisible() && FMath::IsNearlyEqual(Shield->GetRenderTransform().Scale.X, .15 / 1.15, .001),
                        TEXT("Partial shield update"));
                }
            });
            Shot(TEXT("partial"));
            Wait(.15);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .45f, nullptr, nullptr, nullptr);
                Check(!Form->GetFormShield() && FMath::IsNearlyEqual(Combat->GetCurrentLife() / Combat->GetMaxLife(), .70f, .001f), TEXT("Shield clears"));
            });
            Shot(TEXT("overflow"));
            HudTap();
            Steps.Add([this]() { return Action() == TEXT("YellowAxeToSword"); });
            Idle();
            Wait(.2);
            Do([this]() {
                Check(!Hud->GetWidgetFromName(TEXT("YellowOrbIcon"))->IsVisible() &&
                    Hud->GetWidgetFromName(TEXT("YellowOrbAlternate"))->IsVisible(), TEXT("Sword offers axe"));
                Check(!Axe() && Hud->GetWidgetFromName(TEXT("RedOrbIcon"))->GetRenderOpacity() > .95f, TEXT("Red blue restored"));
                YellowInput(true);
            });
            Steps.Add([this]() { return Action() == TEXT("YellowHold") && Form->GetHoldUnits() >= 3; });
            Shot(TEXT("hold"));
            Do([this]() { YellowInput(false); });
            Idle();
            Do([this]() { Check(!Axe() && Form->HasBlazingEmblem() && Form->GetStarlight() > 0.f, TEXT("HUD hold exits early")); });
            if (bUseSlate) Do([this]() { Key(EKeys::LeftAlt, false); });
            Shot(TEXT("emblem"));
            Steps.Add([this, Down = false, Last = -1.]() mutable {
                if (Down) { Key(EKeys::LeftShift, false); Down = false; }
                if (Combat->IsDodgeDisplayDepleted()) return true;
                if (Age() - Last >= .09) { Key(EKeys::LeftShift, true); Last = Age(); Down = true; }
                return false;
            });
            Wait(.15);
            Shot(TEXT("depleted"));
            Wait(3.2);
            Do([this]() { Check(Combat->GetDodgeDisplayFraction() > 0.f && !Combat->IsDodgeDisplayDepleted(), TEXT("Dodge recovers")); });
            Shot(TEXT("recover"));
            Wait(.25);
        }

        void PlayUltimates(bool bInterrupt)
        {
            // Compare the actual camera cache to the pre-cast view. Screen effects on
            // the HUD's post-process volumes are independent of this base grade.
            Do([this]() {
                const APlayerCameraManager* Camera = PC->PlayerCameraManager;
                if (!Camera) { Check(false, TEXT("Training camera")); return; }
                const FMinimalViewInfo& View = Camera->GetCameraCacheView();
                const auto& Post = View.PostProcessSettings;
                const bool bBattle = !FParse::Param(FCommandLine::Get(), TEXT("PGRDisableTrainingBattlePost"));
                Check(Post.bOverride_BloomIntensity == bBattle, TEXT("Training battle post at rest"));
                CheckView = [this, Camera, Base = Post, Weight = View.PostProcessBlendWeight]() {
                    const FMinimalViewInfo& Current = Camera->GetCameraCacheView();
                    const auto& P = Current.PostProcessSettings;
                    const bool bSame = Current.PostProcessBlendWeight == Weight
                        && P.bOverride_AutoExposureMethod == Base.bOverride_AutoExposureMethod
                        && P.AutoExposureMethod == Base.AutoExposureMethod
                        && P.AutoExposureBias == Base.AutoExposureBias
                        && P.bOverride_BloomIntensity == Base.bOverride_BloomIntensity
                        && P.BloomIntensity == Base.BloomIntensity
                        && P.BloomThreshold == Base.BloomThreshold
                        && P.bOverride_ColorGradingIntensity == Base.bOverride_ColorGradingIntensity
                        && P.ColorGradingIntensity == Base.ColorGradingIntensity
                        && P.ColorGradingLUT == Base.ColorGradingLUT
                        && P.WeightedBlendables.Array.Num() == Base.WeightedBlendables.Array.Num();
                    if (!bSame) Check(false, TEXT("Training camera grade changed during an ultimate"));
                };
            });
            for (const bool bAxe : {false, true})
            {
                if (bAxe)
                {
                    Do([this]() { Form->AddStarlight(100.f); });
                    Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
                    Idle();
                }
                Do([this]() { Combat->SetUltimateSP(80); });
                Tap(EKeys::R, bAxe ? TEXT("Attack52") : TEXT("Attack51"));
                // Interrupt inside the original colour/outline pass as well as
                // exercising the long recovery after the camera returns to follow.
                Frame(bAxe ? 3.65f : 5.5f, bAxe ? TEXT("axe-effect") : TEXT("sword-effect"));
                if (bInterrupt) Do([this]() { Motion->StopAction(); });
                else Frame(8.5f, bAxe ? TEXT("axe-recovery") : TEXT("sword-recovery"));
                Idle();
                Wait(.4);
                Shot(bAxe ? TEXT("axe-after") : TEXT("sword-after"));
            }
            Do([this]() { Check(!Axe() && Action().IsNone(), TEXT("Ultimates settled")); });
        }
        void UltimatePost() { PlayUltimates(false); }
        void UltimateInterrupt() { PlayUltimates(true); }

        void PlayAxeImpact(bool bInterrupt)
        {
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Key(EKeys::J, true); });
            Steps.Add([this]() { return Action() == TEXT("Attack42"); });
            Do([this]() { Key(EKeys::J, false); });
            Steps.Add([this, bInterrupt, bStopped = false, Seen = TSet<uint64>()]() mutable {
                const float Position = Motion->GetActionMontagePosition();
                TInlineComponentArray<UAudioComponent*> Components(Pawn);
                for (UAudioComponent* Audio : Components)
                {
                    if (!Audio->IsPlaying() || !Audio->GetSound() ||
                        Audio->GetSound()->GetFName() != TEXT("Cue15024026_Wave60")) continue;
                    const uint64 Id = Audio->GetAudioComponentID();
                    if (Seen.Contains(Id)) continue;
                    Seen.Add(Id);
                    Check(!bInterrupt && Action() == TEXT("Attack42") && Position >= 1.30f &&
                        Position < 1.50f, TEXT("Ground impact at Attack42 landing"));
                }
                if (bInterrupt && !bStopped && Position >= 1.f)
                {
                    Motion->StopAction();
                    bStopped = true;
                }
                if (!Action().IsNone() || Age() < 2.) return false;
                Check(bInterrupt ? bStopped && Seen.IsEmpty() : Seen.Num() == 1,
                    TEXT("One ground impact unless cancelled before landing"));
                return true;
            });
        }
        void AxeImpact() { PlayAxeImpact(false); }
        void AxeImpactCancel() { PlayAxeImpact(true); }

        void StartMix()
        {
            Do([this]() {
                FAudioDeviceHandle Device = World->GetAudioDevice();
                if (!Device || Proof.IsEmpty()) { Check(false, TEXT("Audio mixer and output folder required")); return; }
                Device->StartRecording(nullptr, 30.f);
            });
            Wait(.35);
        }
        void Rotation()
        {
            StartMix();
            Tap(EKeys::One, TEXT("Attack11"));
            Tap(EKeys::One, TEXT("Attack12"));
            Tap(EKeys::Two, TEXT("Attack22"));
            Idle();
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            for (int32 I = 1; I <= 4; ++I) Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack6%d"), I)));
            Idle();
            Do([this]() { Key(EKeys::J, true); });
            Steps.Add([this]() { return Action() == TEXT("Attack42"); });
            Do([this]() { Key(EKeys::J, false); });
            Idle();
            Tap(EKeys::R, TEXT("Attack52"));
            Idle();
            EndMix();
        }
        void Chain()
        {
            StartMix();
            for (int32 I = 1; I <= 4; ++I) Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack0%d"), I)));
            Idle();
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Key(EKeys::J, true); });
            Steps.Add([this]() { return Action() == TEXT("Attack42"); });
            Do([this]() { Key(EKeys::J, false); });
            Frame(.35f, TEXT("heavy"));
            Frame(1.f, TEXT("heavy-release"));
            Idle();
            EndMix();
        }
        void Sound()
        {
            StartMix();
            Tap(EKeys::J, TEXT("Attack01"));
            Idle();
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            for (int32 I = 1; I <= 4; ++I) Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack6%d"), I)));
            Idle();
            Tap(EKeys::Three, TEXT("YellowAxeToSword"));
            Idle();
            Do([this]() { Form->AddStarlight(100.f); Key(EKeys::Three, true); });
            Steps.Add([this]() { return Action() == TEXT("YellowHold") && Form->GetHoldUnits() >= 17; });
            Do([this]() { Key(EKeys::Three, false); });
            Idle();
            EndMix();
        }
        void EndMix()
        {
            Wait(1.);
            Do([this]() {
                FAudioDeviceHandle Device = World->GetAudioDevice();
                float Channels = 0.f, Rate = 0.f;
                const auto& Samples = Device->StopRecording(nullptr, Channels, Rate);
                Check(Samples.Num() > Channels * Rate && Channels >= 1.f && Rate > 0.f, TEXT("Master submix captured"));
                if (Failed) return;
                TArray<int16> PCM;
                PCM.Reserve(Samples.Num());
                float Peak = 0.f;
                for (float Sample : Samples)
                {
                    Peak = FMath::Max(Peak, FMath::Abs(Sample));
                    PCM.Add(FMath::RoundToInt(FMath::Clamp(Sample, -1.f, 1.f) * 32767.f));
                }
                TArray<uint8> File;
                SerializeWaveFile(File, reinterpret_cast<const uint8*>(PCM.GetData()), PCM.Num() * sizeof(int16), int32(Channels), int32(Rate));
                UE_LOG(LogTemp, Display, TEXT("SHOW_MIX channels=%.0f rate=%.0f peak=%.6f seconds=%.3f"), Channels, Rate, Peak, PCM.Num() / Channels / Rate);
                Check(FFileHelper::SaveArrayToFile(File, *(Proof / TEXT("master.wav"))) && Peak > .001f, TEXT("Non-silent mix"));
                Check(Peak < 1.f, TEXT("No clipping"));
            });
        }
    };

    bool Run(FAutomationTestBase& Test, void (FReplay::*Build)())
    {
        TSharedRef<FReplay> Runner = MakeShared<FReplay>(Test);
        if (Runner->Failed) return false;
        ((*Runner).*Build)();
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Runner]() { return Runner->Tick(); }));
        return true;
    }
}

#define NANAMI_SHOW_CASE(Name) \
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiShow##Name, "PGR.Presentation." #Name, EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter) \
    bool FNanamiShow##Name::RunTest(const FString&) { return NanamiPresentation::Run(*this, &NanamiPresentation::FReplay::Name); }

NANAMI_SHOW_CASE(Move)
NANAMI_SHOW_CASE(Rest)
NANAMI_SHOW_CASE(RestAttack)
NANAMI_SHOW_CASE(Stand)
NANAMI_SHOW_CASE(Switch)
NANAMI_SHOW_CASE(Vitals)
NANAMI_SHOW_CASE(HudInput)
NANAMI_SHOW_CASE(Pointer)
NANAMI_SHOW_CASE(Sound)
NANAMI_SHOW_CASE(Chain)
NANAMI_SHOW_CASE(Rotation)
NANAMI_SHOW_CASE(AxeImpact)
NANAMI_SHOW_CASE(AxeImpactCancel)
NANAMI_SHOW_CASE(UltimatePost)
NANAMI_SHOW_CASE(UltimateInterrupt)
#undef NANAMI_SHOW_CASE
#endif
