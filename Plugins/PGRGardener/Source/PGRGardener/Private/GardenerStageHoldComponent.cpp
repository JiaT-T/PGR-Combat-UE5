#include "GardenerStageHoldComponent.h"
#include "GardenerChargePawn.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
bool UGardenerStageHoldComponent::ConfigureSource(){
 if(bKnownLocal)return false;FString S;TSharedPtr<FJsonObject>D;if(!FFileHelper::LoadFileToString(S,*(FPaths::ProjectPluginsDir()/TEXT("PGRGardener/Resources/GardenerStageHold.json")))||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S),D)||!D.IsValid())return false;
 Stage=D->GetIntegerField(TEXT("stage"));Hold=D->GetIntegerField(TEXT("holdValue"));Released=D->GetIntegerField(TEXT("releasedValue"));PassValue=D->GetIntegerField(TEXT("allowedValue"));AuthoredTimerSeconds=D->GetIntegerField(TEXT("originalTimerArgumentSec"));StartMagic=D->GetIntegerField(TEXT("initialMagic"));EndMagic=D->GetIntegerField(TEXT("releaseMagic"));Support=D->GetIntegerField(TEXT("supportBuff"));Kind=D->GetIntegerField(TEXT("supportKind"));
 FirstSlots.Reset();for(auto v:D->GetArrayField(TEXT("firstSlots")))FirstSlots.Add(v->AsString());return FirstSlots.Num()==4&&Stage==30200014&&AuthoredTimerSeconds==5;
}
bool UGardenerStageHoldComponent::ApplyFirstWaveGrant(int S,const FString&Slot){
 if(!Cast<AGardenerChargePawn>(GetOwner())||!Stage||S!=Stage||!FirstSlots.Contains(Slot)||bKnownLocal)return false;
 OwnerSlot=Slot;bKnownLocal=true;Local93015=Hold;bHasSupportKind=true;RequestedSourceMagics.Add(StartMagic);RequestedSourceMagics.Add(Support);return true;
}
bool UGardenerStageHoldComponent::ApplyStageRelease(int S,int Phase,const FString&Slot,bool Time,bool Valid){
 if(S!=Stage||Phase!=1||!bKnownLocal||bReleased||Slot!=OwnerSlot||!Time||!Valid)return false;
 RequestedSourceMagics.Add(EndMagic);Local93015=Released;bReleased=true;if(bHasSupportKind){bHasSupportKind=false;RemovedSourceBuffKinds.Add(Kind);}return true;
}
EGardenerSourceGate UGardenerStageHoldComponent::InspectCoreGate(bool Conflict)const{
 if(!bKnownLocal||Conflict)return EGardenerSourceGate::Unknown;
 return Local93015==PassValue?EGardenerSourceGate::Eligible:EGardenerSourceGate::Blocked;
}
bool UGardenerStageHoldComponent::TryResolvedBaseCandidate(int C,double V,AActor*T,bool Host,bool Conflict){
 auto*G=Cast<AGardenerChargePawn>(GetOwner());return G&&InspectCoreGate(Conflict)==EGardenerSourceGate::Eligible&&G->TrySourceBaseSlot(C,V,T,Host);
}
