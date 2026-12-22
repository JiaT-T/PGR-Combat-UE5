#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAxeVfxPlaytest, "PGR.Local.AxeVfx.Combo", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// 实机输入 3 换盾斧、点按 J 进入完整连段，录制实战镜头，不绕过战斗组件。
bool FAxeVfxPlaytest::RunTest(const FString& Parameters)
{
    UWorld* World = AutomationCommon::GetAnyGameWorld();
    APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    ACharacter* Pawn = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
    UCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<UCombatComponent>() : nullptr;
    UNanamiFormComponent* Form = Pawn ? Pawn->FindComponentByClass<UNanamiFormComponent>() : nullptr;
    if (!TestTrue(TEXT("Training pawn is possessed"), PC && Pawn && Combat && Form))
    {
        return false;
    }
    PC->ConsoleCommand(TEXT("r.MotionBlurQuality 0"));
    for (int32 I = 0; I < 8; ++I)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseScrollDown, IE_Pressed, 1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseScrollDown, IE_Released, 0.f));
    }
    FString Folder;
    FParse::Value(FCommandLine::Get(), TEXT("AxeVfxMovie="), Folder);
    if (!Folder.IsEmpty())
    {
        IFileManager::Get().MakeDirectory(*Folder, true);
    }
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, PC, Pawn, Combat, Form, Folder, NowStart = -1.0, Stamp = 0.0,
        First = -1.0, Last = -1.0, Stage = 0, Yellow = 0, Shots = 0, JDown = false, SawMask = 0,
        Drawn = TSet<FString>(), bEmpty = FParse::Param(FCommandLine::Get(), TEXT("PGRTestAxeEmpty"))]() mutable
    {
        const double Now = Pawn->GetWorld()->GetTimeSeconds();
        if (NowStart < 0.0) NowStart = Now;
        const auto Press = [PC](FKey Key, bool Down)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Down ? IE_Pressed : IE_Released, Down ? 1.f : 0.f));
        };
        if (Now - NowStart > 15)
        {
            AddError(FString::Printf(TEXT("Axe combo timeout at stage %d, action %s"), Stage, *Combat->GetActiveActionId().ToString()));
            return true;
        }
        if (Yellow == 0 && Now - NowStart > .65)
        {
            Press(EKeys::Three, true);
            Yellow = 1;
        }
        else if (Yellow == 1)
        {
            Press(EKeys::Three, false);
            Yellow = 2;
        }
        if (Yellow != 2 || Form->GetWeaponForm() != ENanamiWeaponForm::ShieldAxe)
        {
            return false;
        }
        const FName Action = Combat->GetActiveActionId();
        if (Stage == 0 && Action.IsNone() && First < 0)
        {
            if (bEmpty) Form->ConsumeStarlight(Form->GetStarlight());
            First = Now;
            Stamp = Now;
        }
        if (First < 0) return false;
        const int32 Next = Stage + 1;
        if (Stage < 4 && Action == FName(*FString::Printf(TEXT("Attack%d"), 60 + Next)))
        {
            Stage++;
            Last = Now;
            const UAnimInstance* Anim = Pawn->GetMesh()->GetAnimInstance();
            const UAnimMontage* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
            TestEqual(TEXT("Axe montage follows the accepted attack"), GetNameSafe(Montage), TEXT("AM_Equipped") + Action.ToString());
            UE_LOG(LogTemp, Display, TEXT("AXE_GAMEPLAY_ACTION %s t=%.3f root=%s blade=%s"), *Action.ToString(), Now - First,
                *Pawn->GetMesh()->GetComponentLocation().ToCompactString(),
                *Pawn->GetMesh()->GetSocketLocation(TEXT("Bip001Prop2")).ToCompactString());
        }
        if (Stage > 0)
        {
            const FTransform Socket = Pawn->GetMesh()->GetSocketTransform(TEXT("WeaponCase3"));
            TInlineComponentArray<UProceduralMeshComponent*> Parts(Pawn);
            for (UProceduralMeshComponent* Part : Parts)
            {
                const auto* Section = Part->GetProcMeshSection(0);
                if (!Part->IsVisible() || !Section || !Section->bSectionVisible || Section->ProcIndexBuffer.IsEmpty()) continue;
                const auto* MID = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0));
                if (!MID || !MID->Parent) continue;
                const FString Path = MID->Parent->GetPathName();
                if (Path.Contains(TEXT("/VFX/Attack6")))
                {
                    Drawn.Add(FPaths::GetCleanFilename(FPaths::GetPath(FPaths::GetPath(Path))));
                }
                if (MID->Parent->GetFName() == TEXT("MI_A105_L06_SawB") && Part->GetComponentTransform().EqualsNoScale(Socket, .01))
                {
                    SawMask |= 1 << (Stage - 1);
                }
            }
        }
        if (Action==TEXT("Attack62") || Action==TEXT("Attack64"))
        {
            const auto* Mesh=Pawn->GetMesh();
            const auto* Anim=Mesh->GetAnimInstance();
            const auto* Montage=Anim?Anim->GetCurrentActiveMontage():nullptr;
            if(Montage)
            {
                const FVector Base=Mesh->GetComponentLocation();
                const FVector Blade=Mesh->GetSocketLocation(TEXT("Bip001Prop2"));
                const FVector Hand=Mesh->GetSocketLocation(TEXT("Bip001 R Hand"));
                const FRotator W=Mesh->GetSocketRotation(TEXT("Bip001Prop2"));
                const FVector Rel=FQuat(FRotator(0,Pawn->GetActorRotation().Yaw,0)).UnrotateVector(Blade-Base);
                UE_LOG(LogTemp, Display,TEXT("AXE_PATH %s %.4f %.4f | %.1f %.1f %.1f | %.1f %.1f %.1f | %.1f %.1f %.1f | %.1f %.1f %.1f | %.1f | %.1f %.1f %.1f"),
                    *Action.ToString(),Anim->Montage_GetPosition(Montage),Now-First,
                    Base.X,Base.Y,Base.Z,Blade.X,Blade.Y,Blade.Z,Rel.X,Rel.Y,Rel.Z,W.Pitch,W.Yaw,W.Roll,Pawn->GetActorRotation().Yaw,Hand.X,Hand.Y,Hand.Z);
            }
        }
        if (!Folder.IsEmpty() && Now + 1e-4 >= First + Shots / 30.0)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, FString::Printf(TEXT("f%04d.png"), Shots)), false, false);
            ++Shots;
        }
        if (JDown)
        {
            Press(EKeys::J, false);
            JDown = false;
        }
        else if (Stage < 4 && Now >= Stamp)
        {
            Press(EKeys::J, true);
            JDown = true;
            Stamp = Now + .125;
        }
        if (Stage == 4 && Action.IsNone() && Now - Last > 1.12)
        {
            const bool bExtra = !bEmpty && !FParse::Param(FCommandLine::Get(), TEXT("AxeBaseVfx"));
            for (const TCHAR* Clip : {TEXT("Attack61"), TEXT("Attack62"), TEXT("Attack62_Impact"), TEXT("Attack63"),
                TEXT("Attack64_Ex"), TEXT("Attack64_ExImpact")})
            {
                TestTrue(FString::Printf(TEXT("Direct cast draws %s"), Clip), Drawn.Contains(Clip));
            }
            for (const TCHAR* Clip : {TEXT("Attack61_Ex"), TEXT("Attack62_Ex"), TEXT("Attack62_ExImpact"),
                TEXT("Attack63_Ex"), TEXT("Attack64")})
            {
                TestEqual(FString::Printf(TEXT("Enhanced cast gate for %s"), Clip), Drawn.Contains(Clip), bExtra);
            }
            TestEqual(TEXT("All four swings show a saw following WeaponCase3"), SawMask, 15);
            UE_LOG(LogTemp, Display, TEXT("AXE_GAMEPLAY_DONE shots=%d"), Shots);
            return true;
        }
        return false;
    }));
    return true;
}
#endif



