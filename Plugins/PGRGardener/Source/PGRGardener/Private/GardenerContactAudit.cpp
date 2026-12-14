#include "GardenerContactAudit.h"
#include "GardenerContactVFX.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "AssetCompilingManager.h"
#include "RenderingThread.h"
bool GardenerContactAuditTick(UWorld*W){
#if !UE_BUILD_SHIPPING
 static FString Out;static bool Init=false,Flag=false;if(!Init){Flag=FParse::Value(FCommandLine::Get(),TEXT("GardenerHitFxAudit="),Out);Init=true;}
 if(!Flag)return false;if(!W||!W->IsGameWorld())return true;auto*PC=W->GetFirstPlayerController();if(!PC)return true;
 static TMap<int,AGardenerContactReplay*> Pool;static int Warm=0;static ACameraActor* Cam=nullptr;static AGardenerContactReplay* Fx=nullptr;static int phase=-1,num=0,old=-1;
 struct FProbe{int Skill,Vi,Fr;};
 static TArray<FProbe> Cases;
 if(!Cam){
 IFileManager::Get().MakeDirectory(*Out,true);
 for(auto S:{902101,902102,902103,902104,902106,-1827111596})for(int V=264;V<=270;V++)for(int F:{0,1,3,6,9,12,18,24,33})Cases.Add({S,V,F});
 auto*Sky=W->SpawnActor<AStaticMeshActor>();auto*Sc=Sky->GetStaticMeshComponent();Sc->SetMobility(EComponentMobility::Movable);Sc->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere")));Sc->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/GardenerEvidence/SourceHitFx/M_HitFx_Background.M_HitFx_Background")));Sky->SetActorScale3D(FVector(100));Sc->SetCastShadow(false);Sc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 GEngine->DisplayGamma=1;Cam=W->SpawnActor<ACameraActor>();PC->bAutoManageActiveCameraTarget=false;PC->SetViewTarget(Cam);auto*c=Cam->GetCameraComponent();c->SetProjectionMode(ECameraProjectionMode::Perspective);c->SetAspectRatio(384.f/216.f);c->SetConstraintAspectRatio(false);c->bOverrideAspectRatioAxisConstraint=true;c->SetAspectRatioAxisConstraint(EAspectRatioAxisConstraint::AspectRatio_MaintainXFOV);auto&pp=c->PostProcessSettings;pp.bOverride_AutoExposureMinBrightness=pp.bOverride_AutoExposureMaxBrightness=pp.bOverride_AutoExposureBias=true;pp.AutoExposureMinBrightness=pp.AutoExposureMaxBrightness=pp.AutoExposureBias=0;pp.bOverride_BloomIntensity=pp.bOverride_VignetteIntensity=true;pp.BloomIntensity=pp.VignetteIntensity=0;
 }
 if(Pool.IsEmpty()){for(int Id:{902101,902102,902103,902104,902106,-1827111596}){auto* P=W->SpawnActor<AGardenerContactReplay>();P->bManual=true;if(!P->Open(Id)){FPlatformMisc::RequestExitWithStatus(false,8);return true;}Pool.Add(Id,P);} UE_LOG(LogTemp,Display,TEXT("GD_POOL_AUDIT assets=%d"),Pool.Num());
#if WITH_EDITOR
 UMaterialInterface::SubmitRemainingJobsForWorld(W);FAssetCompilingManager::Get().FinishAllCompilation();FlushRenderingCommands();
#endif
 }
 if(Warm<75){FVector off(-1,0,0);Cam->SetActorLocationAndRotation(off*400,(-off).Rotation());for(auto& K:Pool)K.Value->SetActiveSample(Warm<65?3:0,off);++Warm;return true;}
 if(num>=Cases.Num()){UE_LOG(LogTemp,Display,TEXT("GD_HITFX_AUDIT_FINISH cases=%d"),num);FPlatformMisc::RequestExitWithStatus(false,0);return true;}
 const auto&Q=Cases[num];const float Y[]={7.5,37,172.5,302,95,220,0},P[]={7.5,-11,28,51,12,44,0},R[]={4,4,4,4,7,3.2f,4},A[]={48,48,48,48,57,43,48};
 int vi=Q.Vi-264;double yaw=FMath::DegreesToRadians(Y[vi]),pitch=FMath::DegreesToRadians(P[vi]);
 const FVector To(-FMath::Cos(yaw)*FMath::Cos(pitch),FMath::Sin(yaw)*FMath::Cos(pitch),FMath::Sin(pitch));
 if(phase<0){if(Q.Skill!=old){if(Fx)Fx->SetActiveSample(0,To);Fx=Pool.FindChecked(Q.Skill);old=Q.Skill;}
 Cam->SetActorLocationAndRotation(To*R[vi]*100.,(-To).Rotation());Cam->GetCameraComponent()->SetFieldOfView(FMath::RadiansToDegrees(2*FMath::Atan(FMath::Tan(FMath::DegreesToRadians(A[vi]*.5))*384./216.)));Fx->SetActiveSample(Q.Fr,To);phase=0;}
 ++phase;if(phase==(num==0?35:4)){FString File=Out/FString::Printf(TEXT("s%d-v%d-f%03d.png"),Q.Skill,Q.Vi,Q.Fr);FScreenshotRequest::RequestScreenshot(File,false,false,false);}
 if(phase>=(num==0?37:6)){num++;phase=-1;} return true;
#else
 return false;
#endif
}
