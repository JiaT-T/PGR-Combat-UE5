#include "Motion/NanamiSourceReaction.h"
#include "Animation/AnimInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
UAnimSequence* UNanamiSourceReaction::FindResolvedSequence(int32 Id, bool bAxe)
{
    bool bExplicitAxe34 = false;
#if !UE_BUILD_SHIPPING
    bExplicitAxe34 = FParse::Param(FCommandLine::Get(), TEXT("PGRAxeResolvedHit34"));
#endif
    if (Id < 22 || Id > (bAxe && !bExplicitAxe34 ? 23 : 25)) return nullptr;
    const FString Name = FString::Printf(TEXT("%s_Hit%d"), bAxe ? TEXT("Axe") : TEXT("Sword"), Id-21);
    const FString Path = FString::Printf(TEXT("/Game/Characters/Nanami/Startrail/Animation/Sequences/SourceReactions/%s.%s"), *Name, *Name);
    if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path))) return nullptr;
    return LoadObject<UAnimSequence>(nullptr, *Path);
}
UAnimMontage* UNanamiSourceReaction::TryPlayResolvedHit(ACharacter* P, int32 Id)
{
    if (!IsValid(P)) return nullptr;
    auto* C=P->FindComponentByClass<UCombatComponent>();
    auto* F=P->FindComponentByClass<UNanamiFormComponent>();
    auto* Mesh=P->GetMesh();
    auto* A=Mesh ? Mesh->GetAnimInstance():nullptr;
    if (!C || !F || !A || !Mesh->GetSkeletalMeshAsset() || C->GetCurrentLife()<=0.f || !C->GetActiveActionId().IsNone() || A->IsAnyMontagePlaying()) return nullptr;
    auto* Seq=FindResolvedSequence(Id,F->GetWeaponForm()==ENanamiWeaponForm::ShieldAxe);
    if (!Seq || Seq->GetSkeleton()!=Mesh->GetSkeletalMeshAsset()->GetSkeleton()) return nullptr;
    return A->PlaySlotAnimationAsDynamicMontage(Seq,TEXT("DefaultSlot"),0.f,0.f,1.f,1);
}