#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExtraVfxPlaytest, "PGR.Local.Vfx.ExtraOverlays", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// 依次通过真实输入触发剑盾四段和黄球往返形态，不直接调用特效。
bool FExtraVfxPlaytest::RunTest(const FString& Parameters)
{
    auto* World=AutomationCommon::GetAnyGameWorld();
    auto* PC=World?World->GetFirstPlayerController():nullptr;
    auto* Pawn=PC?Cast<ACharacter>(PC->GetPawn()):nullptr;
    auto* Combat=Pawn?Pawn->FindComponentByClass<UCombatComponent>():nullptr;
    if(!TestTrue(TEXT("Training combat input available"), Combat!=nullptr))return false;
    FString Folder;
    FParse::Value(FCommandLine::Get(), TEXT("AxeVfxMovie="), Folder);
    if(!Folder.IsEmpty())IFileManager::Get().MakeDirectory(*Folder,true);
    PC->ConsoleCommand(TEXT("r.MotionBlurQuality 0"));
    for(int i=0;i<6;++i)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseScrollDown,IE_Pressed,1));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseScrollDown,IE_Released,0));
    }
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,World,PC,Combat,Folder,Start=-1.0,Next=0.0,Since=0.0,Shots=0,Stage=0,Key=FKey(),
        bSawFirstHit=false,bSawSwordTrail=false, ChargeLayers=TSet<TWeakObjectPtr<UProceduralMeshComponent>>(), SparkPose=TOptional<FTransform>(),
        FlashCenter=TOptional<FVector>(),
        bLightningOnSword=true,bBurstStationary=true,bSawArcs=false,bSawFlash=false,bArcsEnded=false]()mutable
    {
        const double Now=World->GetTimeSeconds();
        if(Start<0)Start=Now;
        const double T=Now-Start;
        if(T>24)
        {
            AddError(FString::Printf(TEXT("Overlay input timed out stage=%d action=%s"),Stage,*Combat->GetActiveActionId().ToString()));return true;
        }
        const auto A=Combat->GetActiveActionId();
        const bool bCheckFirstHit = A == TEXT("Attack01") && !bSawFirstHit;
        const bool bCheckFourthHit = A == TEXT("Attack04");
        if (bCheckFirstHit || bCheckFourthHit)
        {
            TInlineComponentArray<UProceduralMeshComponent*> Parts(PC->GetPawn());
            bool bVisibleArcs = false;
            for (UProceduralMeshComponent* Part : Parts)
            {
                const FProcMeshSection* Section = Part->GetProcMeshSection(0);
                if (!Part->IsVisible() || !Section || !Section->bSectionVisible || Section->ProcIndexBuffer.IsEmpty())
                {
                    continue;
                }
                if (bCheckFirstHit)
                {
                    bSawFirstHit = true;
                    break;
                }
                const UMaterialInterface* Material = Part->GetMaterial(0);
                if (Material && Material->GetFName() == TEXT("M_Trail02"))
                {
                    bSawSwordTrail = true;
                    continue;
                }
                if (Material && Material->GetFName() == TEXT("M_Sword04Thunder"))
                {
                    bVisibleArcs = true;
                    const auto& Vertices = Section->ProcVertexBuffer;
                    for (int32 V = 0; V + 3 < Vertices.Num(); V += 4)
                    {
                        const FVector Edge = Vertices[V + 1].Position - Vertices[V].Position;
                        const FVector Length = Vertices[V + 2].Position - Vertices[V].Position;
                        if (Vertices[V].UV1.Y > 0 && !FVector::CrossProduct(Edge, Length).IsNearlyZero())
                        {
                            bSawArcs = true;
                            break;
                        }
                    }
                    continue;
                }
                const auto* MID = Cast<UMaterialInstanceDynamic>(Material);
                const UMaterialInterface* Source = MID ? MID->Parent.Get() : nullptr;
                const bool bFlash = Source && Source->GetFName() == TEXT("M_Sword04Flash");
                if (!Source || (!bFlash && !Source->GetName().StartsWith(TEXT("MI_A102_"))))
                {
                    continue;
                }
                bSawFlash |= bFlash;
                ChargeLayers.Add(Part);
                if (Source->GetFName() == TEXT("MI_A102_L00_Lei"))
                {
                    const auto* Mesh = PC->GetCharacter() ? PC->GetCharacter()->GetMesh() : nullptr;
                    bLightningOnSword &= Mesh && Mesh->DoesSocketExist(TEXT("Bip001Prop1")) &&
                        Part->GetComponentTransform().EqualsNoScale(Mesh->GetSocketTransform(TEXT("Bip001Prop1")));
                }
                else if (Source->GetFName() == TEXT("MI_A102_L04_Lizi01Trail"))
                {
                    if (!SparkPose.IsSet())
                    {
                        SparkPose = Part->GetComponentTransform();
                    }
                    bBurstStationary &= Part->GetComponentTransform().Equals(SparkPose.GetValue());
                }
                else
                {
                    if (!FlashCenter.IsSet())
                    {
                        FlashCenter = Part->GetComponentLocation();
                    }
                    bBurstStationary &= Part->GetComponentLocation().Equals(FlashCenter.GetValue());
                }
            }
            bArcsEnded |= bCheckFourthHit && bSawArcs && bSawFlash && !bVisibleArcs;
        }
        if(Stage==0&&A==TEXT("Attack04"))
        {
            Stage=1;Since=T;UE_LOG(LogTemp,Display,TEXT("PGR_EXTRA_ACTION Sword04 at %.3f"),T);
        }
        if(Stage==1&&T-Since>1&&A.IsNone()){Stage=2;Next=T;}
        if(Stage==2&&A==TEXT("YellowSwordToAxe")){Stage=3;Since=T;}
        if(Stage==3&&T-Since>1.4&&A.IsNone()){Stage=4;Next=T;}
        if(Stage==4&&A==TEXT("YellowAxeToSword"))
        {
            Stage=5;Since=T;UE_LOG(LogTemp,Display,TEXT("PGR_EXTRA_ACTION YellowReturn at %.3f"),T);
        }
        if(!Folder.IsEmpty()&&T+1e-4>=Shots/30.0)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder,FString::Printf(TEXT("f%04d.png"),Shots++)),false,false);
        }
        if(Key.IsValid())
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0));Key=FKey();
        }
        else if(T>=Next&&(Stage==0||Stage==2||Stage==4))
        {
            Key=Stage==0?EKeys::J:EKeys::Three;Next=T+(Stage==0?.14:.4);
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1));
        }
        if(Stage==5&&T-Since>1.35)
        {
            TestTrue(TEXT("First basic shows its replacement effect"), bSawFirstHit);
            TestTrue(TEXT("Fourth basic shows the sword trail mesh"), bSawSwordTrail);
            TestEqual(TEXT("Fourth basic draws all five Xuli layers"), ChargeLayers.Num(), 5);
            TestTrue(TEXT("Xuli draws the original cross material"), bSawFlash);
            TestTrue(TEXT("Xuli draws long arcs then retires them during the fourth hit"), bSawArcs && bArcsEnded);
            TestTrue(TEXT("Xuli lightning follows the sword socket"), bLightningOnSword);
            TestTrue(TEXT("Xuli world burst stays at its emission pose"), SparkPose.IsSet() && FlashCenter.IsSet() && bBurstStationary);
            UE_LOG(LogTemp,Display,TEXT("PGR_EXTRA_OVERLAYS_DONE shots=%d"),Shots); return true;
        }
        return false;
    }));
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPGRHoldVfxPlaytest, "PGR.Local.Vfx.HoldAndOrbs", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FPGRHoldVfxPlaytest::RunTest(const FString& Params)
{
    auto* W=AutomationCommon::GetAnyGameWorld();
    auto* PC=W?W->GetFirstPlayerController():nullptr;
    APawn* P=PC?PC->GetPawn():nullptr;
    auto* C=P?P->FindComponentByClass<UCombatComponent>():nullptr;
    auto* F=P?P->FindComponentByClass<UNanamiFormComponent>():nullptr;
    if(!TestTrue(TEXT("Training combat/form"),C&&F))return false;
    FString Folder;
    FParse::Value(FCommandLine::Get(), TEXT("AxeVfxMovie="), Folder);
    if(!Folder.IsEmpty())IFileManager::Get().MakeDirectory(*Folder,true);
    PC->ConsoleCommand(TEXT("r.MotionBlurQuality 0"));
    auto* Character = Cast<ACharacter>(P);
    auto* Mesh = Character ? Character->GetMesh() : nullptr;
    if (!TestTrue(TEXT("Heavy axe attachment"), Mesh && Mesh->GetAnimInstance() && Mesh->DoesSocketExist(TEXT("WeaponCase3")))) return false;
    bool bLeap = false;
    GConfig->GetBool(TEXT("/Script/PGRCombat.NanamiLocalVfxComponent"), TEXT("bTrainingYellowLeap"), bLeap, GGameIni);
    const FString MapName = UWorld::RemovePIEPrefix(W->GetPackage()->GetName());
    bLeap &= (MapName == TEXT("/Game/Maps/Training/Nanami/L_NanamiTraining") ||
              MapName == TEXT("/Game/LocalTraining/Scene00001ExbArt/L_NanamiTraining")) &&
        !FParse::Param(FCommandLine::Get(), TEXT("PGRDisableYellowLeap"));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,W,PC,C,F,Folder,Mesh,Start=-1.0,At=0.0,Stage=0,Shot=0,
        bLeap,bOut=false,bBack=false,bMask=false,bExit=false,bOverlap=false,
        bEarlySaw=false,bLateSaw=false,bArc=false,bFlash=false,bGround=false,bLingering=false]() mutable{
        const double Now=W->GetTimeSeconds();
        if(Start<0)Start=Now;
        const double T=Now-Start;
        const FName A=C->GetActiveActionId();
        const auto key=[PC](FKey K,bool Down){PC->InputKey(FInputKeyEventArgs::CreateSimulated(K,Down?IE_Pressed:IE_Released,Down?1.f:0.f));};
        const auto next=[&](){UE_LOG(LogTemp,Display,TEXT("PGR_VFX_E2E_STAGE %d %s %.3f"),Stage,*A.ToString(),T);++Stage;At=T;};
        if(T>40){AddError(FString::Printf(TEXT("Coverage stage %d stalled, action %s"),Stage,*A.ToString()));return true;}
        if (Stage >= 9)
        {
            bool bHoldLayer = false;
            TInlineComponentArray<UProceduralMeshComponent*> Parts(PC->GetPawn());
            for (UProceduralMeshComponent* Part : Parts)
            {
                const auto* Section = Part->GetProcMeshSection(0);
                if (!Part->IsVisible() || !Section || !Section->bSectionVisible || Section->ProcIndexBuffer.IsEmpty()) continue;
                const auto* MID = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0));
                if (!MID || !MID->Parent) continue;
                const FName Name = MID->Parent->GetFName();
                bOut |= Name == TEXT("MI_Leap31_Xingkong");
                bMask |= Name == TEXT("MI_Leap31_Mask") && Part->bRenderCustomDepth && Part->CustomDepthStencilValue == 128;
                bBack |= Name == TEXT("MI_Leap32_Qiliu2A");
                bExit |= Name == TEXT("MI_A112_L06_Wenli01");
                bHoldLayer |= MID->Parent->GetPathName().Contains(TEXT("/VFX/Attack44_"));
            }
            bOverlap |= bExit && bHoldLayer;
        }
        if(!Folder.IsEmpty() && T+.0001>=Shot/24.0)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder,FString::Printf(TEXT("f%04d.png"),Shot++)),false,false);
        }
        switch(Stage)
        {
        case 0: if(T>.7){key(EKeys::One,true);next();} break;
        case 1: if(A==TEXT("Attack11")){key(EKeys::One,false);next();} break;
        case 2: if(T-At>1.08){key(EKeys::One,true);next();} break;
        case 3: if(A==TEXT("Attack12")){key(EKeys::One,false);next();}else if(T-At>.12){key(EKeys::One,false);key(EKeys::One,true);At=T;} break;
        // 等待 SS 直出窗口到期，确保蓝色一段和二段都被采样。
        case 4: if(T-At>3.1&&A.IsNone()){key(EKeys::Two,true);next();} break;
        case 5: if(A==TEXT("Attack21")){key(EKeys::Two,false);next();} break;
        case 6: if(T-At>1.00){key(EKeys::Two,true);next();} break;
        case 7: if(A==TEXT("Attack22")){key(EKeys::Two,false);next();}else if(T-At>.12){key(EKeys::Two,false);key(EKeys::Two,true);At=T;} break;
        case 8: if(T-At>1.1&&A.IsNone()){key(EKeys::Three,true);next();} break;
        case 9: if(T-At>.06){key(EKeys::Three,false);next();} break;
        case 10: if(T-At>1.2&&A.IsNone()&&F->GetWeaponForm()==ENanamiWeaponForm::ShieldAxe){key(EKeys::J,true);next();} break;
        case 11: if(A==TEXT("Attack42")){key(EKeys::J,false);next();} break;
        case 12:
        {
            if (A == TEXT("Attack42"))
            {
                UAnimInstance* Anim = Mesh->GetAnimInstance();
                const UAnimMontage* Montage = Anim->GetCurrentActiveMontage();
                if (!Montage || Montage->GetFName() != TEXT("AM_EquippedAttack42")) break;
                const float Pos = Anim->Montage_GetPosition(Montage);
                const FTransform Socket = Mesh->GetSocketTransform(TEXT("WeaponCase3"));
                TInlineComponentArray<UProceduralMeshComponent*> Parts(PC->GetPawn());
                bool bSawA = false, bSawB = false;
                for (UProceduralMeshComponent* Part : Parts)
                {
                    const auto* Section = Part->GetProcMeshSection(0);
                    if (!Part->IsVisible() || !Section || !Section->bSectionVisible || Section->ProcIndexBuffer.IsEmpty()) continue;
                    const UMaterialInterface* Material = Part->GetMaterial(0);
                    const auto* MID = Cast<UMaterialInstanceDynamic>(Material);
                    if (MID) Material = MID->Parent.Get();
                    if (!Material) continue;
                    const FName Name = Material->GetFName();
                    const bool bThunder = Name == TEXT("MI_A105_L12_XThunder");
                    bLingering |= Pos > 1.95f && (bThunder || Name.ToString().StartsWith(TEXT("MI_A105_")));
                    bGround |= Pos > 1.3f && Name.ToString().StartsWith(TEXT("MI_A106_"));
                    if (Pos < .25f || Pos > 1.25f) continue;
                    bArc |= bThunder && Part->GetComponentTransform().EqualsNoScale(Socket, .01) &&
                        Section->ProcVertexBuffer.ContainsByPredicate([](const FProcMeshVertex& V)
                        {
                            return V.Color.G > 0 && V.Color.A > 0;
                        });
                    bFlash |= Name == TEXT("MI_A105_L09_GlowB");
                    if (Part->GetComponentTransform().EqualsNoScale(Socket, .01))
                    {
                        bSawA |= Name == TEXT("MI_A105_L05_SawA");
                        bSawB |= Name == TEXT("MI_A105_L06_SawB");
                    }
                }
                bEarlySaw |= bSawA && bSawB && Pos < .65f;
                bLateSaw |= bSawA && bSawB && Pos > 1.f;
            }
            if (T - At > 1.9 && A.IsNone())
            {
                TestTrue(TEXT("Attack42 saw follows WeaponCase3 through ascent and descent"), bEarlySaw && bLateSaw);
                TestTrue(TEXT("Attack42 emits lightning"), bArc);
                TestTrue(TEXT("Attack42 horizontal flash"), bFlash);
                TestTrue(TEXT("Attack42 ground impact"), bGround);
                TestFalse(TEXT("Attack42 airborne effects end during recovery"), bLingering);
                TestTrue(TEXT("Heavy cast consumed its resources"), F->GetStarlight() == 0.f && F->GetOverload() == 0);
                key(EKeys::Three, true);
                next();
            }
            break;
        }
        case 13: if(A==TEXT("YellowAxeToSword")){key(EKeys::Three,false);next();} else if(T-At>.06){key(EKeys::Three,false);next();} break;
        case 14:
            if (T - At > 1.7 && A.IsNone() && F->GetWeaponForm() == ENanamiWeaponForm::SwordShield)
            {
                // Attack42 spent the training stars. Fund the next independent VFX sample.
                F->AddStarlight(100.f);
                key(EKeys::Three, true);
                next();
            }
            break;
        case 15: if(A==TEXT("YellowHold")){next();} break;
        case 16: if(T-At>3.25){key(EKeys::Three,false);next();} break;
        case 17:
            if (T-At>1.6 && A.IsNone())
            {
                TestEqual(TEXT("Forward yellow leap"), bOut, bLeap);
                TestEqual(TEXT("Forward yellow stencil"), bMask, bLeap);
                TestEqual(TEXT("Reverse yellow leap"), bBack, bLeap);
                TestTrue(TEXT("Yellow hold exit burst"), bExit);
                TestFalse(TEXT("Hold layers retire before the exit burst"), bOverlap);
                UE_LOG(LogTemp,Display,TEXT("PGR_VFX_E2E_DONE frames=%d"),Shot);
                return true;
            }
            break;
        }
        return false;
    }));
    return true;
}
#endif


