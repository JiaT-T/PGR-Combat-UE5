#include "Motion/NanamiResolvedDownWitness.h"
#include "Animation/AnimSequence.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
namespace {
bool Gate(){return FParse::Param(FCommandLine::Get(),TEXT("PGRResolvedDownPreview"));}
bool Eligible(ACharacter* P){
 if(!IsValid(P)||!P->GetWorld()||!P->IsPlayerControlled())return false;
 auto* F=P->FindComponentByClass<UNanamiFormComponent>();auto* C=P->FindComponentByClass<UCombatComponent>();
 return F&&C&&F->GetWeaponForm()==ENanamiWeaponForm::SwordShield&&C->GetCurrentLife()>0.f&&C->GetActiveActionId().IsNone()&&P->GetClass()->GetFName()==TEXT("BP_NanamiEquipped_C");}
}
UNanamiResolvedDownWitness::UNanamiResolvedDownWitness(){PrimaryComponentTick.bCanEverTick=true;PrimaryComponentTick.bStartWithTickEnabled=false;}
bool UNanamiResolvedDownWitness::Apply(ACharacter* P,int32 Id){
 if(!Gate()||!Eligible(P)||(Id!=29&&Id!=30))return false;
 auto* V=P->FindComponentByClass<UNanamiResolvedDownWitness>();
 if(!V){if(Id!=29)return false; V=NewObject<UNanamiResolvedDownWitness>(P);P->AddInstanceComponent(V);V->RegisterComponent();}
 return V->Show(P,Id);
}
bool UNanamiResolvedDownWitness::Show(ACharacter* P,int32 Id){
 if(Current==Id)return true;
 if((Id==29&&Current!=0)||(Id==30&&Current!=29))return false;
 auto* Body=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Nanami/Startrail/Meshes/SK_Nanami.SK_Nanami"));
 auto* Clip=LoadObject<UAnimSequence>(nullptr,Id==29?TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/BaseLayer/Hitdown.Hitdown"):TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/BaseLayer/Lieonfloor.Lieonfloor"));
 if(!Body||!Clip||Body->GetSkeleton()!=Clip->GetSkeleton()||!P->GetMesh())return false;
 if(!Demo){
  Demo=NewObject<USkeletalMeshComponent>(P);P->AddInstanceComponent(Demo);Demo->SetCollisionEnabled(ECollisionEnabled::NoCollision);Demo->SetGenerateOverlapEvents(false);Demo->SetCanEverAffectNavigation(false);Demo->SetSkeletalMeshAsset(Body);Demo->SetupAttachment(P->GetRootComponent());Demo->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
  FTransform Pose=P->GetMesh()->GetComponentTransform();Pose.AddToTranslation(P->GetActorRightVector()*135.f);Demo->SetRelativeTransform(Pose.GetRelativeTransform(P->GetRootComponent()->GetComponentTransform()));Demo->RegisterComponent();
 }
 const FName RootBone(TEXT("Root"));if(Demo->GetBoneIndex(RootBone)==INDEX_NONE){ResetDemo();return false;}
 const bool bCarrySourceRoot=Current==29&&Id==30;const FVector PreviousRoot=Demo->GetSocketLocation(RootBone);
 Demo->SetAnimationMode(EAnimationMode::AnimationSingleNode);Demo->PlayAnimation(Clip,Id==30);Demo->TickAnimation(0.f,false);Demo->RefreshBoneTransforms();
 if(bCarrySourceRoot){const FVector Before=Demo->GetSocketLocation(RootBone);Demo->AddWorldOffset(PreviousRoot-Before,false,nullptr,ETeleportType::TeleportPhysics);UE_LOG(LogTemp,Display,TEXT("DOWN_ROOT source explicit 29->30 previous=(%.4f,%.4f,%.4f) rawNext=(%.4f,%.4f,%.4f) appliedCM=%.4f"),PreviousRoot.X,PreviousRoot.Y,PreviousRoot.Z,Before.X,Before.Y,Before.Z,FVector::Dist(PreviousRoot,Before));}
 Current=Id;++Changes;SetComponentTickEnabled(true);return true;
}
void UNanamiResolvedDownWitness::ResetDemo(){if(IsValid(Demo))Demo->DestroyComponent();Demo=nullptr;Current=0;SetComponentTickEnabled(false);}
void UNanamiResolvedDownWitness::Close(ACharacter* P){if(IsValid(P))if(auto* V=P->FindComponentByClass<UNanamiResolvedDownWitness>())V->ResetDemo();}
void UNanamiResolvedDownWitness::EndPlay(const EEndPlayReason::Type Why){ResetDemo();Super::EndPlay(Why);}
void UNanamiResolvedDownWitness::TickComponent(float Dt,ELevelTick T,FActorComponentTickFunction* Fn){
 Super::TickComponent(Dt,T,Fn);if(Current&&!Eligible(Cast<ACharacter>(GetOwner())))ResetDemo();
}
static FAutoConsoleCommandWithWorldAndArgs GNanamiDownWitness(TEXT("pgr.ResolvedDownPreview"),TEXT("Body-only side-by-side. Explicit animator ID 29 then 30. off to release; opt-in command line required."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A,UWorld* W){
 if(!Gate()||!W||A.Num()!=1)return;auto* PC=W->GetFirstPlayerController();auto* P=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
 if(A[0].Equals(TEXT("off"),ESearchCase::IgnoreCase)){UNanamiResolvedDownWitness::Close(P);return;}
 const bool Ok=UNanamiResolvedDownWitness::Apply(P,FCString::Atoi(*A[0]));UE_LOG(LogTemp,Display,TEXT("ResolvedDownPreview input=%s accepted=%d"),*A[0],Ok);
}));
