#pragma once
#include "CoreMinimal.h"
#include "AIController.h"
#include "BehaviorTree/BTTaskNode.h"
#include "NativeGardenerAI.generated.h"
class UBehaviorTree;
class UBehaviorTreeComponent;
UCLASS()
class NATIVEGARDENERTREE_API ANativeGardenerAI:public AAIController{
 GENERATED_BODY()
public:
 ANativeGardenerAI();UPROPERTY() TObjectPtr<UBehaviorTreeComponent> SourceBrain;
 bool EvaluateNative(UBehaviorTree* Tree,int32 K,int32 V,int32 Serial,AActor* Target);int32 Observed();int32 TruthBits();
 TArray<int32> Commands,Visited;int32 Attack=0,Result=-9;bool Unknown=false;int32 LastUnknown=0;
};
UCLASS()
class NATIVEGARDENERTREE_API UGardenerSourceTreeLeaf:public UBTTaskNode{
 GENERATED_BODY()
public:
 UPROPERTY(EditAnywhere,Category="Original") int32 OriginalNode=0;
 UPROPERTY(EditAnywhere,Category="Original") FString Operation;
 UPROPERTY(EditAnywhere,Category="Original") FString OriginalArguments;
 UPROPERTY(EditAnywhere,Category="Original") int32 PredicateSlot=-1;
 UPROPERTY(EditAnywhere,Category="Original") bool bNegateOriginal=false;
 UPROPERTY(EditAnywhere,Category="Original") bool bEmitsCommand=false;
 UPROPERTY(EditAnywhere,Category="Original") int32 CastOriginalSkill=0;
 UPROPERTY() int32 Boundary=0;
 virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp,uint8* NodeMemory)override;
 virtual FString GetStaticDescription()const override;
};
