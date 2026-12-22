#include "GardenerChargePawn.h"
#include "GardenerChargeRules.h"
#include "Components/SkeletalMeshComponent.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
AGardenerChargePawn::AGardenerChargePawn(){PrimaryActorTick.bCanEverTick=true;}
void AGardenerChargePawn::LoadManifest(){
 auto Plug=IPluginManager::Get().FindPlugin("PGRGardener");if(!Plug)return;FString Data;if(!FFileHelper::LoadFileToString(Data,*(Plug->GetBaseDir()/TEXT("Resources/Charge.json"))))return;TSharedPtr<FJsonObject> J;if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data),J)||!J)return;
 for(auto V:J->GetArrayField(TEXT("contacts"))){auto R=V->AsObject();FContact H{};H.Live=R->GetNumberField(TEXT("live"));H.Delay=R->GetNumberField(TEXT("delay"));H.X=R->GetNumberField(TEXT("x"));H.Y=R->GetNumberField(TEXT("y"));H.OX=R->GetNumberField(TEXT("ox"));H.OY=R->GetNumberField(TEXT("oy"));H.Bind=R->GetIntegerField(TEXT("bind"));H.Repeat=R->GetIntegerField(TEXT("repeat"));H.Shape=R->GetIntegerField(TEXT("shape"));H.Type=R->GetIntegerField(TEXT("type"));H.State=R->GetIntegerField(TEXT("state"));for(auto A:R->GetArrayField(TEXT("target")))H.Target.Add(int32(A->AsNumber()));for(auto A:R->GetArrayField(TEXT("caster")))H.Caster.Add(int32(A->AsNumber()));Contacts.Add(R->GetIntegerField(TEXT("id")),H);}
 for(auto V:J->GetArrayField(TEXT("basePreset"))){if(V->AsNumber()>0)BaseEnabled.Add(int32(V->AsNumber()));}
 for(auto V:J->GetArrayField(TEXT("baseRules"))){auto R=V->AsObject();Base.Add(R->GetIntegerField(TEXT("candidate")),FBase{R->GetIntegerField(TEXT("skill")),R->GetIntegerField(TEXT("gate")),R->GetIntegerField(TEXT("writer")),R->GetIntegerField(TEXT("armed")),R->GetNumberField(TEXT("radius")),R->GetNumberField(TEXT("timer")),R->GetBoolField(TEXT("outside"))});}
 for(auto V:J->GetArrayField(TEXT("skills"))){auto R=V->AsObject();Skills.Add(R->GetIntegerField(TEXT("id")),FSkill{R->GetStringField(TEXT("final"))});}
 for(auto V:J->GetArrayField(TEXT("rules"))){auto R=V->AsObject();Rules.Add(R->GetStringField(TEXT("name")),FRule{R->GetIntegerField(TEXT("behavior")),R->GetIntegerField(TEXT("node")),R->GetIntegerField(TEXT("to"))});}
 for(auto V:J->GetArrayField(TEXT("magic"))){auto R=V->AsObject();FMagic M;M.Op=R->GetStringField(TEXT("op"));for(auto A:R->GetArrayField(TEXT("args")))M.Args.Add(A->AsString());Magics.Add(R->GetIntegerField(TEXT("id")),M);}
 for(auto V:J->GetArrayField(TEXT("buffs"))){auto R=V->AsObject();BuffData.Add(R->GetIntegerField(TEXT("id")),FBuff{R->GetIntegerField(TEXT("magic")),R->GetStringField(TEXT("kind")),R->GetStringField(TEXT("cover")),R->GetStringField(TEXT("effect"))});}
 for(auto V:J->GetArrayField(TEXT("hitBonusCaster")))CasterOps.Add(int32(V->AsNumber()));for(auto V:J->GetArrayField(TEXT("hitTarget")))ContactOps.Add(int32(V->AsNumber()));
 for(auto V:J->GetArrayField(TEXT("stage10170114Mutexes"))){auto R=V->AsObject();StageBuffMutex.Add(R->GetIntegerField(TEXT("id")),R->GetStringField(TEXT("kinds")));}
 for(auto V:J->GetArrayField(TEXT("chargeHelperLifetimes"))){auto R=V->AsObject();OriginalHelperLife.Add(R->GetIntegerField(TEXT("id")),R->GetNumberField(TEXT("duration")));}
 Limit=J->GetNumberField(TEXT("limitSeconds"));DeathSeconds=J->GetNumberField(TEXT("deathSeconds"));DeathEffect=J->GetStringField(TEXT("deathEffect"));DeathJoint=J->GetStringField(TEXT("deathJoint"));DeathMissile=J->GetIntegerField(TEXT("deathMissile"));bReady=Rules.Num()==7&&Skills.Num()==10&&Limit==5&&DeathMissile!=0;}
