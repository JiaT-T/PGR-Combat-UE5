#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GardenerChargeRules.generated.h"
struct FGardenChargeStep{int32 State=-1,Cast=0;TArray<int32> Events;};
UCLASS()
class PGRGARDENER_API UGardenerChargeRules:public UActorComponent{
 GENERATED_BODY()
 struct FNode{int32 Type=0,Slot=-1,Invert=0,Cast=0,Emit=0;TArray<int32> Children;};
 TMap<int32,FNode> All;TMap<int32,int32> Roots;
 int32 EvalNode(int32 Node,int32 Known,int32 Bits,FGardenChargeStep& Out,int32 Depth) const;
public:
 bool LoadRules();
 FGardenChargeStep Evaluate(int32 Behavior,int32 Known,int32 Bits)const;
};
