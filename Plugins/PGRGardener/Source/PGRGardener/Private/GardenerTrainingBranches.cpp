#include "GardenerTrainingBranches.h"
#include "GardenerChargePawn.h"
#include "GardenerContactVFX.h"
#include "GardenerParalysisStage.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "InputCoreTypes.h"
#include "UnrealClient.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
namespace{
struct FTrainingSlice{
 TWeakObjectPtr<UWorld> World;TWeakObjectPtr<ACharacter> Player;TWeakObjectPtr<AGardenerChargePawn> First,Second;TWeakObjectPtr<UGardenerParalysisStage> Stage;TArray<TWeakObjectPtr<AActor>> Tags;
 int Checks=0,Fails=0,Frame=0,LastSkill=-1;FString FilmOut;bool Prepared=false,TestDone=false,StageStarted=false,Recording=false;int FilmEnd=176;
 FString WeaponFilm; TWeakObjectPtr<ACameraActor> WeaponCamera;
 void Say(const FString& S){UE_LOG(LogTemp,Display,TEXT("GD_BRANCHES %s"),*S);if(!Recording&&!FParse::Param(FCommandLine::Get(),TEXT("GardenerBranchesTest"))&&GEngine)GEngine->AddOnScreenDebugMessage(-1,2.f,FColor::Yellow,S);}
 void Check(bool B,const TCHAR* T){++Checks;if(!B)++Fails;UE_LOG(LogTemp,Display,TEXT("GD_BRANCH_ASSERT %d %s"),B,T);}
 AGardenerChargePawn* Spawn(double Side,bool IsTest){
  auto*P=Player.Get();if(!P)return nullptr;auto*W=World.Get();FVector Dir=P->GetActorForwardVector();Dir.Z=0;Dir.Normalize();const FVector Right=FVector::CrossProduct(FVector::UpVector,Dir);
  FVector Foot=P->GetActorLocation();Foot.Z-=P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();FActorSpawnParameters SP;SP.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  auto* E=W->SpawnActor<AGardenerChargePawn>(AGardenerChargePawn::StaticClass(),Foot+Dir*145.+Right*Side,(-Dir).Rotation(),SP);
  if(E){int32 Correct=0;for(auto& It:E->Clips){const FString N=It.Key.ToString();auto* Clip=LoadObject<UAnimSequence>(nullptr,*(TEXT("/Game/GardenerEvidence/SourceToolPose/A_")+N+TEXT(".A_")+N));if(Clip&&It.Value&&Clip->GetSkeleton()==It.Value->GetSkeleton()){It.Value=Clip;++Correct;}}if(Correct!=26){UE_LOG(LogTemp,Error,TEXT("GD_BRANCH_POSE_REJECT real source clips=%d"),Correct);E->Destroy();return nullptr;}E->ReturnToStand();UE_LOG(LogTemp,Display,TEXT("GD_BRANCH_TOOLPOSE original body and tool=%d sameSkeleton=1"),Correct);if(!E->ArmEvidenceTree()){E->Destroy();return nullptr;}E->bAdvanceFromWorldTick=!IsTest;
   if(!IsTest&&FParse::Param(FCommandLine::Get(),TEXT("GardenerOriginalContactVFX"))){auto*R=NewObject<UGardenerHitFxRelay>(E);E->AddInstanceComponent(R);R->RegisterComponent();R->Watch(E);}}
  return E;
 }
 bool Fresh(bool IsTest=false){
  if(auto* S=Stage.Get())S->DestroyComponent();Stage.Reset();for(auto T:Tags)if(T.IsValid())T->Destroy();Tags.Reset();
  if(auto* E=First.Get())E->Destroy();if(auto* E=Second.Get())E->Destroy();Second.Reset();First=Spawn(0,IsTest);LastSkill=-1;BaseEnd=-1;StageStarted=false;return First.IsValid();
 }
 bool StartCharge(){auto*E=First.Get();return E&&!StageStarted&&!E->ActiveOriginalSkill&&E->BeginResolvedAbility(902105,Player.Get());}
 double Us=0,BaseEnd=-1;
 bool Basic(int K){
  auto*E=First.Get();auto*P=Player.Get();if(K<1||K>3||!E||!P||StageStarted||E->ActiveOriginalSkill)return false;
  const double Dist=FVector::Dist2D(E->GetActorLocation(),P->GetActorLocation())*.01;if(!E->TrySourceBaseSlot(K,Dist,P,true))return false;
  auto*C=E->Clips.Find(FName(*FString::Printf(TEXT("Attack%02d"),K)));BaseEnd=Us+(C&&*C?(*C)->GetPlayLength():-1);return true;
 }
 void AdvanceBasic(){
  auto*E=First.Get();auto*P=Player.Get();if(!E||!P||E->ActiveOriginalSkill<902101||E->ActiveOriginalSkill>902103)return;
  auto*C=P->GetCapsuleComponent();auto FP=P->GetActorLocation();FP.Z-=C->GetScaledCapsuleHalfHeight();
  if(E->ActiveOriginalSkill<902103)E->TryRectangleContact(E->Epoch,E->ActiveOriginalSkill*100+1,P,E->GetActorLocation(),E->GetActorForwardVector(),FP,C->GetScaledCapsuleRadius(),true);
  else for(int id:{90210301,90210302,90210303})E->TryCircleContact(E->Epoch,id,P,E->GetActorLocation(),FP,C->GetScaledCapsuleRadius(),true);
  if(BaseEnd>=0&&Us>BaseEnd){E->ReturnToStand();BaseEnd=-1;}
 }
 bool Fact(int32 K){
  auto*E=First.Get();if(!E)return false;
  if(K==6&&E->ActiveOriginalSkill==902105)return E->SupplySourceHelperPredicates(E->Epoch,1<<2,1<<2);
  if(K==7&&E->ActiveOriginalSkill==902106)return E->SupplySourceHelperPredicates(E->Epoch,(1<<5)|(1<<6),0);
  if(K==8&&E->ActiveOriginalSkill==902106){int32 Obs=(1<<5)|(1<<7)|(1<<8);return E->SupplySourceHelperPredicates(E->Epoch,Obs,Obs);}
  return false;
 }
 bool Pose(bool IsTest=false){
  if(StageStarted||!First.IsValid()||First->ActiveOriginalSkill)return false;
  if(!Second.IsValid())Second=Spawn(125,IsTest);auto*E=First.Get();auto*Y=Second.Get();if(!E||!Y)return false;auto*W=World.Get();
  if(!Stage.IsValid()){Stage=NewObject<UGardenerParalysisStage>(E);E->AddInstanceComponent(Stage.Get());Stage->RegisterComponent();if(!Stage->Load())return false;}
  if(Tags.Num()==0)for(int i=0;i<2;i++){auto*T=W->SpawnActor<AActor>();T->Tags.Add(TEXT("SourceNPC92030"));Tags.Add(T);}
  if(Tags.Num()!=2)return false;TMap<FString,AActor*> Slots;int v=0,b=0;for(auto&r:Stage->Def){AActor*A=r.Npc==92210?static_cast<AActor*>(v++==0?E:Y):Tags[b++].Get();Slots.Add(r.Slot,A);}
  if(IsTest){Check(!Stage->Apply(30200014,true,2,0,Slots),TEXT("wrong stage 30200014 does not inherit action"));Check(!Stage->Apply(10170114,false,2,0,Slots),TEXT("unproven upstream section cannot silently give paralysis"));auto Copy=Slots;Copy[TEXT("1#4007")]=E;Check(!Stage->Apply(10170114,true,2,0,Copy),TEXT("duplicate identity rejected before writing either actor"));}
  StageStarted=Stage->Apply(10170114,true,2,0,Slots);return StageStarted;
 }
 void FullTest(){
  if(TestDone)return;TestDone=true;auto* Actual=Player.Get();Check(Actual&&Actual->GetClass()->GetName().Contains(TEXT("BP_NanamiEquipped"))&&Actual->GetMesh()->GetSkeletalMeshAsset()!=nullptr,TEXT("real player controller equipped Nanami mesh"));
  if(!Fresh(true)){Check(false,TEXT("first prepared pawn"));FPlatformMisc::RequestExitWithStatus(false,8);return;}
  auto*G=First.Get();Check(G->NpcId==92210&&G->Body->GetSkeletalMeshAsset()&&G->Clips.Num()==26,TEXT("actual enemy 92210 original imported mesh and all 26 clips"));
  Check(StartCharge()&&G->Buffs.Contains(730008),TEXT("start 902105 gives 730008"));G->StepSourceClock(.75);Check(G->ActiveOriginalSkill==902105&&G->LastHelperState==-1,TEXT("missing CheckAction0 stays unknown, no automatic charge"));int32 Stale=G->Epoch;Check(Fact(6),TEXT("supply source CheckAction(0) on current epoch"));G->StepSourceClock(.04);Check(G->ActiveOriginalSkill==902106&&G->LastSuccessfulHelper==730008&&G->LastSourceCmds==TEXT("105988,105989"),TEXT("raw helper 730008 dispatches charge and time command"));Check(!G->SupplySourceHelperPredicates(Stale,1<<2,1<<2),TEXT("prior attack instance predicates rejected"));Check(!G->SupplySourceHelperPredicates(G->Epoch,1,1),TEXT("cannot spoof actual owner/target facts"));
  G->StepSourceClock(.06);Check(G->ActiveOriginalSkill==902106&&G->LastHelperState==-1,TEXT("unknown angle or wall does not cause guessing"));Check(Fact(7),TEXT("source outside cone AND range supplied"));G->StepSourceClock(.03);Check(G->ActiveOriginalSkill==902107&&G->LastSourceCmds==TEXT("1669,105997,1892"),TEXT("outside branch abort/cast/cleanup then 902107"));
  Fresh(true);G=First.Get();StartCharge();Fact(6);G->StepSourceClock(.04);Check(G->ActiveOriginalSkill==902106,TEXT("second independent charge"));Fact(8);G->StepSourceClock(.04);Check(G->ActiveOriginalSkill==902108&&G->LastSourceCmds==TEXT("1669,106001,1892"),TEXT("confirmed original obstacle predicate casts 902108; no actual raycast claimed"));
  G->StepSourceClock(.31);Check(G->ActiveOriginalSkill==902108&&!G->Behaviors.Contains(730011),TEXT("no stun branch before source frame10"));G->StepSourceClock(.04);G->StepSourceClock(.04);Check(G->ActiveOriginalSkill==902109&&G->LastSuccessfulHelper==730011&&G->LastSourceCmds==TEXT("106008,1892"),TEXT("raw frame10 grants helper and original 106008 dispatches stun"));
  Fresh(true);G=First.Get();StartCharge();G->StepSourceClock(4.12);Check(!G->Behaviors.Contains(730008),TEXT("raw four-second helper expires"));Fact(6);G->StepSourceClock(.03);Check(G->ActiveOriginalSkill==902105&&G->OriginalTreeDispatches==0,TEXT("late CheckAction0 cannot revive expired 730008"));
  Fresh(true);G=First.Get();StartCharge();Fact(6);G->StepSourceClock(.12);G->StepSourceClock(4.9);Check(G->ActiveOriginalSkill==902106,TEXT("4.9 sec does not imply original 5 second stop"));G->StepSourceClock(.15);Check(G->ActiveOriginalSkill==902107&&G->LastSourceCmds==TEXT("1669,105997,1892"),TEXT("after five seconds exits without manufacturing wall/angle data"));
  Fresh(true);Check(Pose(true),TEXT("resolved stage 10170114 phase2 applies to two distinct original 92210"));Check(!Pose(true),TEXT("no repeated forced stage application"));
  for(auto P:{First,Second}){auto*E=P.Get();if(!E){Check(false,TEXT("stage pawn missing"));continue;}auto* Node=E->Body->GetSingleNodeInstance();Check(E->ActiveOriginalSkill==902110&&E->Buffs.Contains(700015)&&Node&&Node->GetCurrentAsset()&&Node->GetCurrentAsset()->GetName()==TEXT("A_Lieonfloor"),TEXT("original 902110/700015 and real A_Lieonfloor"));E->StepSourceClock(1./30+.00001);Check(E->GetLastSourceMissile()==90211006&&E->SourceStates.Num()==4&&E->SourceStates.Contains(11)&&E->SourceStates.Contains(21)&&E->SourceStates.Contains(22)&&E->SourceStates.Contains(1),TEXT("frame1 on both enemies: 90211006 and all four raw states"));}
  Say(FString::Printf(TEXT("FINISH checks=%d failed=%d realPlayer=%s; independent stage role-92030 slots only"),Checks,Fails,*GetNameSafe(Actual)));FPlatformMisc::RequestExitWithStatus(false,Fails?3:0);
 }
 void Command(int K){
  if(K==0){Say(Fresh()?TEXT("reset local fixture only"):TEXT("failed reset"));return;}if(!First.IsValid())return;
  bool ok=K<=3?Basic(K):K==5?StartCharge():K==9?Pose():Fact(K);Say(FString::Printf(TEXT("input=%d applied=%d first=%d stage=%d"),K,ok,First->ActiveOriginalSkill,StageStarted));
 }
 void CaptureWeaponFilm(APlayerController* PC){
  auto* E=First.Get();
  if(Frame==4){
   auto* Camera=World->SpawnActor<ACameraActor>();
   if(!Camera){FPlatformMisc::RequestExitWithStatus(false,4);return;}
   WeaponCamera=Camera;
   const FVector Focus=E->GetActorLocation()+FVector(0,0,83);
   const FVector Offset=E->GetActorForwardVector()*325.+E->GetActorRightVector()*330.+FVector(0,0,87);
   Camera->SetActorLocationAndRotation(Focus+Offset,(-Offset).Rotation());
   Camera->GetCameraComponent()->SetFieldOfView(42.f);
   Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
   PC->bAutoManageActiveCameraTarget=false;PC->SetViewTarget(Camera);
   UE_LOG(LogTemp,Display,TEXT("GD_WEAPON_CAMERA map=%s npc=%d body=%s target=%s floor=%s pos=%s rot=%s hfov=42"),
    *World->GetMapName(),E->NpcId,*GetPathNameSafe(E->Body->GetSkeletalMeshAsset()),*GetNameSafe(Player.Get()),
    *E->GetActorLocation().ToString(),*Camera->GetActorLocation().ToString(),*Camera->GetActorRotation().ToString());
  }
  if(Frame==24){
   Command(1);
   if(E->ActiveOriginalSkill!=902101){FPlatformMisc::RequestExitWithStatus(false,5);return;}
  }
  if(Frame==2||(Frame>=10&&Frame<=71)){
   auto* Instance=E->Body->GetSingleNodeInstance();
   UE_LOG(LogTemp,Display,TEXT("GD_WEAPON_FRAME n=%d npc=%d skill=%d sourceFrame=%d clip=%s pos=%.6f camera=%s"),
    Frame,E->NpcId,E->ActiveOriginalSkill,E->GetLastSourceFrame(),*GetPathNameSafe(Instance?Instance->GetCurrentAsset():nullptr),
    Instance?Instance->GetCurrentTime():-1.f,*GetNameSafe(PC->GetViewTarget()));
   FScreenshotRequest::RequestScreenshot(WeaponFilm/FString::Printf(TEXT("frame%04d.png"),Frame),false,false,false);
  }
  if(Frame==75){UE_LOG(LogTemp,Display,TEXT("GD_WEAPON_FILM_END"));FPlatformMisc::RequestExitWithStatus(false,0);}
  ++Frame;
 }
 void Tick(float Dt){
  if(FParse::Param(FCommandLine::Get(),TEXT("GardenerBranchesTest"))){FullTest();return;}
  if(!Prepared){Prepared=true;FParse::Value(FCommandLine::Get(),TEXT("GardenerBranchFilm="),FilmOut);Recording=!FilmOut.IsEmpty();if(Recording)IFileManager::Get().MakeDirectory(*FilmOut,true);FParse::Value(FCommandLine::Get(),TEXT("GardenerWeaponFilm="),WeaponFilm);
   if(!WeaponFilm.IsEmpty())IFileManager::Get().MakeDirectory(*WeaponFilm,true);
   if(!Fresh())return;}
  auto*PC=World->GetFirstPlayerController();if(!PC||!First.IsValid())return;
  Us+=Dt;AdvanceBasic();if(!WeaponFilm.IsEmpty()){CaptureWeaponFilm(PC);return;}if(Recording){if(Frame==12)Command(5);if(Frame==43)Command(6);if(Frame==71)Command(8);if(Frame==108)Command(0);if(Frame==120)Command(9);
   if(Frame==42)Check(First->ActiveOriginalSkill==902105,TEXT("actual world tick kept unresolved wind-up"));if(Frame==70)Check(First->ActiveOriginalSkill==902106,TEXT("world tick released active charge"));if(Frame==89)Check(First->ActiveOriginalSkill==902109,TEXT("world tick collision-fact route reached stun"));if(Frame==135)Check(First->ActiveOriginalSkill==902110&&Second.IsValid()&&Second->GetLastSourceMissile()==90211006,TEXT("world tick actually reached both stage enemy timelines"));
   FString file=FilmOut/FString::Printf(TEXT("frame%04d.png"),Frame);FScreenshotRequest::RequestScreenshot(file,false,false,false);
   if(Frame>=FilmEnd){Say(FString::Printf(TEXT("FILM_FINISH count=%d checks=%d failed=%d"),Frame,Checks,Fails));FPlatformMisc::RequestExitWithStatus(false,Fails?3:0);}++Frame;
  }else{for(auto X:{TPair<FKey,int>(EKeys::NumPadZero,0),TPair<FKey,int>(EKeys::NumPadOne,1),TPair<FKey,int>(EKeys::NumPadTwo,2),TPair<FKey,int>(EKeys::NumPadThree,3),TPair<FKey,int>(EKeys::NumPadFive,5),TPair<FKey,int>(EKeys::NumPadSix,6),TPair<FKey,int>(EKeys::NumPadSeven,7),TPair<FKey,int>(EKeys::NumPadEight,8),TPair<FKey,int>(EKeys::NumPadNine,9)})if(PC->WasInputKeyJustPressed(X.Key))Command(X.Value);}
  if(First.IsValid()&&LastSkill!=First->ActiveOriginalSkill){LastSkill=First->ActiveOriginalSkill;Say(FString::Printf(TEXT("sourceSkill=%d sourceHelper=%d compiledOriginalOrder=%s"),LastSkill,First->LastSuccessfulHelper,*First->LastSourceCmds));}
 }
};FTrainingSlice Slice;
}
bool GardenerTrainingBranches(UWorld*W,float dt){if(!FParse::Param(FCommandLine::Get(),TEXT("GardenerBehaviorBranches")))return false;
 if(!W||!W->IsGameWorld()||!W->GetMapName().Contains(TEXT("L_NanamiTraining")))return true;
 auto*PC=W->GetFirstPlayerController();auto*P=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;if(!P||!P->GetMesh()||!P->GetMesh()->GetSkeletalMeshAsset())return true;
 if(Slice.World.Get()!=W){Slice=FTrainingSlice();Slice.World=W;Slice.Player=P;}Slice.Tick(dt);return true;
}
