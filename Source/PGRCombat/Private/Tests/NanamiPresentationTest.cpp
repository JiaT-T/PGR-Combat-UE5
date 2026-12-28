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
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/TrainingPlayerController.h"
#include "Training/NanamiTrainingTarget.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/DamageType.h"
#include "Training/NanamiDefenseComponent.h"
#include "Characters/Nanami/Startrail/Presentation/NanamiLocalVfxComponent.h"
#include "Training/GardenerOpponent.h"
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
            Do([this]() {
                auto* Mesh = Pawn->GetMesh();
                const FName Toe(TEXT("Bip001RToe0"));
                const FName Tip(TEXT("BoneRToe0"));
                // The two siblings are aligned in the base idle. The old
                // equipped animation twisted the front of the shoe by 28°.
                Check(Mesh->GetBoneIndex(Toe) != INDEX_NONE && Mesh->GetBoneIndex(Tip) != INDEX_NONE &&
                    Mesh->GetSocketQuaternion(Toe).AngularDistance(Mesh->GetSocketQuaternion(Tip)) <
                        FMath::DegreesToRadians(10.f), TEXT("Right toe follows the idle foot"));
            });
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
        void CheckBars(int32 SP, float Life, float Shield)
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
            const auto* Button = Hud->GetWidgetFromName(TEXT("UltimateButton"));
            const auto* Label = Cast<UTextBlock>(Hud->GetWidgetFromName(TEXT("HealthValue")));
            Check(!Hud->GetWidgetFromName(TEXT("HealthDelta")), TEXT("No extra health overlay"));
            const auto CheckTexture = [this](const TCHAR* Name, FName Texture)
            {
                const auto* Image = Cast<UImage>(Hud->GetWidgetFromName(Name));
                const UObject* Asset = Image ? Image->GetBrush().GetResourceObject() : nullptr;
                Check(Asset && Asset->GetFName() == Texture, TEXT("Expected HUD texture bound"));
            };
            CheckTexture(TEXT("HealthAmount"), TEXT("T_HealthFill"));
            CheckTexture(TEXT("FormShieldAmount"), TEXT("T_HealthFill"));
            CheckTexture(TEXT("EnergyAmount"), TEXT("T_EnergyFill"));
            CheckTexture(TEXT("DodgeIcon"), TEXT("T_Dodge"));
            CheckTexture(TEXT("VitalsLead"), TEXT("T_VitalsMarker"));
            CheckTexture(TEXT("TotalStockBrackets"), TEXT("T_StockCorners"));
            CheckTexture(TEXT("RedOrbTriplePing"), TEXT("T_TriplePingArc"));
            CheckTexture(TEXT("BlueOrbTriplePing"), TEXT("T_TriplePingArc"));
            CheckTexture(TEXT("DodgeCharge"), TEXT("T_DodgeChargeArc"));
            Check(Button && Button->IsVisible() == (SP >= Cost) && Button->GetIsEnabled() == (SP >= Cost), TEXT("SP and button agree"));
            Check(Label && Label->GetText().ToString() == FString::Printf(TEXT("%d/%d"),
                FMath::CeilToInt(Combat->GetCurrentLife()), FMath::CeilToInt(Combat->GetMaxLife())), TEXT("Live HP digits"));
        }
        void CheckPlayerLayer(bool Visible)
        {
            Check(Hud->GetVisibility() == (Visible ? ESlateVisibility::SelfHitTestInvisible :
                ESlateVisibility::HitTestInvisible), TEXT("Cinematic HUD remains visible without accepting pointer input"));
            for (const TCHAR* Name : {TEXT("PlayerVitals"), TEXT("RuntimeYellowOrbButton"), TEXT("RedOrbStock")})
            {
                const UWidget* Part = Hud->GetWidgetFromName(Name);
                while (Part && Part->GetParent() && Part->GetParent() != Hud->GetRootWidget())
                    Part = Part->GetParent();
                Check(Part && Part->IsVisible() == Visible, Name);
            }
        }
        void Vitals()
        {
            Do([this]() { FindHud(); });
            Do([this]() { CheckBars(0, 1, 0); });
            Shot(TEXT("spawn"));
            Tap(EKeys::One, TEXT("Attack11"));
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() { CheckBars(12, 1, 0); });
            Tap(EKeys::Two, TEXT("Attack22"));
            Do([this]() { CheckBars(24, 1, 0); });
            Idle();
            Shot(TEXT("orbs"));
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { CheckBars(39, 1, .30f); });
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
                CheckBars(39, 1, .14f);
                Check(Hud->GetWidgetFromName(TEXT("DynamicProtector"))->IsVisible() &&
                    !Hud->GetWidgetFromName(TEXT("HpLost"))->IsVisible(), TEXT("Shield-only hit affects only DynamicProtector"));
            });
            Shot(TEXT("absorbed"));
            Wait(.53);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .46f, nullptr, nullptr, nullptr);
                CheckBars(39, .68f, 0);
                Check(Hud->GetWidgetFromName(TEXT("DynamicProtector"))->IsVisible() &&
                    Hud->GetWidgetFromName(TEXT("HpLost"))->IsVisible(), TEXT("Breaking shield and overflow have independent transitions"));
            });
            Shot(TEXT("broken"));
            Wait(.19);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .48f, nullptr, nullptr, nullptr);
                CheckBars(39, .20f, 0);
            });
            Shot(TEXT("damage"));
            Wait(.32);
            Shot(TEXT("trail"));
            Wait(.43);
            Do([this]() { CheckBars(39, .20f, 0); });
            Shot(TEXT("low"));
            Wait(.65);
            Do([this]() {
                Check(!Hud->GetWidgetFromName(TEXT("DynamicProtector"))->IsVisible() &&
                    !Hud->GetWidgetFromName(TEXT("HpLost"))->IsVisible(), TEXT("Loss layers expire after HpTransitionDuration"));
                Combat->RestoreLife(Combat->GetMaxLife() * .54f);
                CheckBars(39, .74f, 0);
            });
            Shot(TEXT("heal"));
            Wait(.65);
            Do([this]() {
                Combat->SetUltimateSP(Combat->GetUltimateSPCost() - 1);
                CheckBars(79, .74f, 0);
            });
            Wait(.45);
            Shot(TEXT("threshold"));
            Do([this]() {
                Combat->AddUltimateSP(1);
                CheckBars(80, .74f, 0);
            });
            Wait(.84);
            Shot(TEXT("ready"));
            Wait(.56);
            Tap(EKeys::R, TEXT("Attack52"));
            Do([this]() {
                CheckPlayerLayer(false);
                Check(!Combat->GetUltimateSP(), TEXT("SP spent at cinematic start"));
                Combat->RestoreLife(Combat->GetMaxLife());
            });
            Frame(.6f, TEXT("hidden"));
            Do([this]() { Motion->StopAction(); });
            Idle();
            Wait(.2);
            Do([this]() { CheckPlayerLayer(true); CheckBars(0, 1, 0); });
            Shot(TEXT("restored"));
            Wait(.64);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife(), nullptr, nullptr, nullptr);
                CheckBars(0, 0, 0);
                Combat->RestoreLife(Combat->GetMaxLife() * 2.f);
                CheckBars(0, 1, 0);
            });
            Wait(.65);
            Do([this]() { CheckBars(0, 1, 0); });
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
                const auto* Emblem = Hud->GetWidgetFromName(TEXT("PlayerAffixIcon"));
                Check(Emblem && !Emblem->IsVisible(), TEXT("No player affix before YellowHold"));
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
            Do([this]() {
                Check(!Axe() && Form->HasBlazingEmblem() && Form->GetStarlight() > 0.f, TEXT("HUD hold exits early"));
                const auto* Emblem = Hud->GetWidgetFromName(TEXT("PlayerAffixIcon"));
                const auto* Slot = Emblem ? Cast<UCanvasPanelSlot>(Emblem->Slot) : nullptr;
                Check(Slot && Emblem->IsVisible() && Slot->GetSize().Equals(FVector2D(29.7, 29.7), .01) &&
                    Slot->GetPosition().Equals(FVector2D(96., 68.25), .01), TEXT("Player affix below energy bar"));
            });
            if (bUseSlate) Do([this]() { Key(EKeys::LeftAlt, false); });
            Shot(TEXT("emblem"));
            ExhaustDodges();
            Wait(.15);
            Do([this]() {
                // The preceding separation granted a ping. Depletion cannot spend it.
                const auto Balls = Stock()->GetOrbState();
                Check(Combat->GetDodgeDisplayFraction() == 0.f && Balls.bBlueTriplePing, TEXT("Depleted with live grant"));
                CheckRings(false, true, true);
            });
            Shot(TEXT("depleted"));
            Wait(3.2);
            Do([this]() { Check(Combat->GetDodgeDisplayFraction() > 0.f && !Combat->IsDodgeDisplayDepleted(), TEXT("Dodge recovers")); });
            Do([this]() {
                const auto Balls = Stock()->GetOrbState();
                CheckRings(Stock()->GetMatrixCooldown() <= 0.f, Balls.bRedTriplePing, Balls.bBlueTriplePing);
            });
            Shot(TEXT("recover"));
            Wait(.25);
        }

        // Exercise the actual viewport, including the camera manager and aspect constraint.
        void ExpectFace(float Start, float End, const TCHAR* ShotName)
        {
            Steps.Add([this, Start, End, ShotName, Samples = 0]() mutable {
                const float Time = Motion->GetActionMontagePosition();
                if (Time < Start) return false;
                if (Time > End)
                {
                    Check(Samples > 0, *FString::Printf(TEXT("%s both eyes in frame, samples=%d"), ShotName, Samples));
                    return true;
                }
                int32 Width = 0, Height = 0;
                PC->GetViewportSize(Width, Height);
                const FTransform Head = Pawn->GetMesh()->GetSocketTransform(TEXT("Bip001Head"));
                // Atk52Bip001Head/gua in head-local metres, mirrored to bound both eyes.
                for (double Side : {-0.0386, 0.0386})
                {
                    const FVector Eye = Head.TransformPosition(FVector(-0.0443, 0.0467, Side));
                    FVector2D Pixel = FVector2D::ZeroVector;
                    if (!PC->ProjectWorldLocationToScreen(Eye, Pixel) ||
                        Pixel.X < .07 * Width || Pixel.X > .93 * Width || Pixel.Y < .05 * Height || Pixel.Y > .95 * Height)
                    {
                        Check(false, *FString::Printf(TEXT("%s eye outside margin at %.4f, %s in %dx%d"),
                            ShotName, Time, *Pixel.ToString(), Width, Height));
                        return true;
                    }
                }
                if (Samples == 0) Capture(ShotName);
                ++Samples;
                return false;
            });
        }

        void UltimateFraming()
        {
            if (FParse::Param(FCommandLine::Get(), TEXT("NanamiGardener")))
            {
                GardenReady();
                Do([this]() {
                    // Face a close target from an angle so its collision limits the sword lunge.
                    MoveEnemy(0, Pawn->GetActorForwardVector().RotateAngleAxis(55., FVector::UpVector), 115.);
                    FocusTap();
                    CheckFocus(0, true);
                });
            }
            PlayUltimates(false, true);
        }

        void PlayUltimates(bool bInterrupt, bool bCheckFraming = false)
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
                if (bCheckFraming)
                {
                    if (bAxe) ExpectFace(1.10f, 1.96f, TEXT("axe-eyes"));
                    else
                    {
                        ExpectFace(.65f, 1.05f, TEXT("sword-profile"));
                        ExpectFace(3.80f, 4.38f, TEXT("sword-eyes"));
                    }
                }
                // Interrupt inside the original colour/outline pass as well as
                // exercising the long recovery after the camera returns to follow.
                Frame(bAxe ? 3.65f : 5.5f, bAxe ? TEXT("axe-effect") : TEXT("sword-effect"));
                if (bInterrupt) Do([this, bAxe]() {
                    const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                    const TCHAR* Burst = bAxe ? TEXT("Attack52_Impact") : TEXT("Attack51_Burst");
                    Check(!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(Burst)),
                        TEXT("World burst active before interruption"));
                    Motion->StopAction();
                });
                else Frame(8.5f, bAxe ? TEXT("axe-recovery") : TEXT("sword-recovery"));
                Idle();
                Wait(.4);
                if (bInterrupt) Do([this]() {
                    const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                    Check(!Form->IsInUltimateCloseUp() && (!Fx ||
                        (!Fx->IsPlayingFeedback(TEXT("Attack51_Burst")) && !Fx->IsPlayingFeedback(TEXT("Attack52_Impact")))),
                        TEXT("No cinematic burst after camera recovery"));
                });
                Shot(bAxe ? TEXT("axe-after") : TEXT("sword-after"));
            }
            Do([this]() { Check(!Axe() && Action().IsNone(), TEXT("Ultimates settled")); });
        }
        void UltimateBlade()
        {
            Do([this]() {
                USkeletalMeshComponent* Mesh = Pawn->GetMesh();
                const int32 Sword = Mesh->GetMaterialIndex(TEXT("E3BladeMd010011P01"));
                const int32 Edge = Mesh->GetMaterialIndex(TEXT("E3BladeMd010011P01_001"));
                const int32 Disk = Mesh->GetMaterialIndex(TEXT("E3AegisMd010011P02"));
                const APlayerCameraManager* Camera = PC->PlayerCameraManager;
                if (Sword < 0 || Edge < 0 || Disk < 0 || !Camera)
                {
                    Check(false, TEXT("Equipped weapon and training camera required"));
                    return;
                }
                const auto& Post = Camera->GetCameraCacheView().PostProcessSettings;
                CheckView = [this, Mesh, Camera, Sword, Edge, Disk, Original = Mesh->GetOverlayMaterial(true, Sword),
                    EdgeBase = Mesh->GetOverlayMaterial(true, Edge), DiskBase = Mesh->GetOverlayMaterial(true, Disk),
                    Override = bool(Post.bOverride_MotionBlurAmount), Blur = Post.MotionBlurAmount]() {
                    const auto& P = Camera->GetCameraCacheView().PostProcessSettings;
                    const float T = Motion->GetActionMontagePosition();
                    const bool bSwing = Action() == TEXT("Attack51");
                    if (!bSwing && (!Action().IsNone() || Age() < .25)) return;
                    const bool bLit = bSwing && T >= 2.12f && T < 4.20f;
                    const bool bClear = !bSwing || (T > .3f && T < 1.65f) || (T > 4.4f && T < 4.7f);
                    if (bClear || bLit)
                    {
                        UMaterialInterface* Light = Mesh->GetOverlayMaterial(true, Sword);
                        UMaterialInterface* Second = Mesh->GetOverlayMaterial(true, Edge);
                        if (bLit)
                        {
                            float W = 0.f;
                            const bool bValid = Light && Light == Second &&
                                Light->GetScalarParameterValue(FMaterialParameterInfo(TEXT("MaskOffsetW")), W);
                            if (!bValid || (T < 2.3f && W >= 0.f) || (T > 3.9f && !FMath::IsNearlyEqual(W, .993866f, .001f)))
                                Check(false, TEXT("Missing or mistimed sword mask"));
                        }
                        else if (Light != Original || Second != EdgeBase) Check(false, TEXT("Sword overlay leaked"));
                        if (Mesh->GetOverlayMaterial(true, Disk) != DiskBase) Check(false, TEXT("Sword affected shield"));
                    }
                    if (bLit && (!P.bOverride_MotionBlurAmount || P.MotionBlurAmount != 0.f))
                        Check(false, TEXT("Unexpected velocity blur on sword close-up"));
                    if (!bSwing && (P.bOverride_MotionBlurAmount != Override || P.MotionBlurAmount != Blur))
                        Check(false, TEXT("Camera blur override leaked"));
                };
            });
            for (const bool bStop : {true, false})
            {
                Do([this]() { Combat->SetUltimateSP(80); });
                Tap(EKeys::R, TEXT("Attack51"));
                Frame(2.45f, bStop ? TEXT("blade-interrupt") : TEXT("blade-lit"));
                if (bStop) Do([this]() { Motion->StopAction(); });
                else
                {
                    Frame(3.97f, TEXT("blade-eye"));
                    Frame(4.5f, TEXT("blade-end"));
                }
                Idle();
                Wait(.5);
            }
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

        ANanamiTrainingTarget* Target() const
        {
            return CastChecked<ATrainingPlayerController>(PC)->GetTrainingTarget();
        }

        UNanamiDefenseComponent* Defense() const { return Pawn->FindComponentByClass<UNanamiDefenseComponent>(); }
        UNanamiOrbComponent* Stock() const { return Pawn->FindComponentByClass<UNanamiOrbComponent>(); }
        void Pulse()
        {
            Do([this]() { Check(Target() && Defense() && !Target()->IsSparring(), TEXT("Manual stand")); });
            Do([this]() { Key(EKeys::I,true); Key(EKeys::I,false); });
            Steps.Add([this]() { return Target()->GetWarningLeft() > 0.f; });
        }
        void ResolvePulse()
        {
            Steps.Add([this]() { return Target()->GetWarningLeft() <= 0.f; });
        }
        void Counter(FKey K, FName Expected)
        {
            Steps.Add([this]() { return Target()->GetWarningLeft() <= .26f; });
            Tap(K,Expected);
            ResolvePulse();
        }

        AGardenerOpponent* Garden() const { return Target() ? Target()->GetGardener() : nullptr; }

        void GardenReady()
        {
            Steps.Add([this]() { return Garden() && Garden()->IsReady() && !Combat->IsReacting(); });
        }

        // Arrange starting geometry without changing the player or camera rotation.
        void GardenAt(float Range, float OffsetYaw = 0.f, float Bearing = 0.f)
        {
            GardenReady();
            Do([this, Range, OffsetYaw, Bearing]() {
                const FVector Lane = Pawn->GetActorForwardVector().RotateAngleAxis(Bearing, FVector::UpVector);
                const FVector At = Pawn->GetActorLocation() + Lane * Range;
                Garden()->SetActorLocation(FVector(At.X, At.Y, Garden()->GetActorLocation().Z));
                Garden()->SetActorRotation((-Lane).Rotation() + FRotator(0., OffsetYaw, 0.));
                Target()->SetSparring(true);
            });
        }

        // Observe the final evaluated skeleton, not just the collision hull.
        void ObserveGardenMovement()
        {
            CheckView = [this, LastPose=FName(), Prev=FVector::ZeroVector, Plant=FVector::ZeroVector,
                Support=0]() mutable {
                const auto* Enemy = Garden();
                if (!Enemy) return;
                auto* Mesh = Enemy->Body.Get();
                const FName Pose = Enemy->GetPhaseName();
                const FVector Here = Enemy->Feet();
                const FVector Hips = Mesh->GetSocketLocation(TEXT("Bip001Pelvis"));
                const FVector Saw = Mesh->GetSocketLocation(TEXT("Chilun"));
                const FVector Left = Mesh->GetSocketLocation(TEXT("Bip001LFoot"));
                const FVector Right = Mesh->GetSocketLocation(TEXT("Bip001RFoot"));
                const float Time = Mesh->GetPosition();
                if (Pose == LastPose && Pose == TEXT("Attack06") && FVector::Dist2D(Here, Prev)>1.)
                {
                    const double Dot = FVector::DotProduct((Here-Prev).GetSafeNormal2D(), (Saw-Hips).GetSafeNormal2D());
                    if (Dot < .96) Check(false, TEXT("Saw must point along rush travel"));
                }
                // Mid-stance intervals of the forward cycle, away from heel lift.
                const int32 Foot = Pose != TEXT("Walk") ? 0 :
                    (Time>.08f && Time<.44f ? 1 : Time>.75f && Time<1.11f ? 2 : 0);
                if (Foot)
                {
                    const FVector At = Foot==1 ? Left : Right;
                    if (Foot!=Support) Plant=At;
                    if (FVector::Dist2D(At,Plant)>6.) Check(false, TEXT("Planted foot slid during pursuit"));
                }
                UE_LOG(LogTemp, Verbose, TEXT("GARDEN motion %s %.5f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f"),
                    *Pose.ToString(), Time, Here.X,Here.Y, Hips.X,Hips.Y, Saw.X,Saw.Y,
                    Left.X,Left.Y,Left.Z-Here.Z, Right.X,Right.Y,Right.Z-Here.Z);
                Support = Foot;
                LastPose = Pose;
                Prev = Here;
            };
        }

        void GardenSkill(int32 Skill)
        {
            Steps.Add([this, Skill]() { return Garden()->ActiveOriginalSkill == Skill; });
        }

        void GardenPursuit()
        {
            GardenAt(565.f, 170.f);
            Wait(.8);
            Do([this]() {
                const double D = FVector::Dist2D(Garden()->Feet(), Pawn->GetActorLocation());
                Check(Garden()->GetPhaseName()==TEXT("Walk") && D<530. && D>455. && !Garden()->GetContactCount(),
                    TEXT("Turned and closed at walk speed without hitting at range"));
            });
            Shot(TEXT("walk"));
            Steps.Add([this]() { return Garden()->ActiveOriginalSkill != 0; });
            Do([this]() {
                const int32 Skill = Garden()->ActiveOriginalSkill;
                Check(Skill>=902101 && Skill<=902104 && FVector::Dist2D(Garden()->Feet(), Pawn->GetActorLocation())<=301.,
                    TEXT("Selected melee only after reaching its range"));
            });
            Steps.Add([this]() { return Garden()->GetContactCount() > 0; });
            Do([this]() { Target()->SetSparring(false); });
            GardenReady();
            GardenAt(860.f);
            GardenSkill(902105);
            Wait(.57);
            Shot(TEXT("windup"));
            GardenSkill(902106);
            Wait(.32);
            Shot(TEXT("rush"));
            GardenSkill(902107);
            Shot(TEXT("contact"));
            Do([this]() {
                Check(Garden()->GetContactCount()==2 && Garden()->Behaviors.IsEmpty() &&
                    !Garden()->Buffs.Contains(902118), TEXT("One confirmed rush hit consumed the helper and trail"));
            });
            Steps.Add([this]() { return Garden()->IsReady(); });
            Do([this]() {
                Check(Garden()->Buffs.IsEmpty() && Garden()->GetContactCount()==2,
                    TEXT("All temporary charge state released"));
                Target()->SetSparring(false);
            });
        }

        void GardenRush()
        {
            const auto Floor = MakeShared<FVector2D>();
            Do([this, Floor]() {
                *Floor = FVector2D(Pawn->GetActorLocation().Z, Pawn->GetCharacterMovement()->GravityScale);
            });
            GardenAt(920.f);
            GardenSkill(902105);
            Wait(.52);
            Shot(TEXT("windup"));
            GardenSkill(902106);
            Wait(.45);
            Shot(TEXT("moving"));
            GardenSkill(902107);
            Shot(TEXT("hit"));
            Do([this]() {
                Check(Combat->GetCurrentLife()==Combat->GetMaxLife()-925.f && Garden()->GetContactCount()==1 &&
                    Combat->IsReacting(), TEXT("37 percent charge paid once through player defense"));
            });
            Wait(.22);
            Do([this, Floor]() {
                Check(Pawn->GetCharacterMovement()->IsFalling() && Pawn->GetActorLocation().Z > Floor->X + 50.,
                    TEXT("Charge launches the capsule above the floor"));
            });
            Shot(TEXT("air"));
            Steps.Add([this]() { return Garden()->IsReady(); });
            Do([this]() { Target()->SetSparring(false); });
            GardenReady();
            Do([this, Floor]() {
                Check(Pawn->GetCharacterMovement()->IsMovingOnGround() &&
                    FMath::IsNearlyEqual(float(Floor->Y), Pawn->GetCharacterMovement()->GravityScale),
                    TEXT("Original landing and recovery restore normal gravity"));
                Check(Garden()->GetContactCount()==1 && Garden()->Buffs.IsEmpty(), TEXT("No duplicate receipt after looping"));
                // Challenge the 20-second gate by opening the same lane again.
                Garden()->AddActorWorldOffset(Pawn->GetActorForwardVector()*960.);
                Target()->SetSparring(true);
            });
            Wait(2.4);
            Do([this]() {
                Check(Garden()->GetPhaseName()==TEXT("Walk") && !Garden()->ActiveOriginalSkill,
                    TEXT("Charge cooldown forces pursuit"));
                Key(EKeys::U,true); Key(EKeys::U,false);
            });
            Steps.Add([this, From=FVector::ZeroVector]() mutable {
                if (From.IsZero()) From=Garden()->Feet();
                if (Age()<.5) return false;
                Check(!Target()->IsSparring() && From.Equals(Garden()->Feet(),.1) &&
                    Garden()->GetPhaseName()==TEXT("Stand2"), TEXT("U stops autonomous motion"));
                return true;
            });
        }

        void GardenBase()
        {
            // The default EXB spawn faces a perimeter wall 10 m ahead.
            Do([this]() { Pawn->AddActorWorldOffset(-Pawn->GetActorForwardVector()*700., true); });
            ObserveGardenMovement();
            GardenAt(1480.f);
            Wait(5.3);
            Do([this]() {
                Check(Garden()->GetPhaseName()==TEXT("Run") && !Garden()->GetContactCount(),
                    TEXT("92210 closed charge slot and picked up speed after five seconds"));
            });
            Shot(TEXT("running"));
            Steps.Add([this]() { return Garden()->ActiveOriginalSkill != 0; });
            Do([this]() {
                Check(Garden()->ActiveOriginalSkill>=902101 && Garden()->ActiveOriginalSkill<=902103,
                    TEXT("922100 only admits the three basic skills"));
            });
        }

        void GardenWall()
        {
            GardenAt(940.f);
            GardenSkill(902105);
            // Query-only blocker, spawned AFTER commitment. No visible test geometry.
            Do([this]() {
                UBoxComponent* Blocker = NewObject<UBoxComponent>(Target());
                Blocker->InitBoxExtent(FVector(40., 260., 200.));
                Blocker->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
                Blocker->SetCollisionObjectType(ECC_WorldStatic);
                Blocker->SetCollisionResponseToAllChannels(ECR_Block);
                Blocker->SetWorldLocationAndRotation(Pawn->GetActorLocation()+Pawn->GetActorForwardVector()*460., Pawn->GetActorRotation());
                Blocker->RegisterComponent();
            });
            GardenSkill(902108);
            Shot(TEXT("impact"));
            GardenSkill(902109);
            Wait(3.9);
            Shot(TEXT("stun"));
            Do([this]() { Check(Garden()->GetPhaseName()==TEXT("Stun") && !Garden()->GetContactCount() &&
                !Garden()->RequestAttack(1), TEXT("Blocked charge enters non-attacking stun")); });
            GardenReady();
            Do([this]() { Check(Garden()->Buffs.IsEmpty() && Garden()->Behaviors.IsEmpty() &&
                Combat->GetCurrentLife()==Combat->GetMaxLife(), TEXT("Wall recovery clears helpers without hurting player")); });
        }

        void GardenEvade()
        {
            GardenAt(890.f);
            GardenSkill(902106);
            Steps.Add([this]() { return FVector::Dist2D(Garden()->Feet(),Pawn->GetActorLocation()) < 282.; });
            Tap(EKeys::LeftShift,TEXT("DodgeBack"));
            Steps.Add([this]() { return Defense()->MatrixRemaining()>0.f; });
            Wait(.33);
            Do([this]() { Check(Garden()->ActiveOriginalSkill==902106 && Garden()->GetContactCount()==1 &&
                Combat->GetCurrentLife()==Combat->GetMaxLife() && !Garden()->Behaviors.Contains(730010),
                TEXT("Dodge enters matrix without granting caster a hit")); });
            GardenSkill(902107);
            Do([this]() { Check(Garden()->GetContactCount()==1 && Combat->GetCurrentLife()==Combat->GetMaxLife() &&
                FVector::Dist2D(Garden()->Feet(),Pawn->GetActorLocation())>500. &&
                CastChecked<UPrimitiveComponent>(Garden()->GetRootComponent())->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block,
                TEXT("Miss exits only when both angle and range fail and restores collision")); });
        }

        void GardenRound()
        {
            // One continuous autonomous encounter. No manual skill requests, resets
            // or transforms after the starting arrangement.
            ObserveGardenMovement();
            const bool bOblique = FParse::Param(FCommandLine::Get(), TEXT("GardenOblique"));
            GardenAt(890.f, 0.f, bOblique ? 28.f : 0.f);
            GardenSkill(902106);
            GardenSkill(902107);
            Steps.Add([this]() { return Garden()->GetContactCount()>=2; });
            Wait(1.25);
            Do([this]() {
                Check(Garden()->GetContactCount()>=2 && Garden()->Buffs.IsEmpty() &&
                    Combat->GetCurrentLife()<Combat->GetMaxLife()-925.f,
                    TEXT("Autonomous melee resumes after charge hit and recovery"));
            });
        }

        void GardenAxeRush()
        {
            GardenReady();
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            GardenAt(825.f);
            GardenSkill(902107);
            Wait(.22);
            Do([this]() { Check(Axe() && Form->GetFormShield()<=0.f && Pawn->GetCharacterMovement()->IsFalling(),
                TEXT("Rush can break the shield and launch the axe form")); });
            Shot(TEXT("axe-air"));
            Do([this]() { Target()->SetSparring(false); });
            GardenReady();
            Do([this]() { Check(Pawn->GetCharacterMovement()->IsMovingOnGround() && Garden()->GetContactCount()==1,
                TEXT("Axe landed without a repeated hit")); });
        }

        void GardenCancel()
        {
            GardenAt(850.f);
            GardenSkill(902106);
            Do([this]() { Key(EKeys::U,true); Key(EKeys::U,false); });
            Wait(1.);
            Do([this]() { Check(Garden()->IsReady() && Garden()->Buffs.IsEmpty() && Garden()->Behaviors.IsEmpty() &&
                !Garden()->GetContactCount(), TEXT("No lingering rush after pause"));
                Check(Garden()->RequestAttack(5), TEXT("Can wind up after interruption")); });
            Wait(.46);
            Do([this]() { Key(EKeys::Y,true); Key(EKeys::Y,false); });
            Wait(2.);
            Do([this]() { Check(Garden()->IsReady() && !Garden()->GetContactCount() && Garden()->Buffs.IsEmpty(),
                TEXT("Reset destroys pending charge")); });
        }

        void GardenCleave()
        {
            GardenReady();
            Do([this]() { Check(Garden()->RequestAttack(4), TEXT("Start fourth melee move")); });
            Steps.Add([this]() { return Garden()->GetContactCount()==1; });
            Shot(TEXT("cleave"));
            GardenReady();
            Do([this]() { Check(Garden()->GetContactCount()==1 && Combat->GetCurrentLife()==Combat->GetMaxLife()-1250.f,
                TEXT("Fourth attack uses its own frame and 50 percent damage")); });
        }

        void GardenReceive()
        {
            GardenReady();
            Shot(TEXT("entry"));
            for (int32 I = 0; I < 3; ++I)
            {
                // Put the opponent back in range between examples. Never rotate
                // the player, or use the pulse damage path to simulate a hit.
                Do([this, I]() {
                    const FVector At = Pawn->GetActorLocation() + Pawn->GetActorForwardVector()*185.;
                    Garden()->SetActorLocation(FVector(At.X, At.Y, Garden()->GetActorLocation().Z));
                    Garden()->SetActorRotation((-Pawn->GetActorForwardVector()).Rotation());
                    Check(Garden()->RequestAttack(I+1), TEXT("Start authored Gardener move"));
                });
                Steps.Add([this]() { return Target()->GetWarningLeft() > 0.f && Target()->GetWarningLeft() < .4f; });
                Shot(I==0 ? TEXT("warn") : I==1 ? TEXT("stab") : TEXT("spin"));
                Steps.Add([this, I]() {
                    if (Garden()->GetContactCount() <= I) return false;
                    // At 30 fps a screenshot and a delayed assertion would outlast a 150 ms hit.
                    Check(Defense()->HasReactionClip() && Combat->IsReacting(), TEXT("Attack plays a player reaction"));
                    return true;
                });
                Wait(.08);
                Shot(I==0 ? TEXT("smash") : I==1 ? TEXT("thrust") : TEXT("spin-impact"));
                GardenReady();
                Do([this, I]() {
                    const float Loss = I==0 ? 1500.f : I==1 ? 3000.f : 5125.f;
                    Check(Garden()->GetContactCount() == (I==2 ? 5 : I+1) &&
                        FMath::IsNearlyEqual(Combat->GetCurrentLife(), Combat->GetMaxLife()-Loss,.01f),
                        TEXT("Single or three-contact damage, no duplicates"));
                    if (I < 2)
                        Check(FMath::IsNearlyEqual(FVector::Dist2D(Pawn->GetActorLocation(), Garden()->GetActorLocation()),285.,3.),
                            TEXT("20 m/s braking at 200 m/s2 pushes one metre"));
                });
            }
        }

        void GardenInterrupt()
        {
            GardenReady();
            Pulse();
            Wait(.45);
            Tap(EKeys::J,TEXT("Attack01"));
            Wait(.28);
            Do([this]() {
                Check(!Garden()->ActiveOriginalSkill && Garden()->GetPhaseName()==TEXT("Hit2") &&
                    Target()->GetLostHealth()==720 && Combat->GetUltimateSP()==1, TEXT("Light opener interrupts a windup"));
                Check(!Garden()->RequestAttack(2), TEXT("Cannot begin an attack during stun"));
            });
            Shot(TEXT("interrupt"));
            Wait(1.1);
            Do([this]() { Check(Garden()->IsReady() && Garden()->GetContactCount()==0 &&
                Combat->GetCurrentLife()==Combat->GetMaxLife(), TEXT("No stale contact after interruption")); });
            Idle();
            Do([this]() { Garden()->AddActorWorldOffset(Pawn->GetActorForwardVector()*1300.); });
            Wait(.12);
            Tap(EKeys::J,TEXT("Attack01"));
            Idle();
            Pulse();
            GardenReady();
            Do([this]() { Check(Target()->GetLostHealth()==720 && Combat->GetUltimateSP()==1 &&
                Garden()->GetContactCount()==0, TEXT("Both sides miss out of range")); });
        }

        void CombatScreen()
        {
            GardenReady();
            Shot(TEXT("baseline"));
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .04f, nullptr, nullptr, nullptr);
                Check(Defense()->LastHurtAt() < 0., TEXT("Small hits stay below the hurt distortion threshold"));
            });
            // NormalMyself holds for 0.75 s. Allow another tick for removal at all frame rates.
            Wait(.85);
            GardenReady();
            Do([this]() {
                Check(Defense()->Readout().Numbers().IsEmpty(), TEXT("First incoming value expired before the next hit"));
                UGameplayStatics::ApplyDamage(Pawn, Combat->GetMaxLife() * .74f, nullptr, nullptr, nullptr);
                const auto Numbers = Defense()->Readout().Numbers();
                Check(Defense()->LastHurtAt() >= 0. && Numbers.Num()==1 && Numbers[0].IsIncoming() &&
                    !Defense()->Readout().Combo(Pawn->GetWorld()->GetTimeSeconds()), TEXT("One actual life loss without outgoing combo"));
            });
            Wait(.035);
            Shot(TEXT("hurt"));
            Wait(.21);
            Shot(TEXT("low"));
            Wait(.5);
            Shot(TEXT("pulse"));
            Wait(.5);
            Do([this]() { Combat->RestoreLife(Combat->GetMaxLife()); });
            Wait(.24);
            Shot(TEXT("fade"));
            Wait(.46);
            Do([this]() {
                Check(Defense()->Readout().Numbers().IsEmpty() && !Combat->IsReacting(), TEXT("Hurt text and reaction ended"));
            });
            Shot(TEXT("restored"));
        }

        void GardenGuard()
        {
            GardenReady();
            const bool bAudio = FParse::Param(FCommandLine::Get(), TEXT("StrikeMix"));
            if (bAudio) StartMix();
            Pulse();
            Steps.Add([this]() { return Target()->GetWarningLeft() <= .105f; });
            Tap(EKeys::One, TEXT("Attack11"));
            Steps.Add([this]() { return Garden()->GetContactCount()==1; });
            Do([this]() { Check(Stock()->GetOrbState().Stars==1 && Combat->GetCurrentLife()==Combat->GetMaxLife() &&
                !Combat->IsReacting() && Action() == TEXT("Attack40"), TEXT("Incoming contact interrupted the opener")); });
            Shot(TEXT("block"));
            Wait(.09);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk40"))),
                    TEXT("Confirmed guard uses the Atk40 effect"));
                Check(Defense()->Readout().Numbers().FindByPredicate([](const auto& Roll) { return Roll.IsIncoming(); }) == nullptr,
                    TEXT("No incoming HP number on a guard"));
            });
            Shot(TEXT("guard-effect"));
            Wait(.29);
            Do([this]() { Check(Target()->GetLostHealth()>0 && Target()->GetHitCount()==1 && !Target()->HasActiveMark() &&
                Stock()->GetOrbState().Stars==1 && !Combat->GetUltimateSP(),
                TEXT("Only 13082403 landed and only one crystal")); });
            if (bAudio) EndMix();
        }

        void GardenRemoval()
        {
            GardenReady();
            Tap(EKeys::Two, TEXT("Attack21"));
            Steps.Add([this]() { return Target()->GetHitCount()==1; });
            Wait(.12);
            Do([this]() {
                Check(Defense()->Readout().Combo(Pawn->GetWorld()->GetTimeSeconds()) == 1 &&
                    !Defense()->Readout().Numbers().IsEmpty(), TEXT("Live number and combo before removal"));
                Key(EKeys::T,true); Key(EKeys::T,false);
            });
            Wait(.10);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!Target() && !Defense()->Readout().Combo(Pawn->GetWorld()->GetTimeSeconds()) &&
                    Defense()->Readout().Numbers().IsEmpty() && (!Fx || !Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk4010Warn"))),
                    TEXT("Removal retires the live number, combo and pending mark"));
            });
            Shot(TEXT("removed"));
            Wait(.85);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!Fx || !Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk4010Hit")), TEXT("No delayed burst after removal"));
            });
        }

