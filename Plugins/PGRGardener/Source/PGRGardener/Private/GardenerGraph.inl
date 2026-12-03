#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
static TSharedPtr<FJsonObject> GDReadGraphJson(const FString& Path){
 FString Text;TSharedPtr<FJsonObject> Out;
 if(!FFileHelper::LoadFileToString(Text,*Path)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Out))return {};
 return Out;
}
static bool GDFromGraph(TMap<int32,int32>& Seed,int32& RootCount,int32& NodeCount){
 auto Plugin=IPluginManager::Get().FindPlugin(TEXT("PGRGardener"));if(!Plugin.IsValid())return false;
 const FString Folder=FPaths::Combine(Plugin->GetBaseDir(),TEXT("Resources"));
 static const auto Roots=GDReadGraphJson(FPaths::Combine(Folder,TEXT("GardenerRoots.json")));
 static const auto Nodes=GDReadGraphJson(FPaths::Combine(Folder,TEXT("GardenerNodes.json")));
 if(!Roots.IsValid()||!Nodes.IsValid())return false;RootCount=Roots->Values.Num();NodeCount=Nodes->Values.Num();
 for(const auto& P:Roots->Values)for(const TCHAR* K:{TEXT("Root"),TEXT("PrefixRoot"),TEXT("RemoveRoot"),TEXT("PreLoadRoot")}){
  int32 N=P.Value->AsObject()->GetIntegerField(K);if(N&&!Nodes->HasField(FString::FromInt(N)))return false;
 }
 for(const auto& P:Nodes->Values)for(const auto& C:P.Value->AsObject()->GetArrayField(TEXT("Children")))if(!Nodes->HasField(FString::FromInt((int32)C->AsNumber())))return false;
 const auto RootRec=Roots->GetObjectField(TEXT("922100"));const auto Init=Nodes->GetObjectField(FString::FromInt(RootRec->GetIntegerField(TEXT("Root"))));
 TMap<int32,int32> Pending; bool Removed=false;int32 Count=0;
 for(const auto& Id:Init->GetArrayField(TEXT("Children"))){
  const auto Item=Nodes->GetObjectField(FString::FromInt((int32)Id->AsNumber())); const FString Name=Item->GetStringField(TEXT("Name"));
  if(Removed||Item->GetIntegerField(TEXT("Negative"))!=0)return false;
  if(Name==TEXT("DoSetInt")){FString A,B;const FString Param=Item->GetStringField(TEXT("Param"));if(!Param.Split(TEXT("|"),&A,&B)||!A.RemoveFromStart(TEXT("2#"))||!A.IsNumeric()||!B.IsNumeric())return false; Pending.Add(FCString::Atoi(*A),FCString::Atoi(*B)); ++Count;}
  else if(Name==TEXT("DoRemoveCurrentBehavior"))Removed=true;else return false;
 }
 if(!Removed||Count==0)return false;Seed=MoveTemp(Pending);return true;
}