void AGardenerChargePawn::BeginPlay(){Super::BeginPlay();LoadManifest();OnOriginalCue.AddDynamic(this,&AGardenerChargePawn::ReadCue);}
void AGardenerChargePawn::Tick(float Dt){Super::Tick(Dt);if(bAdvanceFromWorldTick)StepSourceClock(Dt);}
void AGardenerChargePawn::SetResolvedFacts(bool A0,bool A1,bool Outside,bool Obstacle){bIdle=A0;bAct1=A1;bOutside=Outside;bObstacle=Obstacle;}
void AGardenerChargePawn::RemoveBuff(int32 ID){ExpireHelperAt.Remove(ID);if(!Buffs.Remove(ID))return;if(auto B=BuffData.Find(ID))if(auto M=Magics.Find(B->Magic))if(M->Op=="AddBehavior"&&M->Args.Num())Behaviors.Remove(FCString::Atoi(*M->Args[0]));}
void AGardenerChargePawn::Magic(int32 ID){auto M=Magics.Find(ID);if(!M||M->Args.IsEmpty())return;const FString A=M->Args[0];const int32 I=FCString::Atoi(*A);
 if(M->Op=="AddBuff"){auto B=BuffData.Find(I);if(!B)return;if(const FString* Mutex=StageBuffMutex.Find(I)){TArray<FString> Deny;Mutex->ParseIntoArray(Deny,TEXT("|"));for(int Prev:Buffs){const auto* Old=BuffData.Find(Prev);if(!Old)continue;TArray<FString>K;Old->Kind.ParseIntoArray(K,TEXT("|"));for(const auto& Kind:K)if(Deny.Contains(Kind))return;}}TArray<FString> Covers;B->Cover.ParseIntoArray(Covers,TEXT("|"));const auto Old=Buffs.Array();for(auto Prev:Old){TArray<FString>K;BuffData[Prev].Kind.ParseIntoArray(K,TEXT("|"));for(const auto& Kind:K)if(Covers.Contains(Kind)){RemoveBuff(Prev);break;}}if(Buffs.Contains(I))return;Buffs.Add(I);if(const double* Life=OriginalHelperLife.Find(I);Life&&*Life>0.)ExpireHelperAt.Add(I,Clock+*Life);if(B->Magic)Magic(B->Magic);}
 else if(M->Op=="AddBehavior"){Behaviors.Add(I);AttachedAt=Clock;if(I>=730008&&I<=730011){TraceHelperStart.Add(I,Clock);}}
 else if(M->Op=="RemoveBuff"){RemoveBuff(I);}
 else if(M->Op=="HideJoint"&&A=="Root"){if(Body->GetBoneIndex(FName(*A))!=INDEX_NONE){Body->HideBoneByName(FName(*A),EPhysBodyOp::PBO_None);}else{UE_LOG(LogTemp,Warning,TEXT("GD_DEATH original Root absent in UE; not hiding substitute"));}}
 else if(M->Op=="AddNpcState"){SourceStates.Add(I);}
 else if(M->Op=="AddMissile"&&I==DeathMissile){bDeathEffectRequested=true;OnOriginalVisualRequested.Broadcast(DeathEffect,DeathJoint,float(DeathSeconds));}}
