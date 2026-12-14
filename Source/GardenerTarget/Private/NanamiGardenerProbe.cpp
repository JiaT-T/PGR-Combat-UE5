#if WITH_DEV_AUTOMATION_TESTS
#include "NanamiContactBridge.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/CombatComponent.h"
#include "Motion/CombatMotionComponent.h"
#include "GardenerPackagePawn.h"
#include "GardenerAfterDamage.h"
#include "GardenerResolvedDamageBus.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/DamageType.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNanamiToTwoGardeners,"PGR.Combat.IsolatedSmoke.NanamiTwoGardeners.Attack01Receipts",EAutomationTestFlags::ClientContext|EAutomationTestFlags::ProductFilter)
bool FNanamiToTwoGardeners::RunTest(const FString&){
 auto*W=AutomationCommon::GetAnyGameWorld();auto*PC=W?W->GetFirstPlayerController():nullptr;auto*P=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
 if(!TestTrue(TEXT("Default real training and possessed equipped Nanami"),W&&PC&&P&&W->GetMapName().Contains(TEXT("L_NanamiTraining"))&&P->GetClass()->GetFName()==TEXT("BP_NanamiEquipped_C")))return false;
 auto* RenderRig=P->GetMesh();if(!TestNotNull(TEXT("Has actual equipped render mesh on default pawn"),RenderRig))return false;
 const bool OriginalAlways=RenderRig->bEnableUpdateRateOptimizations;
 const auto OriginalTick=RenderRig->VisibilityBasedAnimTickOption;
 RenderRig->bEnableUpdateRateOptimizations=false;RenderRig->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
 RenderRig->RefreshBoneTransforms();
 const int HitIx=RenderRig->GetBoneIndex(TEXT("HitCase"));const int RootIx=0;
 if(!TestTrue(TEXT("actual equipped mesh has HitCase"),HitIx!=INDEX_NONE))return false;
 const FTransform Hit=RenderRig->GetSocketTransform(TEXT("HitCase"),RTS_World);const FTransform Root=RenderRig->GetBoneTransform(RootIx);const FTransform Comp=RenderRig->GetComponentTransform();const FVector Local=Comp.InverseTransformPosition(Hit.GetTranslation());
 const auto Rel=RenderRig->GetRelativeTransform();auto V=[](const FVector& E){return FString::Printf(TEXT("%.7f,%.7f,%.7f"),E.X,E.Y,E.Z);};auto QuatText=[](const FQuat& E){return FString::Printf(TEXT("%.9f,%.9f,%.9f,%.9f"),E.X,E.Y,E.Z,E.W);};
 AddInfo(FString::Printf(TEXT("PGR_NANAMI_RIG instance=%s map=%s relT=%s relQuatXYZW=%s relScale=%s worldT=%s worldQuatXYZW=%s worldScale=%s rootWorld=%s HitIx=%d HitCaseWorld=%s HitLocal=%s refRootToHitZCm=%.4f"),*P->GetName(),*W->GetMapName(),*V(Rel.GetLocation()),*QuatText(Rel.GetRotation()),*V(Rel.GetScale3D()),*V(Comp.GetLocation()),*QuatText(Comp.GetRotation()),*V(Comp.GetScale3D()),*V(Root.GetTranslation()),HitIx,*V(Hit.GetTranslation()),*V(Local),Hit.GetTranslation().Z-Root.GetTranslation().Z));
 RenderRig->bEnableUpdateRateOptimizations=OriginalAlways;RenderRig->VisibilityBasedAnimTickOption=OriginalTick;
 auto*C=P->FindComponentByClass<UCombatComponent>();auto*M=P->FindComponentByClass<UCombatMotionComponent>();
 FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 auto Spawn=[&](int i){return W->SpawnActor<AGardenerPackagePawn>(AGardenerPackagePawn::StaticClass(),P->GetActorLocation()+FVector(210,(i?130:-130),350),FRotator::ZeroRotator,Params);};
 auto* A=Spawn(0);auto* B=Spawn(1);
 if(!TestTrue(TEXT("Both distinct real source-rigged 92210 defenders initialized"),C&&M&&A&&B&&A!=B&&A->NpcId==92210&&B->NpcId==92210&&A->Body->GetSkeletalMeshAsset()&&B->Body->GetSkeletalMeshAsset()&&A->Clips.Contains(TEXT("Stand2"))&&B->Clips.Contains(TEXT("Stand2"))&&A->SourceNodeCount>0&&B->SourceNodeCount>0))return false;
 A->SetCanBeDamaged(true);B->SetCanBeDamaged(true);
 constexpr ECollisionChannel Q=ECC_GameTraceChannel17;
 auto Rig=[&](AGardenerPackagePawn* T){auto* S=NewObject<USphereComponent>(T);T->AddInstanceComponent(S);S->SetupAttachment(T->GetRootComponent());S->InitSphereRadius(18.f);S->SetCollisionEnabled(ECollisionEnabled::QueryOnly);S->SetCollisionResponseToAllChannels(ECR_Ignore);S->SetCollisionResponseToChannel(Q,ECR_Block);S->RegisterComponent();return S;};
 auto*SA=Rig(A);auto*SB=Rig(B);
 auto Probe=[W,P,Q](FVector Center){FHitResult H;FCollisionQueryParams F(SCENE_QUERY_STAT(NanamiGardenerEvidence),false,P);W->SweepSingleByChannel(H,Center-FVector(60,0,0),Center+FVector(60,0,0),FQuat::Identity,Q,FCollisionShape::MakeSphere(2.f),F);return H;};
 auto*Bus=NewObject<UGardenerResolvedDamageBus>(P);P->AddInstanceComponent(Bus);Bus->RegisterComponent();auto*Bridge=NewObject<UNanamiContactBridge>(P);P->AddInstanceComponent(Bridge);Bridge->RegisterComponent();
 if(!TestTrue(TEXT("Bridge observes real Nanami as instigator and original receiver class as actors"),Bridge->Init(P,PC,A,B,Bus)))return false;
 auto Rec=[&](AGardenerPackagePawn*T){auto*R=NewObject<UGardenerAfterDamage>(T);T->AddInstanceComponent(R);R->RegisterComponent();if(!R->Load()||!R->Bind(Bus))return static_cast<UGardenerAfterDamage*>(nullptr);R->SetActivationWitness(1);return R;};auto*RA=Rec(A);auto*RB=Rec(B);if(!TestTrue(TEXT("unchanged receiver two original data rows and independent binding"),RA&&RB&&RA!=RB))return false;
 const bool TwoPending=FParse::Param(FCommandLine::Get(),TEXT("PGRGardenerTwoPending"));const bool Abandon=FParse::Param(FCommandLine::Get(),TEXT("PGRGardenerAbandon"));bool Reverse=FParse::Param(FCommandLine::Get(),TEXT("PGRGardenerReverse"));bool Bad=FParse::Param(FCommandLine::Get(),TEXT("PGRGardenerWrongOwner"));
 auto Key=[PC](bool Down){PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton,Down?IE_Pressed:IE_Released,Down?1.f:0.f));};
 AddInfo(FString::Printf(TEXT("PGR_PAIR_WORLD map=%s pawn=%s A=%s B=%s sourceNodes=%d/%d activation=explicit-confirmed-fixture noOriginalHpFormula"),*W->GetMapName(),*P->GetClass()->GetName(),*A->GetName(),*B->GetName(),A->SourceNodeCount,B->SourceNodeCount));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Step=0,Round=0,Id=int64(0),Prev=int64(0),N=0,At=FPlatformTime::Seconds()]()mutable{
  auto Finish=[&](){Key(false);Bridge->Close();RA->Unbind();RB->Unbind();A->Destroy();B->Destroy();};
  if(FPlatformTime::Seconds()-At>35){AddError(FString::Printf(TEXT("timed out step=%d round=%d active=%s pos=%.4f"),Step,Round,*C->GetActiveActionId().ToString(),M->GetActionMontagePosition()));Finish();return true;}
  bool Left=(Round==0)!=Reverse;auto*T=Left?A:B;auto*Other=Left?B:A;auto*Sensor=Left?SA:SB;auto*RT=Left?RA:RB;auto*RO=Left?RB:RA;
  if(Step==0){if(!C->GetActiveActionId().IsNone())return false;if(++N<4)return false;Key(true);Step=1;N=0;return false;}
  if(Step==1){if(C->GetActiveActionId()!=TEXT("Attack01"))return false;Id=C->GetActiveInstanceId();if(!TestTrue(TEXT("fresh real basic instance"),Id>0&&Id!=Prev)){Finish();return true;}Key(false);Step=2;}
  if(Step==2){
   const float Pos=M->GetActionMontagePosition();if(Pos<.15f)return false;if(!TestTrue(TEXT("source frame3/20 opening within .1s life"),C->GetActiveActionId()==TEXT("Attack01")&&Pos<.25f)){Finish();return true;}
   auto Empty=Probe(Sensor->GetComponentLocation()+FVector(0,0,130));auto H=Probe(Sensor->GetComponentLocation());
   if(!TestTrue(TEXT("Chaos contact on intended real Gardener only; separate lane is a miss"),H.bBlockingHit&&H.GetActor()==T&&H.GetComponent()==Sensor&&Empty.GetActor()!=T&&Empty.GetActor()!=Other)){Finish();return true;}
   int rb=RT->Requests,ob=RO->Requests,cc=Bridge->AcceptedContacts,dd=Bridge->AfterPublished;
   if(TwoPending){
    const auto OtherHit=Probe(SB->GetComponentLocation());
    const bool Arms=Bridge->AcceptHit(H,SA,13080102,Id,41)&&Bridge->AcceptHit(OtherHit,SB,13080102,Id,42);
    if(!TestTrue(TEXT("two explicitly separate externally identified contacts can coexist in fixture"),Arms)){Finish();return true;}
    TestFalse(TEXT("receipt cannot be applied to bystander even when that defender has a different pending receipt"),Bridge->DeliverRecognized(B,Id,41));
    TestTrue(TEXT("numeric-free settled receipt B first, leaves A unchanged"),Bridge->DeliverRecognized(B,Id,42)&&RA->Requests==0&&RB->Requests==1);
    TestFalse(TEXT("replay B while A still pending does not consume A"),Bridge->DeliverRecognized(B,Id,42));
    TestTrue(TEXT("independent numeric-free settled receipt A succeeds second"),Bridge->DeliverRecognized(A,Id,41)&&RA->Requests==1&&RB->Requests==1);
    TestTrue(TEXT("no generic damage callback or invented HP subtraction needed"),Bridge->DamageCallbacks==0&&Bridge->AfterPublished==2);
    AddInfo(FString::Printf(TEXT("PGR_PAIR_END separate-authoritative-receipts=41,42 acknowledgmentOrder=42,41 markers=1,1 numericDamageCallbacks=0 nativeMultiTargetPolicyNotAsserted=1 pos=%.4f"),Pos));Finish();return true;
   }
   TestFalse(TEXT("miss does not arm receipt"),Bridge->AcceptHit(Empty,Sensor,13080102,Id));
   TestFalse(TEXT("visual source13080103 cannot arm damage"),Bridge->AcceptHit(H,Sensor,13080103,Id));
   TestFalse(TEXT("old or zero instance cannot arm"),Bridge->AcceptHit(H,Sensor,13080102,Prev));TestFalse(TEXT("hit actor cannot be substituted via other sensor"),Bridge->AcceptHit(H,Left?SB:SA,13080102,Id));
   if(!TestTrue(TEXT("actual spatial Hit accepts only current authorized damaging source"),Bridge->AcceptHit(H,Sensor,13080102,Id))){Finish();return true;}
   TestFalse(TEXT("second report of same sweep before settlement is not a second contact"),Bridge->AcceptHit(H,Sensor,13080102,Id));Bus->Publish(1,P,T,W->GetTimeSeconds());
   if(!TestTrue(TEXT("Contact and explicit BeforeDamage still create zero defender marker"),RT->Requests==rb&&RO->Requests==ob)){Finish();return true;}
   if(Abandon&&Round==0){auto*AI=P->GetMesh()->GetAnimInstance();auto*Active=AI?AI->GetCurrentActiveMontage():nullptr;if(!TestNotNull(TEXT("abandon an actual Attack01 after spatial contact before damage"),Active)){Finish();return true;}AI->Montage_Stop(0.f,Active);AddInfo(FString::Printf(TEXT("PGR_PAIR_ABANDON id=%lld target=%s resolvedBeforeStop=%d"),Id,*T->GetName(),Bridge->AfterPublished));Step=4;return false;}
   TestFalse(TEXT("wrong candidate cannot acknowledge a receipt"),Bridge->DeliverRecognized(Other,Id));TestFalse(TEXT("old action id cannot settle"),Bridge->DeliverRecognized(T,Prev));
   const float Fixture=7.f;const int cb=Bridge->DamageCallbacks;UGameplayStatics::ApplyDamage(Other,Fixture,PC,P,UDamageType::StaticClass());
   if(!TestTrue(TEXT("foreign UE OnTakeAnyDamage cannot consume active defender ticket"),Bridge->DamageCallbacks==cb+1&&Bridge->AfterPublished==dd&&RT->Requests==rb&&RO->Requests==ob)){Finish();return true;}
   UGameplayStatics::ApplyDamage(T,Fixture,PC,P,UDamageType::StaticClass());
   if(!TestTrue(TEXT("even same attacker and correct target numeric UE callback cannot steal receipt absent its original event ID"),Bridge->DamageCallbacks==cb+2&&Bridge->AfterPublished==dd&&RT->Requests==rb)){Finish();return true;}
   TestFalse(TEXT("mismatching authenticated event ID cannot confirm valid contact"),Bridge->DeliverRecognized(T,Id,88002));
   TestEqual(TEXT("No damage call on a bystander"),Bridge->DispatchUETransportFixture(Other,Id,1,Fixture),0.f);
   TestEqual(TEXT("No damage call on an old instance"),Bridge->DispatchUETransportFixture(T,Prev,1,Fixture),0.f);
   TestEqual(TEXT("No damage call on a foreign receipt"),Bridge->DispatchUETransportFixture(T,Id,88002,Fixture),0.f);
   TestEqual(TEXT("Rejected transports do not notify other listeners"),Bridge->DamageCallbacks,cb+2);
   const float Engine=Bridge->DispatchUETransportFixture(T,Id,1,Fixture);
   if(!TestTrue(TEXT("real engine callback releases one confirmed targeted AfterDamage; magnitude is only a test transport"),Engine==Fixture&&Bridge->AfterPublished==dd+1&&Bridge->AcceptedContacts==cc+1&&RT->Requests==rb+1&&RO->Requests==ob&&RT->LastSelfMagic==900052&&RT->LastWriter.Get()==T&&RT->LastRecipient.Get()==T)){Finish();return true;}
   TestEqual(TEXT("No damage call on replay"),Bridge->DispatchUETransportFixture(T,Id,1,Fixture),0.f);
   TestFalse(TEXT("same authenticated receipt retransmission is rejected"),Bridge->DeliverRecognized(T,Id));TestFalse(TEXT("same damaging emission/target key cannot re-arm after ack"),Bridge->AcceptHit(H,Sensor,13080102,Id));
   UGameplayStatics::ApplyDamage(T,Fixture,PC,P,UDamageType::StaticClass());const double t=W->GetTimeSeconds();
   if(!TestTrue(TEXT("engine callback replay does not duplicate source 900052 or mark a different Gardener"),RT->Requests==rb+1&&RO->Requests==ob&&Bridge->AfterPublished==dd+1&&RT->Inspect(t+.049)==EGdMarkerKnowledge::Present&&RT->Inspect(t+.050)==EGdMarkerKnowledge::ExactBoundaryUnresolved&&RT->Inspect(t+.051)==EGdMarkerKnowledge::Clear)){Finish();return true;}
   AddInfo(FString::Printf(TEXT("PGR_PAIR_CONTACT round=%d instance=%lld source=13080102 skill=130801 frame=3 pos=%.4f target=%s wrong=%s realHit=%d sourceDamage=130864 receipts=%d callbacks=%d defenderA=%d defenderB=%d mode=transport-only"),Round,Id,Pos,*T->GetName(),*Other->GetName(),H.bBlockingHit?1:0,Bridge->AfterPublished,Bridge->DamageCallbacks,RA->Requests,RB->Requests));
   if(Bad){TestEqual(TEXT("Deliberately wrong: bystander gained the attack recipient marker"),RO->Requests,ob+1);Finish();return true;}
   Step=3;return false;
  }
  if(Step==4){if(!C->GetActiveActionId().IsNone())return false;TestFalse(TEXT("late original owner cannot route abandoned contact after action ended"),Bridge->DeliverRecognized(T,Id));if(!TestTrue(TEXT("no marker on canceled or wrong target"),RA->Requests==0&&RB->Requests==0&&Bridge->AfterPublished==0)){Finish();return true;}Prev=Id;++Round;Step=0;N=0;At=FPlatformTime::Seconds();return false;}
  if(Step==3){if(!C->GetActiveActionId().IsNone())return false;Prev=Id;++Round;if(Round==2){if(Abandon){TestTrue(TEXT("abandoned old source did not poison next valid new attack"),RA->Requests==0&&RB->Requests==1&&Bridge->AcceptedContacts==2&&Bridge->AfterPublished==1&&Bridge->DamageCallbacks==4);AddInfo(TEXT("PGR_PAIR_END order=abandonA-then-B realCasts=2 markers=0,1 oldReceiptRejected=true nextReceived=true"));Finish();return true;}TestTrue(TEXT("two independent fresh casts route to two different NPCs exactly once"),RA->Requests==1&&RB->Requests==1&&Bridge->AfterPublished==2&&Bridge->AcceptedContacts==2&&Bridge->DamageCallbacks==8);AddInfo(FString::Printf(TEXT("PGR_PAIR_END order=%s realCasts=2 markers=1,1 exactNativeDamage=unknown numericHPChangesAppliedByBridge=0"),Reverse?TEXT("BA"):TEXT("AB")));Finish();return true;}Step=0;N=0;At=FPlatformTime::Seconds();}
  return false;
 }));return true;
}
#endif
