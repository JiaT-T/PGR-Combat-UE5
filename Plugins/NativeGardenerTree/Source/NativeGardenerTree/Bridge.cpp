#include "Modules/ModuleManager.h"
#include "NativeGardenerAI.h"
#include "GardenerChargePawn.h"
#include "GardenerChargeRules.h"
#include "BehaviorTree/BehaviorTree.h"
#include "Engine/World.h"
#include "AIController.h"
class FGardenerOriginalNativeBridge:public IModuleInterface{
 bool Enabled=false;TMap<int32,TWeakObjectPtr<UBehaviorTree>> Assets;TMap<TWeakObjectPtr<AGardenerChargePawn>,int32> LastShown;
 bool Eval(AGardenerChargePawn* P,int32 Beh,int32 Epoch,int32 Known,int32 Bits,AActor* Target,FGardenChargeStep& Out){
  if(!IsValid(P)||!P->GetWorld()||P->Epoch!=Epoch||(Beh<730008||Beh>730011))return false;
  auto* AI=Cast<ANativeGardenerAI>(P->GetController());if(!AI){if(P->IsPlayerControlled())return false;auto* Previous=P->GetController();
   if(Previous){UE_LOG(LogTemp,Warning,TEXT("GD_NATIVE_TRAIN cannot commandeer unrelated AI or player controller %s; no commands"),*GetNameSafe(Previous));return false;}
   FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;AI=P->GetWorld()->SpawnActor<ANativeGardenerAI>(ANativeGardenerAI::StaticClass(),P->GetActorTransform(),Params);if(!AI)return false;AI->Possess(P);if(AI->GetPawn()!=P)return false;
   UE_LOG(LogTemp,Display,TEXT("GD_NATIVE_TRAIN adopted real Gardener %s old=None bridge=%s"),*P->GetPathName(),*AI->GetClass()->GetName());}
  auto& weak=Assets.FindOrAdd(Beh);UBehaviorTree* B=weak.Get();if(!B){auto path=FString::Printf(TEXT("/Game/AI/Gardener/BT_Gardener_%d.BT_Gardener_%d"),Beh,Beh);B=LoadObject<UBehaviorTree>(nullptr,*path);weak=B;}if(!B||!AI->EvaluateNative(B,Known,Bits,Epoch,Target))return false;
  if(P->Epoch!=Epoch)return false;Out.State=AI->Result;Out.Cast=AI->Attack;Out.Events=AI->Commands;
  if(Out.Cast||!LastShown.Contains(P)||LastShown.FindRef(P)!=Beh){UE_LOG(LogTemp,Display,TEXT("GD_NATIVE_TRAIN src=%d observed=%d bits=%d epoch=%d result=%d cast=%d sequence=%d unknown=%d pawn=%s target=%s"),Beh,Known,Bits,Epoch,Out.State,Out.Cast,Out.Events.Num(),AI->LastUnknown,*GetNameSafe(P),*GetNameSafe(Target));LastShown.Add(P,Beh);}
  return true;
 }
public:
 void StartupModule()override{Enabled=FParse::Param(FCommandLine::Get(),TEXT("GardenerNativeCharge"));if(Enabled){GetMutableDefault<AGardenerChargePawn>()->AIControllerClass=ANativeGardenerAI::StaticClass();AGardenerChargePawn::NativeChargeHook.BindRaw(this,&FGardenerOriginalNativeBridge::Eval);UE_LOG(LogTemp,Display,TEXT("GD_NATIVE_TRAIN subscribed four native source assets; no approximate fallback"));}}
 void ShutdownModule()override{if(Enabled)AGardenerChargePawn::NativeChargeHook.Unbind();}
};IMPLEMENT_MODULE(FGardenerOriginalNativeBridge,NativeGardenerTree);