#include "Tests/NanamiFocusScenarios.inl"

        void GardenMark()
        {
            GardenReady();
            Tap(EKeys::Two, TEXT("Attack21"));
            Steps.Add([this]() { return Target()->GetHitCount()==1; });
            Wait(.12);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk4010Warn"))),
                    TEXT("130818 warning follows a successful attack"));
            });
            Shot(TEXT("warning"));
            Wait(.24);
            Shot(TEXT("mark-middle"));
            Steps.Add([this]() { return Target()->GetHitCount()==2; });
            Wait(.11);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk4010Hit")) &&
                    !Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk4010Warn"))), TEXT("190803 replaces warning at detonation"));
                Check(!Combat->GetUltimateSP() && Defense()->Readout().Combo(Pawn->GetWorld()->GetTimeSeconds())==2,
                    TEXT("Two hits from one orb and mark without basic attack credit"));
            });
            Shot(TEXT("burst"));
            Wait(1.93);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(Fx && !Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoAtk4010Hit")), TEXT("Burst expired"));
            });
        }

        void GardenDodge()
        {
            GardenReady();
            Pulse();
            Steps.Add([this]() { return Target()->GetWarningLeft() <= .11f; });
            Tap(EKeys::LeftShift,TEXT("DodgeBack"));
            Steps.Add([this]() { return Garden()->GetContactCount()==1; });
            Wait(.33);
            Shot(TEXT("matrix"));
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                const auto* Outline = Garden()->SourceOutline->GetMaterial(0);
                float Width = 0.f;
                Check(!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(TEXT("FxJixianshanbi")) &&
                    Outline && Outline->GetScalarParameterValue(FMaterialParameterInfo(TEXT("XCharOutlineWidth")), Width) &&
                    FMath::IsNearlyEqual(Width, .5f)), TEXT("Matrix grid and receiver outline after slow entry"));
            });
            Do([this]() { Check(Defense()->MatrixRemaining()>2.f && Defense()->GetThreatRate()==.05f &&
                Stock()->GetOrbState().bRedTriplePing && Combat->GetCurrentLife()==Combat->GetMaxLife(),
                TEXT("Real contact triggered matrix")); });
            Steps.Add([this, Start=-1]() mutable {
                if (Start<0) Start=Garden()->GetLastSourceFrame();
                if (Age()<1.) return false;
                const int32 Frames = Garden()->GetLastSourceFrame()-Start;
                Check(Frames>=0 && Frames<=2 && Garden()->ActiveOriginalSkill==902101,
                    TEXT("Enemy advances at five percent"));
                return true;
            });
            Shot(TEXT("matrix-hold"));
            GardenReady();
            Do([this]() { Check(Defense()->GetThreatRate()==1.f && Garden()->GetContactCount()==1,
                TEXT("No retrigger across slow and resume")); });
            Wait(.95);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                const auto* Outline = Garden()->SourceOutline->GetMaterial(0);
                Check(!FApp::CanEverRender() || (Fx && !Fx->IsPlayingFeedback(TEXT("FxJixianshanbi")) &&
                    Outline && Outline->GetFName()==TEXT("M_GardenerSourceOutline")), TEXT("Matrix and material restored"));
            });
            Shot(TEXT("matrix-end"));
        }

        void GardenAir()
        {
            GardenReady();
            Tap(EKeys::Two,TEXT("Attack21"));
            Steps.Add([this]() { return Garden()->GetHeight()>35.f; });
            Shot(TEXT("air"));
            Do([this]() { Check(Garden()->GetPhaseName()==TEXT("Behitfly") && !Garden()->RequestAttack(1),
                TEXT("Blue opener launches opponent and prevents attacks")); });
            Steps.Add([this]() { return Garden()->GetPhaseName()==TEXT("Falldown"); });
            Shot(TEXT("fall"));
            Do([this]() { Check(Garden()->GetHeight()==0.f, TEXT("Landed at floor")); });
            GardenReady();
            Do([this]() { Check(Target()->GetHitCount()==2 && Target()->GetLostHealth()==2400,
                TEXT("Blue mark resolves on the same pawn")); });
        }

        void GardenSmash()
        {
            GardenReady();
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Key(EKeys::J, true); });
            Steps.Add([this]() { return Action()==TEXT("Attack42"); });
            Do([this]() { Key(EKeys::J, false); });
            Steps.Add([this]() { return Garden()->GetPhaseName()==TEXT("Hitdown"); });
            Wait(.25);
            Shot(TEXT("knockdown"));
            Wait(.3);
            // With the Lv18 class skill and both SSS reductions the third contact
            // takes the remaining 128 HP on a default 150k opponent. Also run at 1M.
            Do([this]() {
                int32 Health = 150000;
                FParse::Value(FCommandLine::Get(), TEXT("GardenHP="), Health);
                const int32 Total = 2 * 13224 + 3 * 61712;
                const bool bLethal = Health <= Total;
                Check(Target()->GetHitCount() == 5 && Target()->GetLostHealth() == FMath::Min(Health, Total) &&
                    (bLethal ? Garden()->bDead && Garden()->bDeathEffectRequested :
                        Garden()->GetPhaseName()==TEXT("Hitdown") && !Garden()->bDead),
                    TEXT("Final slam kills or preserves protected knockdown"));
            });
            Steps.Add([this]() { return Garden()->bDead || Garden()->GetPhaseName()==TEXT("Standup"); });
            Shot(TEXT("stand"));
            GardenReady();
        }

        // Read the actual image slots after the post-combat UI tick. An exact
        // segment boundary displays a full bar, and the last segment hides "xN".
        void CheckEnemy(bool Visible)
        {
            if (!Hud) { Check(false, TEXT("Enemy HUD unavailable")); return; }
            const auto* Base = Hud->GetWidgetFromName(TEXT("EnemyHpBg"));
            const auto* Current = Hud->GetWidgetFromName(TEXT("EnemyCurHp"));
            const auto* Count = Cast<UImage>(Hud->GetWidgetFromName(TEXT("EnemyHpCount")));
            const auto* Armor = Hud->GetWidgetFromName(TEXT("EnemyArmorSlot"));
            if (!Base || !Current || !Count || !Armor) { Check(false, TEXT("Missing enemy slots")); return; }
            Check(Base->IsVisible() == Visible && Current->IsVisible() == Visible &&
                Armor->IsVisible() == Visible, TEXT("Enemy bar visibility"));
            Check(!Hud->GetWidgetFromName(TEXT("EnemyHeadBg")) &&
                !Hud->GetWidgetFromName(TEXT("EnemyHeadDamage")) &&
                !Hud->GetWidgetFromName(TEXT("EnemyHeadHp")), TEXT("No overhead enemy HP widgets"));
            if (!Visible) { Check(!Count->IsVisible(), TEXT("No stale counter")); return; }
            const auto* Receiver = Target();
            if (!Receiver || Receiver->IsDefeated()) { Check(false, TEXT("Needs a live gardener")); return; }
            const double Layers = 5. * Receiver->GetHealth() / Receiver->GetMaxHealth();
            const int32 N = FMath::CeilToInt(Layers);
            const auto Width = [](const UWidget* Image) { return CastChecked<UCanvasPanelSlot>(Image->Slot)->GetSize().X; };
            Check(FMath::IsNearlyEqual(Width(Current) / Width(Base), Layers - N + 1., .00001), TEXT("Live HP fraction"));
            Check(Count->IsVisible() == (N > 1) && (N == 1 ||
                GetNameSafe(Count->GetBrush().GetResourceObject()) == FString::Printf(TEXT("T_HpCount%d"), N)),
                TEXT("Live HP bar count"));
        }

        void CinematicHUD() { CheckUltimateVisibility(false); }
        void CinematicFeedback() { CheckUltimateVisibility(true); }

        void CheckUltimateVisibility(bool bCompleteAxe)
        {
            GardenReady();
            Do([this]() { FindHud(); });
            Tap(EKeys::J, TEXT("Attack01"));
            Idle();
            for (const bool bAxe : {false, true})
            {
                if (bAxe)
                {
                    Do([this]() { Form->AddStarlight(100.f); });
                    Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
                    Idle();
                }
                Do([this]() { CheckPlayerLayer(true); Combat->SetUltimateSP(Combat->GetUltimateSPCost()); });
                Tap(EKeys::R, bAxe ? TEXT("Attack52") : TEXT("Attack51"));
                Frame(1.8f, bAxe ? TEXT("axe-cinematic") : TEXT("sword-cinematic"));
                Do([this, bAxe, bCompleteAxe]() {
                    CheckPlayerLayer(false);
                    CheckEnemy(true);
                    const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                    Check(Form->IsInUltimateCloseUp() && (!Fx || (!Fx->IsPlayingFeedback(TEXT("FxZhiyePodun")) &&
                        !Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoBuffHit")))), TEXT("No world feedback over the close-up"));
                    const UWidget* Affix = Hud->GetWidgetFromName(TEXT("EnemyArmorAffix"));
                    Check(Affix && Affix->GetParent() == Hud->GetRootWidget() &&
                        Affix->IsVisible() == (Target()->GetStatus().ArmorLeft > 0.) &&
                        (bAxe || Affix->IsVisible()), TEXT("Enemy debuff remains live during the close-up"));
                    if (bAxe && !bCompleteAxe) Motion->StopAction();
                });
                if (!bAxe || bCompleteAxe)
                {
                    Frame(bAxe ? 4.8f : 6.4f, bAxe ? TEXT("axe-recovery") : TEXT("sword-recovery"));
                    Do([this]() {
                        CheckPlayerLayer(true);
                        Check(Form->GetFieldCast() != Combat->GetActiveInstanceId(), TEXT("Recovery precedes field"));
                    });
                    Frame(bAxe ? 5.15f : 6.75f, bAxe ? TEXT("axe-field") : TEXT("sword-field"));
                    Do([this, bAxe]() {
                        CheckPlayerLayer(true);
                        Check(Form->GetFieldCast() == Combat->GetActiveInstanceId() && Target()->GetFieldHits() > 0,
                            TEXT("New field is live at first pulse"));
                        const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                        Check(Action() == (bAxe ? TEXT("Attack52") : TEXT("Attack51")) && !Form->IsInUltimateCloseUp() &&
                            (!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(TEXT("FxZhiyePodun")) &&
                            Fx->IsPlayingFeedback(TEXT("FxR5YongyechaoBuffHit")))),
                            TEXT("First field pulse and armor effect visible before montage end"));
                    });
                }
                Idle();
                Wait(.2);
                Do([this]() { CheckPlayerLayer(true); CheckEnemy(true); });
            }
            Shot(TEXT("axe-restored"));
        }

        void AffixHUD()
        {
            GardenReady();
            Do([this]() { FindHud(); });
            Tap(EKeys::J, TEXT("Attack01"));
            Idle();
            Do([this]() {
                auto* Enemy = Target();
                Check(Enemy->GetStatus().ArmorLeft > 0. && !Enemy->GetStatus().Special.IsActive() &&
                    !Enemy->ObserveArmorAffix(100087, true) && !Enemy->ObserveArmorAffix(130823, true),
                    TEXT("Nanami armor and thunder reductions stay in the ordinary row"));
                // Exercise an incoming buff notification. No test-only magic is granted to Nanami.
                Check(Enemy->ObserveArmorAffix(106175, true), TEXT("Group 226 notification accepted"));
            });
            Wait(.18);
            Do([this]() {
                Check(AffixVisible(TEXT("EnemySpecialAffix")) && AffixVisible(TEXT("EnemySpecialBegin")) &&
                    !AffixVisible(TEXT("EnemyArmorSlot")) && !AffixVisible(TEXT("EnemySpecialFade")) &&
                    AffixVisible(TEXT("EnemyArmorAffix")), TEXT("Physical slot separate from the normal row"));
            });
            Shot(TEXT("physical-begin"));
            Wait(1.13);
            Do([this]() {
                Check(AffixVisible(TEXT("EnemySpecialFade")) && !AffixVisible(TEXT("EnemySpecialBegin")),
                    TEXT("LastBuffTimeTips triggers the exit emitter in the last second"));
            });
            Shot(TEXT("physical-fade"));
            Do([this]() { Target()->ObserveArmorAffix(106175, true); });
            Wait(.1);
            Do([this]() {
                Check(!AffixVisible(TEXT("EnemySpecialFade")) && AffixVisible(TEXT("EnemySpecialBegin")),
                    TEXT("Refreshing the buff cancels the old fade"));
            });
            Wait(2.05);
            Do([this]() {
                Check(AffixVisible(TEXT("EnemyArmorSlot")) && !AffixVisible(TEXT("EnemySpecialAffix")) &&
                    !AffixVisible(TEXT("EnemySpecialFade")), TEXT("Empty plate restored on expiry"));
                Target()->ObserveArmorAffix(112443, true);
            });
            Wait(.2);
            Do([this]() {
                Check(AffixVisible(TEXT("EnemySpecialAffix")) && !AffixVisible(TEXT("EnemySpecialBegin")),
                    TEXT("Second physical family has no opening emitter"));
            });
            Shot(TEXT("physical-extended"));
            Do([this]() { Key(EKeys::Y,true); Key(EKeys::Y,false); });
            GardenReady();
            Wait(.4);
            Do([this]() {
                Check(!Target()->GetStatus().Special.IsActive() && AffixVisible(TEXT("EnemyArmorSlot")) &&
                    !AffixVisible(TEXT("EnemySpecialAffix")), TEXT("Reset clears the special slot"));
            });
        }

        bool AffixVisible(FName Name) const
        {
            const auto* Image = Hud->GetWidgetFromName(Name);
            return Image && Image->IsVisible();
        }

        void EnemyHUD()
        {
            GardenReady();
            Do([this]() { FindHud(); CheckEnemy(true); });
            Shot(TEXT("before"));
            Tap(EKeys::J, TEXT("Attack01"));
            Steps.Add([this]() { return Target()->GetLostHealth() > 0; });
            Wait(.10);
            Do([this]() { CheckEnemy(true); });
            Shot(TEXT("hit"));
            Idle();
            Do([this]() { Key(EKeys::Y,true); Key(EKeys::Y,false); });
            GardenReady();
            Wait(.4);
            Do([this]() {
                CheckEnemy(true);
                Check(!Target()->GetLostHealth() && !Target()->GetStatus().ArmorLeft &&
                    !Defense()->Readout().Combo(Pawn->GetWorld()->GetTimeSeconds()) &&
                    Defense()->Readout().Numbers().IsEmpty(), TEXT("No stale HP, affix or readout after Y"));
            });
            Shot(TEXT("reset"));
            Do([this]() { Key(EKeys::T,true); Key(EKeys::T,false); });
            Wait(.2);
            Do([this]() { CheckEnemy(false); });
            Shot(TEXT("removed"));
            Do([this]() { Key(EKeys::T,true); Key(EKeys::T,false); });
            GardenReady();
            Wait(.4);
            Do([this]() { CheckEnemy(true); });
            Shot(TEXT("restored"));
        }

        void GardenDeath()
        {
            GardenReady();
            Pulse();
            Tap(EKeys::J,TEXT("Attack01"));
            Wait(.3);
            Do([this]() {
                Check(Garden()->bDead && Garden()->bDeathEffectRequested && Garden()->IsHidden() &&
                    Target()->GetHitCount()==1 && Target()->GetLostHealth()==500 && !Garden()->RequestAttack(1),
                    TEXT("Overkill clamped, actor hidden and casts closed"));
            });
            Do([this]() { FindHud(); CheckEnemy(false); });
            Shot(TEXT("dead"));
            Wait(.17);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!FApp::CanEverRender() || (Fx && Fx->IsPlayingFeedback(TEXT("FxMe1ArmorMd010091Death"))),
                    TEXT("Death particles outlive the receiver mesh"));
            });
            Shot(TEXT("death-particles"));
            Wait(.98);
            Do([this]() {
                const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
                Check(!Fx || !Fx->IsPlayingFeedback(TEXT("FxMe1ArmorMd010091Death")), TEXT("Death effect retires before respawn"));
            });
            Do([this]() { Check(Garden()->GetContactCount()==0 && Combat->GetCurrentLife()==Combat->GetMaxLife(),
                TEXT("Dead attack cannot deliver damage")); });
            GardenReady();
            Do([this]() { Check(Target()->GetLostHealth()==0 && !Garden()->IsHidden() && Combat->GetUltimateSP()==1,
                TEXT("Fresh body, player resources retained")); });
            Do([this]() { CheckEnemy(true); });
            Shot(TEXT("reborn"));
            Do([this]() { Key(EKeys::T,true); Key(EKeys::T,false); });
            Wait(.18);
            Do([this]() { Check(!Target(),TEXT("Removed both encounter and body")); Key(EKeys::T,true); Key(EKeys::T,false); });
            GardenReady();
        }

        void GardenRecoil()
        {
            GardenReady();
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Tap(EKeys::J,TEXT("Attack61"));
            Tap(EKeys::J,TEXT("Attack62"));
            Tap(EKeys::J,TEXT("Attack63"));
            Steps.Add([this, Origin=FVector::ZeroVector, Started=false]() mutable {
                if (!Started) { Origin=Garden()->Feet(); Started=true; }
                if (Age()<1.15) return false;
                const float Moved = FVector::Dist2D(Origin,Garden()->Feet());
                const float Lateral = FVector::DotProduct(Garden()->Feet() - Origin, Pawn->GetActorRightVector());
                Check(FMath::Abs(Lateral) < 1.f, TEXT("Centre 3 pushes along strike, no lateral drift"));
                Check(Moved > 55.f && Moved < 210.f,
                    *FString::Printf(TEXT("Axe 3 drives the pawn back through its actual body, cm=%.2f"),Moved));
                return true;
            });
            Shot(TEXT("push"));
            Idle();
        }

        void ShieldReturn()
        {
            GardenReady();
            Do([this]() { FindHud(); Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Check(Axe() && Form->GetFormShield() > 0.f, TEXT("Entered axe with protector")); });
            Tap(EKeys::Three, TEXT("YellowAxeToSword"));
            Steps.Add([this]() { return !Axe(); });
            Wait(.1);
            Do([this]() {
                Check(!Form->GetFormShield() && !Hud->GetWidgetFromName(TEXT("DynamicProtector"))->IsVisible() &&
                    !Hud->GetWidgetFromName(TEXT("HpLost"))->IsVisible() &&
                    !Defense()->Readout().Numbers().FindByPredicate([](const auto& Roll) { return Roll.IsIncoming(); }),
                    TEXT("Removing protector by form change is not a damaging break"));
            });
        }

        void GardenShield()
        {
            GardenReady();
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            GardenReady();
            for (int32 I=0; I<3; ++I)
            {
                Pulse();
                GardenReady();
                Do([this,I]() {
                    const float Total = I==0 ? 1500.f : I==1 ? 3000.f : 5125.f;
                    const float Delta = .3f * Combat->GetMaxLife() - Total;
                    Check(FMath::Abs(Form->GetFormShield()-FMath::Max(0.f, Delta))<.15f &&
                        FMath::Abs(Combat->GetCurrentLife()-Combat->GetMaxLife()-FMath::Min(0.f, Delta))<.15f,
                        TEXT("Shield absorbs actual attack, only overflow reaches HP"));
                });
            }
        }

        void GardenAuto()
        {
            Do([this]() {
                Check(Garden() && Target()->IsSparring(),TEXT("Launch with automatic practice enabled"));
                if (Failed) return;
                Defense()->ResetPlayer();
                Combat->RestoreLife(Combat->GetMaxLife());
                Key(EKeys::Y,true); Key(EKeys::Y,false);
            });
            // Observe the first automatic contact immediately. Waiting for Idle can
            // skip a full 902103 combo when reset lands during a player reaction.
            Do([this]() { Check(Garden() && !Garden()->GetContactCount() && Target()->IsSparring(),
                TEXT("Reset starts a new automatic round")); });
            Steps.Add([this]() { return Garden()->GetContactCount()==1; });
            Do([this]() { Key(EKeys::U,true); Key(EKeys::U,false); });
            Wait(.08);
            Do([this]() {
                Check(!Target()->IsSparring() && Garden()->IsReady(),TEXT("Automatic attacks paused"));
            });
            Wait(3.);
            Do([this]() {
                Check(Garden()->GetContactCount()==1,TEXT("No contact when paused"));
                Key(EKeys::Y,true); Key(EKeys::Y,false);
            });
            GardenReady();
            Do([this]() { Check(!Garden()->GetContactCount() && !Target()->IsSparring(),TEXT("Manual reset also clears enemy clock")); });
            Pulse();
            ResolvePulse();
            Do([this]() { Check(Garden()->GetContactCount()==1,TEXT("Manual move after reset")); });
        }

        // Identical controller inputs for the frame capture and the live audio pass.
        void GardenShow()
        {
            const bool bAudio = FParse::Param(FCommandLine::Get(), TEXT("StrikeMix"));
            if (bAudio) StartMix();
            else { Wait(0.); Wait(.35); }
            GardenReady();
            Pulse();
            GardenReady();
            Do([this]() { Check(Combat->GetCurrentLife()==Combat->GetMaxLife()-1500.f, TEXT("Took first hit")); });
            Pulse();
            Steps.Add([this]() { return Target()->GetWarningLeft() <= .105f; });
            Tap(EKeys::Two,TEXT("Attack21"));
            // The thrust interrupts the blue opener before its mark. GardenAir covers an unguarded launch.
            Steps.Add([this]() { return Garden()->GetContactCount()==2; });
            Do([this]() {
                Check(Action()==TEXT("Attack40") && Stock()->GetOrbState().Stars==1 &&
                    Combat->GetCurrentLife()==Combat->GetMaxLife()-1500.f, TEXT("Guarded thrust replaces blue opener"));
            });
            Idle();
            GardenReady();
            Do([this]() {
                Check(Target()->GetHitCount()==1 && !Target()->HasActiveMark() && !Combat->GetUltimateSP(),
                    TEXT("Only the guard counter landed"));
            });
            for (int32 I=1; I<=4; ++I)
            {
                Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack0%d"),I)));
                Wait(.28);
            }
            Idle();
            Do([this]() {
                Check(Target()->GetHitCount()==11 && Combat->GetUltimateSP()==4, TEXT("Counter then ten sword hits"));
                Key(EKeys::Y,true); Key(EKeys::Y,false);
            });
            Wait(.45);
            GardenReady();
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Key(EKeys::J,true); });
            Steps.Add([this]() { return Action()==TEXT("Attack42"); });
            Do([this]() { Key(EKeys::J,false); });
            Steps.Add([this]() { return Garden()->bDead; });
            GardenReady();
            Do([this]() {
                const float Z = Pawn->GetActorLocation().Z - Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
                Check(FMath::Abs(Garden()->Feet().Z - Z) < 3.f, TEXT("Respawn on training floor after slam"));
            });
            if (bAudio) EndMix();
            else Wait(1.);
        }

        void GardenPlayerDeath()
        {
            GardenReady();
            Pulse();
            Steps.Add([this]() { return Defense()->IsDefeated(); });
            Shot(TEXT("down"));
            Do([this]() { Check(!Combat->GetCurrentLife() && !Garden()->ActiveOriginalSkill, TEXT("Player KO stops incoming attack")); });
            Steps.Add([this]() { return !Defense()->IsDefeated(); });
            GardenReady();
            Do([this]() { Check(Combat->GetCurrentLife()==Combat->GetMaxLife() && !Target()->GetHitCount(),
                TEXT("Both sides reset")); });
        }

        void DefenseGuard()
        {
            Pulse();
            Wait(.41);
            Shot(TEXT("warn"));
            Counter(EKeys::One,TEXT("Attack11"));
            Do([this]() {
                Check(Stock()->GetOrbState().Stars == 1 && Combat->GetCurrentLife() == Combat->GetMaxLife() &&
                    !Stock()->TryGuardContact(Target()),TEXT("Guard blocks one incoming hit per opener"));
            });
            Shot(TEXT("guard"));
            Tap(EKeys::One, TEXT("Attack12"));
            Do([this]() {
                Check(!Stock()->GetOrbState().Stars && Stock()->HasCrystalProtection(), TEXT("Followup spent crystal"));
                UGameplayStatics::ApplyDamage(Pawn, 800.f, nullptr, Target(), UDamageType::StaticClass());
                Check(Combat->GetCurrentLife() == Combat->GetMaxLife()-400.f,TEXT("Protection halves incoming damage"));
            });
            Wait(1.3);
            Do([this]() { Check(!Stock()->HasCrystalProtection(), TEXT("Crystal protection expires")); });
        }
        void DefenseSurge()
        {
            Do([this]() { Check(Target() && Defense(), TEXT("Training actor")); });
            Tap(EKeys::Two, TEXT("Attack21"));
            Frame(.36f, TEXT("armed"));
            Tap(EKeys::One, TEXT("Attack11"));
            Steps.Add([this]() { return Stock()->GetOrbState().Stars == 2; });
            Shot(TEXT("surge"));
            Do([this]() {
                Check(Combat->GetCurrentLife() == Combat->GetMaxLife() && Target()->GetHitCount() >= 2,
                    TEXT("Receiver mark really burst into opener for two crystals"));
            });
            Idle();
            Wait(.8);
            Do([this]() { Check(Stock()->GetOrbState().Stars == 2, TEXT("No duplicate reward")); });
        }

        void DefenseShield()
        {
            Do([this]() { Form->AddStarlight(100.f); });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            for (int32 N = 0; N < 3; ++N)
            {
                Pulse();
                ResolvePulse();
                Wait(.09);
                Do([this,N]() {
                    const float Left = Combat->GetMaxLife()*.3f-(N == 2 ? 7000.f : 1500.f*(N+1));
                    Check(FMath::Abs(Form->GetFormShield()-FMath::Max(0.f,Left)) < .1f &&
                        FMath::Abs(Combat->GetCurrentLife()-(Combat->GetMaxLife()+FMath::Min(0.f,Left))) < .1f,
                        TEXT("Absorption and exact overflow"));
                    Check(N == 2 ? Defense()->HasReactionClip() : !Combat->IsReacting(),TEXT("Only penetration staggers"));
                });
                Shot(N == 2 ? TEXT("break") : N == 1 ? TEXT("thin") : TEXT("shield"));
            }
            Wait(.58);
            Do([this]() { Check(!Combat->IsReacting(), TEXT("Control returns after break")); });
        }
        void CheckRings(bool Ready, bool Red, bool Blue)
        {
            auto Image = [this](FName Name, bool Show, FName Asset)
            {
                auto* Icon = Cast<UImage>(Hud->GetWidgetFromName(Name));
                Check(Icon && Icon->IsVisible() == Show && Icon->GetBrush().GetResourceObject() &&
                    Icon->GetBrush().GetResourceObject()->GetFName() == Asset, *Name.ToString());
            };
            const auto Orbs = Stock()->GetOrbState();
            Image(TEXT("DodgeRim"), true, TEXT("T_ButtonRim"));
            Image(TEXT("DodgeCharge"), Ready, TEXT("T_DodgeChargeArc"));
            Image(TEXT("DodgeDepletedEffect"), Combat->IsDodgeDisplayDepleted() && Combat->GetCurrentLife() > 0.f,
                TEXT("T_FxUiShanbi02V30"));
            Image(TEXT("RedOrbTriplePing"), Orbs.RedStock > 0, TEXT("T_TriplePingArc"));
            Image(TEXT("BlueOrbTriplePing"), Orbs.BlueStock > 0, TEXT("T_TriplePingArc"));
            Image(TEXT("RedMatrixEffect"), Red, TEXT("T_FxUijixianshanbi"));
            Image(TEXT("BlueMatrixEffect"), Blue, TEXT("T_FxUijixianshanbi"));
            UE_LOG(LogTemp, Display, TEXT("SHOW_RINGS energy=%.4f cooldown=%.2f ready=%d stock=%d+%d ex=%d+%d"),
                Combat->GetDodgeDisplayFraction(), Stock()->GetMatrixCooldown(), Ready, Orbs.RedStock, Orbs.BlueStock, Red, Blue);
        }

        void ExhaustDodges()
        {
            Steps.Add([this, Down = false, Last = -1.]() mutable {
                if (Down) { Key(EKeys::LeftShift, false); Down = false; }
                if (Combat->IsDodgeDisplayDepleted()) return true;
                if (Age() - Last >= .09) { Key(EKeys::LeftShift, true); Last = Age(); Down = true; }
                return false;
            });
        }

        void DodgeDepleted()
        {
            Do([this]() { FindHud(); });
            Wait(.6);
            Do([this]() { CheckRings(true, false, false); });
            Shot(TEXT("ready"));
            ExhaustDodges();
            auto Sample = [this](double AtSeconds, int32 ExpectedTile, const TCHAR* Name)
            {
                Steps.Add([this, AtSeconds, ExpectedTile, Name]() {
                    const auto Elapsed = Combat->GetDodgeDepletionElapsed();
                    if (!Elapsed) { Check(false, TEXT("Depletion ended early")); return true; }
                    if (Elapsed.GetValue() < AtSeconds) return false;
                    CheckRings(false, false, false);
                    if (Failed) return true;
                    const auto* Effect = CastChecked<UImage>(Hud->GetWidgetFromName(TEXT("DodgeDepletedEffect")));
                    const FBox2f UV = Effect->GetBrush().GetUVRegion();
                    const int32 Tile = FMath::RoundToInt(UV.Min.X * 10.f) + FMath::RoundToInt(UV.Min.Y * 9.f) * 10;
                    Check(Effect->GetVisibility() == ESlateVisibility::HitTestInvisible &&
                        Combat->GetDodgeDisplayFraction() == 0.f && FMath::Abs(Tile - ExpectedTile) <= 3,
                        TEXT("Depletion clip follows the spend clock without blocking input"));
                    UE_LOG(LogTemp, Display, TEXT("SHOW_DEPLETED %s elapsed=%.4f tile=%d"), Name, Elapsed.GetValue(), Tile);
                    Capture(Name);
                    return true;
                });
            };
            Sample(.15, 9, TEXT("enable"));
            Sample(.40, 24, TEXT("open"));
            Sample(.65, 39, TEXT("pulse"));
            Do([this]() { Key(EKeys::LeftAlt, true); });
            Wait(.1);
            Do([this]() {
                const auto Before = Combat->GetDodgeDepletionElapsed();
                const auto Instance = Combat->GetActiveInstanceId();
                RouteHudPointer(TEXT("RuntimeDodgeButton"), true, true);
                Check(Before.IsSet() && Before == Combat->GetDodgeDepletionElapsed() &&
                    Instance == Combat->GetActiveInstanceId(), TEXT("Blocked touch does not restart cue or dodge"));
            });
            Do([this]() { RouteHudPointer(TEXT("RuntimeDodgeButton"), false, true); Key(EKeys::LeftAlt, false); });
            Sample(1.10, 66, TEXT("loop"));
            Sample(1.65, 39, TEXT("repeat"));
            Sample(1.90, 54, TEXT("last"));
            Steps.Add([this]() { return Combat->GetDodgeDisplayFraction() > 0.f; });
            Wait(.1);
            Do([this]() {
                Check(!Combat->IsDodgeDisplayDepleted() && Combat->GetDodgeDisplayFraction() < .03f,
                    TEXT("Recovery clears depletion as soon as the bar refills"));
                CheckRings(true, false, false);
            });
            Shot(TEXT("recovered"));
            Wait(1.2);
            Do([this]() { CheckRings(true, false, false); });
            Shot(TEXT("refill"));
            Wait(.3);
        }

        void MatrixRings()
        {
            Do([this]() { FindHud(); Key(EKeys::LeftAlt, true); });
            Wait(.35);
            Do([this]() { CheckRings(true, false, false); });
            Shot(TEXT("ready"));
            Do([this]() {
                RouteHudPointer(TEXT("RuntimeDodgeButton"), true, false);
                Check(Action() == TEXT("DodgeBack") && FMath::IsNearlyEqual(Combat->GetDodgeDisplayFraction(), .75f),
                    TEXT("Pointer debits 250 on accepted press"));
            });
            Wait(.05);
            Do([this]() {
                RouteHudPointer(TEXT("RuntimeDodgeButton"), false, false);
                Key(EKeys::LeftAlt, false);
                CheckRings(true, false, false);
            });
            Shot(TEXT("ordinary"));
            Idle();
            Wait(.65);
            Do([this]() {
                Check(Combat->GetDodgeDisplayFraction() > .82f && Combat->GetDodgeDisplayFraction() < 1.f,
                    TEXT("Passive recovery after ordinary dodge"));
                CheckRings(true, false, false);
            });
            Shot(TEXT("recovering"));
            Steps.Add([this]() { return Combat->GetDodgeDisplayFraction() >= 1.f; });
            Pulse();
            Steps.Add([this]() { return Target()->GetWarningLeft() <= .26f; });
            Do([this]() {
                RouteHudPointer(TEXT("RuntimeDodgeButton"), true, true);
                Check(Action() == TEXT("DodgeBack") && FMath::IsNearlyEqual(Combat->GetDodgeDisplayFraction(), .75f),
                    TEXT("Touch debits once"));
            });
            Do([this]() { RouteHudPointer(TEXT("RuntimeDodgeButton"), false, true); });
            ResolvePulse();
            Wait(.12);
            Do([this]() {
                Check(Defense()->MatrixRemaining() > 2.f && Stock()->GetMatrixCooldown() > 11.f, TEXT("Touch perfect dodge"));
                CheckRings(false, true, true);
            });
            Shot(TEXT("perfect"));
            Idle();
            Wait(.85);
            Do([this]() { RouteHudPointer(TEXT("RuntimeRedOrbButton"), true, true); });
            Do([this]() { RouteHudPointer(TEXT("RuntimeRedOrbButton"), false, true); });
            Wait(.16);
            Do([this]() {
                Check(Action() == TEXT("Attack11") && Stock()->GetOrbState().RedStock == 5, TEXT("Free touch opener"));
                CheckRings(false, true, true);
            });
            Shot(TEXT("opener"));
            // The full Attack11 recovery exceeds its three-second follow-up window.
            Steps.Add([this]() { return Motion->GetChainWindow() == ECombatChainWindow::Chain; });
            Do([this]() { RouteHudPointer(TEXT("RuntimeRedOrbButton"), true, true); });
            Do([this]() { RouteHudPointer(TEXT("RuntimeRedOrbButton"), false, true); });
            Wait(.1);
            Do([this]() {
                Check(Action() == TEXT("Attack12") && Stock()->GetOrbState().RedStock == 4 &&
                    Stock()->GetCommittedPings(Combat->GetActiveInstanceId()) == 3, TEXT("One red pays for three"));
                CheckRings(false, false, false);
            });
            Shot(TEXT("spent"));
            Idle();
            Do([this]() {
                Check(Combat->GetDodgeDisplayFraction() == 1.f && Stock()->GetMatrixCooldown() > 0.f, TEXT("Full during cooldown"));
                CheckRings(false, false, false);
            });
            Shot(TEXT("cooldown"));
            Steps.Add([this]() { return Stock()->GetMatrixCooldown() <= 0.f; });
            Wait(.15);
            Do([this]() { CheckRings(true, false, false); });
            Shot(TEXT("rearmed"));
            Wait(.65);
        }

        void MatrixStock()
        {
            Do([this]() {
                FindHud();
                Stock()->SetTrainingStock(ENanamiOrbColor::Red, 1);
                Stock()->SetTrainingStock(ENanamiOrbColor::Blue, 0);
                Check(Stock()->TryGrantMatrixPing(), TEXT("Grant with one red"));
            });
            Wait(.1);
            Do([this]() { CheckRings(false, true, true); });
            Shot(TEXT("one"));
            Do([this]() { RouteHudPointer(TEXT("RuntimeBlueOrbButton"), true, true); });
            Do([this]() { RouteHudPointer(TEXT("RuntimeBlueOrbButton"), false, true); });
            Wait(.15);
            Do([this]() {
                const auto Balls = Stock()->GetOrbState();
                Check(Action() == TEXT("Attack21") && !Balls.BlueStock && !Balls.bBlueFollowUp &&
                    Balls.bBlueTriplePing && !Combat->GetUltimateSP() && !Form->GetStarlight(),
                    TEXT("Empty blue permits a free opening but cannot spend the grant"));
                CheckRings(false, true, true);
            });
            Idle();
            Do([this]() { Stock()->SetTrainingStock(ENanamiOrbColor::Blue, 2); });
            Wait(.1);
            Do([this]() { CheckRings(false, true, true); });
            Shot(TEXT("two"));
            Steps.Add([this]() { return Defense()->MatrixRemaining() <= 0.f; });
            Wait(.12);
            Do([this]() { CheckRings(false, true, true); });
            Shot(TEXT("afterSlow"));
            Steps.Add([this]() { return !Stock()->GetOrbState().bBlueTriplePing; });
            Wait(.12);
            Do([this]() {
                Check(Stock()->GetMatrixCooldown() > 1.f, TEXT("Grant expires before cooldown"));
                CheckRings(false, false, false);
            });
            Shot(TEXT("expired"));
            Steps.Add([this]() { return Stock()->GetMatrixCooldown() <= 0.f; });
            Wait(.08);
            Do([this]() {
                CheckRings(true, false, false);
                Check(Stock()->TryGrantMatrixPing(), TEXT("Grant with two blue"));
                Key(EKeys::LeftAlt, true);
            });
            Wait(.1);
            Do([this]() { RouteHudPointer(TEXT("RuntimeBlueOrbButton"), true, false); });
            Do([this]() { RouteHudPointer(TEXT("RuntimeBlueOrbButton"), false, false); });
            Wait(.12);
            Do([this]() { Check(Action() == TEXT("Attack21"), TEXT("Blue pointer opener")); CheckRings(false,true,true); });
            Steps.Add([this]() { return Motion->GetChainWindow() == ECombatChainWindow::Chain; });
            Do([this]() { RouteHudPointer(TEXT("RuntimeBlueOrbButton"), true, false); });
            Do([this]() { RouteHudPointer(TEXT("RuntimeBlueOrbButton"), false, false); Key(EKeys::LeftAlt, false); });
            Wait(.1);
            Do([this]() {
                Check(Action() == TEXT("Attack22") && Stock()->GetOrbState().BlueStock == 1 &&
                    Stock()->GetCommittedPings(Combat->GetActiveInstanceId()) == 3, TEXT("One blue pays for three"));
                CheckRings(false, false, false);
            });
            Shot(TEXT("blueSpent"));
        }

        void DefenseDodge()
        {
            Pulse();
            Counter(EKeys::LeftShift,TEXT("DodgeBack"));
            Do([this]() {
                Check(Defense()->MatrixRemaining()>2.9f && Stock()->GetMatrixCooldown()>11.f &&
                    Stock()->GetOrbState().bBlueTriplePing && Combat->GetCurrentLife() == Combat->GetMaxLife(),
                    TEXT("Perfect dodge granted one matrix"));
                UGameplayStatics::ApplyDamage(Pawn, 1500.f, nullptr, Target(), UDamageType::StaticClass());
                Check(Combat->GetCurrentLife() == Combat->GetMaxLife(), TEXT("Same dodge covers duplicate contact"));
            });
            Shot(TEXT("perfect"));
            Wait(.28);
            Steps.Add([this,Start=-1.f]() mutable {
                if (Start < 0) Start = Target()->GetThreatClock();
                if (Age() < .72) return false;
                Check(Defense()->GetThreatRate()==.05f && FMath::IsNearlyEqual(Target()->GetThreatClock()-Start,.036f,.01f),
                    TEXT("Opponent clock runs at five percent"));
                return true;
            });
            Shot(TEXT("matrix"));
            Tap(EKeys::One,TEXT("Attack11"));
            Tap(EKeys::One,TEXT("Attack12"));
            Do([this]() {
                auto Balls = Stock()->GetOrbState();
                Check(Balls.RedStock == 4 && !Balls.bBlueTriplePing && !Balls.bRedTriplePing &&
                    Combat->GetUltimateSP()==12, TEXT("One stock triple and no second color"));
            });
            Idle();
            Steps.Add([this]() { return Defense()->MatrixRemaining() <= 0; });
            Do([this]() { Check(Defense()->GetThreatRate()==1.f, TEXT("Opponent clock recovered")); });
            Pulse();
            Counter(EKeys::LeftShift,TEXT("DodgeBack"));
            Do([this]() {
                Check(Stock()->GetMatrixCooldown()>0.f && Defense()->MatrixRemaining()==0.f &&
                    !Stock()->GetOrbState().bRedTriplePing && Combat->GetCurrentLife()==Combat->GetMaxLife(),
                    TEXT("Ordinary dodge during cooldown"));
            });
            Shot(TEXT("ordinary"));
            Steps.Add([this]() { return Stock()->GetMatrixCooldown() <= 0.f; });
            Pulse();
            Counter(EKeys::LeftShift,TEXT("DodgeBack"));
            Do([this]() { Check(Defense()->MatrixRemaining()>2.9f && Stock()->GetOrbState().bRedTriplePing,
                TEXT("New perfect dodge after cooldown")); });
        }

        void DefenseLife()
        {
            Pulse();
            ResolvePulse();
            Wait(.06);
            Do([this]() {
                Check(Defense()->HasReactionClip() && Combat->GetCurrentLife()==Combat->GetMaxLife()-1500.f, TEXT("Sword hit reaction"));
                Key(EKeys::J,true);
            });
            Wait(.05);
            Do([this]() { Key(EKeys::J,false); Check(Action().IsNone() && Combat->IsReacting(),TEXT("No action in hitstun")); });
            Shot(TEXT("hurt"));
            Wait(.46);
            Tap(EKeys::One,TEXT("Attack11"));
            Do([this]() {
                Combat->SetUltimateSP(53);
                Form->AddStarlight(75.f);
                UGameplayStatics::ApplyDamage(Pawn, 25000.f, nullptr, Target(), UDamageType::StaticClass());
                Check(Combat->GetCurrentLife() > 0.f && Stock()->GetOrbState().Stars==1, TEXT("Lethal hit can be guarded"));
            });
            Wait(.63);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn, 25000.f, nullptr, Target(), UDamageType::StaticClass());
                Check(Defense()->IsDefeated() && Defense()->HasReactionClip() && Combat->GetCurrentLife()==0.f,
                    TEXT("Late guard fails, death interrupts"));
                Key(EKeys::T,true); Key(EKeys::T,false);
            });
            Wait(.72);
            Shot(TEXT("down"));
            Wait(.91);
            Shot(TEXT("fall"));
            Do([this]() {
                Key(EKeys::LeftShift,true); Key(EKeys::LeftShift,false);
                Check(!Target() && Combat->IsReacting() && Action().IsNone(),TEXT("Removing stand cannot bypass defeat"));
            });
            Steps.Add([this]() { return !Defense()->IsDefeated(); });
            Do([this]() {
                const auto Balls = Stock()->GetOrbState();
                Check(Balls.RedStock + Balls.BlueStock < 8 && !Balls.bRedTriplePing, TEXT("Respawn starts a fresh entry"));
            });
            Wait(.3); // 100089 grants the final three balls on frame 5.
            Do([this]() {
                Check(Combat->GetCurrentLife()==Combat->GetMaxLife() && !Combat->IsReacting() && !Axe() &&
                    !Stock()->GetOrbState().Stars && Stock()->GetOrbState().RedStock==5 && !Combat->GetUltimateSP() &&
                    Form->GetStarlight()==0.f && !Stock()->GetMatrixCooldown(),TEXT("Reset resources and cooldowns"));
            });
            Wait(.2);
            Shot(TEXT("back"));
            Tap(EKeys::J,TEXT("Attack01"));
        }
        void DefenseAxe()
        {
            Do([this]() {
                Check(Target() && Defense(), TEXT("Stand enabled"));
                Form->AddStarlight(100.f);
            });
            Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
            Idle();
            Do([this]() { Key(EKeys::A,true); });
            Tap(EKeys::LeftShift, TEXT("DodgeTravel"));
            Do([this]() { Key(EKeys::A,false); });
            Frame(.13f,TEXT("travel"));
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn,5000.f,nullptr,Target(),UDamageType::StaticClass());
                Check(Combat->GetCurrentLife()==Combat->GetMaxLife() && Form->GetFormShield()>3100.f &&
                    Defense()->MatrixRemaining()>3.f,TEXT("Axe directional i-frames precede shield"));
            });
            Frame(.45f,TEXT("late"));
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn,5000.f,nullptr,Target(),UDamageType::StaticClass());
                Check(!Form->GetFormShield() && Combat->GetCurrentLife()<Combat->GetMaxLife(),
                    TEXT("No invulnerability in recovery"));
            });
            Wait(.8);
            Do([this]() {
                UGameplayStatics::ApplyDamage(Pawn,30000.f,nullptr,Target(),UDamageType::StaticClass());
                Check(Defense()->IsDefeated() && Defense()->HasReactionClip() && !Defense()->MatrixRemaining(),
                    TEXT("Axe defeat interrupts matrix"));
            });
            Wait(1.3);
            Shot(TEXT("axe-down"));
            Steps.Add([this]() { return !Defense()->IsDefeated(); });
            Wait(.32);
            Shot(TEXT("restored"));
            Do([this]() {
                Check(!Axe() && !Stock()->GetOrbState().bBlueTriplePing && !Stock()->GetMatrixCooldown() &&
                    !Combat->IsReacting() && Combat->GetCurrentLife()==Combat->GetMaxLife() &&
                    !Form->GetFormShield() && !Target()->GetHitCount(), TEXT("Fresh sword stance and target on revival"));
            });
        }
        void DefenseSpar()
        {
            Do([this]() {
                Check(Target() && Defense() && Target()->IsSparring(),TEXT("Sparring entry auto-enabled"));
            });
            Do([this]() {
                Defense()->ResetPlayer();
                Combat->RestoreLife(Combat->GetMaxLife());
                Key(EKeys::Y,true); Key(EKeys::Y,false);
            });
            Steps.Add([this]() { return Target()->GetWarningLeft() > 0.f; });
            Shot(TEXT("windup"));
            Do([this]() { Key(EKeys::U,true); Key(EKeys::U,false); });
            ResolvePulse();
            Do([this]() { Check(!Target()->IsSparring(),TEXT("Cancel queued attack")); });
            Wait(1.3);
            Do([this]() { Check(!Target()->GetWarningLeft(),TEXT("Off remains quiet")); });
            Pulse();
            Do([this]() { Key(EKeys::D,true); });
            ResolvePulse();
            Do([this]() { Key(EKeys::D,false); Check(!Combat->IsReacting() && !Defense()->MatrixRemaining(),
                TEXT("Free movement dodges a fixed area without triggering matrix")); });
            Wait(.36);
            Do([this]() { Key(EKeys::Y,true); Key(EKeys::Y,false); });
            Wait(.2);
            Do([this]() { Key(EKeys::U,true); Key(EKeys::U,false); });
            Steps.Add([this]() { return Target()->GetWarningLeft() > 0.f; });
            ResolvePulse();
            Do([this]() { Check(Combat->IsReacting() && Defense()->HasReactionClip(), TEXT("Re-enabled automatic pulse")); });
        }
        void DefenseShow()
        {
            const bool bAudio = FParse::Param(FCommandLine::Get(), TEXT("StrikeMix"));
            if (bAudio) StartMix();
            else { Wait(0.); Wait(.35); }
            Pulse();
            Counter(EKeys::Two,TEXT("Attack21"));
            Do([this]() { Check(Stock()->GetOrbState().Stars==1,TEXT("Blue guard")); });
            Idle();
            Pulse();
            ResolvePulse();
            Wait(.55);
            Pulse();
            Counter(EKeys::LeftShift,TEXT("DodgeBack"));
            Do([this]() { Check(Defense()->MatrixRemaining()>0.f,TEXT("Perfect dodge")); });
            Wait(.48);
            Tap(EKeys::One,TEXT("Attack11"));
            Tap(EKeys::One,TEXT("Attack12"));
            Idle();
            if (bAudio) EndMix();
            else Wait(1.);
        }

        void StrikeContact()
        {
            Do([this]() { Check(Target() && !Target()->GetHitCount() && !Combat->GetUltimateSP(), TEXT("Fresh independent target")); });
            Shot(TEXT("ready"));
            Tap(EKeys::J, TEXT("Attack01"));
            Frame(.08f, TEXT("swing"));
            Frame(.18f, TEXT("hit"));
            Frame(.34f, TEXT("number"));
            Idle();
            Do([this]() {
                Check(Target()->GetHitCount() == 1 && Target()->GetLostHealth() == 720 && Combat->GetUltimateSP() == 1,
                    TEXT("One real contact for 60 percent and one SP"));
                Target()->AddActorWorldOffset(Pawn->GetActorForwardVector() * 3000.);
            });
            Tap(EKeys::J, TEXT("Attack01"));
            Idle();
            Do([this]() {
                Check(Target()->GetHitCount() == 1 && Combat->GetUltimateSP() == 1, TEXT("Miss has no SP or damage"));
                Key(EKeys::Y, true); Key(EKeys::Y, false);
            });
            Wait(.16);
            Do([this]() { Check(Target() && Target()->GetLostHealth() == 0, TEXT("Reset in front")); });
            Tap(EKeys::J, TEXT("Attack01"));
            Do([this]() { Motion->StopAction(); });
            Wait(.65);
            Do([this]() {
                Check(!Target()->GetHitCount() && Combat->GetUltimateSP() == 1, TEXT("Cancel before contact"));
                Key(EKeys::T, true); Key(EKeys::T, false);
            });
            Wait(.15);
            Do([this]() { Check(!Target(), TEXT("Target removed")); });
            Shot(TEXT("off"));
        }

        void StrikeMark()
        {
            Do([this]() { Check(Target() != nullptr, TEXT("Target enabled")); });
            Tap(EKeys::Two, TEXT("Attack21"));
            Frame(.26f, TEXT("mark"));
            Idle();
            Wait(.85);
            Do([this]() {
                Check(Target()->GetHitCount() == 2 && Target()->GetLostHealth() == 2400 &&
                    !Combat->GetUltimateSP(), TEXT("Blue contact and one delayed burst, no basic credit"));
            });
            // The first follow-up window has expired. Re-open and spend while its mark is pending.
            Tap(EKeys::Two, TEXT("Attack21"));
            Frame(.28f, TEXT("reopen"));
            Tap(EKeys::Two, TEXT("Attack22"));
            Idle();
            Do([this]() {
                Check(Target()->GetHitCount() == 13 && Target()->GetLostHealth() == 4800 + 9 * 1408 &&
                    Combat->GetUltimateSP() == 12, TEXT("Blue triple, nine hits with SS bonus"));
            });
        }
        void StrikeSword()
        {
            const bool bRecord = FParse::Param(FCommandLine::Get(), TEXT("StrikeMix"));
            if (bRecord) StartMix();
            Do([this]() { Check(Target() != nullptr, TEXT("Target enabled")); });
            Shot(TEXT("ready"));
            for (int32 I = 1; I <= 4; ++I)
            {
                Tap(EKeys::J, FName(*FString::Printf(TEXT("Attack0%d"), I)));
                Frame(I == 4 ? .86f : .28f, I == 1 ? TEXT("first") : I == 2 ? TEXT("second") :
                    I == 3 ? TEXT("third") : TEXT("fourth"));
            }
            Idle();
            Do([this]() {
                Check(Target()->GetHitCount() == 10 && Target()->GetLostHealth() == 6120 &&
                    Combat->GetUltimateSP() == 4, TEXT("Four basic attacks, ten contacts, SP once per instance"));
            });
            Shot(TEXT("done"));
            if (bRecord) EndMix();
        }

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

