#include "Camera/TrainingPlayerController.h"
#include "Training/NanamiTrainingTarget.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/CommandLine.h"
#if WITH_DEV_AUTOMATION_TESTS && __has_include("Tests/Study/NanamiOriginalSPStudy.h")
#include "Tests/Study/NanamiOriginalSPStudy.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "GameFramework/Pawn.h"
#endif

#include "Camera/PlayerCameraManager.h"
#include "Combat/CombatComponent.h"
#include "Components/InputComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "UI/NanamiTrainingGM.h"
#include "UI/SNanamiGMPanel.h"
#include "Combat/NanamiFormComponent.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#endif
#include "InputKeyEventArgs.h"
#include "Misc/Parse.h"

bool ATrainingPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Params.Key == EKeys::Equals && NanamiTrainingGM::IsAllowed(GetPawn()))
    {
        if (Params.Event == IE_Pressed)
        {
            if (GMPanel) CloseGMPanel();
            else OpenGMPanel();
        }
        return true;
    }
    if (GMPanel) return Super::InputKey(Params);
#endif
    // DefaultKeyMap input map 1, operations 137/138/139. BackQuote must
    // reach gameplay before Slate navigation and the developer console.
    if (Params.Key == EKeys::Tab || Params.Key == EKeys::Tilde)
    {
        if (Params.Key == EKeys::Tab) HandleFocusKey(Params);
        else if (Params.Event == IE_Pressed) ReleaseFocus();
        return true;
    }
    if (Params.Key == EKeys::Gamepad_RightThumbstick || Params.Key == EKeys::Gamepad_LeftThumbstick)
    {
        const bool bChord = IsInputKeyDown(EKeys::Gamepad_LeftTrigger);
        if (Params.Key == EKeys::Gamepad_RightThumbstick && (bChord || HeldFocusKey == Params.Key))
            HandleFocusKey(Params);
        else if (Params.Event == IE_Pressed)
        {
            if (bChord) ReleaseFocus();
            else if (Params.Key == EKeys::Gamepad_RightThumbstick) Recenter();
        }
        if (bChord || Params.Key == EKeys::Gamepad_RightThumbstick) return true;
    }
    return Super::InputKey(Params);
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
void ATrainingPlayerController::OpenGMPanel()
{
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Viewport || !FSlateApplication::IsInitialized()) return;
    HideHUDPointer();
    PreviousCaptureMode = Viewport->GetMouseCaptureMode();
    PreviousLockMode = Viewport->GetMouseLockMode();
    // Slate will receive key-up. Cancel unresolved gestures while preserving
    // the playing action and any already accepted follow-up.
    if (auto* Combat = GetPawn()->FindComponentByClass<UCombatComponent>())
        Combat->CancelTrainingBasicGesture();
    GetPawn()->FindComponentByClass<UNanamiFormComponent>()->CancelTrainingYellowGesture();
    FlushPressedKeys();
    GMPanel = SNew(SNanamiGMPanel).Controller(this).OnClose(FSimpleDelegate::CreateUObject(this, &ThisClass::CloseGMPanel));
    Viewport->AddViewportWidgetContent(GMPanel.ToSharedRef(), 100);
    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(GMPanel).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Mode);
    SetShowMouseCursor(true);
    UE_LOG(LogTemp, Display, TEXT("NanamiGM Open cursor=%d ignoreGameInput=%d"), bShowMouseCursor, Viewport->IgnoreInput());
}

void ATrainingPlayerController::CloseGMPanel()
{
    if (!GMPanel) return;
    if (auto* Viewport = GetWorld()->GetGameViewport())
    {
        Viewport->RemoveViewportWidgetContent(GMPanel.ToSharedRef());
        SetInputMode(FInputModeGameOnly());
        SetShowMouseCursor(false);
        Viewport->SetMouseCaptureMode(PreviousCaptureMode);
        Viewport->SetMouseLockMode(PreviousLockMode);
        if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsLeftAltDown())
            ShowHUDPointer();
        UE_LOG(LogTemp, Display, TEXT("NanamiGM Close cursor=%d ignoreGameInput=%d"), bShowMouseCursor, Viewport->IgnoreInput());
    }
    GMPanel.Reset();
}

#endif

void ATrainingPlayerController::OnUnPossess()
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    CloseGMPanel();
#endif
    RemoveOpponents();
    Super::OnUnPossess();
}

void ATrainingPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    CloseGMPanel();
#endif
    RemoveOpponents();
    Super::EndPlay(Reason);
}

// 视角输入由训练关卡的控制器处理，角色仍由自己的 Enhanced Input 映射接收普攻。
void ATrainingPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::T, IE_Pressed, this, &ThisClass::ToggleTarget);
    InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &ThisClass::PlaceTarget);
    InputComponent->BindKey(EKeys::U, IE_Pressed, this, &ThisClass::ToggleSparring);
    InputComponent->BindKey(EKeys::I, IE_Pressed, this, &ThisClass::PulseTarget);
    InputComponent->BindAxisKey(EKeys::MouseX, this, &ThisClass::OrbitYaw);
    InputComponent->BindAxisKey(EKeys::MouseY, this, &ThisClass::OrbitPitch);
    InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &ThisClass::Zoom);
    InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &ThisClass::Zoom);
    InputComponent->BindKey(EKeys::LeftAlt, IE_Pressed, this, &ThisClass::ShowHUDPointer);
    InputComponent->BindKey(EKeys::LeftAlt, IE_Released, this, &ThisClass::HideHUDPointer);
}

