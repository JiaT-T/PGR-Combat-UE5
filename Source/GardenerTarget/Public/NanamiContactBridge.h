#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "NanamiContactBridge.generated.h"
class AGardenerPackagePawn;class UCombatComponent;class UCombatMotionComponent;class UGardenerResolvedDamageBus;class USphereComponent;class ACharacter;
UCLASS() class UNanamiContactBridge:public UActorComponent{
 GENERATED_BODY()
public:
 bool Init(ACharacter* Nanami,APlayerController* OwnerController,AGardenerPackagePawn* A,AGardenerPackagePawn* B,UGardenerResolvedDamageBus* InBus);
 bool AcceptHit(const FHitResult& Hit,USphereComponent* AuthorizedFixture,int32 SourceMissile,int64 OriginalActionInstance,uint64 ReceiptId=1);
 bool DeliverRecognized(AGardenerPackagePawn* Actual,int64 ExpectedAbilityInstance,uint64 ReceiptId=1);
 float DispatchUETransportFixture(AGardenerPackagePawn* Actual,int64 ExpectedAbilityInstance,uint64 ReceiptId,float PositiveSentinel);
 UFUNCTION() void OnActualDamage(AActor* DamagedActor,float Damage,const UDamageType* Type,AController* Instigator,AActor* Causer);
 void Close();
 void EndPlay(const EEndPlayReason::Type Why)override;
 int32 AcceptedContacts=0,AfterPublished=0,DamageCallbacks=0,RejectedReceipts=0;
private:
 void ReconcileOwner();bool bOpen=false;int64 TrackedInstance=0;
 TWeakObjectPtr<ACharacter> Attacker;TWeakObjectPtr<APlayerController> Controller;
 TWeakObjectPtr<UCombatComponent>C;TWeakObjectPtr<UCombatMotionComponent>M;TWeakObjectPtr<UGardenerResolvedDamageBus> Bus;
 TWeakObjectPtr<AGardenerPackagePawn> Left,Right;
 TMap<uint64,TWeakObjectPtr<AGardenerPackagePawn>> Pending;TSet<uint64> Settled;int64 DispatchInstance=0;uint64 DispatchReceipt=0;
};
