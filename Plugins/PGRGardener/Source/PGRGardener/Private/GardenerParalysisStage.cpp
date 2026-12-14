#include "GardenerParalysisStage.h"
#include "GardenerChargePawn.h"
#include "Animation/AnimSequence.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Interfaces/IPluginManager.h"
#include "Serialization/JsonSerializer.h"
bool UGardenerParalysisStage::Load(){FString s;TSharedPtr<FJsonObject>j;if(!FFileHelper::LoadFileToString(s,*(IPluginManager::Get().FindPlugin(TEXT("PGRGardener"))->GetBaseDir()/TEXT("Resources/GardenerStageParalysis.json")))||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(s),j)||!j)return false;Def.Reset();SourceStage=j->GetIntegerField(TEXT("stage"));PhaseA=j->GetIntegerField(TEXT("phase"));PhaseB=j->GetIntegerField(TEXT("otherGate"));for(auto&x:j->GetArrayField(TEXT("slots"))){auto v=x->AsObject();Def.Add({v->GetStringField(TEXT("slot")),v->GetStringField(TEXT("anchor")),v->GetIntegerField(TEXT("npc")),v->GetIntegerField(TEXT("skill")),v->GetIntegerField(TEXT("post")),v->GetIntegerField(TEXT("spawnNode")),v->GetIntegerField(TEXT("castNode")),v->GetIntegerField(TEXT("rawX")),v->GetIntegerField(TEXT("rawY"))});}return SourceStage==10170114&&Def.Num()==4;}
bool UGardenerParalysisStage::Apply(int32 Stage,bool Upstream,int32 Phase,int32 Other,const TMap<FString,AActor*>& Slots){CastNodes.Reset();if(Applied||!Upstream||Stage!=SourceStage||Phase!=PhaseA||Other!=PhaseB||Def.Num()!=4||Slots.Num()!=4)return false;
 TSet<AActor*> Unique;for(const auto&r:Def){auto v=Slots.Find(r.Slot);if(!v||!IsValid(*v)||(*v)->GetWorld()!=GetWorld()||Unique.Contains(*v))return false;Unique.Add(*v);auto* g=Cast<AGardenerChargePawn>(*v);if(r.Npc==92210){if(!g||g->bDead||g->ActiveOriginalSkill!=0||!g->Clips.Contains(FName(TEXT("Lieonfloor"))))return false;}else if(g||!(*v)->ActorHasTag(FName(TEXT("SourceNPC92030"))))return false;}
 for(const auto&r:Def)if(r.Npc==92210)CastChecked<AGardenerChargePawn>(Slots[r.Slot])->ReturnToStand();
 for(const auto&r:Def)if(r.Npc==92210){auto*g=CastChecked<AGardenerChargePawn>(Slots[r.Slot]);if(!g->BeginResolvedAbility(r.Skill,nullptr))return false;CastNodes.Add(r.Cast);}
 for(const auto&r:Def)if(r.Npc==92210){auto*g=CastChecked<AGardenerChargePawn>(Slots[r.Slot]);if(!g->ApplyResolvedStagePoseMagic(Stage,r.Slot))return false;}++Applied;return true;
}