#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPGRUltVfxPlaytest, "PGR.Local.Vfx.UltimatesWorld", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FPGRUltVfxPlaytest::RunTest(const FString& Params)
{
    auto* W=AutomationCommon::GetAnyGameWorld();
    auto* PC=W?W->GetFirstPlayerController():nullptr;
    APawn* P=PC?PC->GetPawn():nullptr;
    auto* C=P?P->FindComponentByClass<UCombatComponent>():nullptr;
    auto* F=P?P->FindComponentByClass<UNanamiFormComponent>():nullptr;
    if(!TestTrue(TEXT("Training combat"),C&&F))return false;
    FString Folder;
    FParse::Value(FCommandLine::Get(), TEXT("AxeVfxMovie="), Folder);
    if(!Folder.IsEmpty())IFileManager::Get().MakeDirectory(*Folder,true);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,W,PC,C,F,P,Folder,Start=-1.0,At=0.0,Stage=0,Shot=0,
        TailOrigin=TOptional<FTransform>(), SeenLayers=TSet<FName>(), bOverlap=false, bDrift=false]() mutable{
        const double Now=W->GetTimeSeconds();
        if(Start<0)Start=Now;
        const double T=Now-Start;
        const FName A=C->GetActiveActionId();
        const auto key=[PC](FKey K,bool Down){PC->InputKey(FInputKeyEventArgs::CreateSimulated(K,Down?IE_Pressed:IE_Released,Down?1.f:0.f));};
        const auto next=[&](){UE_LOG(LogTemp,Display,TEXT("PGR_ULT_VFX_STAGE %d %s %.3f"),Stage,*A.ToString(),T);++Stage;At=T;};
        // Both bursts have 120 frames of core FX. Check the actual mesh
        // sections in the later Remaining window, including the form change.
        if (Stage == 2 || Stage == 6)
        {
            const bool bSword = Stage == 2;
            const TCHAR* Prefix = bSword ? TEXT("MI_A116_L") : TEXT("MI_A117_L");
            const int32 First = bSword ? 39 : 55;
            int32 Clouds = 0, Bolts = 0;
            TInlineComponentArray<UProceduralMeshComponent*> Parts(P);
            for (auto* Part : Parts)
            {
                const auto* MID = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0));
                if (!MID || !MID->Parent || !Part->IsVisible() || !Part->GetProcMeshSection(0)) continue;
                const FString Name = MID->Parent->GetName();
                if (!Name.StartsWith(Prefix)) continue;
                const int32 Layer = FCString::Atoi(*Name.Mid(FCString::Strlen(Prefix), 2));
                const bool bBolt = Name.EndsWith(TEXT("_LeiSky02")) || Name.EndsWith(TEXT("_LeiQuan"));
                if (!bBolt && (Layer < First || Layer >= First + 8)) continue;

                SeenLayers.Add(MID->Parent->GetFName());
                if (bBolt || Name.Contains(TEXT("_LeiCanliu"))) ++Bolts;
                if (Name.Contains(TEXT("_Yun"))) ++Clouds;
                if (!TailOrigin.IsSet()) TailOrigin = Part->GetComponentTransform();
                bDrift |= !TailOrigin.GetValue().Equals(Part->GetComponentTransform());
            }
            bOverlap |= Clouds == 4 && Bolts == 6;
            if (T - At > 7 && A.IsNone())
            {
                TestEqual(TEXT("All Remaining layers played"), SeenLayers.Num(), 10);
                TestTrue(TEXT("Clouds and lightning overlap in world space"), bOverlap && !bDrift);
                TestEqual(TEXT("Burst retired before next action"), Clouds + Bolts, 0);
                SeenLayers.Reset();
                TailOrigin.Reset();
                bOverlap = bDrift = false;
            }
        }
        if(T>34){AddError(FString::Printf(TEXT("Ult effect stage %d stalled, action %s"),Stage,*A.ToString()));return true;}
        if(!Folder.IsEmpty() && T+.0001>=Shot/12.0)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder,FString::Printf(TEXT("f%04d.png"),Shot++)),false,false);
        }
        switch(Stage)
        {
        case 0:
            if (T > .70)
            {
                C->SetUltimateSP(79);
                TestFalse(TEXT("Ultimate unavailable below cost"), C->CanStartUltimate());
                TestTrue(TEXT("Reject early input"), C->SubmitInput(ECombatCommand::Ultimate, ECombatInputPhase::Pressed) == ECombatInputResult::Rejected);
                TestEqual(TEXT("Rejection preserves SP"), C->GetUltimateSP(), 79);
                C->SetUltimateSP(80);
                TestTrue(TEXT("Ultimate available at cost"), C->CanStartUltimate());
                key(EKeys::R, true);
                next();
            }
            break;
        case 1: if(A==TEXT("Attack51")){TestEqual(TEXT("Ultimate spent SP"), C->GetUltimateSP(), 0);key(EKeys::R,false);next();}break;
        case 2: if(T-At>7&&A.IsNone()){key(EKeys::Three,true);next();}break;
        case 3: if(T-At>.06){key(EKeys::Three,false);next();}break;
        case 4:
            if (T - At > 1.2 && A.IsNone() && F->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe)
            {
                C->SetUltimateSP(79);
                TestFalse(TEXT("Ultimate unavailable below cost"), C->CanStartUltimate());
                TestTrue(TEXT("Reject early input"), C->SubmitInput(ECombatCommand::Ultimate, ECombatInputPhase::Pressed) == ECombatInputResult::Rejected);
                TestEqual(TEXT("Rejection preserves SP"), C->GetUltimateSP(), 79);
                C->SetUltimateSP(80);
                TestTrue(TEXT("Ultimate available at cost"), C->CanStartUltimate());
                key(EKeys::R, true);
                next();
            }
            break;
        case 5: if(A==TEXT("Attack52")){TestEqual(TEXT("Ultimate spent SP"), C->GetUltimateSP(), 0);key(EKeys::R,false);next();}break;
        case 6: if(T-At>7&&A.IsNone()){UE_LOG(LogTemp,Display,TEXT("PGR_ULT_VFX_DONE frames=%d"),Shot);return true;}break;
        }
        return false;
    }));
    return true;
}
#endif
