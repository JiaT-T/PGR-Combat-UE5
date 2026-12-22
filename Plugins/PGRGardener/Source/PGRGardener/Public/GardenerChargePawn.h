#pragma once
#include "CoreMinimal.h"
#include "GardenerPackagePawn.h"
#include "GardenerChargePawn.generated.h"
class UGardenerChargeRules;
class AGardenerChargePawn;struct FGardenChargeStep;
DECLARE_DELEGATE_RetVal_SevenParams(bool,FNativeChargeHook,AGardenerChargePawn*,int32,int32,int32,int32,AActor*,FGardenChargeStep&);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGardenerTargetMagic,AActor*,Victim,int32,OriginalMagicId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FGardenerVisualRequest,FString,Effect,FString,Joint,float,Seconds);
UCLASS(BlueprintType,Blueprintable)
class PGRGARDENER_API AGardenerChargePawn:public AGardenerPackagePawn{
 GENERATED_BODY()
public:
 static FNativeChargeHook NativeChargeHook;
 AGardenerChargePawn();
 UFUNCTION(BlueprintCallable,Category="Source Gardener") bool TrySourceBaseSlot(int32 Candidate,double ResolvedDistance,AActor* ActualTarget,bool SharedCastGateResolved);
 UFUNCTION(BlueprintPure,Category="Source Gardener") double GetBaseRadius(int32 Candidate)const;
 bool ApplyResolvedStagePoseMagic(int32 Stage,const FString& OriginalSlot);
 void BeginPlay()override;
 void Tick(float DeltaSeconds)override;
 UFUNCTION(BlueprintCallable,Category="Source Gardener") bool BeginResolvedAbility(int32 SourceSkillId,AActor* InitialTarget);
 UFUNCTION(BlueprintCallable,Category="Source Gardener") void SetResolvedFacts(bool Action0,bool Action1,bool OutsideBoth,bool ObstaclePredicate);
 UFUNCTION(BlueprintCallable,Category="Source Gardener") bool TryRectangleContact(int32 SkillInstance,int32 Missile,AActor* Other,FVector ConfirmedOrigin,FVector Forward,FVector OpposingFoot,float OpposingRadiusCm,bool ConfirmedOpponent);
 UFUNCTION(BlueprintCallable,Category="Source Gardener") bool TryCircleContact(int32 SkillInstance,int32 Missile,AActor* Other,FVector ConfirmedOrigin,FVector OpposingFoot,float OpposingRadiusCm,bool ConfirmedOpponent);
 UFUNCTION(BlueprintCallable,Category="Source Gardener") bool SupplySourceContact(int32 SkillInstance,int32 Projectile,AActor* ResolvedTarget);
 UFUNCTION(BlueprintCallable,Category="Source Gardener") void SupplyResolvedDeath();
 UFUNCTION(BlueprintCallable,Category="Source Gardener") void StepSourceClock(double Seconds);
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Source Gardener") bool bAdvanceFromWorldTick=false;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") int32 Epoch=0;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") TArray<int32> SkillHistory;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") TArray<int32> TargetOps;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") TSet<int32> SourceStates;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") TSet<int32> Buffs;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") TSet<int32> Behaviors;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") bool bDead=false;
 UPROPERTY(BlueprintReadOnly,Category="Source Gardener") bool bDeathEffectRequested=false;
 UPROPERTY(BlueprintAssignable,Category="Source Gardener") FGardenerTargetMagic OnTargetMagicRequested;
 UPROPERTY(BlueprintAssignable,Category="Source Gardener") FGardenerVisualRequest OnOriginalVisualRequested;
public:
 bool ArmEvidenceTree();bool SupplySourceHelperPredicates(int32 Instance,int32 Known,int32 Values);int32 OriginalTreeDispatches=0,LastHelperId=0,LastHelperState=-1,LastSuccessfulHelper=0;FString LastSourceCmds;
protected:
 // Externally timed combat uses the same manifest and helper graph as the preview.
 bool ReadBaseMove(int32 Candidate, int32& Skill, float& RangeCm, float& Cooldown, bool& Outside) const;
 int32 ResolveCharge(int32 Helper, bool HasTarget, bool Idle, bool TimedOut, bool InFront, bool InRange, bool Blocked);
 void ClearCharge();

private:
 UPROPERTY() TObjectPtr<UGardenerChargeRules> ActiveTreeRules;int32 ObservedMask=0,ObservedBits=0;TMap<int32,double> TraceHelperStart;void ExecuteTypedHelperTree();

 struct FContact{double Live,Delay,X,Y,OX,OY;int32 Bind,Repeat,Shape,Type,State;TArray<int32> Target,Caster;};
 TMap<int32,FContact> Contacts;TMap<int32,int32> EmittedAt;TMap<int32,TSet<TWeakObjectPtr<AActor>>> Seen;
 struct FBase{int32 Skill,Gate,Writer,Armed;double Radius,Timer;bool Outside;};
 TMap<int32,FBase> Base;TSet<int32> BaseEnabled;TMap<int32,double> ReArm;
 struct FSkill{FString Final;};
 struct FRule{int32 Behavior,Node,To;};
 struct FMagic{FString Op;TArray<FString> Args;};
 struct FBuff{int32 Magic;FString Kind,Cover,Effect;};
 TMap<int32,FString> StageBuffMutex;
 TMap<int32,double> OriginalHelperLife,ExpireHelperAt;
 TMap<int32,FSkill> Skills; TMap<FString,FRule> Rules;TMap<int32,FMagic> Magics;TMap<int32,FBuff> BuffData;
 TArray<int32> CasterOps,ContactOps; TWeakObjectPtr<AActor> Victim;int32 DeathMissile=0;FString DeathEffect,DeathJoint;
 double Clock=0,Start=0,AttachedAt=0,Limit=0,DeathSeconds=0; bool bReady=false,bIdle=false,bAct1=false,bOutside=false,bObstacle=false,bContact=false;
 void LoadManifest();void Magic(int32 ID);void RemoveBuff(int32 ID);bool StartSkill(int32 ID);void Take(const TCHAR* Rule);bool bCastDamageMissile=false;
 UFUNCTION() void ReadCue(int32 SkillId,int32 SourceFrame,FString Key);
};
