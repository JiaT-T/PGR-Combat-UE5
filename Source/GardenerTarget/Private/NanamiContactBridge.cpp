#include "NanamiContactBridge.h"
#include "Combat/CombatComponent.h"
#include "Motion/CombatMotionComponent.h"
#include "GardenerPackagePawn.h"
#include "GardenerResolvedDamageBus.h"
#include "OriginalBasicContactStudy.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/DamageType.h"
bool UNanamiContactBridge::Init(ACharacter*P,APlayerController*PC,AGardenerPackagePawn*A,AGardenerPackagePawn*B,UGardenerResolvedDamageBus*D){
 Close();
 if(!IsValid(P)||!IsValid(PC)||PC->GetPawn()!=P||GetOwner()!=P||!IsValid(A)||!IsValid(B)||A==B||!IsValid(D)||A->GetWorld()!=GetWorld()||B->GetWorld()!=GetWorld()||D->GetWorld()!=GetWorld())return false;
 Attacker=P;Controller=PC;Left=A;Right=B;Bus=D;C=P->FindComponentByClass<UCombatComponent>();M=P->FindComponentByClass<UCombatMotionComponent>();
 if (!C.IsValid() || !M.IsValid()) return false;
 bOpen=true;A->OnTakeAnyDamage.AddUniqueDynamic(this,&UNanamiContactBridge::OnActualDamage);B->OnTakeAnyDamage.AddUniqueDynamic(this,&UNanamiContactBridge::OnActualDamage);return true;
}
void UNanamiContactBridge::ReconcileOwner(){
 const bool Owns=bOpen&&Controller.IsValid()&&Attacker.IsValid()&&Controller->GetPawn()==Attacker.Get()&&C.IsValid()&&C->GetActiveActionId()==TEXT("Attack01");
 const int64 LiveId=Owns?C->GetActiveInstanceId():0;
 if(TrackedInstance!=LiveId){Pending.Reset();Settled.Reset();TrackedInstance=LiveId;}
}
void UNanamiContactBridge::EndPlay(const EEndPlayReason::Type Why){Close();Super::EndPlay(Why);}
bool UNanamiContactBridge::AcceptHit(const FHitResult&H,USphereComponent*Fixture,int32 Missile,int64 Instance,uint64 ReceiptId){
 ReconcileOwner();auto*T=Cast<AGardenerPackagePawn>(H.GetActor());if(!bOpen||TrackedInstance<=0||!T||!Fixture||H.GetComponent()!=Fixture||Fixture->GetOwner()!=T||!H.bBlockingHit||(T!=Left.Get()&&T!=Right.Get())||!C.IsValid()||!M.IsValid()||!Bus.IsValid())return false;
 if(C->GetActiveActionId()!=TEXT("Attack01")||Missile!=13080102||!NanamiContactStudy::Accept(C->GetActiveActionId(),C->GetActiveInstanceId(),Instance,Missile,M->GetActionMontagePosition(),true))return false;
 if(ReceiptId==0||Settled.Contains(ReceiptId)||Pending.Contains(ReceiptId))return false;
 Pending.Add(ReceiptId,T);++AcceptedContacts;
 Bus->Publish(0,Attacker.Get(),T,GetWorld()->GetTimeSeconds());return true;
}
bool UNanamiContactBridge::DeliverRecognized(AGardenerPackagePawn*T,int64 Instance,uint64 ReceiptId){
 ReconcileOwner();const auto* Ticket=Pending.Find(ReceiptId);
 if(!bOpen||TrackedInstance!=Instance||Instance<=0||!IsValid(T)||!Ticket||Ticket->Get()!=T||!Attacker.IsValid()||!Bus.IsValid()||Settled.Contains(ReceiptId)){++RejectedReceipts;return false;}
 Settled.Add(ReceiptId);Pending.Remove(ReceiptId);++AfterPublished;Bus->Publish(2,Attacker.Get(),T,GetWorld()->GetTimeSeconds());return true;
}
float UNanamiContactBridge::DispatchUETransportFixture(AGardenerPackagePawn*T,int64 Instance,uint64 ReceiptId,float PositiveSentinel){
 // Even a test transport invokes all of the target's damage listeners.
 ReconcileOwner();
 const auto* Ticket = Pending.Find(ReceiptId);
 if (!bOpen || !IsValid(T) || !Ticket || Ticket->Get() != T || !Bus.IsValid()
     || Instance <= 0 || TrackedInstance != Instance || DispatchReceipt != 0
     || !FMath::IsFinite(PositiveSentinel) || PositiveSentinel <= 0) return 0;
 TGuardValue<int64> ScopeInstance(DispatchInstance,Instance);TGuardValue<uint64> ScopeReceipt(DispatchReceipt,ReceiptId);
 return UGameplayStatics::ApplyDamage(T,PositiveSentinel,Controller.Get(),Attacker.Get(),UDamageType::StaticClass());
}
void UNanamiContactBridge::OnActualDamage(AActor* Target,float ProbeMagnitude,const UDamageType*,AController* Instigator,AActor* Causer){
 ++DamageCallbacks;if(DispatchReceipt==0||ProbeMagnitude<=0||Instigator!=Controller.Get()||Causer!=Attacker.Get()){++RejectedReceipts;return;}
 DeliverRecognized(Cast<AGardenerPackagePawn>(Target),DispatchInstance,DispatchReceipt);
}
void UNanamiContactBridge::Close(){
 if(auto*A=Left.Get())A->OnTakeAnyDamage.RemoveDynamic(this,&UNanamiContactBridge::OnActualDamage);
 if(auto*B=Right.Get())B->OnTakeAnyDamage.RemoveDynamic(this,&UNanamiContactBridge::OnActualDamage);
 Pending.Reset();Settled.Reset();TrackedInstance=0;bOpen=false;
 Left.Reset();Right.Reset();Controller.Reset();Attacker.Reset();C.Reset();M.Reset();Bus.Reset();
}
