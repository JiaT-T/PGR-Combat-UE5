#pragma once
#include "Components/ActorComponent.h"
#include "NanamiResolvedRiseWitness.generated.h"
class ACharacter;
class USkeletalMeshComponent;
class UAnimSequence;
UCLASS()
class PGRCOMBAT_API UNanamiResolvedRiseWitness : public UActorComponent
{
 GENERATED_BODY()
public:
 UNanamiResolvedRiseWitness();
 static bool Apply(ACharacter* Player,int32 ResolvedAction);
 static void Close(ACharacter* Player);
 int32 State() const { return Current; }
 USkeletalMeshComponent* Visual() const { return Demo; }
 uint32 Revision() const { return Changes; }
protected:
 virtual void EndPlay(const EEndPlayReason::Type Why) override;
 virtual void TickComponent(float Dt,ELevelTick Tick,FActorComponentTickFunction* Fn) override;
private:
 void ResetDemo();
 bool Show(ACharacter* P,int32 Id);
 UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Demo;
 int32 Current=0; bool AxeAtStart=false;
 uint32 Changes=0;
};