void AGardenerChargePawn::ReadCue(int32 S,int32 F,FString Key){TArray<FString>P;Key.ParseIntoArray(P,TEXT("|"),false);if(P.Num()<3)return;if(P[1]=="Magic"&&P[2].IsNumeric())Magic(FCString::Atoi(*P[2]));if(P[1]=="Cast")for(int i=2;i<P.Num();++i)if(P[i].IsNumeric()){EmittedAt.Add(FCString::Atoi(*P[i]),F);if(P[i]=="90210601")bCastDamageMissile=true;}}
bool AGardenerChargePawn::StartSkill(int32 ID){if(!bReady||bDead||!Skills.Contains(ID))return false;if(auto Prev=Skills.Find(ActiveOriginalSkill))if(Prev->Final.IsNumeric())Magic(FCString::Atoi(*Prev->Final));Start=Clock;ObservedBits=0;ObservedMask=0;bIdle=false;bOutside=false;bObstacle=false;bContact=false;bCastDamageMissile=false;EmittedAt.Reset();Seen.Reset();Epoch++;if(!BeginConfirmedSkill(ID))return false;SkillHistory.Add(ID);return true;}
bool AGardenerChargePawn::BeginResolvedAbility(int32 ID,AActor*T){if(!bReady||bDead||!Skills.Contains(ID))return false;Victim=T;return StartSkill(ID);}
void AGardenerChargePawn::Take(const TCHAR* K){auto R=Rules.Find(K);if(!R||!Behaviors.Contains(R->Behavior))return;UE_LOG(LogTemp,Display,TEXT("GD_RULE %s tree=%d node=%d cast=%d"),K,R->Behavior,R->Node,R->To);StartSkill(R->To);}
void AGardenerChargePawn::StepSourceClock(double Dt){if(!bReady||bDead||Dt<=0||!FMath::IsFinite(Dt))return;Clock+=Dt;TArray<int32> Expired;for(const auto& Pair:ExpireHelperAt)if(Clock>=Pair.Value)Expired.Add(Pair.Key);for(int32 Id:Expired)RemoveBuff(Id);if(!ActiveOriginalSkill)return;AdvanceSourceFrame(FMath::FloorToInt((Clock-Start)*30.+.0001));if(ActiveTreeRules){ExecuteTypedHelperTree();return;}if(Behaviors.Contains(730011)){Take(TEXT("stun"));Behaviors.Remove(730011);return;}if(Behaviors.Contains(730010)){Take(TEXT("contact"));return;}if(Behaviors.Contains(730008)&&Victim.IsValid()&&bIdle){Take(TEXT("idle"));return;}if(!Behaviors.Contains(730009))return;const TCHAR* R=nullptr;if(!Victim.IsValid())R=TEXT("lost");else if(Clock-AttachedAt+.00001>=Limit)R=TEXT("elapsed");else if(bOutside)R=TEXT("outside");else if(bAct1&&bObstacle)R=TEXT("obstacle");if(R){Take(R);Behaviors.Remove(730009);}}
bool AGardenerChargePawn::TryRectangleContact(int32 Gen,int32 M,AActor*T,FVector O,FVector F,FVector Foot,float R,bool Opposing){if(!Opposing||!FMath::IsFinite(R)||R<0||O.ContainsNaN()||F.ContainsNaN()||Foot.ContainsNaN()||FMath::Abs(O.Z-Foot.Z)>2.f)return false;auto H=Contacts.Find(M);if(!H||H->Shape!=1||H->Type!=4||H->X<=0||H->Y<=0)return false;F.Z=0;if(!F.Normalize())return false;auto D=Foot-O;auto Right=FVector::CrossProduct(FVector::UpVector,F);double X=FMath::Abs(FVector::DotProduct(D,Right)-H->OX*100.);double Y=FMath::Abs(FVector::DotProduct(D,F)-H->OY*100.);if(X+R>=H->X*50.-.001||Y+R>=H->Y*50.-.001)return false;return SupplySourceContact(Gen,M,T);}
bool AGardenerChargePawn::TryCircleContact(int32 Gen,int32 M,AActor*T,FVector O,FVector Foot,float Radius,bool Opposing){if(!Opposing||!FMath::IsFinite(Radius)||Radius<0||O.ContainsNaN()||Foot.ContainsNaN()||FMath::Abs(O.Z-Foot.Z)>2.f)return false;auto H=Contacts.Find(M);if(!H||H->Shape!=2||H->Type!=4||H->OX!=0||H->OY!=0||H->Y!=0||H->X<=0||FVector::Dist2D(O,Foot)+Radius>=H->X*100.-.001)return false;return SupplySourceContact(Gen,M,T);}
bool AGardenerChargePawn::SupplySourceContact(int32 Gen,int32 M,AActor*T){if(bDead||!ActiveOriginalSkill||Gen!=Epoch||!IsValid(T)||T!=Victim.Get())return false;const int32* At=EmittedAt.Find(M);const FContact*H=Contacts.Find(M);if(!At||!H||H->Bind!=1||H->Repeat!=0||(H->Target.Num()+H->Caster.Num()==0))return false;const double Age=(Clock-Start)-*At/30.;if(Age+.000005<H->Delay||Age+.000005>=H->Live)return false;auto&Set=Seen.FindOrAdd(M);if(Set.Contains(T))return false;Set.Add(T);const int32 S=Epoch;for(auto C:H->Target){TargetOps.Add(C);OnTargetMagicRequested.Broadcast(T,C);if(Epoch!=S)return true;}if(H->State)DispatchConfirmedContact(M,T);if(Epoch!=S)return true;for(auto C:H->Caster)Magic(C);UE_LOG(LogTemp,Display,TEXT("GD_CONTACT missile=%d target=%s state=%d targetOps=%d first=%d"),M,*GetNameSafe(T),H->State,H->Target.Num(),H->Target.IsEmpty()?0:H->Target[0]);return true;}
void AGardenerChargePawn::SupplyResolvedDeath(){if(bDead)return;bDead=true;Epoch++;ReturnToStand();Body->Stop();bCastDamageMissile=false;Behaviors.Reset();for(auto M:{90210098,90210096,90210094,90210092})Magic(M);}
double AGardenerChargePawn::GetBaseRadius(int32 C)const{const auto* B=Base.Find(C);return B?B->Radius:0.;}
bool AGardenerChargePawn::TrySourceBaseSlot(int32 C,double Dist,AActor*T,bool SharedGate){if(!bReady||bDead||!IsValid(T)||T==this||!SharedGate||!BaseEnabled.Contains(C)||!FMath::IsFinite(Dist)||Dist<0)return false;auto* B=Base.Find(C);if(!B||FMath::Abs(Dist-B->Radius)<.000001|| (B->Outside?Dist<B->Radius:Dist>B->Radius))return false;if(const double*At=ReArm.Find(C);At&&Clock+.000001<*At)return false;if(!BeginResolvedAbility(B->Skill,T))return false;ReArm.Add(C,Clock+B->Timer);UE_LOG(LogTemp,Display,TEXT("GD_BASE candidate=%d skill=%d gate=%d writer=%d rearm=%.1fs"),C,B->Skill,B->Gate,B->Writer,B->Timer);return true;}
bool AGardenerChargePawn::ApplyResolvedStagePoseMagic(int32 Stage,const FString& Slot){if(Stage!=10170114 || !(Slot==TEXT("1#4005")||Slot==TEXT("1#4007"))||ActiveOriginalSkill!=902110||bDead||!bReady)return false;Magic(700015);return Buffs.Contains(700015);}

