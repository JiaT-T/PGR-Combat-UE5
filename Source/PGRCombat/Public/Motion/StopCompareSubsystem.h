#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "StopCompareSubsystem.generated.h"
class USkeletalMeshComponent;
class ACharacter;
UCLASS()
class UStopCompareSubsystem : public UTickableWorldSubsystem {
 GENERATED_BODY()
public:
 bool ShouldCreateSubsystem(UObject* Outer) const override;
 void Deinitialize() override;
 void Tick(float DeltaTime) override;
 TStatId GetStatId() const override;
 USkeletalMeshComponent* Visual()const{return Piece;}
 int Revision() const {return Requests;}
private:
 UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Piece;
 TWeakObjectPtr<ACharacter> Owner;
 bool WasStop=false,WasAxe=false;
 int Requests=0;double EndSeenAt=-1;
 void Clean();
};
