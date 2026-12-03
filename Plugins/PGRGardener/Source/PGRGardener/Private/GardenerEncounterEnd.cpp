#include "GardenerEncounterEnd.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
bool UGardenerEncounterEnd::LoadSource(){FString s;if(!FFileHelper::LoadFileToString(s,*(FPaths::ProjectPluginsDir()/TEXT("PGRGardener/Resources/GardenerStageEnd.json"))))return false;TSharedPtr<FJsonObject> ob;auto r=TJsonReaderFactory<>::Create(s);if(!FJsonSerializer::Deserialize(r,ob)||!ob.IsValid()||ob->GetIntegerField(TEXT("stage"))!=30200014)return false;Authored.Reset();auto read=[&](int k,const TCHAR* f){auto& a=Authored.Add(k);for(auto& v:ob->GetArrayField(f))a.Add(v->AsString());};read(2,TEXT("wave2Emissions"));read(3,TEXT("clearEmissions"));return Authored[2].Num()==9&&Authored[3].Num()==3;}
int32 UGardenerEncounterEnd::BindEncounter(int32 Stage,int32 P){++Key;Phase=-1;Known=Present=0;Role=Note=-1;LastBatch.Reset();if(Authored.Num()!=2||Stage!=30200014||(P!=2&&P!=3))return 0;Phase=P;return Key;}
bool UGardenerEncounterEnd::SetSourceCheckNPC(int32 Token,int32 Slot,int32 Exists){if(Token!=Key||Phase<0||Slot<3001||Slot>3008||Exists<0||Exists>1)return false;int32 bit=1<<(Slot-3001);Known|=bit;if(Exists)Present|=bit;else Present&=~bit;return true;}
bool UGardenerEncounterEnd::SetSourceControl(int32 Token,int32 R,int32 N){if(Token!=Key||Phase<0||R< -1||R>1||N< -1||N>1)return false;Role=R;Note=N;return true;}
int32 UGardenerEncounterEnd::Decide(int32 Ph,int32 K,int32 P,int32 R,int32 N){if(Ph!=2&&Ph!=3)return 0;int mask=Ph==2?15:255;if((K&mask)!=mask||(P&mask)!=0)return 0;if(Ph==3&&(R!=1||N!=0))return 0;return Ph+1;}
int32 UGardenerEncounterEnd::TryAdvance(int32 Token){if(Token!=Key||!Authored.Contains(Phase))return 0;int n=Decide(Phase,Known,Present,Role,Note);if(!n)return 0;auto batch=Authored[Phase];Phase=n;LastBatch=batch;if(n==3){Known&=15;Present&=15;}const int32 epoch=Key;for(const FString& cmd:batch){if(Key!=epoch)break;OnAuthoredCommand.Broadcast(cmd);}return n;}