bool AGardenerChargePawn::ArmEvidenceTree(){
 if(!ActiveTreeRules){ActiveTreeRules=NewObject<UGardenerChargeRules>(this);AddInstanceComponent(ActiveTreeRules);ActiveTreeRules->RegisterComponent();}
 if(!ActiveTreeRules->LoadRules()){ActiveTreeRules->DestroyComponent();ActiveTreeRules=nullptr;return false;}return true;
}
bool AGardenerChargePawn::SupplySourceHelperPredicates(int32 K,int32 Known,int32 Values){
 const int32 Allowed=(1<<2)|(1<<5)|(1<<6)|(1<<7)|(1<<8);
 if(!ActiveTreeRules||K!=Epoch||!ActiveOriginalSkill||!Known||(Known&~Allowed)||(Values&~Known))return false;
 ObservedBits=(ObservedBits&~Known)|(Values&Known);ObservedMask|=Known;return true;
}
void AGardenerChargePawn::ExecuteTypedHelperTree(){
 int32 Active=0;for(int32 H:{730008,730009,730010,730011})if(Behaviors.Contains(H)){if(Active){return;}Active=H;}if(!Active)return;
 int32 Known=ObservedMask|1|2,Bits=ObservedBits|1;if(Victim.IsValid())Bits|=2;const double* Began=TraceHelperStart.Find(Active);
 if(Began){const double T=Clock-*Began; if(T>0.000001){Known|=1<<3;Bits|=1<<3;} if(FMath::Abs(T-5.)>0.00001){Known|=1<<4;if(T>5.)Bits|=1<<4;}}
 FGardenChargeStep Out;if(NativeChargeHook.IsBound()){if(!NativeChargeHook.Execute(this,Active,Epoch,Known,Bits,Victim.Get(),Out))return;}else Out=ActiveTreeRules->Evaluate(Active,Known,Bits);
 LastHelperId=Active;LastHelperState=Out.State;
 if(Out.State!=1||!Out.Cast)return;
 const int32 Prior=ActiveOriginalSkill;FString Trace;bool DidCast=false;
 for(const int32 Node:Out.Events){
  if(!Trace.IsEmpty())Trace.AppendChar(',');Trace.AppendInt(Node);
  if(Node==105988||Node==105997||Node==106001||Node==106008){if(!StartSkill(Out.Cast))return;DidCast=true;}
  if(Node==1892){Behaviors.Remove(Active);TraceHelperStart.Remove(Active);}
  if(Node==105989&&Behaviors.Contains(Active)){TraceHelperStart.Remove(Active);}
 }
 if(DidCast){LastSuccessfulHelper=Active;LastSourceCmds=Trace;OriginalTreeDispatches++;UE_LOG(LogTemp,Display,TEXT("GD_TYPED_TREE base=%d rootBehavior=%d known=%d bits=%d order=%s next=%d"),Prior,Active,Known,Bits,*Trace,Out.Cast);}
}

