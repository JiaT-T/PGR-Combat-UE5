#include "GardenerTrainingWaves.h"
#include "GardenerChargePawn.h"
#include "GardenerStageHoldComponent.h"
#include "GardenerEncounterEnd.h"
#include "GardenerRoster.h"
#include "GardenerContactVFX.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "InputCoreTypes.h"
namespace{
TSharedPtr<FJsonObject> Data(const TCHAR* F){FString S;TSharedPtr<FJsonObject> J;return FFileHelper::LoadFileToString(S,*(FPaths::ProjectPluginsDir()/TEXT("PGRGardener/Resources")/F))&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S),J)?J:nullptr;}
struct FSlot{int32 Id=0,NPC=0;FString Anchor;TWeakObjectPtr<AGardenerChargePawn> GD;TWeakObjectPtr<UGardenerStageHoldComponent> Hold;bool Present=false;double End=-1;FVector Original,Spawn;};
struct FWaveWorld{
 TWeakObjectPtr<UWorld> W;TWeakObjectPtr<ACharacter>P;TWeakObjectPtr<APlayerController>C;TWeakObjectPtr<UGardenerEncounterEnd> End;TWeakObjectPtr<AActor> EventOwner;TArray<FSlot> Slots;FGardenerRoster Roster;TSharedPtr<FJsonObject> Pos,Floor;FVector Foot=FVector::ZeroVector,Fwd=FVector::ForwardVector,Right=FVector::RightVector;int32 Generation=0,Phase=-1,Token=0,Checks=0,Fails=0,Guards=0,ResolvedNpcs=0;bool Attempted=false,Armed=false,InTest=false,TestDone=false;double T=0,Started=0;
 void Say(const FString& S){UE_LOG(LogTemp,Display,TEXT("GD_WAVES %s"),*S);if(!InTest&&GEngine)GEngine->AddOnScreenDebugMessage(-1,3,FColor::Cyan,S);}
 void Check(bool B,const TCHAR* S){++Checks;if(!B)++Fails;UE_LOG(LogTemp,Display,TEXT("GD_WAVE_ASSERT %d %s"),B,S);}
 void Clear(){for(auto& s:Slots){if(s.GD.IsValid())s.GD->Destroy();}Slots.Reset();if(EventOwner.IsValid())EventOwner->Destroy();EventOwner.Reset();End.Reset();Roster.Notes.Reset();Token=0;Phase=-1;Armed=false;Guards=ResolvedNpcs=0;}
 bool Ground(const FString& Key,double& Z){if(!Floor)return false;auto H=Floor->GetObjectField(TEXT("heightCm"));return H&&H->TryGetNumberField(Key,Z);}
 bool Load(){Pos=Data(TEXT("GardenerStagePositions.json"));Floor=Data(TEXT("GardenerStageFloorResolved.json"));auto allow=Data(TEXT("GardenerEncounter.json"));return Pos&&Floor&&allow&&Pos->GetIntegerField(TEXT("stage"))==30200014&&Pos->GetStringField(TEXT("scene"))==TEXT("scene01602")&&Floor->GetIntegerField(TEXT("rawPerUnit"))==64&&allow->GetIntegerField(TEXT("flag"))==1&&allow->GetStringField(TEXT("globalKey"))==TEXT("4#93027")&&Roster.Configure(Data(TEXT("RoleTarget.json")));}
 bool Choose(){auto*Player=P.Get();auto*PC=C.Get();if(!IsValid(PC)||!IsValid(Player)||PC->GetPawn()!=Player)return false;
  Roster.Notes.Remove(TEXT("2#61"));Roster.Notes.Remove(TEXT("1#2002"));auto Active=[PC,Player](AActor*A){return A==Player&&PC->GetPawn()==Player&&!A->IsActorBeingDestroyed();};
  return Roster.Single([Player](int id)->AActor*{return id==1?Player:nullptr;},Active,Active,[Player](AActor*A,int i)->AActor*{return A==Player&&i==0?Player:nullptr;})&&Roster.Candidate(1038119,Active,Active)&&Roster.Notes.FindRef(TEXT("1#2002"))==Player;
 }
 int KnownCount(int from,int until)const{int n=0;for(const auto& S:Slots)if(S.Id>=from&&S.Id<=until&&S.Present)n++;return n;}
 bool Spawn(bool Wave2){auto* World=W.Get();if(!World||!P.IsValid()||!Pos)return false;auto wa=Pos->GetArrayField(TEXT("waves"));if(wa.Num()!=2)return false;auto q=wa[Wave2?1:0]->AsObject();auto actors=q->GetArrayField(TEXT("actors"));if(actors.Num()!=4||q->GetIntegerField(TEXT("state"))!=(Wave2?2:0))return false;
  const double x0=Pos->GetNumberField(TEXT("s1x")),y0=Pos->GetNumberField(TEXT("s1y"));double z0=0;if(!Ground("S1",z0))return false;
  for(int i=0;i<4;i++){auto j=actors[i]->AsObject();FSlot s;s.Id=3001+(Wave2?4:0)+i;s.NPC=j->GetIntegerField(TEXT("npc"));s.Anchor=j->GetStringField(TEXT("anchor"));if(j->GetStringField(TEXT("slot"))!=FString::Printf(TEXT("1#%d"),s.Id)||j->GetStringField(TEXT("face"))!=TEXT("S1"))return false;
   double z=0;if(!Ground(s.Anchor,z))return false;s.Original=FVector(j->GetNumberField(TEXT("x")),j->GetNumberField(TEXT("y")),z);s.Spawn=Foot+Right*((s.Original.X-x0)*100./64.)-Fwd*((s.Original.Y-y0)*100./64.)+FVector::UpVector*(z-z0);s.Present=true;
   if(s.NPC==92210){FVector d=Foot-s.Spawn;d.Z=0;FActorSpawnParameters par;par.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;auto*G=World->SpawnActor<AGardenerChargePawn>(AGardenerChargePawn::StaticClass(),s.Spawn,d.Rotation(),par);if(!G)return false;s.GD=G;int n=0;
    for(auto& It:G->Clips){auto N=It.Key.ToString();auto* E=LoadObject<UAnimSequence>(nullptr,*(TEXT("/Game/GardenerEvidence/SourceToolPose/A_")+N+TEXT(".A_")+N));if(E&&It.Value&&E->GetSkeleton()==It.Value->GetSkeleton()){It.Value=E;++n;}}if(n!=26){G->Destroy();return false;}G->ReturnToStand();G->bAdvanceFromWorldTick=!InTest;
    if(!Wave2){auto*Hold=NewObject<UGardenerStageHoldComponent>(G);G->AddInstanceComponent(Hold);Hold->RegisterComponent();if(!Hold->ConfigureSource()||!Hold->ApplyFirstWaveGrant(30200014,j->GetStringField(TEXT("slot")))){G->Destroy();return false;}s.Hold=Hold;}
    if(!InTest&&FParse::Param(FCommandLine::Get(),TEXT("GardenerOriginalContactVFX"))){auto* V=NewObject<UGardenerHitFxRelay>(G);G->AddInstanceComponent(V);V->RegisterComponent();V->Watch(G);}
   }else if(s.NPC!=90850||i!=3)return false;
   Slots.Add(s);Say(FString::Printf(TEXT("spawn slot=%d npc=%d anchor=%s mesh=%d facing=S1 local-relative-cm=(%.2f,%.2f,%.2f)"),s.Id,s.NPC,*s.Anchor,s.GD.IsValid(),s.Spawn.X-Foot.X,s.Spawn.Y-Foot.Y,s.Spawn.Z-Foot.Z));}
  return true;
 }
 bool Start(){++Generation;Clear();if(!P.IsValid()||!W.IsValid()||!Load())return false;Foot=P->GetActorLocation();Foot.Z-=P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();Fwd=P->GetActorForwardVector();Fwd.Z=0;Fwd.Normalize();Right=FVector::CrossProduct(FVector::UpVector,Fwd);Started=T;Phase=0;
  EventOwner=W->SpawnActor<AActor>();if(!EventOwner.IsValid())return false;auto* e=NewObject<UGardenerEncounterEnd>(EventOwner.Get());EventOwner->AddInstanceComponent(e);e->RegisterComponent();End=e;if(!e->LoadSource()||!Spawn(false)||!Choose()){Clear();return false;}
  Phase=1;Armed=true;Say(TEXT("stage 30200014 first group: 3 true Gardener and one 90850 logical slot, timed hold 700208 (5 sec); no neutral enemy impersonated"));return true;
 }
 bool Release(double Elapsed){if(Phase!=1||Elapsed<=5.||!End.IsValid())return false;for(auto& s:Slots)if(s.Present&&s.GD.IsValid()){if(!s.Hold.IsValid()||!s.Hold->ApplyStageRelease(30200014,1,FString::Printf(TEXT("1#%d"),s.Id),true,true))return false;++Guards;}
  const int next=End->BindEncounter(30200014,2);if(!next)return false;Token=next;Phase=2;for(const auto& s:Slots)End->SetSourceCheckNPC(Token,s.Id,s.Present);Say(TEXT("five-second original timer passed; held live Gardener slots released by 700271; no attack implied"));return true;}
 bool PlayBase(int32 K){if(Phase!=2||K<1||K>3||!Choose())return false;bool any=false;for(auto& s:Slots)if(s.Present&&s.Hold.IsValid()&&s.GD.IsValid()&&!s.GD->ActiveOriginalSkill&&!s.GD->bDead){
   double meters=FVector::Dist2D(P->GetActorLocation(),s.GD->GetActorLocation())/100.;if(!s.Hold->TryResolvedBaseCandidate(K,meters,Roster.Notes.FindRef(TEXT("1#2002")).Get(),true,false))continue;auto* a=s.GD->Clips.Find(FName(*FString::Printf(TEXT("Attack%02d"),K)));s.End=T+(a&&*a?(*a)->GetPlayLength():0);any=true;}
  if(!any)Say(TEXT("no accepted candidate: blocked, not in authored range, active or not eligible"));return any;}
 void FinishAct(){for(auto& s:Slots)if(s.Present&&s.GD.IsValid()&&s.End>=0&&!s.GD->bDead){auto* G=s.GD.Get();auto* PCaps=P->GetCapsuleComponent();FVector Feet=P->GetActorLocation();Feet.Z-=PCaps->GetScaledCapsuleHalfHeight();int id=G->ActiveOriginalSkill;
   if(id==902101||id==902102)G->TryRectangleContact(G->Epoch,id*100+1,P.Get(),G->GetActorLocation(),G->GetActorForwardVector(),Feet,PCaps->GetScaledCapsuleRadius(),true);
   if(id==902103)for(int mid:{90210301,90210302,90210303})G->TryCircleContact(G->Epoch,mid,P.Get(),G->GetActorLocation(),Feet,PCaps->GetScaledCapsuleRadius(),true);
   if(T>s.End){G->ReturnToStand();s.End=-1;}}}
 bool Death(int id){for(auto& s:Slots)if(s.Id==id&&s.Present&&s.GD.IsValid()&&!s.GD->bDead){s.GD->SupplyResolvedDeath();Say(FString::Printf(TEXT("resolved-death animation slot=%d only; source slot still present=1"),id));return s.GD->bDead;}return false;}
 bool ReportRetirement(int Context,int id){if(Context!=Generation)return false;return Retire(id);}
 bool Retire(int id){if((Phase!=2&&Phase!=3)||!End.IsValid())return false;for(auto& s:Slots)if(s.Id==id&&s.Present){if(!End->SetSourceCheckNPC(Token,id,0))return false;s.Present=false;if(s.GD.IsValid())s.GD->Destroy();++ResolvedNpcs;Say(FString::Printf(TEXT("explicit upstream CheckNpc(slot=%d)=false"),id));return true;}return false;}
 bool Progress(int pstate=1,int note=0){if(!End.IsValid()||(Phase!=2&&Phase!=3))return false;auto* pc=C.Get();pstate=pc&&pc->GetPawn()==P.Get()?pstate:0;End->SetSourceControl(Token,pstate,note);int next=End->TryAdvance(Token);if(!next)return false;
  if(next==3){if(End->LastBatch.Num()!=9||!Spawn(true)){Clear();return false;}Phase=3;for(const auto& s:Slots)if(s.Id>=3005&&!End->SetSourceCheckNPC(Token,s.Id,s.Present))return false;Say(TEXT("second group: source B105..B108; 3 real 92210, no inherited first-wave hold"));return true;}
  if(next==4&&End->LastBatch.Num()==3){Phase=4;Say(TEXT("authored clear flag 4#94001=1, request 8 sec timer, phase4; not immediate victory settlement or exit"));return true;}return false;}
 int NextPresent(bool OnlyLive=false)const{for(const auto& s:Slots)if(s.Present&&(!OnlyLive||(s.GD.IsValid()&&!s.GD->bDead)))return s.Id;return -1;}
 void Cmd(int k){if(k==0){Start();return;}if(k>=1&&k<=3){PlayBase(k);return;}if(k==4)Death(NextPresent(true));if(k==5){Retire(NextPresent());Progress();}if(k==6)Say(FString::Printf(TEXT("phase=%d 1st=%d 2nd=%d time=%.2f; 4=visual death only, 5=supply slot retirement"),Phase,KnownCount(3001,3004),KnownCount(3005,3008),T-Started));}
 void Test(){TestDone=true;Check(Start(),TEXT("real training world spawns first source group"));if(!Armed){FPlatformMisc::RequestExitWithStatus(false,8);return;}
  Check(P->GetClass()->GetName().Contains(TEXT("BP_NanamiEquipped"))&&Choose()&&Roster.Called==TArray<int>({95618,95619,1038120}),TEXT("actual possessed Nanami resolved by source roster output on stage flag"));
  Check(Slots.Num()==4&&KnownCount(3001,3004)==4&&!Slots[3].GD.IsValid()&&Slots[3].NPC==90850,TEXT("three actual Gardener, fourth true other NPC logical slot never impersonated"));
  for(int i=0;i<3;i++){auto& s=Slots[i];auto*G=s.GD.Get();Check(G&&G->Body->GetSkeletalMeshAsset()&&G->Clips.Num()==26&&G->GetActorLocation().Equals(s.Spawn,.025)&&FVector::DotProduct(G->GetActorForwardVector(),(Foot-s.Spawn).GetSafeNormal2D())>.99998&&s.Hold->InspectCoreGate(false)==EGardenerSourceGate::Blocked,TEXT("real source anchor S1 facing, 26 poses, initialized gate"));}
  Check(Slots[1].GD.IsValid()&&FMath::IsNearlyEqual(FVector::Dist2D(Foot,Slots[1].Spawn),FMath::Sqrt(5.*5.+227.*227.)*100./64.,.01),TEXT("B102 distance respects supported scene01602 scale, not raw UE cm"));
  Check(!Release(4.99)&&!Release(5.)&&Phase==1&&!PlayBase(1),TEXT("no premature exact-edge release or blind cast"));Check(Release(5.01)&&Guards==3&&Phase==2,TEXT("all three local hold blocks released, not cast"));
  Check(!PlayBase(1),TEXT("original anchors place all three outside candidate1 radius at S1"));FVector orig=P->GetActorLocation(),Near=Slots[1].Spawn+(Foot-Slots[1].Spawn).GetSafeNormal2D()*145.+FVector::UpVector*P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();P->SetActorLocation(Near,false,nullptr,ETeleportType::TeleportPhysics);
  Check(PlayBase(1)&&Slots[1].GD->ActiveOriginalSkill==902101,TEXT("same controlled host cast accepted when actual player in range"));
  Slots[1].GD->StepSourceClock(.9);FinishAct();Check(Slots[1].GD->GetLastSourceMissile()==90210101,TEXT("B102 actor dispatches original frame 26 missile"));P->SetActorLocation(orig,false,nullptr,ETeleportType::TeleportPhysics);
  Check(Death(3001)&&!Progress()&&KnownCount(3001,3004)==4,TEXT("actual death presentation does not retire authoritative source window"));for(int i=3001;i<=3003;i++)Check(Retire(i)&&!Progress(),TEXT("3/4 invalid must not spawn next wave"));Check(Retire(3004)&&Progress()&&Phase==3&&End->LastBatch.Num()==9,TEXT("fourth non-Gardener slot retirement opens original 9 command batch"));
  Check(Slots.Num()==8&&KnownCount(3005,3008)==4&&!Slots[4].Hold.IsValid()&&Slots[7].NPC==90850,TEXT("wave2 does not inherit 700208"));for(int i=3005;i<=3008;i++)Check(Retire(i),TEXT("retire each real second-wave source slot"));Check(!Progress(0,0)&&!Progress(1,1)&&Progress(1,0)&&Phase==4,TEXT("valid player, all eight retired and no finish note required"));Check(!Progress()&&End->LastBatch[1]==TEXT("DoGetTime=1#1001|8"),TEXT("settlement not fired on eight-second request"));int old=Generation;Check(Start()&&Release(5.1)&&!ReportRetirement(old,3001)&&KnownCount(3001,3004)==4,TEXT("fresh encounter does not accept stale/invalid token"));Say(FString::Printf(TEXT("FINISH checks=%d failed=%d"),Checks,Fails));FPlatformMisc::RequestExitWithStatus(false,Fails?3:0);}
 void Tick(UWorld*World,double dt){if(!World||!World->IsGameWorld())return;if(W.Get()!=World){*this=FWaveWorld();W=World;InTest=FParse::Param(FCommandLine::Get(),TEXT("GardenerStagesTest"));}auto*PC=World->GetFirstPlayerController();auto*pl=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;if(!PC||!pl||!pl->GetMesh()||!pl->GetMesh()->GetSkeletalMeshAsset())return;C=PC;P=pl;T+=dt;
  if(InTest){if(!TestDone)Test();return;}if(!Armed){
  if(!Attempted){Attempted=true;if(!Start())Say(TEXT("stage data unavailable; install local Gardener resources and press NumPad0 to retry"));}
  else if(PC->WasInputKeyJustPressed(EKeys::NumPadZero))Start();
  return;
 }
  if(Phase==1)Release(T-Started);FinishAct();const FKey K[]={EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,EKeys::NumPadFour,EKeys::NumPadFive,EKeys::NumPadSix};for(int i=0;i<7;i++)if(PC->WasInputKeyJustPressed(K[i]))Cmd(i);}
};FWaveWorld Wav;}
bool GardenerTrainingWaves(UWorld* W,double Dt){if(!FParse::Param(FCommandLine::Get(),TEXT("GardenerSourceWaves")))return false;Wav.Tick(W,Dt);return true;}
