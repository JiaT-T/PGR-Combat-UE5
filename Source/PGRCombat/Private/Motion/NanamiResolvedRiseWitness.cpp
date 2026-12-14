#include "Motion/NanamiResolvedRiseWitness.h"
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
bool IsResolvedRisePreviewEnabled(){return FParse::Param(FCommandLine::Get(),TEXT("PGRResolvedRisePreview"));}
bool IsResolvedRisePreviewEligible(ACharacter* P){
 if(!IsValid(P)||!P->GetWorld()||!P->IsPlayerControlled())return false;
 auto* F=P->FindComponentByClass<UNanamiFormComponent>();auto* C=P->FindComponentByClass<UCombatComponent>();
 return F&&C&&C->GetCurrentLife()>0.f&&C->GetActiveActionId().IsNone()&&P->GetClass()->GetFName()==TEXT("BP_NanamiEquipped_C");}
}
UNanamiResolvedRiseWitness::UNanamiResolvedRiseWitness(){PrimaryComponentTick.bCanEverTick=true;PrimaryComponentTick.bStartWithTickEnabled=false;}
bool UNanamiResolvedRiseWitness::Apply(ACharacter* P,int32 Id){
 if(!IsResolvedRisePreviewEnabled()||!IsResolvedRisePreviewEligible(P)||(Id!=30&&Id!=31))return false;
 auto* V=P->FindComponentByClass<UNanamiResolvedRiseWitness>();
 if(!V){if(Id!=30)return false; V=NewObject<UNanamiResolvedRiseWitness>(P);P->AddInstanceComponent(V);V->RegisterComponent();}
 return V->Show(P,Id);
}
bool UNanamiResolvedRiseWitness::Show(ACharacter* P,int32 Id){
 if(Current==Id)return true;
 if((Id==30&&Current!=0)||(Id==31&&Current!=30))return false;
 const auto* Form=P->FindComponentByClass<UNanamiFormComponent>();const bool Axe=Form->GetWeaponForm()==ENanamiWeaponForm::ShieldAxe;if(Current&&Axe!=AxeAtStart){ResetDemo();return false;}if(!Current)AxeAtStart=Axe;
 auto* Body=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Nanami/Startrail/Meshes/SK_Nanami.SK_Nanami"));
 const bool SourceCandidate=!FParse::Param(FCommandLine::Get(),TEXT("PGRShowLegacyLie"));const TCHAR* Path=Id==30?(Axe?(SourceCandidate?TEXT("/Game/SourceReactionTest/Axe_Lieonfloor_RiseContinuity.Axe_Lieonfloor_RiseContinuity"):TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/Layer1/Lieonfloor.Lieonfloor")):TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/BaseLayer/Lieonfloor.Lieonfloor")):(Axe?TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/Layer1/Standup.Standup"):TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/BaseLayer/Standup.Standup"));
 auto* Clip=LoadObject<UAnimSequence>(nullptr,Path);
 if(!Body||!Clip||Body->GetSkeleton()!=Clip->GetSkeleton()||!P->GetMesh())return false;
 if(!Demo){
  Demo=NewObject<USkeletalMeshComponent>(P);P->AddInstanceComponent(Demo);Demo->SetCollisionEnabled(ECollisionEnabled::NoCollision);Demo->SetGenerateOverlapEvents(false);Demo->SetCanEverAffectNavigation(false);Demo->SetSkeletalMeshAsset(Body);Demo->SetupAttachment(P->GetRootComponent());Demo->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
  FTransform Pose=P->GetMesh()->GetComponentTransform();Pose.AddToTranslation(P->GetActorRightVector()*135.f);Demo->SetRelativeTransform(Pose.GetRelativeTransform(P->GetRootComponent()->GetComponentTransform()));Demo->RegisterComponent();
 }
 const FName RootBone(TEXT("Root"));if(Demo->GetBoneIndex(RootBone)==INDEX_NONE){ResetDemo();return false;}
 const bool bCarrySourceRoot=Current==30&&Id==31;const FVector PreviousRoot=Demo->GetSocketLocation(RootBone);
 Demo->SetAnimationMode(EAnimationMode::AnimationSingleNode);Demo->PlayAnimation(Clip,Id==30);Demo->TickAnimation(0.f,false);Demo->RefreshBoneTransforms();
 if(bCarrySourceRoot){const FVector Before=Demo->GetSocketLocation(RootBone);Demo->AddWorldOffset(PreviousRoot-Before,false,nullptr,ETeleportType::TeleportPhysics);UE_LOG(LogTemp,Display,TEXT("RISE_ROOT explicit witness 30->31 previous=(%.4f,%.4f,%.4f) rawNext=(%.4f,%.4f,%.4f) appliedCM=%.4f"),PreviousRoot.X,PreviousRoot.Y,PreviousRoot.Z,Before.X,Before.Y,Before.Z,FVector::Dist(PreviousRoot,Before));}
 Current=Id;++Changes;SetComponentTickEnabled(true);return true;
}
void UNanamiResolvedRiseWitness::ResetDemo(){if(IsValid(Demo))Demo->DestroyComponent();Demo=nullptr;Current=0;SetComponentTickEnabled(false);}
void UNanamiResolvedRiseWitness::Close(ACharacter* P){if(IsValid(P))if(auto* V=P->FindComponentByClass<UNanamiResolvedRiseWitness>())V->ResetDemo();}
void UNanamiResolvedRiseWitness::EndPlay(const EEndPlayReason::Type Why){ResetDemo();Super::EndPlay(Why);}
void UNanamiResolvedRiseWitness::TickComponent(float Dt,ELevelTick T,FActorComponentTickFunction* Fn){
 Super::TickComponent(Dt,T,Fn);if(Current){auto* P=Cast<ACharacter>(GetOwner());auto* Form=P?P->FindComponentByClass<UNanamiFormComponent>():nullptr;if(!IsResolvedRisePreviewEligible(P)||!Form||((Form->GetWeaponForm()==ENanamiWeaponForm::ShieldAxe)!=AxeAtStart))ResetDemo();}
}
static FAutoConsoleCommandWithWorldAndArgs GNanamiRiseWitness(TEXT("pgr.ResolvedRisePreview"),TEXT("Body-only side-by-side. Explicit animator ID 30 then 31. off to release; opt-in command line required."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A,UWorld* W){
 if(!IsResolvedRisePreviewEnabled()||!W||A.Num()!=1)return;auto* PC=W->GetFirstPlayerController();auto* P=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
 if(A[0].Equals(TEXT("off"),ESearchCase::IgnoreCase)){UNanamiResolvedRiseWitness::Close(P);return;}
 const bool Ok=UNanamiResolvedRiseWitness::Apply(P,FCString::Atoi(*A[0]));UE_LOG(LogTemp,Display,TEXT("ResolvedRisePreview input=%s accepted=%d"),*A[0],Ok);
}));
