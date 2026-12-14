#include "GardenerAfterDamage.h"
#include "GardenerPackagePawn.h"
#include "GardenerResolvedDamageBus.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
bool UGardenerAfterDamage::Bind(UGardenerResolvedDamageBus* B){Unbind();if(!bSourceReady||!IsValid(B)||B->GetWorld()!=GetWorld())return false;CurrentBus=B;B->Observed.AddUniqueDynamic(this,&UGardenerAfterDamage::OnObserved);return true;}
void UGardenerAfterDamage::Unbind(){if(auto* b=CurrentBus.Get())b->Observed.RemoveDynamic(this,&UGardenerAfterDamage::OnObserved);CurrentBus.Reset();}
void UGardenerAfterDamage::EndPlay(const EEndPlayReason::Type Why){Unbind();Super::EndPlay(Why);}
void UGardenerAfterDamage::OnObserved(int32 ph,AActor* a,AActor* b,double t){if(ph>=0&&ph<=2)Consume(static_cast<EGdObservedPhase>(ph),a,b,ActivationKnowledge,t);}
void UGardenerAfterDamage::Forget(){bHas=false;bOverlap=false;Requests=0;LastSelfMagic=0;First=Latest=0;LastWriter.Reset();LastRecipient.Reset();}
bool UGardenerAfterDamage::Load(){FString s;TSharedPtr<FJsonObject>j;auto* p=Cast<AGardenerPackagePawn>(GetOwner());if(!IsValid(p)||!FFileHelper::LoadFileToString(s,*(FPaths::ProjectContentDir()/TEXT("Evidence/GardenerAfterDamage.json")))||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(s),j)||!j)return false;Marker=j->GetIntegerField(TEXT("grant"));Limit=j->GetIntegerField(TEXT("limit"));Duration=j->GetNumberField(TEXT("duration"));bSourceReady=p->NpcId==j->GetIntegerField(TEXT("npc"))&&j->GetStringField(TEXT("phase"))==TEXT("OnAfterDamage")&&j->GetStringField(TEXT("compare"))==TEXT("1#2001|1#2|1")&&j->GetStringField(TEXT("apply"))==TEXT("1#2001|1#2001|0|900052")&&Marker==900052&&Limit==99&&FMath::IsNearlyEqual(Duration,.05,1e-7);Forget();return bSourceReady;}
EGdMarkerKnowledge UGardenerAfterDamage::Inspect(double t)const{if(!bHas)return EGdMarkerKnowledge::Clear;if(!FMath::IsFinite(t)||t<First||bOverlap)return EGdMarkerKnowledge::OverlapUnresolved;if(FMath::IsNearlyEqual(t,First+Duration,1e-10))return EGdMarkerKnowledge::ExactBoundaryUnresolved;return t<First+Duration?EGdMarkerKnowledge::Present:EGdMarkerKnowledge::Clear;}
bool UGardenerAfterDamage::Consume(EGdObservedPhase phase,AActor* FirstSlot,AActor* Second,int32 Active,double t){(void)FirstSlot;auto* me=GetOwner();if(!bSourceReady||phase!=EGdObservedPhase::AfterDamage||!IsValid(me)||Active!=1||Second!=me||!FMath::IsFinite(t)||t<0|| (bHas&&t<Latest))return false;auto old=Inspect(t);if(old==EGdMarkerKnowledge::Clear){bHas=true;bOverlap=false;First=t;}else{bOverlap=true;}Latest=t;++Requests;LastSelfMagic=Marker;LastWriter=me;LastRecipient=me;return true;}