FNativeChargeHook AGardenerChargePawn::NativeChargeHook;

bool AGardenerChargePawn::ReadBaseMove(int32 Candidate, int32& Skill, float& RangeCm, float& Cooldown, bool& Outside) const
{
    const FBase* Row = Base.Find(Candidate);
    if (!bReady || !Row) return false;
    Skill = Row->Skill;
    RangeCm = Row->Radius * 100.;
    Cooldown = Row->Timer;
    Outside = Row->Outside;
    return true;
}

int32 AGardenerChargePawn::ResolveCharge(int32 Helper, bool HasTarget, bool Idle, bool TimedOut,
    bool InFront, bool InRange, bool Blocked)
{
    if (!ActiveTreeRules || bDead) return 0;
    // Only a confirmed hit grants the caster operation on missile 90210601.
    if (Helper == 730010 && Behaviors.Contains(730009) && bCastDamageMissile)
        Magic(730010);
    if (!Behaviors.Contains(Helper)) return 0;

    // ChargeRules.json slots 0..8. The caller evaluates after a positive time step.
    const int32 Bits = 1 | (HasTarget << 1) | (Idle << 2) | (1 << 3) | (TimedOut << 4)
        | (InFront << 5) | (InRange << 6) | ((!Idle) << 7) | (Blocked << 8);
    const FGardenChargeStep Step = ActiveTreeRules->Evaluate(Helper, 0x1ff, Bits);
    return Step.State == 1 ? Step.Cast : 0;
}

void AGardenerChargePawn::ClearCharge()
{
    // ReturnToStand only resets animation events. Drop the transient helpers even
    // when interruption prevents 07/08 from applying the usual final operations.
    if (Buffs.Contains(902118)) Magic(902119);
    for (int32 Id : {730008, 730009, 730010, 730011, 730012, 902118, 902119})
    {
        RemoveBuff(Id);
        TraceHelperStart.Remove(Id);
    }
    bCastDamageMissile = false;
    EmittedAt.Reset();
    Seen.Reset();
}
