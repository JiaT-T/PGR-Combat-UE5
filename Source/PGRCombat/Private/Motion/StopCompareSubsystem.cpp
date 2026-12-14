#include "Motion/StopCompareSubsystem.h"
#include "Motion/NanamiAnimInstance.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
static int RequestedStopSide(){int Id=0;FParse::Value(FCommandLine::Get(),TEXT("PGRStopSideMode="),Id);return Id;}
bool UStopCompareSubsystem::ShouldCreateSubsystem(UObject* Outer) const{return (RequestedStopSide()==38||RequestedStopSide()==21)&&Super::ShouldCreateSubsystem(Outer);}
TStatId UStopCompareSubsystem::GetStatId()const{RETURN_QUICK_DECLARE_CYCLE_STAT(UStopCompareSubsystem,STATGROUP_Tickables);}
void UStopCompareSubsystem::Clean(){if(IsValid(Piece))Piece->DestroyComponent();Piece=nullptr;EndSeenAt=-1;}
void UStopCompareSubsystem::Deinitialize(){Clean();Super::Deinitialize();}
void UStopCompareSubsystem::Tick(float Dt){
 Super::Tick(Dt);auto* W=GetWorld();auto* PC=W?W->GetFirstPlayerController():nullptr;auto* P=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
 if(!P||P->GetClass()->GetFName()!=TEXT("BP_NanamiEquipped_C")||!W->GetMapName().EndsWith(TEXT("L_NanamiTraining"))){Clean();Owner.Reset();WasStop=false;return;}
 if(Owner.Get()!=P){Clean();Owner=P;WasStop=false;}
 auto* Main=P->GetMesh();auto* A=Main?Cast<UNanamiAnimInstance>(Main->GetAnimInstance()):nullptr;auto* C=P->FindComponentByClass<UCombatComponent>();auto* F=P->FindComponentByClass<UNanamiFormComponent>();auto* M=P->GetCharacterMovement();if(!A||!M||!F||!C){Clean();WasStop=false;return;}
 bool Axe=F->GetWeaponForm()==ENanamiWeaponForm::ShieldAxe;bool S=A->bPlayingRunStop;
 bool Rising=S&&!WasStop;WasStop=S;bool Driving=!M->GetCurrentAcceleration().IsNearlyZero();
 if(C->GetCurrentLife()<=0.f||!C->GetActiveActionId().IsNone()||Driving){Clean();return;}
 if(Piece&&Axe!=WasAxe)Clean();
 if(Rising&&!Piece){const int Id=RequestedStopSide();FString State=Id==38?TEXT("Stop"):TEXT("RunStartEnd01");
  const FString Name=TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/")+FString(Axe?TEXT("Layer1/"):TEXT("BaseLayer/"))+State+TEXT(".")+State;
  auto* Body=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Nanami/Startrail/Meshes/SK_Nanami.SK_Nanami"));auto* Clip=LoadObject<UAnimSequence>(nullptr,*Name);
  if(!Body||!Clip||Body->GetSkeleton()!=Clip->GetSkeleton())return;
  Piece=NewObject<USkeletalMeshComponent>(P);P->AddInstanceComponent(Piece);Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);Piece->SetGenerateOverlapEvents(false);Piece->SetCanEverAffectNavigation(false);Piece->SetSkeletalMeshAsset(Body);Piece->SetupAttachment(P->GetRootComponent());Piece->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
  FTransform Site=Main->GetComponentTransform();const FVector Offset=P->GetActorRightVector()*135.f;Site.AddToTranslation(Offset);Piece->SetRelativeTransform(Site.GetRelativeTransform(P->GetRootComponent()->GetComponentTransform()));Piece->RegisterComponent();Piece->SetAnimationMode(EAnimationMode::AnimationSingleNode);Piece->PlayAnimation(Clip,false);Piece->TickAnimation(0.f,false);Piece->RefreshBoneTransforms();
  const FName root(TEXT("Root"));if(Piece->GetBoneIndex(root)>=0&&Main->GetBoneIndex(root)>=0){Piece->AddWorldOffset(Main->GetSocketLocation(root)+Offset-Piece->GetSocketLocation(root),false,nullptr,ETeleportType::TeleportPhysics);}
  WasAxe=Axe;++Requests;EndSeenAt=-1;UE_LOG(LogTemp,Display,TEXT("STOP_SIDE selectedTestAction=%d form=%s actualPlayer=%s sideBody=%s seqSeconds=%.5f; no change to real selection or capsule"),Id,Axe?TEXT("axe"):TEXT("sword"),*GetPathNameSafe(A->ActiveRunStop),*Name,Clip->GetPlayLength());}
 if(Piece){auto* N=Piece->GetSingleNodeInstance();if(!N){Clean();return;}if(N->GetCurrentTime()>=N->GetLength()-.005f){if(EndSeenAt<0)EndSeenAt=W->GetTimeSeconds();else if(W->GetTimeSeconds()-EndSeenAt>.18)Clean();}}
}
