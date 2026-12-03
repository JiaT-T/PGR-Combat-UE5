#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GardenerStageHoldComponent.generated.h"
class AGardenerChargePawn;
UENUM(BlueprintType) enum class EGardenerSourceGate:uint8 {Unknown,Blocked,Eligible};
UCLASS(ClassGroup=Gardener,meta=(BlueprintSpawnableComponent)) class PGRGARDENER_API UGardenerStageHoldComponent:public UActorComponent{
 GENERATED_BODY()
public:
 UFUNCTION(BlueprintCallable) bool ConfigureSource();
 UFUNCTION(BlueprintCallable) bool ApplyFirstWaveGrant(int SourceStage,const FString& SourceSlot);
 UFUNCTION(BlueprintCallable) bool ApplyStageRelease(int SourceStage,int SourcePhase,const FString& SourceSlot,bool bResolvedPassTime,bool bResolvedNpcValid);
 UFUNCTION(BlueprintPure) EGardenerSourceGate InspectCoreGate(bool bConflictingGlobalNote)const;
 UFUNCTION(BlueprintCallable) bool TryResolvedBaseCandidate(int Candidate,double SourceDistance,AActor* SourceTarget,bool bResolvedCastGate,bool bConflictingGlobalNote);
 UPROPERTY(BlueprintReadOnly) int Local93015=0;
 UPROPERTY(BlueprintReadOnly) bool bKnownLocal=false;
 UPROPERTY(BlueprintReadOnly) bool bHasSupportKind=false;
 UPROPERTY(BlueprintReadOnly) TArray<int> RequestedSourceMagics;
 UPROPERTY(BlueprintReadOnly) TArray<int> RemovedSourceBuffKinds;
 UPROPERTY(BlueprintReadOnly) int AuthoredTimerSeconds=0;
private:
 TArray<FString>FirstSlots;FString OwnerSlot;int Stage=0,Hold=0,Released=0,PassValue=0,StartMagic=0,EndMagic=0,Support=0,Kind=0;
 bool bReleased=false;
};
