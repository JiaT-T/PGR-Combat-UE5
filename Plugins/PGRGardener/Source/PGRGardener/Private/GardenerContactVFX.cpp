#include "GardenerContactVFX.h"
#include "GardenerChargePawn.h"
#include "ProceduralMeshComponent.h"
#include "AssetCompilingManager.h"
#include "RenderingThread.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Engine/World.h"

struct FGDVert{FVector2D UV;FColor Color;};
struct FGDTopo{TArray<FGDVert> V;TArray<int32>I;};
struct FGDPacket{int32 T;TArray<FVector3f> P;};
struct FGDLayerFrame{TArray<FGDTopo> T;TArray<FGDPacket>P;TArray<uint16> Views;};
struct FGardenerHitBank{int32 FPS=0,F=0,N=0;TArray<int32> Mat,Max,Trail;TArray<FBox> Bounds;TArray<FGDLayerFrame>L;};
namespace {
struct FRd{const TArray<uint8>&B;int At=0;bool Err=false;template<typename T>T R(){T V{};if(At> B.Num()-(int)sizeof(T)){Err=true;return V;}FMemory::Memcpy(&V,B.GetData()+At,sizeof(T));At+=sizeof(T);return V;}int C(int Max){int n=R<int>();if(n<0||n>Max){Err=true;return 0;}return n;}};
TMap<int32,TSharedPtr<FGardenerHitBank>> Cache;
TSharedPtr<FGardenerHitBank> GetBank(int32 Id){
 if(auto*Old=Cache.Find(Id))return *Old;
 auto Plugin=IPluginManager::Get().FindPlugin(TEXT("PGRGardener"));if(!Plugin)return {};
 TArray<uint8>B;auto Path=Plugin->GetBaseDir()/TEXT("Resources/HitFx")/FString::Printf(TEXT("%d.gdfx"),Id);
 if(!FFileHelper::LoadFileToArray(B,*Path)||B.Num()<12)return {};
 FRd Head{B};if(Head.R<int>()!=0x33435a47)return {};int Sz=Head.C(100*1024*1024);if(Head.R<int>()!=1||Sz<32)return {};
 TArray<uint8>Raw;Raw.SetNumUninitialized(Sz);if(!FCompression::UncompressMemory(NAME_Zlib,Raw.GetData(),Sz,B.GetData()+12,B.Num()-12))return {};
 FRd R{Raw};if(R.R<int>()!=0x33414750||R.R<int>()!=1||R.R<int>()!=Id)return {};
 auto K=MakeShared<FGardenerHitBank>();K->FPS=R.R<int>();K->F=R.C(150);if(K->FPS!=60||K->F<2||R.R<int>()!=24||R.R<int>()!=11)return {};K->N=R.C(16);if(!K->N)return {};
 for(int l=0;l<K->N;l++){R.R<int>();K->Trail.Add(R.C(1));K->Mat.Add(R.C(Id==-1827111596?3:5));K->Max.Add(0);K->Bounds.Add(FBox(ForceInit));}
 K->L.SetNum(K->N*K->F);
 for(int j=0;j<K->L.Num();j++){
  auto& L=K->L[j];int nt=R.C(264);if(!nt)continue;L.T.SetNum(nt);
  for(auto& T:L.T){int nv=R.C(4096),ni=R.C(24576);if(ni%3||R.Err)return {};K->Max[j%K->N]=FMath::Max(ni,K->Max[j%K->N]);T.V.SetNum(nv);
   for(auto& V:T.V){auto u=R.R<float>(),v=R.R<float>();uint8 rr=R.R<uint8>(),gg=R.R<uint8>(),bb=R.R<uint8>(),aa=R.R<uint8>();V.UV=FVector2D(u,1.-v);V.Color=FColor(rr,gg,bb,aa);}
   T.I.SetNum(ni);for(auto& i:T.I){i=R.R<int>();if(i<0||i>=nv)return {};}
  }
  int np=R.C(264);if(!np)return {};L.P.SetNum(np);
  for(auto&P:L.P){P.T=R.R<int>();if(!L.T.IsValidIndex(P.T))return {};P.P.SetNum(L.T[P.T].V.Num());for(auto&v:P.P){auto x=R.R<float>(),y=R.R<float>(),z=R.R<float>();v=FVector3f(z*100,x*100,y*100);K->Bounds[j%K->N]+=FVector(v);}}
  L.Views.SetNum(264);for(auto& v:L.Views){v=R.R<uint16>();if(!L.P.IsValidIndex(v))return {};}
 }
 if(R.Err||R.At!=Raw.Num())return {};
 UE_LOG(LogTemp,Display,TEXT("GD_HITFX_BANK skill=%d fps=%d sourceFrames=%d sections=%d bytes=%d angles=264"),Id,K->FPS,K->F,K->N,B.Num());
 Cache.Add(Id,K);return K;
}
bool Row(int S,int M,int St,int Ty){
 if(S==902101)return M==90210101&&St==902101011&&Ty==5;
 if(S==902102)return M==90210201&&St==902102011&&Ty==5;
 if(S==902103)return M>=90210301&&M<=90210303&&St==M*10+1&&Ty==2;
 if(S==902104)return M==90210401&&St==902104011&&Ty==6;
 return S==902106&&M==90210601&&St==902106011&&Ty==3;
}
}
FBoxSphereBounds UGardenerSourceFxMesh::CalcBounds(const FTransform& T) const {return SourceBound.IsValid? FBoxSphereBounds(SourceBound.ExpandBy(1.)).TransformBy(T):Super::CalcBounds(T);}
AGardenerContactReplay::AGardenerContactReplay(){PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickGroup=TG_PostUpdateWork;SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("HitOrigin")));}
int32 AGardenerContactReplay::Frames()const{return Bank?Bank->F:0;}
bool AGardenerContactReplay::Open(int Skill){
 CurrentSkill=Skill;Bank=GetBank(Skill);if(!Bank)return false;
 for(int i=0;i<(Skill==-1827111596?4:6);i++){const FString S=(Skill==-1827111596 ? FString::Printf(TEXT("/Game/GardenerEvidence/SourceWarning/M_Warning_%02d.M_Warning_%02d"),i,i) : FString::Printf(TEXT("/Game/GardenerEvidence/SourceHitFx/M_HitFx_%02d.M_HitFx_%02d"),i,i));NativeMats.Add(LoadObject<UMaterialInterface>(nullptr,*S));if(!NativeMats.Last())return false;}
 for(int l=0;l<Bank->N;l++){auto*C=NewObject<UGardenerSourceFxMesh>(this);C->SourceBound=Bank->Bounds[l];C->SetupAttachment(GetRootComponent());C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetCastShadow(false);C->bUseAsOccluder=false;C->SetGenerateOverlapEvents(false);C->SetMaterial(0,NativeMats[Bank->Mat[l]]);AddInstanceComponent(C);C->RegisterComponent();SourceFXLayers.Add(C);int n=Bank->Max[l];if(!n)continue;
 TArray<FVector>V;V.Init(FVector::ZeroVector,n);TArray<int32>I;TArray<FVector2D>U;U.Init(FVector2D::ZeroVector,n);TArray<FColor>Col;Col.Init(FColor(0,0,0,0),n);for(int k=0;k<n;k++)I.Add(k);C->CreateMeshSection(0,V,I,{},U,Col,{},false);}
 Age=0.;return true;
}
void AGardenerContactReplay::SetActiveSample(int32 Fr,const FVector& SourceToCamera){
 SubmittedTriangles=0;if(!Bank)return;FVector D=GetActorQuat().UnrotateVector(SourceToCamera.GetSafeNormal());float Yaw=FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(D.Y,-D.X))+360.,360.)/15.,El=FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(D.Z,-1.,1.)))/15.+5.,0.,10.);
 int x=FMath::FloorToInt(Yaw)%24,y=FMath::FloorToInt(El);float tx=Yaw-FMath::FloorToInt(Yaw),ty=El-y;
 int v[4]={y*24+x,y*24+(x+1)%24,FMath::Min(10,y+1)*24+x,FMath::Min(10,y+1)*24+(x+1)%24};float w[4]={(1-tx)*(1-ty),tx*(1-ty),(1-tx)*ty,tx*ty};int q=0;for(int a=1;a<4;a++)if(w[a]>w[q])q=a;
 for(int l=0;l<Bank->N;l++){int n=Bank->Max[l];if(!n)continue;auto&L=Bank->L[FMath::Clamp(Fr,0,Bank->F-1)*Bank->N+l];TArray<FVector>P;P.Init(FVector::ZeroVector,n);TArray<FVector2D>U;U.Init(FVector2D::ZeroVector,n);TArray<FColor>C;C.Init(FColor(0,0,0,0),n);
  if(L.Views.Num()){const auto&Best=L.P[L.Views[v[q]]];const auto&T=L.T[Best.T];bool same=true;for(int a=0;a<4;a++)if(w[a]>1e-6&&L.P[L.Views[v[a]]].T!=Best.T){const auto& Ne=L.T[L.P[L.Views[v[a]]].T];if(!Bank->Trail[l]||Ne.I!=T.I||Ne.V.Num()!=T.V.Num()){same=false;break;}for(int h=0;h<Ne.V.Num();h++)if(Ne.V[h].Color!=T.V[h].Color||!Ne.V[h].UV.Equals(T.V[h].UV,1.e-4)){same=false;break;}}
   for(int i=0;i<T.I.Num();i++){int j=T.I[i];FVector3f pos=Best.P[j];if(same){pos=FVector3f::ZeroVector;for(int a=0;a<4;a++)if(w[a]>1e-6)pos+=L.P[L.Views[v[a]]].P[j]*w[a];}P[i]=FVector(pos);U[i]=T.V[j].UV;C[i]=T.V[j].Color;}SubmittedTriangles+=T.I.Num()/3;
  }SourceFXLayers[l]->UpdateMeshSection(0,P,{},U,C,{});
 }
}
void AGardenerContactReplay::Trigger(const FVector&At,const FQuat&Q){SetActorLocationAndRotation(At,Q);Age=0;bRunning=true;}
void AGardenerContactReplay::Tick(float dt){Super::Tick(dt);if(bManual||!Bank||!bRunning)return;int f=FMath::FloorToInt(60*Age+1e-4);auto*PC=GetWorld()->GetFirstPlayerController();if(!PC||!PC->PlayerCameraManager)return;
 FVector Dir=PC->PlayerCameraManager->GetCameraLocation()-GetActorLocation();if(f>=Bank->F){UE_LOG(LogTemp,Display,TEXT("GD_HITFX_END skill=%d sourceFrames=%d"),CurrentSkill,Bank->F);if(bPooled){SetActiveSample(Bank->F-1,Dir);bRunning=false;}else{Destroy();}return;}SetActiveSample(f,Dir);if(f>=1&&f<=3)UE_LOG(LogTemp,Display,TEXT("GD_HITFX_DRAW skill=%d frame=%d triangles=%d"),CurrentSkill,f,SubmittedTriangles);Age+=dt;}
