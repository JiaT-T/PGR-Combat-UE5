#include "GardenerTrainingWaves.h"
#include "GardenerTrainingBranches.h"
#include "Modules/ModuleManager.h"
#include "GardenerChargePawn.h"
#include "GardenerContactVFX.h"
#include "GardenerContactAudit.h"
#include "GardenerSocketAudit.h"
#include "UnrealClient.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "InputCoreTypes.h"
class FGardenerMod:public IModuleInterface{
 FDelegateHandle Handle;
 TWeakObjectPtr<AGardenerChargePawn> Trial;TWeakObjectPtr<UWorld> OldWorld; int32 Step=0,Checks=0,Fail=0; float Elapsed=0,UntilIdle=0,SkillStarted=0;bool Smoke=false;int MovieFrame=-1;FString MovieDir;
 void Log(UWorld* W,const FString& S){UE_LOG(LogTemp,Display,TEXT("GD_TRAINING %s"),*S);if(!Smoke&&GEngine)GEngine->AddOnScreenDebugMessage(-1,4,FColor::Yellow,S);}
 void Test(UWorld*W,bool B,const TCHAR* N){++Checks;if(!B)++Fail;Log(W,FString::Printf(TEXT("%s %s"),B?TEXT("PASS"):TEXT("FAIL"),N));}
 void OnTick(UWorld*W,ELevelTick,float Dt){
  if (!W || !W->IsGameWorld()) return;
  static const bool MissingTrainingData = [](){
   FString Audit;
   return !FParse::Value(FCommandLine::Get(), TEXT("GardenerHitFxAudit="), Audit)
      && (!FPaths::FileExists(FPaths::ProjectPluginsDir()/TEXT("PGRGardener/Resources/Charge.json"))
          || !FPackageName::DoesPackageExist(TEXT("/Game/Enemies/Gardener/Model/SK_Gardener")));
  }();
  if (MissingTrainingData)
  {
   UE_LOG(LogTemp, Warning, TEXT("GD_TRAINING_DISABLED missing local Gardener mesh or Charge.json; see docs/integration/gardener.md"));
   FWorldDelegates::OnWorldPostActorTick.Remove(Handle);
   Handle.Reset();
   if (Smoke || FParse::Param(FCommandLine::Get(),TEXT("GardenerBranchesTest")) || FParse::Param(FCommandLine::Get(),TEXT("GardenerStagesTest")))
    FPlatformMisc::RequestExitWithStatus(false, 8);
   return;
  }
  if(GardenerTrainingBranches(W,Dt))return;if(GardenerTrainingWaves(W,Dt))return;if(GardenerContactAuditTick(W))return;
  if(!W||!W->IsGameWorld()||!W->GetMapName().Contains("L_NanamiTraining"))return;auto PC=W->GetFirstPlayerController();if(!PC)return;auto* Player=Cast<ACharacter>(PC->GetPawn());if(!Player||!Player->GetMesh()||!Player->GetMesh()->GetSkeletalMeshAsset())return;
  if(OldWorld.Get()!=W){OldWorld=W;Trial.Reset();Step=0;Checks=0;Fail=0;Elapsed=0;UntilIdle=0;}
  if(!Trial.IsValid()){FVector Fwd=Player->GetActorForwardVector();Fwd.Z=0;Fwd.Normalize();auto Foot=Player->GetActorLocation();Foot.Z-=Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();FVector Pos=Foot+Fwd*145.;
   FActorSpawnParameters SP;SP.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;auto* G=W->SpawnActor<AGardenerChargePawn>(AGardenerChargePawn::StaticClass(),Pos,(-Fwd).Rotation(),SP);if(!G)return;Trial=G;FString SocketAudit;if(FParse::Value(FCommandLine::Get(),TEXT("GardenerSocketAudit="),SocketAudit)){GardenerAuditOriginalSocket(G,SocketAudit);return;}if(FParse::Param(FCommandLine::Get(),TEXT("GardenerOriginalContactVFX"))){auto* Relay=NewObject<UGardenerHitFxRelay>(G);G->AddInstanceComponent(Relay);Relay->RegisterComponent();Relay->Watch(G);Log(W,TEXT("original source contact VFX relay armed; candidate casts do not emit a hit effect"));}G->bAdvanceFromWorldTick=true;Log(W,FString::Printf(TEXT("spawn actual player=%s mesh=%s gardener=%s map=%s"),*Player->GetClass()->GetName(),*Player->GetMesh()->GetSkeletalMeshAsset()->GetName(),*GetNameSafe(G->Body->GetSkeletalMeshAsset()),*W->GetMapName()));
   return;}
  auto* E=Trial.Get();Elapsed+=Dt;if(!MovieDir.IsEmpty()){MovieFrame++;
   if (FParse::Param(FCommandLine::Get(), TEXT("GardenerWeaponCloseup"))) {
    if (MovieFrame == 1) {
     const FVector Target = E->GetActorLocation() + FVector(0, 0, 83);
     const FVector Offset = E->GetActorForwardVector() * 325 + E->GetActorRightVector() * 330 + FVector(0, 0, 87);
     auto* Camera = W->SpawnActor<ACameraActor>(Target + Offset, (-Offset).Rotation());
     if (!Camera) { FPlatformMisc::RequestExitWithStatus(false, 4); return; }
     Camera->GetCameraComponent()->SetFieldOfView(42);
     Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
     PC->bAutoManageActiveCameraTarget = false;
     PC->SetViewTarget(Camera);
     UE_LOG(LogTemp, Display, TEXT("GD_BASIC_CAMERA target=%s pos=%s rot=%s HFOV=42"), *Target.ToString(), *Camera->GetActorLocation().ToString(), *Camera->GetActorRotation().ToString());
    }
    auto* Node = E->Body->GetSingleNodeInstance();
    UE_LOG(LogTemp, Display, TEXT("GD_BASIC_POSE frame=%d npc=%d clip=%s time=%.6f shaft=%s disk=%s"), MovieFrame, E->NpcId,
     *GetPathNameSafe(Node ? Node->GetCurrentAsset() : nullptr), Node ? Node->GetCurrentTime() : -1.f,
     *E->Body->GetSocketTransform(TEXT("Bip001Prop2"), RTS_Component).GetLocation().ToString(),
     *E->Body->GetSocketTransform(TEXT("Chilun"), RTS_Component).GetLocation().ToString());
   }
   const auto File=MovieDir/FString::Printf(TEXT("frame%04d.png"),MovieFrame);FScreenshotRequest::RequestScreenshot(File,false,false,false);UE_LOG(LogTemp,Display,TEXT("GD_HITFX_MOVIE frame=%d t=%.6f step=%d skill=%d source=%d"),MovieFrame,Elapsed,Step,E->ActiveOriginalSkill,E->GetLastSourceFrame());}
 if(E->ActiveOriginalSkill==902101||E->ActiveOriginalSkill==902102){auto Foot=Player->GetActorLocation();auto C=Player->GetCapsuleComponent();Foot.Z-=C->GetScaledCapsuleHalfHeight();int M=E->ActiveOriginalSkill*100+1;E->TryRectangleContact(E->Epoch,M,Player,E->GetActorLocation(),E->GetActorForwardVector(),Foot,C->GetScaledCapsuleRadius(),true);}
 if(E->ActiveOriginalSkill==902103){FVector Foot=Player->GetActorLocation();Foot.Z-=Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();float R=Player->GetCapsuleComponent()->GetScaledCapsuleRadius();for(auto M:{90210301,90210302,90210303})E->TryCircleContact(E->Epoch,M,Player,E->GetActorLocation(),Foot,R,true);}if(UntilIdle>0&&Elapsed>=UntilIdle){E->ReturnToStand();UntilIdle=0;}
  int Key=0;int testSlot=Step/2+1;
  if(Smoke){
   if(Step>=6){if(auto* Relay=E->FindComponentByClass<UGardenerHitFxRelay>()){Test(W,Relay->Accepted==5&&Relay->Rejected==0,TEXT("actual HitCase recipient receives 1+1+3 source visual impacts")); if(FParse::Param(FCommandLine::Get(),TEXT("GardenerOriginalWarning"))){Test(W,Relay->Warnings==3&&Relay->WarningRejected==0,TEXT("classic 902101/2/3 warning produced by attacker at 14/11/10 only"));}
     if (!FParse::Param(FCommandLine::Get(), TEXT("GardenerTrainingCombined")))
     {
      const auto Spawned = Relay->Pool;
      E->Destroy();
      Test(W, !Spawned.IsEmpty() && !Spawned.ContainsByPredicate([](const auto& Fx){ return IsValid(Fx); }),
        TEXT("training reset destroys all pooled contact and warning actors"));
     }
    }
    Log(W,FString::Printf(TEXT("FINISH checks=%d failed=%d"),Checks,Fail));if(!FParse::Param(FCommandLine::Get(),TEXT("GardenerTrainingCombined"))||Fail)FPlatformMisc::RequestExitWithStatus(false,Fail?3:0);Smoke=false;return;}
   if(Step%2==0&&Elapsed>=0.3f&&UntilIdle==0)Key=testSlot;
   if(Step%2==1&&Elapsed-SkillStarted>((!MovieDir.IsEmpty()&&testSlot==3)?2.0:1.35)){int Ms[]={90210101,90210201,90210303};Test(W,E->GetLastSourceMissile()==Ms[testSlot-1],TEXT("original cast from advancing game clock"));TArray<int32> Expected{801060,902114};if(testSlot>=2)Expected.Append(TArray<int32>{801060,902115});if(testSlot==3)Expected.Append(TArray<int32>{801025,902116,801025,902116,801035,902116});Test(W,E->TargetOps==Expected,TEXT("actual opposing Nanami: correct original complete hit/spell sequence; no fabricated HP"));Step++;}
  }else{if(PC->WasInputKeyJustPressed(EKeys::NumPadOne))Key=1;if(PC->WasInputKeyJustPressed(EKeys::NumPadTwo))Key=2;if(PC->WasInputKeyJustPressed(EKeys::NumPadThree))Key=3;}
  if(!Key)return;
  double Dist=FVector::Dist2D(Player->GetActorLocation(),E->GetActorLocation())/100.;bool ok=E->TrySourceBaseSlot(Key,Dist,Player,UntilIdle==0);Log(W,FString::Printf(TEXT("lab input candidate=%d distance=%.3fm accepted=%d source=%d"),Key,Dist,ok,E->ActiveOriginalSkill));
  if(ok){FName ClipName=*FString::Printf(TEXT("Attack%02d"),Key);auto C=E->Clips.Find(ClipName);UntilIdle=Elapsed+(C&&*C?(*C)->GetPlayLength():2.4f);SkillStarted=Elapsed;}
  if(Smoke){Test(W,ok&&E->ActiveOriginalSkill==902100+Key,TEXT("training target actual playable Nanami + source gate chosen"));if(!ok){FPlatformMisc::RequestExitWithStatus(false,5);return;}Step++;}
 }
public:
 void StartupModule()override{if(FParse::Value(FCommandLine::Get(),TEXT("GardenerHitFxMovie="),MovieDir)){IFileManager::Get().MakeDirectory(*MovieDir,true);}Smoke=FParse::Param(FCommandLine::Get(),TEXT("GardenerTrainingSmoke"));FString AuditArg;if(FParse::Value(FCommandLine::Get(),TEXT("GardenerHitFxAudit="),AuditArg)||Smoke||FParse::Param(FCommandLine::Get(),TEXT("GardenerSourceWaves"))||FParse::Param(FCommandLine::Get(),TEXT("GardenerBehaviorBranches"))||FParse::Param(FCommandLine::Get(),TEXT("GardenerTrainingTrial")))Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FGardenerMod::OnTick);}
 void ShutdownModule()override{if(Handle.IsValid())FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
};
IMPLEMENT_MODULE(FGardenerMod,PGRGardener)
