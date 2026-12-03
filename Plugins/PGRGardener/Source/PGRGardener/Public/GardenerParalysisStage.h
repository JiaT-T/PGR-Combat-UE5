#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GardenerParalysisStage.generated.h"
class AGardenerChargePawn;
struct FGdStageSlot{FString Slot,Anchor;int32 Npc=0,Skill=0,Post=0,Spawn=0,Cast=0,RawX=0,RawY=0;};
UCLASS(ClassGroup=Gardener,meta=(BlueprintSpawnableComponent))
class PGRGARDENER_API UGardenerParalysisStage:public UActorComponent{
 GENERATED_BODY()
public:
 bool Load();
 bool Apply(int32 Stage,bool Upstream,int32 Phase,int32 Other,const TMap<FString,AActor*>& Slots);
 TArray<FGdStageSlot> Def;TArray<int32> CastNodes;int32 Applied=0;
private:int32 SourceStage=0,PhaseA=0,PhaseB=0;
};
