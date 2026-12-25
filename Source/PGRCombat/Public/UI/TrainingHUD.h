#pragma once

#include "GameFramework/HUD.h"
#include "TrainingHUD.generated.h"

class ACharacter;
class UCombatComponent;
class UUserWidget;
class UTexture2D;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class APostProcessVolume;
class USkeletalMeshComponent;

UCLASS()
class PGRCOMBAT_API ATrainingHUD : public AHUD
{
    GENERATED_BODY()

protected:
    // 将训练关卡指定的界面添加到本地玩家的视口。
    virtual void BeginPlay() override;
    virtual void DrawHUD() override;
    // 关卡切换或 HUD 被替换时移除旧界面。
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void LoadCombatScreen();
    void UpdateCombatScreen(ACharacter* Character, const UCombatComponent* Combat, bool bCinematic);

    UPROPERTY(Transient)
    TObjectPtr<APostProcessVolume> CombatScreenVolume;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> CombatScreenMaterial;
    TWeakObjectPtr<ACharacter> ScreenOwner;
    bool bLowLife = false;
    double LifeEdgeAt = -1.;
    float EdgeOpacity = 0.f;
    float LowOpacity = 0.f;

    struct FUltimateScreenClip
    {
        float Start = 0.f;
        float End = 0.f;
        float SourceStart = 0.f;
        float SourceEnd = 0.f;
        float Opacity = 1.f;
        float Scale = 1.f;
        float SampleRate = 30.f;
        float HeadWidth = 0.f;
        FVector HeadOffset = FVector::ZeroVector;
        int32 First = 0;
        int32 Count = 0;
        bool bHead = false;
        bool bBehind = false;
        bool bPremultiplied = false;
        FName Action;
        FString Base;
    };
    struct FOriginalRadialClip
    {
        FName Action;
        float Start = 0.f;
        float End = 0.f;
        float Conversion = 0.f;
        float Radius = 0.f;
        FString Source;
        TArray<FVector4f> Keys;
    };
    void LoadOriginalRadials();
    void SetOriginalRadial(FName Action, float Time);
    UPROPERTY(Transient)
    TObjectPtr<APostProcessVolume> OriginalRadialVolume;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> OriginalRadialMID;
    TArray<FOriginalRadialClip> OriginalRadialClips;
    FString ActiveOriginalRadial;
    struct FUltimateFinishSample
    {
        FLinearColor Color = FLinearColor::Transparent;
        float Width = 0.f;
        float Brightness = 0.f;
    };
    struct FUltimateFinishClip
    {
        FName Action;
        float Start = 0.f;
        float End = 0.f;
        int32 Order = 0;
        bool bOutline = false;
        FString Source;
        TArray<FUltimateFinishSample> Samples;
    };
    void LoadOriginalUltimateFinish();
    void UpdateOriginalUltimateFinish(FName Action, float Time, USkeletalMeshComponent* Mesh);
    void RestoreOriginalUltimateOutline();
    void UpdateUltimateBlade(FName Action, float Time, USkeletalMeshComponent* Mesh);
    void RestoreUltimateBlade();
    void UpdateHeadLighting(USkeletalMeshComponent* Mesh = nullptr, float Reduction = 0.f, float SwordFill = 0.f);
    TWeakObjectPtr<USkeletalMeshComponent> HeadLightingMesh;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> BladeLight;
    UPROPERTY(Transient)
    TMap<int32, TObjectPtr<UMaterialInterface>> SavedBladeOverlays;
    TWeakObjectPtr<USkeletalMeshComponent> BladeMesh;
    TArray<FUltimateFinishClip> UltimateFinishClips;
    FString ActiveUltimateColor;
    FString ActiveUltimateOutline;
    UPROPERTY(Transient)
    TObjectPtr<APostProcessVolume> UltimateColorVolume;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> UltimateColorMID;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInterface>> SavedOutlineOverlays;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInstanceDynamic>> UltimateOutlineMIDs;
    TArray<FLinearColor> UltimateNormalOutlineWidths;
    TWeakObjectPtr<USkeletalMeshComponent> UltimateOutlineMesh;
    static FString UltimateScreenDirectory();
    void LoadUltimateScreenClips();
    void SetUltimateSpeedBackground(USkeletalMeshComponent* Mesh, UTexture2D* Texture, const FLinearColor& Frame);
    void ClearUltimateSpeedBackground();
    void ClearUltimateScreenState();
    UPROPERTY(Transient)
    TObjectPtr<APostProcessVolume> UltimateSpeedVolume;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> UltimateSpeedMaterial;
    TWeakObjectPtr<USkeletalMeshComponent> UltimateSpeedActor;
    bool bSavedUltimateDepth = false;
    int32 SavedUltimateStencil = 0;
    bool bUltimateScreenLoaded = false;
    TArray<FUltimateScreenClip> UltimateScreenClips;
    UPROPERTY(Transient)
    TMap<FString, TObjectPtr<UTexture2D>> UltimateScreenTextures;
    UPROPERTY(EditDefaultsOnly, Category = "Training|HUD")
    TSubclassOf<UUserWidget> AbilityWidgetClass;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> AbilityWidget;
};
