#include "GardenerChargeRules.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Interfaces/IPluginManager.h"
bool UGardenerChargeRules::LoadRules(){FString Text;if(!FFileHelper::LoadFileToString(Text,*(IPluginManager::Get().FindPlugin(TEXT("PGRGardener"))->GetBaseDir()/TEXT("Resources/ChargeRules.json"))))return false;TSharedPtr<FJsonObject>D;if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),D)||!D)return false;All.Reset();Roots.Reset();
 for(auto& X:D->GetArrayField(TEXT("roots"))){auto r=X->AsObject();Roots.Add(r->GetIntegerField(TEXT("behavior")),r->GetIntegerField(TEXT("root")));}
 for(auto& X:D->GetArrayField(TEXT("nodes"))){auto r=X->AsObject();FNode n;n.Type=r->GetIntegerField(TEXT("t"));n.Slot=r->GetIntegerField(TEXT("slot"));n.Invert=r->GetIntegerField(TEXT("inv"));n.Cast=r->GetIntegerField(TEXT("cast"));n.Emit=r->GetIntegerField(TEXT("emit"));for(auto&v:r->GetArrayField(TEXT("children")))n.Children.Add((int32)v->AsNumber());All.Add(r->GetIntegerField(TEXT("id")),n);}
 return Roots.Num()==4&&All.Num()==35;}
FGardenChargeStep UGardenerChargeRules::Evaluate(int32 B,int32 Known,int32 Bits)const{FGardenChargeStep o;auto r=Roots.Find(B);if(!r)return o;o.State=EvalNode(*r,Known,Bits,o,0);if(o.State!=1){o.Events.Reset();o.Cast=0;}return o;}
int32 UGardenerChargeRules::EvalNode(int32 Id,int32 Known,int32 Bits,FGardenChargeStep& Out,int32 Depth)const{auto N=All.Find(Id);if(!N||Depth>16)return -1;if(N->Type!=0){const bool seq=N->Type==2;for(int c:N->Children){int v=EvalNode(c,Known,Bits,Out,Depth+1);if((seq&&v!=1)||(!seq&&v!=0))return v;}return seq?1:0;}
 if(N->Slot>=32)return -1;
 if(N->Slot>=0){uint32 b=1u<<N->Slot;if(!(Known&b))return -1;bool ok=((Bits&b)!=0)!=(N->Invert!=0);return ok?1:0;}
 if(N->Emit){Out.Events.Add(Id);if(N->Cast)Out.Cast=N->Cast;}return 1;}
