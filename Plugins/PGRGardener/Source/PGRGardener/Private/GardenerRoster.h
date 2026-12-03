#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "GameFramework/Actor.h"
struct FGardenerRoster {
 struct FBranch{FString Read,Out;int Npc,Active,Copy;};
 TMap<int,FBranch> Branch;TMap<FString,TWeakObjectPtr<AActor>> Notes;TArray<int> Called;int Ordinal=0,Index=-1,Lookup=0,Npc=0,Active=0,Member=0;FString Tmp,Out;
 bool Configure(TSharedPtr<FJsonObject> J){if(!J)return false;for(auto& X:J->GetArrayField(TEXT("branches"))){auto R=X->AsObject();Branch.Add(R->GetIntegerField(TEXT("branch")),FBranch{R->GetStringField(TEXT("read")),R->GetStringField(TEXT("output")),R->GetIntegerField(TEXT("leafNPC")),R->GetIntegerField(TEXT("leafActive")),R->GetIntegerField(TEXT("leafCopy"))});}
 auto S=J->GetObjectField(TEXT("singleRole"));Ordinal=S->GetIntegerField(TEXT("activeRoleOrdinal"));Index=S->GetIntegerField(TEXT("rosterIndex"));Lookup=S->GetIntegerField(TEXT("leafLookupActive"));Npc=S->GetIntegerField(TEXT("leafNPC"));Active=S->GetIntegerField(TEXT("leafActive"));Member=S->GetIntegerField(TEXT("leafLookupRoster"));Tmp=S->GetStringField(TEXT("temp"));Out=S->GetStringField(TEXT("output"));return Branch.Num()==5&&Ordinal==1&&Index==0;}
 bool Single(TFunctionRef<AActor*(int)> GetActiveRole,TFunctionRef<bool(AActor*)> IsNPC,TFunctionRef<bool(AActor*)> IsActive,TFunctionRef<AActor*(AActor*,int)> GetNpc){
  Called.Reset();Called.Add(Lookup);AActor* Controller=GetActiveRole(Ordinal);if(!IsValid(Controller))return false;Notes.Add(Tmp,Controller);Called.Add(Npc);if(!IsNPC(Controller))return false;Called.Add(Active);if(!IsActive(Controller))return false;Called.Add(Member);AActor* Chosen=GetNpc(Controller,Index);if(!IsValid(Chosen))return false;Notes.Add(Out,Chosen);return true;
 }
 bool Candidate(int Id,TFunctionRef<bool(AActor*)> IsNPC,TFunctionRef<bool(AActor*)> IsActive){
  Called.Reset();auto S=Branch.Find(Id);if(!S)return false;Called.Add(S->Npc);auto A=Notes.FindRef(S->Read).Get();if(!IsValid(A)||!IsNPC(A))return false;Called.Add(S->Active);if(!IsActive(A))return false;Called.Add(S->Copy);Notes.Add(S->Out,A);return true;
 }
};
