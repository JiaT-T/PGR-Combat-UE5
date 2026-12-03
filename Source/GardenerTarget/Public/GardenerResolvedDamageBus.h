#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GardenerResolvedDamageBus.generated.h"
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FGdObservedDamage,int32,Phase,AActor*,ContextFirst,AActor*,ContextSecond,double,AuthoredTime);
UCLASS(ClassGroup=Gardener) class GARDENERTARGET_API UGardenerResolvedDamageBus:public UActorComponent{
 GENERATED_BODY()
public:UPROPERTY()FGdObservedDamage Observed;
 void Publish(int32 Phase,AActor* First,AActor* Second,double Time){Observed.Broadcast(Phase,First,Second,Time);}
};
