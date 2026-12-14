#include "NativeGardenerAI.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
ANativeGardenerAI::ANativeGardenerAI(){SourceBrain=CreateDefaultSubobject<UBehaviorTreeComponent>(TEXT("OriginalBehaviorBrain"));BrainComponent=SourceBrain;bStartAILogicOnPossess=false;}
int32 ANativeGardenerAI::Observed(){auto* B=GetBlackboardComponent();return B?B->GetValueAsInt(TEXT("ObservedBits")):0;}
int32 ANativeGardenerAI::TruthBits(){auto* B=GetBlackboardComponent();return B?B->GetValueAsInt(TEXT("TruthBits")):0;}
bool ANativeGardenerAI::EvaluateNative(UBehaviorTree*T,int K,int V,int Serial,AActor*Target){
 if(!T||!T->RootNode||!T->BlackboardAsset||!SourceBrain||!GetPawn())return false;UBlackboardComponent* BB=nullptr;if(!UseBlackboard(T->BlackboardAsset,BB)||!BB)return false;
 SourceBrain->StopTree(EBTStopMode::Forced);Unknown=false;LastUnknown=0;Commands.Reset();Visited.Reset();Attack=0;Result=-9;
 BB->SetValueAsInt(TEXT("ObservedBits"),K);BB->SetValueAsInt(TEXT("TruthBits"),V);BB->SetValueAsInt(TEXT("OwnerEpoch"),Serial);BB->SetValueAsObject(TEXT("SourceOwner"),GetPawn());BB->SetValueAsObject(TEXT("SourceTarget"),Target);
 SourceBrain->StartTree(*T,EBTExecutionMode::SingleRun);int n=0;for(;n<160&&Result==-9;n++)SourceBrain->TickComponent(.033333f,LEVELTICK_All,nullptr);
 if(Result==-9){SourceBrain->StopTree(EBTStopMode::Forced);return false;}if(Result!=1){Attack=0;Commands.Reset();}
 SourceBrain->StopTree(EBTStopMode::Forced);return true;
}
EBTNodeResult::Type UGardenerSourceTreeLeaf::ExecuteTask(UBehaviorTreeComponent& B,uint8*){
 auto* A=Cast<ANativeGardenerAI>(B.GetAIOwner());if(!A)return EBTNodeResult::Failed;
 if(Boundary){A->Result=A->Unknown?-1:Boundary==1?1:0;return EBTNodeResult::Succeeded;}
 if(A->Unknown)return EBTNodeResult::Failed;
 A->Visited.Add(OriginalNode);
 if(PredicateSlot>=32){A->Unknown=true;return EBTNodeResult::Failed;}
 if(PredicateSlot>=0){const uint32 mask=1u<<PredicateSlot;if(!(A->Observed()&mask)){A->Unknown=true;A->LastUnknown=OriginalNode;return EBTNodeResult::Failed;}bool v=bool(A->TruthBits()&mask)!=bNegateOriginal;return v?EBTNodeResult::Succeeded:EBTNodeResult::Failed;}
 if(bEmitsCommand){A->Commands.Add(OriginalNode);if(CastOriginalSkill)A->Attack=CastOriginalSkill;}return EBTNodeResult::Succeeded;
}
FString UGardenerSourceTreeLeaf::GetStaticDescription()const{if(Boundary)return TEXT("UE adapter output only; not an original package node");return FString::Printf(TEXT("Original node %d | %s(%s) | predicate slot %d; inverted=%d"),OriginalNode,*Operation,*OriginalArguments,PredicateSlot,bNegateOriginal);}
