#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "GardenerContactVFX.generated.h"
class UProceduralMeshComponent;
class AGardenerChargePawn;
class UMaterialInterface;
struct FGardenerHitBank;
UCLASS()
class PGRGARDENER_API UGardenerSourceFxMesh:public UProceduralMeshComponent{
 GENERATED_BODY()
 public:FBox SourceBound=FBox(ForceInit);virtual FBoxSphereBounds CalcBounds(const FTransform& T)const override;
};
UCLASS()
class PGRGARDENER_API AGardenerContactReplay:public AActor {
 GENERATED_BODY()
 public:
 AGardenerContactReplay();
 virtual void Tick(float DeltaSeconds) override;
 bool Open(int32 Skill);
 void SetActiveSample(int32 SourceFrame,const FVector& SourceToCamera);
 int32 Frames()const;
 int32 GetReplaySkill()const{return CurrentSkill;}
 int32 SubmittedTriangles=0;
 bool bManual=false,bPooled=false,bRunning=true;void Trigger(const FVector& At,const FQuat& Q);
 private:
 TSharedPtr<FGardenerHitBank> Bank;
 UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> SourceFXLayers;
 UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> NativeMats;
 int32 CurrentSkill=0;float Age=0;
};
UCLASS()
class PGRGARDENER_API UGardenerHitFxRelay:public UActorComponent {
 GENERATED_BODY()
 public:
 void Watch(AGardenerChargePawn* Source, bool bUseBoundProjectiles = false);
 bool bBoundProjectiles = false;
 void EndPlay(const EEndPlayReason::Type Reason) override;
 UFUNCTION() void OnOriginalHit(int32 Skill,int32 Missile,int32 State,int32 OriginalType,AActor* Target);
 bool Present(int32 Skill,int32 Missile,int32 State,int32 OriginalType,AActor* Target,const TOptional<FQuat>& TrustedProjectileRotation);
 UFUNCTION() void OnSourceWarning(int32 Skill,int32 Frame,FString Raw);int32 Warnings=0,WarningRejected=0;int32 Accepted=0,Rejected=0;UPROPERTY()TArray<TObjectPtr<AGardenerContactReplay>> Pool;
};
