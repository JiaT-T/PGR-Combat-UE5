#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GardenerEncounterEnd.generated.h"
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGardenerStageCommand,const FString&,Command);
UCLASS(ClassGroup=Gardener,meta=(BlueprintSpawnableComponent))
class PGRGARDENER_API UGardenerEncounterEnd:public UActorComponent{
 GENERATED_BODY()
public:
 UFUNCTION(BlueprintCallable) bool LoadSource();
 UFUNCTION(BlueprintCallable) int32 BindEncounter(int32 SourceStage,int32 SourceState);
 UFUNCTION(BlueprintCallable) bool SetSourceCheckNPC(int32 Token,int32 OriginalSlot,int32 Exists);
 UFUNCTION(BlueprintCallable) bool SetSourceControl(int32 Token,int32 ActivePlayerExists,int32 FinishTimerNoteExists);
 UFUNCTION(BlueprintCallable) int32 TryAdvance(int32 Token);
 UPROPERTY(BlueprintReadOnly) int32 Phase=-1;
 UPROPERTY(BlueprintAssignable) FGardenerStageCommand OnAuthoredCommand;
 UPROPERTY(BlueprintReadOnly) TArray<FString> LastBatch;
 static int32 Decide(int32 Phase,int32 KnownMask,int32 PresentMask,int32 Role,int32 Note);
private:
 int32 Key=0,Known=0,Present=0,Role=-1,Note=-1;TMap<int32,TArray<FString>> Authored;
};