NANAMI_SHOW_CASE(FocusSmart)
NANAMI_SHOW_CASE(FocusGroup)
NANAMI_SHOW_CASE(FocusPointer)
    NANAMI_SHOW_CASE(FocusSpar)
    NANAMI_SHOW_CASE(FocusKnockout)
    NANAMI_SHOW_CASE(FocusBlank)
    NANAMI_SHOW_CASE(FocusTravel)
    NANAMI_SHOW_CASE(FocusBlue)
    NANAMI_SHOW_CASE(FocusHeavy)
    NANAMI_SHOW_CASE(FocusRange)
    NANAMI_SHOW_CASE(FocusDirection)
    NANAMI_SHOW_CASE(FocusPad)
    NANAMI_SHOW_CASE(FocusCinema)
    NANAMI_SHOW_CASE(FocusModes)
    NANAMI_SHOW_CASE(FocusLoss)
    NANAMI_SHOW_CASE(FocusArea)
NANAMI_SHOW_CASE(GardenReceive)
NANAMI_SHOW_CASE(GardenInterrupt)
NANAMI_SHOW_CASE(CombatScreen)
NANAMI_SHOW_CASE(GardenGuard)
NANAMI_SHOW_CASE(GardenDodge)
NANAMI_SHOW_CASE(GardenMark)
NANAMI_SHOW_CASE(GardenRemoval)
NANAMI_SHOW_CASE(GardenAir)
NANAMI_SHOW_CASE(GardenSmash)
NANAMI_SHOW_CASE(EnemyHUD)
NANAMI_SHOW_CASE(AffixHUD)
NANAMI_SHOW_CASE(CinematicHUD)
NANAMI_SHOW_CASE(CinematicFeedback)
NANAMI_SHOW_CASE(GardenDeath)
NANAMI_SHOW_CASE(GardenRecoil)
NANAMI_SHOW_CASE(GardenShield)
NANAMI_SHOW_CASE(ShieldReturn)
NANAMI_SHOW_CASE(GardenAuto)
NANAMI_SHOW_CASE(GardenPursuit)
NANAMI_SHOW_CASE(GardenRush)
NANAMI_SHOW_CASE(GardenWall)
NANAMI_SHOW_CASE(GardenEvade)
NANAMI_SHOW_CASE(GardenBase)
NANAMI_SHOW_CASE(GardenCancel)
NANAMI_SHOW_CASE(GardenRound)
NANAMI_SHOW_CASE(GardenAxeRush)
NANAMI_SHOW_CASE(GardenCleave)
NANAMI_SHOW_CASE(GardenShow)
NANAMI_SHOW_CASE(GardenPlayerDeath)
NANAMI_SHOW_CASE(DefenseGuard)
NANAMI_SHOW_CASE(DefenseSurge)
NANAMI_SHOW_CASE(DefenseDodge)
NANAMI_SHOW_CASE(DodgeDepleted)
NANAMI_SHOW_CASE(MatrixRings)
NANAMI_SHOW_CASE(MatrixStock)
NANAMI_SHOW_CASE(DefenseShield)
NANAMI_SHOW_CASE(DefenseLife)
NANAMI_SHOW_CASE(DefenseAxe)
NANAMI_SHOW_CASE(DefenseSpar)
NANAMI_SHOW_CASE(DefenseShow)
NANAMI_SHOW_CASE(StrikeContact)
NANAMI_SHOW_CASE(StrikeSword)
NANAMI_SHOW_CASE(StrikeMark)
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
NANAMI_SHOW_CASE(UltimateFraming)
NANAMI_SHOW_CASE(UltimateBlade)
NANAMI_SHOW_CASE(UltimatePost)
NANAMI_SHOW_CASE(UltimateInterrupt)
#undef NANAMI_SHOW_CASE
#endif
