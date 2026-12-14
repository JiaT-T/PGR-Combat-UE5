#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GardenerAfterDamage.generated.h"
class AGardenerPackagePawn;class UGardenerResolvedDamageBus;
UENUM() enum class EGdObservedPhase:uint8{ContactOnly,BeforeDamage,AfterDamage};
UENUM() enum class EGdMarkerKnowledge:uint8{Clear,Present,OverlapUnresolved,ExactBoundaryUnresolved};
UCLASS(ClassGroup=Gardener,meta=(BlueprintSpawnableComponent))
class GARDENERTARGET_API UGardenerAfterDamage:public UActorComponent{
 GENERATED_BODY()
public:
 bool Load();
 bool Bind(UGardenerResolvedDamageBus* Bus);void Unbind();void SetActivationWitness(int32 Knowledge){ActivationKnowledge=Knowledge;}
 void EndPlay(const EEndPlayReason::Type Why)override; UFUNCTION()void OnObserved(int32 Phase,AActor* FirstSlot,AActor* SecondSlot,double SourceTime);
 bool Consume(EGdObservedPhase Phase,AActor* ContextFirst,AActor* ContextSecond,int32 OwnerActivation,double AuthoredTime);
 EGdMarkerKnowledge Inspect(double At)const;
 void Forget();
 int32 Requests=0,LastSelfMagic=0;int32 Marker=0,Limit=0;double Duration=0;TWeakObjectPtr<AActor> LastWriter,LastRecipient;
private:
 TWeakObjectPtr<UGardenerResolvedDamageBus> CurrentBus;int32 ActivationKnowledge=-1;
 bool bSourceReady=false,bHas=false,bOverlap=false;double First=0,Latest=0;
};