// 仅在本地开发训练场写入当前玩家的 SP，正式发行构建不执行 GM。
void ATrainingPlayerController::NanamiSP(int32 Points)
{
#if !UE_BUILD_SHIPPING
    if (IsLocalPlayerController() && GetNetMode() == NM_Standalone && GetPawn())
    {
        if (UCombatComponent* Combat = GetPawn()->FindComponentByClass<UCombatComponent>())
        {
            Combat->SetUltimateSP(Points);
        }
    }
#endif
}

// 只在按住左 Alt 时把指针交给 HUD，临时暂停鼠标转向。
void ATrainingPlayerController::ShowHUDPointer()
{
    if (!bHUDPointerActive)
    {
        bHUDPointerActive = true;
        SetIgnoreLookInput(true);
        SetShowMouseCursor(true);
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        SetInputMode(Mode);
    }
}

// 释放本次指针模式占用的视角锁，方向键和原有热键仍由游戏接收。
void ATrainingPlayerController::HideHUDPointer()
{
    if (bHUDPointerActive)
    {
        bHUDPointerActive = false;
        SetIgnoreLookInput(false);
        SetShowMouseCursor(false);
        SetInputMode(FInputModeGameOnly());
    }
}

// 等关卡完成出生朝向设置后再初始化视角，重新接管时也走同一路径。
void ATrainingPlayerController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
#if WITH_DEV_AUTOMATION_TESTS && __has_include("Tests/Study/NanamiOriginalSPStudy.h")
    if (InPawn && InPawn->GetClass()->GetFName() == TEXT("BP_NanamiEquipped_C") && FParse::Param(FCommandLine::Get(),TEXT("PGRStudyPassiveRewards")))
    {
        auto* Study=InPawn->FindComponentByClass<UNanamiOriginalSPStudy>();
        if(!Study){Study=NewObject<UNanamiOriginalSPStudy>(InPawn);InPawn->AddInstanceComponent(Study);Study->RegisterComponent();}
        Study->StartStudy(FParse::Param(FCommandLine::Get(),TEXT("PGRStudyRank10552402")));
    }
#endif
    bInitializeOrbit = true;
}

// 首帧读取弹簧臂的布置角度，随后由相机管理器处理每帧旋转和俯仰限制。
void ATrainingPlayerController::UpdateRotation(float DeltaTime)
{
    if (bInitializeOrbit && GetPawn() && PlayerCameraManager)
    {
        if (const auto* Arm = GetPawn()->FindComponentByClass<USpringArmComponent>())
        {
            SetControlRotation(Arm->GetComponentRotation());
        }
        PlayerCameraManager->ViewPitchMin = -60.0f;
        // 给贴地仰视留出下沿空间，在宽屏训练场也能看见站姿的脚部。
        PlayerCameraManager->ViewPitchMax = 10.0f;
        bInitializeOrbit = false;
        if (FParse::Param(FCommandLine::Get(), TEXT("NanamiTarget")) || FParse::Param(FCommandLine::Get(), TEXT("NanamiGardener"))) PlaceTarget();
    }
    UpdateFocusHold();
    UpdateSelection(NanamiTargeting::ECommand::None);
    UpdateCastTurn();
    UpdateFocusCamera(DeltaTime);
    Super::UpdateRotation(DeltaTime);
}

// 鼠标报告的是本帧的位移，直接累加以保持不同帧率下的转向距离一致。
void ATrainingPlayerController::OrbitYaw(float Delta)
{
    if (!IsLookInputIgnored())
    {
        if (!FMath::IsNearlyZero(Delta)) ViewOverrideUntil = GetWorld()->GetTimeSeconds() + .5;
        RotationInput.Yaw += Delta * MouseSensitivity;
    }
}

// 根据垂直鼠标位移抬高或压低观察方向。
void ATrainingPlayerController::OrbitPitch(float Delta)
{
    if (!IsLookInputIgnored())
    {
        // MouseY 向上为正，训练镜头使用与水平方向相同的灵敏度。
        if (!FMath::IsNearlyZero(Delta)) ViewOverrideUntil = GetWorld()->GetTimeSeconds() + .5;
        RotationInput.Pitch += Delta * MouseSensitivity;
    }
}

// 每个滚轮刻度只改变观察距离，腾空动作继续使用原有的自动取景。
void ATrainingPlayerController::Zoom(FKey Key)
{
    const APawn* ControlledPawn = GetPawn();
    auto* Arm = ControlledPawn ? ControlledPawn->FindComponentByClass<USpringArmComponent>() : nullptr;
    if (Arm)
    {
        const float Step = Key == EKeys::MouseScrollUp ? -ZoomStep : ZoomStep;
        Arm->TargetArmLength = FMath::Clamp(Arm->TargetArmLength + Step, float(ZoomRange.X), float(ZoomRange.Y));
    }
}

void ATrainingPlayerController::HandleFocusKey(const FInputKeyEventArgs& Params)
{
    if (Params.Event == IE_Pressed)
    {
        HeldFocusKey = Params.Key;
        FocusPressedAt = GetWorld()->GetTimeSeconds();
        TapFocus();
    }
    else if (Params.Event == IE_Released && HeldFocusKey == Params.Key)
    {
        UpdateFocusHold();
        HeldFocusKey = EKeys::Invalid;
    }
}

void ATrainingPlayerController::UpdateFocusHold()
{
    if (HeldFocusKey.IsValid() && GetWorld()->GetTimeSeconds() - FocusPressedAt >= NanamiTargeting::HoldSeconds)
        ReleaseFocus();
}

void ATrainingPlayerController::FlushPressedKeys()
{
    HeldFocusKey = EKeys::Invalid;
    Super::FlushPressedKeys();
}
