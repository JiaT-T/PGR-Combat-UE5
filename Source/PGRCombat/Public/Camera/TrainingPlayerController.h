#pragma once

#include "GameFramework/PlayerController.h"
#include "Training/NanamiTargeting.h"
#include "TrainingPlayerController.generated.h"

UCLASS()
class PGRCOMBAT_API ATrainingPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    class ANanamiTrainingTarget* GetTrainingTarget() const;
    ANanamiTrainingTarget* GetDisplayTarget() const;
    ANanamiTrainingTarget* GetFocusTarget() const;
    ANanamiTrainingTarget* GetOpponent(int32 Slot) const;
    const NanamiTargeting::FSelection& GetSelection() const { return Selection; }
    void ResetOpponents();
    void OnOpponentDefeated(int32 Slot);
    void OnCastStarted(FName Action, int64 InstanceId);
    FTransform ApplyAttackTravel(const FTransform& WorldMotion);
    void TapFocus();
    void ReleaseFocus();
    void ApplyFocusView(struct FMinimalViewInfo& View) const;
    virtual bool InputKey(const FInputKeyEventArgs& Params) override;
    virtual void FlushPressedKeys() override;

protected:
    virtual void OnUnPossess() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // 在本地开发版训练场设置所控角色的真实必杀能量，便于检查边界和余量。
    UFUNCTION(Exec, meta = (DevelopmentOnly))
    void NanamiSP(int32 Points);
    // 配置训练镜头的鼠标转向与滚轮输入。
    virtual void SetupInputComponent() override;
    // 重新接管角色时请求恢复关卡布置的初始视角。
    virtual void OnPossess(APawn* InPawn) override;
    // 在出生朝向设置完成后初始化镜头，再应用当帧鼠标输入。
    virtual void UpdateRotation(float DeltaTime) override;

private:
    TArray<TWeakObjectPtr<ANanamiTrainingTarget>> Opponents;
    NanamiTargeting::FSelection Selection;
    void RemoveOpponents();
    void ResetSelection();
    void UpdateSelection(NanamiTargeting::ECommand Command);
    void UpdateFocusCamera(float DeltaTime);
    void UpdateCastTurn();
    bool CastCursor(double& Time);
    NanamiTargeting::FCastTravel Travel;
    void UpdateFocusMarker();
    void Recenter();
    void HandleFocusKey(const FInputKeyEventArgs& Params);
    void UpdateFocusHold();
    FKey HeldFocusKey;
    double FocusPressedAt = 0.;
    int64 CastId = 0;
    int32 CastSlot = INDEX_NONE;
    FName CastSection;
    double PreviousCastTime = 0.;
    double FocusAlpha = 0.;
    FVector CachedAnchor = FVector::ZeroVector;
    FVector CachedSpan = FVector::ZeroVector;
    bool bHasFraming = false;
    double ViewOverrideUntil = -1.;
    bool bRecenter = false;
    void ToggleTarget();
    void PlaceTarget();
    void ToggleSparring();
    void PulseTarget();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    void OpenGMPanel();
    void CloseGMPanel();
    TSharedPtr<class SNanamiGMPanel> GMPanel;
    EMouseCaptureMode PreviousCaptureMode = EMouseCaptureMode::NoCapture;
    EMouseLockMode PreviousLockMode = EMouseLockMode::DoNotLock;
#endif
    // 按住左 Alt 临时释放视口鼠标，供玩家点选 HUD。
    void ShowHUDPointer();
    // 松开左 Alt 后恢复原来的训练视角和游戏输入。
    void HideHUDPointer();
    // 将鼠标水平位移转换为绕角色的偏航角。
    void OrbitYaw(float Delta);
    // 将鼠标垂直位移转换为受相机管理器限制的俯仰角。
    void OrbitPitch(float Delta);
    // 在训练镜头允许的距离内拉近或推远弹簧臂。
    void Zoom(FKey Key);

    UPROPERTY(EditDefaultsOnly, Category = "Training|Camera", meta = (ClampMin = "0"))
    float MouseSensitivity = 3.5f;

    UPROPERTY(EditDefaultsOnly, Category = "Training|Camera", meta = (Units = "cm"))
    FVector2D ZoomRange = FVector2D(320.0, 950.0);

    UPROPERTY(EditDefaultsOnly, Category = "Training|Camera", meta = (Units = "cm", ClampMin = "0"))
    float ZoomStep = 65.0f;

    bool bInitializeOrbit = true;
    bool bHUDPointerActive = false;
};
