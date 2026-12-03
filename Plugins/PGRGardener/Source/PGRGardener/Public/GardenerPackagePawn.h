#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "GardenerPackagePawn.generated.h"
class UAnimSequence;
class USkeletalMeshComponent;
class UMaterialInterface;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FGardenerOriginalCue,int32,SkillId,int32,SourceFrame,FString,OriginalKey);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FGardenerOriginalContact,int32,SkillId,int32,MissileId,int32,BeHitState,int32,OriginalType,AActor*,HitActor);
UCLASS(BlueprintType,Blueprintable)
class PGRGARDENER_API AGardenerPackagePawn:public APawn{
 GENERATED_BODY()
public:
 AGardenerPackagePawn();
 virtual void BeginPlay() override;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Gardener") TObjectPtr<USkeletalMeshComponent> Body;
 UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Gardener") TObjectPtr<USkeletalMeshComponent> SourceOutline;
 UPROPERTY(BlueprintReadOnly,Category="Gardener") int32 NpcId=92210;
 UPROPERTY(BlueprintReadOnly,Category="Gardener") int32 ActiveOriginalSkill=0;
 UPROPERTY(BlueprintReadOnly,Category="Gardener") TMap<int32,int32> SourceBoard2;
 UPROPERTY(EditDefaultsOnly,Category="Gardener") TMap<FName,TObjectPtr<UAnimSequence>> Clips;
 UPROPERTY(BlueprintAssignable,Category="Gardener") FGardenerOriginalCue OnOriginalCue;
 UPROPERTY(BlueprintAssignable,Category="Gardener") FGardenerOriginalContact OnConfirmedContact;
 UPROPERTY(BlueprintReadOnly,Category="Gardener") int32 SourceNodeCount=0;
 UPROPERTY(BlueprintReadOnly,Category="Gardener") int32 SourceBehaviorCount=0;
 UFUNCTION(BlueprintCallable,Category="Gardener") bool BeginConfirmedSkill(int32 SkillId);
 UFUNCTION(BlueprintCallable,Category="Gardener") void AdvanceSourceFrame(int32 NewFrame);
 UFUNCTION(BlueprintCallable,Category="Gardener") bool DispatchConfirmedContact(int32 MissileId,AActor* HitActor);
 UFUNCTION(BlueprintCallable,Category="Gardener") void ReturnToStand();
 UFUNCTION(BlueprintPure,Category="Gardener") int32 GetLastSourceFrame()const{return LastFrame;}
 UFUNCTION(BlueprintPure,Category="Gardener") int32 GetLastSourceMissile()const{return LastMissile;}
private:
 int32 LastFrame=-1,LastMissile=0;
 TSet<int32> EmittedMissiles;
 UPROPERTY() TSoftObjectPtr<USkeletalMesh> SourceMesh;
 UPROPERTY() TSoftObjectPtr<USkeletalMesh> SourceOutlineMesh;
 UPROPERTY() TSoftObjectPtr<UMaterialInterface> SourceOutlineMaterial;
 UPROPERTY() TMap<FName,TSoftObjectPtr<UAnimSequence>> SourceClips;
 int32 DispatchSerial=0;
 void RunSourceSpawnBehavior();
};
