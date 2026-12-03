#include "GardenerPackagePawn.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"
#include "GardenerEvidence.inl"
#include "GardenerGraph.inl"
AGardenerPackagePawn::AGardenerPackagePawn(){
 PrimaryActorTick.bCanEverTick=false;
 Body=CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("OriginalBody"));SetRootComponent(Body);
 SourceOutline = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SourceOutline"));
 SourceOutline->SetupAttachment(Body);
 SourceOutline->SetCollisionEnabled(ECollisionEnabled::NoCollision);
 SourceOutline->SetGenerateOverlapEvents(false);
 SourceOutline->SetCanEverAffectNavigation(false);
 SourceOutline->SetCastShadow(false);
 SourceOutline->SetVisibility(false);
 SourceOutlineMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/GardenerEvidence/SourceRenderer/SK_GardenerStreams.SK_GardenerStreams")));
 SourceOutlineMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/GardenerEvidence/SourceRenderer/M_GardenerSourceOutline.M_GardenerSourceOutline")));
 SourceMesh=TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Enemies/Gardener/Model/SK_Gardener.SK_Gardener")));
 for(const TCHAR* N:GDClips){const FString P=FString::Printf(TEXT("/Game/GardenerEvidence/SourceToolPose/A_%s.A_%s"),N,N);SourceClips.Add(FName(N),TSoftObjectPtr<UAnimSequence>(FSoftObjectPath(P)));}
}
void AGardenerPackagePawn::BeginPlay(){
 Super::BeginPlay();
 Body->SetSkeletalMesh(SourceMesh.LoadSynchronous());
 // The source renderer draws its one submesh twice. Only the outline pass needs
 // the extra vertex streams. The body drives animation, sockets and collision.
 auto* OutlineMesh = SourceOutlineMesh.LoadSynchronous();
 auto* OutlineMaterial = SourceOutlineMaterial.LoadSynchronous();
 if (Body->GetSkeletalMeshAsset() && OutlineMesh && OutlineMaterial)
 {
     SourceOutline->SetSkeletalMesh(OutlineMesh);
     SourceOutline->SetMaterial(0, OutlineMaterial);
     SourceOutline->SetLeaderPoseComponent(Body, true, false);
     SourceOutline->SetVisibility(true);
 }
 else
 {
     UE_LOG(LogTemp, Error, TEXT("Gardener 92210 could not load the source body and outline"));
 }
 for(auto& Pair:SourceClips)if(!Clips.Contains(Pair.Key))if(auto* Seq=Pair.Value.LoadSynchronous())Clips.Add(Pair.Key,Seq);
 UE_LOG(LogTemp, Display, TEXT("GD_GARDENER_WEAPON NPC=%d body=%s outline=%s material=%s leader=%s stand=%s attack01=%s"),
     NpcId, *GetPathNameSafe(Body->GetSkeletalMeshAsset()), *GetPathNameSafe(SourceOutline->GetSkeletalMeshAsset()),
     *GetPathNameSafe(SourceOutline->GetMaterial(0)), *GetNameSafe(SourceOutline->LeaderPoseComponent.Get()),
     *GetPathNameSafe(Clips.FindRef(TEXT("Stand2"))), *GetPathNameSafe(Clips.FindRef(TEXT("Attack01"))));
 RunSourceSpawnBehavior();ReturnToStand();
}
void AGardenerPackagePawn::RunSourceSpawnBehavior(){SourceBoard2.Empty();const bool ok=GDFromGraph(SourceBoard2,SourceBehaviorCount,SourceNodeCount);UE_LOG(LogTemp,Display,TEXT("GD_BOOT NPC=92210 behavior=922100 root=291547 roots=%d nodes=%d sourceInit=%d"),SourceBehaviorCount,SourceNodeCount,ok);}
void AGardenerPackagePawn::ReturnToStand(){++DispatchSerial;ActiveOriginalSkill=0;LastFrame=-1;LastMissile=0;EmittedMissiles.Reset();if(auto A=Clips.Find(FName(TEXT("Stand2"))))Body->PlayAnimation(*A,true);}
bool AGardenerPackagePawn::BeginConfirmedSkill(int32 SkillId){for(const auto& S:GDSkills){if(S.Id!=SkillId)continue;auto A=Clips.Find(FName(S.Clip));if(!A||!*A)return false;++DispatchSerial;EmittedMissiles.Reset();ActiveOriginalSkill=SkillId;LastFrame=-1;LastMissile=0;Body->PlayAnimation(*A,false);AdvanceSourceFrame(0);return true;}return false;}
void AGardenerPackagePawn::AdvanceSourceFrame(int32 F){if(!ActiveOriginalSkill||F<=LastFrame)return;const int32 Serial=DispatchSerial;for(const auto& E:GDCues){if(E.Id!=ActiveOriginalSkill||E.Frame<=LastFrame||E.Frame>F)continue;FString K(E.Key);TArray<FString> Parts;K.ParseIntoArray(Parts,TEXT("|"),false);if(Parts.Num()>2&&Parts[1]==TEXT("Cast"))for(int i=2;i<Parts.Num();++i){if(Parts[i].IsNumeric()){LastMissile=FCString::Atoi(*Parts[i]);EmittedMissiles.Add(LastMissile);}}OnOriginalCue.Broadcast(E.Id,E.Frame,E.Key);if(Serial!=DispatchSerial)return;}LastFrame=F;}
bool AGardenerPackagePawn::DispatchConfirmedContact(int32 M,AActor* HitActor){if(!IsValid(HitActor)||HitActor==this||!EmittedMissiles.Contains(M))return false;for(const auto& H:GDHits){if(H.Missile!=M||!H.State)continue;OnConfirmedContact.Broadcast(ActiveOriginalSkill,M,H.State,H.Type,HitActor);return true;}return false;}