void UGardenerHitFxRelay::EndPlay(const EEndPlayReason::Type Reason)
{
 // Owner is not a lifetime binding for spawned actors. A reset can happen mid-effect.
 for (auto& Fx : Pool)
 {
  if (IsValid(Fx)) Fx->Destroy();
 }
 Pool.Reset();
 Super::EndPlay(Reason);
}
void UGardenerHitFxRelay::Watch(AGardenerChargePawn* S, bool bUseBoundProjectiles){
 bBoundProjectiles = bUseBoundProjectiles;
 if(!S)return;S->OnConfirmedContact.AddDynamic(this,&UGardenerHitFxRelay::OnOriginalHit);FActorSpawnParameters SP;SP.Owner=S;SP.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 TArray<int32>Ids{902101,902102,902103,902103,902103,902104,902106};if(bBoundProjectiles || FParse::Param(FCommandLine::Get(),TEXT("GardenerOriginalWarning"))){Ids.Add(-1827111596);S->OnOriginalCue.AddDynamic(this,&UGardenerHitFxRelay::OnSourceWarning);}
 for(int id:Ids){auto*Fx=GetWorld()->SpawnActor<AGardenerContactReplay>(AGardenerContactReplay::StaticClass(),S->GetActorLocation(),FRotator::ZeroRotator,SP);if(Fx&&Fx->Open(id)){Fx->bPooled=true;Fx->bRunning=false;Pool.Add(Fx);}else if(Fx)Fx->Destroy();}
#if WITH_EDITOR
 if(FApp::CanEverRender()){UMaterialInterface::SubmitRemainingJobsForWorld(GetWorld());FAssetCompilingManager::Get().FinishAllCompilation();FlushRenderingCommands();}
#endif
 UE_LOG(LogTemp,Display,TEXT("GD_HITFX_READY pooled=%d"),Pool.Num());
}
void UGardenerHitFxRelay::OnOriginalHit(int32 S,int32 M,int32 St,int32 Type,AActor*T){
 // 90210401 is bound to its launcher with no local yaw. Free projectiles still
 // require an explicit orientation and never infer it from the victim.
 TOptional<FQuat> Direction;
 if (bBoundProjectiles && M == 90210401 && GetOwner()) Direction = GetOwner()->GetActorQuat();
 Present(S, M, St, Type, T, Direction);
}
bool UGardenerHitFxRelay::Present(int32 S,int32 M,int32 St,int32 Type,AActor*T,const TOptional<FQuat>& Rot){
 auto Reject=[&](const TCHAR* Why){Rejected++;UE_LOG(LogTemp,Display,TEXT("GD_HITFX_REJECT skill=%d missile=%d why=%s"),S,M,Why);return false;};
 if(!Row(S,M,St,Type))return Reject(TEXT("source_tuple"));auto*Victim=Cast<ACharacter>(T);if(!Victim||Victim==GetOwner())return Reject(TEXT("recipient"));
 auto*Sk=Victim->GetMesh();if(!Sk||Sk->GetBoneIndex(TEXT("HitCase"))==INDEX_NONE||Sk->GetParentBone(TEXT("HitCase"))!=TEXT("Bip001Spine2"))return Reject(TEXT("missing_target_original_anchor"));
 if(S==902104&&!Rot.IsSet())return Reject(TEXT("source_explicit_projectile_orientation_required"));const auto At=Sk->GetSocketLocation(TEXT("HitCase"));FActorSpawnParameters SP;SP.Owner=GetOwner();SP.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 AGardenerContactReplay* Fx=nullptr;for(auto& It:Pool)if(It&&It->GetReplaySkill()==S&&!It->bRunning){Fx=It;break;}
 if(!Fx){Fx=GetWorld()->SpawnActor<AGardenerContactReplay>(AGardenerContactReplay::StaticClass(),At,FRotator::ZeroRotator,SP);if(!Fx||!Fx->Open(S)){if(Fx)Fx->Destroy();return Reject(TEXT("missing_original_asset"));}Fx->bPooled=true;Pool.Add(Fx);}
 Fx->Trigger(At,S==902104?Rot.GetValue():FQuat::Identity);FVector2D Pixel(-1,-1);if(auto*PC=GetWorld()->GetFirstPlayerController())PC->ProjectWorldLocationToScreen(At,Pixel);UE_LOG(LogTemp,Display,TEXT("GD_HITFX_SCREEN skill=%d pixel=%.3f,%.3f"),S,Pixel.X,Pixel.Y);
 ++Accepted;UE_LOG(LogTemp,Display,TEXT("GD_HITFX_PRESENT skill=%d missile=%d target=%s bone=%d pos=%s scale=%s type=%d"),S,M,*GetNameSafe(T),Sk->GetBoneIndex(TEXT("HitCase")),*At.ToString(),*Fx->GetActorScale3D().ToString(),Type);return true;
}
void UGardenerHitFxRelay::OnSourceWarning(int32 S,int32 F,FString Raw){
 if(!Raw.Contains(TEXT("|Effect|FxYubei02|")))return;
 const int32 Frames[]={14,11,10,4,8};const int32 I=S-902101;
 auto* E=Cast<AGardenerChargePawn>(GetOwner());auto* M=E?E->Body.Get():nullptr;
 if(I<0||I>=5||Frames[I]!=F||Raw!=FString::Printf(TEXT("%d|Effect|FxYubei02|HitCase|1|||||||"),F)||!M||E->NpcId!=92210||E->ActiveOriginalSkill!=S||M->GetBoneIndex(TEXT("Bip001Spine"))<0){++WarningRejected;UE_LOG(LogTemp,Warning,TEXT("GD_WARNING_REJECT skill=%d f=%d why=source_anchor_or_cue"),S,F);return;}
 AGardenerContactReplay* Fx=nullptr;for(auto& P:Pool)if(P&&P->GetReplaySkill()==-1827111596&&!P->bRunning){Fx=P;break;}
 if(!Fx){++WarningRejected;UE_LOG(LogTemp,Warning,TEXT("GD_WARNING_REJECT skill=%d f=%d why=not_ready"),S,F);return;}
 const FName Src(TEXT("HitCase"));const FTransform Parent=M->GetSocketTransform(TEXT("Bip001Spine"),RTS_World);const FVector Local(-0.255982363589,-0.047096777799,0.000015403303);
 const FVector At=M->DoesSocketExist(Src)?M->GetSocketLocation(Src):Parent.TransformPosition(Local);
 Fx->Trigger(At,FQuat::Identity);++Warnings;FVector2D Pixel(-1,-1);if(auto*PC=GetWorld()->GetFirstPlayerController())PC->ProjectWorldLocationToScreen(At,Pixel);
 UE_LOG(LogTemp,Display,TEXT("GD_WARNING_PRESENT skill=%d f=%d hash=2467855700 owner=%s npc=%d source=HitCase parent=Bip001Spine bone=%d origin=%s pixel=%.3f,%.3f sourceRotationRuntime=unverified"),S,F,*GetNameSafe(E),E->NpcId,M->GetBoneIndex(TEXT("Bip001Spine")),*At.ToString(),Pixel.X,Pixel.Y);
}
