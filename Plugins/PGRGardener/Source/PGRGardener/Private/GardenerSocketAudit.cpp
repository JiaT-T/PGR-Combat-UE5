#include "GardenerSocketAudit.h"
#include "GardenerChargePawn.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Misc/FileHelper.h"
void GardenerAuditOriginalSocket(AGardenerChargePawn* G,const FString& Out){
#if !UE_BUILD_SHIPPING
 if(!G||Out.IsEmpty())return;auto*M=G->Body.Get();check(M);TArray<FString>Rows;Rows.Add(TEXT("clip\tsample\tt\tpx\tpy\tpz\tqx\tqy\tqz\tqw\tsx\tsy\tsz"));FName Parent(TEXT("Bip001Spine"));if(M->GetBoneIndex(Parent)==INDEX_NONE){FPlatformMisc::RequestExitWithStatus(false,6);return;}
 for(const auto&Pair:G->Clips){const auto N=Pair.Key;auto*C=Pair.Value.Get();if(!C)continue;M->PlayAnimation(C,false);M->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;const double End=C->GetPlayLength();int Count=FMath::CeilToInt(End*20.)+2;
  for(int i=0;i<Count;i++){double T=FMath::Min(End,i*.05);M->SetPosition(T,false);M->TickAnimation(0,false);M->RefreshBoneTransforms();auto P=M->GetSocketTransform(Parent,RTS_Component);const auto V=P.GetLocation(),S=P.GetScale3D();auto Q=P.GetRotation();Rows.Add(FString::Printf(TEXT("%s\t%d\t%.7f\t%.9f\t%.9f\t%.9f\t%.12f\t%.12f\t%.12f\t%.12f\t%.9f\t%.9f\t%.9f"),*N.ToString(),i,T,V.X,V.Y,V.Z,Q.X,Q.Y,Q.Z,Q.W,S.X,S.Y,S.Z));}
 }
 bool ok=FFileHelper::SaveStringArrayToFile(Rows,*Out,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);UE_LOG(LogTemp,Display,TEXT("GD_SOURCE_SOCKET curves=%d rows=%d socketImported=%d parentIndex=%d file=%d"),G->Clips.Num(),Rows.Num()-1,M->GetBoneIndex(TEXT("HitCase")),M->GetBoneIndex(Parent),ok);FPlatformMisc::RequestExitWithStatus(false,ok?0:7);
#endif
}
