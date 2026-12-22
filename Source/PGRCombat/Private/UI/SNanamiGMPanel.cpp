#include "UI/SNanamiGMPanel.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "UI/NanamiTrainingGM.h"
#include "Camera/TrainingPlayerController.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Combat/CombatComponent.h"
#include "Combat/NanamiFormComponent.h"
#include "Combat/NanamiOrbComponent.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/Character.h"
#include "Motion/CombatMotionComponent.h"
#include "Motion/NanamiSourceReaction.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    const FLinearColor Surface(0.018f, 0.032f, 0.046f, 0.97f);
    const FLinearColor Tile(0.072f, 0.12f, 0.16f);
    const FLinearColor Muted(0.64f, 0.76f, 0.82f);
    const FLinearColor Mint(0.39f, 0.94f, 0.78f);
    const FLinearColor Amber(1.f, 0.70f, 0.33f);

    TSharedRef<STextBlock> Label(TAttribute<FText> Text, int32 Size, FSlateColor Color, bool bBold = false)
    {
        return SNew(STextBlock).Text(Text).ColorAndOpacity(Color)
            .Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size));
    }

    FText Words(const TCHAR* Value) { return FText::FromString(Value); }

    TSharedRef<SButton> Button(FName Tag, const TSharedRef<SWidget>& Content, FOnClicked Click,
        EHorizontalAlignment Alignment = HAlign_Center)
    {
        return SNew(SButton).Tag(Tag).IsFocusable(false).HAlign(Alignment).VAlign(VAlign_Center)
            .ContentPadding(FMargin(6, 3)).ButtonColorAndOpacity(Tile).OnClicked(Click)[Content];
    }
}

void SNanamiGMPanel::Construct(const FArguments& Args)
{
    Controller = Args._Controller;
    OnClose = Args._OnClose;
    APawn* Pawn = Controller->GetPawn();
    Combat = Pawn->FindComponentByClass<UCombatComponent>();
    Orbs = Pawn->FindComponentByClass<UNanamiOrbComponent>();
    Form = Pawn->FindComponentByClass<UNanamiFormComponent>();
    Feedback = Words(TEXT("点选技能即可播放。"));
    FeedbackColor = Muted;
    SetTag(TEXT("NanamiGMPanel"));

    TSharedRef<SVerticalBox> Body = SNew(SVerticalBox);
    auto Add = [&Body](const TSharedRef<SWidget>& Widget, float Top = 0.f)
    {
        Body->AddSlot().AutoHeight().Padding(0, Top, 0, 0)[Widget];
    };
    auto Heading = [](const TCHAR* Name) { return Label(Words(Name), 12, Mint, true); };

    Add(SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(Words(TEXT("七实训练场  /  GM")), 19, FLinearColor::White, true)]
        + SHorizontalBox::Slot().AutoWidth()[Button(TEXT("GMClose"), Label(Words(TEXT("关闭  [=]")), 11, Muted),
            FOnClicked::CreateLambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); }))]);
    Add(SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1)[Label(TAttribute<FText>::CreateLambda([this]() {
            return Words(bAxe ? TEXT("盾斧技能") : TEXT("剑盾技能"));
        }), 12, Mint, true)]
        + SHorizontalBox::Slot().AutoWidth()[Label(TAttribute<FText>::CreateLambda([this]() {
            const FName Action = Combat.IsValid() ? Combat->GetActiveActionId() : NAME_None;
            if (!Action.IsNone()) return FText::FromName(Action);
            const auto* Character = Controller.IsValid() ? Controller->GetCharacter() : nullptr;
            const auto* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
            return Words(Anim && Anim->IsAnyMontagePlaying() ? TEXT("动画播放中") : TEXT("空闲"));
        }), 10, Muted)], 9);
    Add(SAssignNew(Skills, SVerticalBox), 3);
    Add(Heading(TEXT("受击动作")), 8);
    Add(SAssignNew(Hits, SVerticalBox), 3);

    Add(SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1)[Heading(TEXT("生命值"))]
        + SHorizontalBox::Slot().AutoWidth()[Label(TAttribute<FText>::CreateLambda([this]() {
            if (!Combat.IsValid()) return FText::GetEmpty();
            return FText::FromString(FString::Printf(TEXT("%d / %d    护盾 %d    SP %d / %d"),
                FMath::CeilToInt(Combat->GetCurrentLife()), FMath::CeilToInt(Combat->GetMaxLife()),
                Form.IsValid() ? FMath::CeilToInt(Form->GetFormShield()) : 0,
                Combat->GetUltimateSP(), Combat->GetUltimateSPCost()));
        }), 12, FLinearColor::White, true)], 8);
    Add(SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,5,0)
        [SNew(SNumericEntryBox<int32>).Tag(TEXT("GMDamageAmount")).MinValue(1).MaxValue(Combat.IsValid() ? FMath::CeilToInt(Combat->GetMaxLife()) : 1)
            .AllowSpin(false).Value_Lambda([this]() { return TOptional<int32>(DamageAmount); })
            .OnValueChanged_Lambda([this](int32 Amount) { DamageAmount = FMath::Clamp(Amount, 1, Combat.IsValid() ? FMath::CeilToInt(Combat->GetMaxLife()) : 1); })]
        + SHorizontalBox::Slot().FillWidth(1).Padding(2,0)[Button(TEXT("GMDamage"), Label(Words(TEXT("扣血")), 11, FLinearColor::White), FOnClicked::CreateSP(this, &SNanamiGMPanel::ChangeHealth, false))]
        + SHorizontalBox::Slot().FillWidth(1).Padding(2,0)[Button(TEXT("GMHeal"), Label(Words(TEXT("回血")), 11, FLinearColor::White), FOnClicked::CreateSP(this, &SNanamiGMPanel::ChangeHealth, true))], 3);

    Add(Heading(TEXT("技能球库存")), 8);
    Add(SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).Padding(0,0,8,0)[OrbControls(ENanamiOrbColor::Red)]
        + SHorizontalBox::Slot().FillWidth(1)[OrbControls(ENanamiOrbColor::Blue)], 3);
    Add(Label(Words(TEXT("红蓝共享 16 格。黄球按形态发动，无独立库存。")), 10, Muted), 5);
    Add(SNew(STextBlock).Text_Lambda([this]() { return Feedback; })
        .ColorAndOpacity_Lambda([this]() { return FSlateColor(FeedbackColor); })
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).AutoWrapText(true), 8);

    BuildFormControls();
    ChildSlot.HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(18, 8)
    [
        SNew(SDPIScaler).DPIScale_Lambda([this]()
        {
            // The training HUD scales a 1080p canvas. Keep developer text readable
            // at the launcher's 648p and let the panel scroll in smaller windows.
            const FGeometry& Area = GetCachedGeometry();
            const float Scale = Area.GetAccumulatedLayoutTransform().GetScale();
            const FVector2D Pixels = Area.GetLocalSize() * Scale;
            const float Fit = FMath::Clamp(FMath::Min(Pixels.Y / 555.f, Pixels.X / 1000.f), 0.78f, 1.f);
            return Fit / FMath::Max(0.1f, Scale);
        })
        [SNew(SBox).WidthOverride(426)
        [SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Surface).Padding(FMargin(14, 10))
            [SNew(SScrollBox) + SScrollBox::Slot()[Body]]]]
    ];
}

void SNanamiGMPanel::BuildFormControls()
{
    bAxe = Form.IsValid() && Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe;
    const auto* Motion = Controller->GetPawn()->FindComponentByClass<UCombatMotionComponent>();
    Skills->ClearChildren();
    auto Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(1.5f));
    int32 Index = 0;
    for (const auto& Skill : NanamiTrainingGM::GetSkills())
    {
        if (!NanamiTrainingGM::IsConfigured(Skill, Motion, bAxe)) continue;
        auto Name = Label(Words(Skill.Label), 11, FLinearColor::White);
        auto Id = Label(FText::FromName(Skill.Action), 8, Muted);
        Name->SetJustification(ETextJustify::Center);
        Id->SetJustification(ETextJustify::Center);
        auto Caption = SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[Name]
            + SVerticalBox::Slot().AutoHeight()[Id];
        Grid->AddSlot(Index % 3, Index / 3)
            [Button(Skill.Action, Caption, FOnClicked::CreateSP(this, &SNanamiGMPanel::PlaySkill, Skill.Action), HAlign_Fill)];
        ++Index;
    }
    Skills->AddSlot().AutoHeight()[Grid];
    if (!Index) Skills->AddSlot().AutoHeight()[Label(Words(TEXT("当前形态没有已配置的技能。")), 11, Amber)];
    Hits->ClearChildren();
    auto Row = SNew(SHorizontalBox);
    for (int32 Id = 22; Id <= 25; ++Id)
    {
        if (!UNanamiSourceReaction::FindResolvedSequence(Id, bAxe)) continue;
        FName ButtonTag(*FString::Printf(TEXT("Hit%d"), Id));
        Row->AddSlot().FillWidth(1).Padding(1,0)
            [Button(ButtonTag, Label(FText::FromString(FString::Printf(TEXT("Hit %d · %d"), Id - 21, Id)), 10, FLinearColor::White),
                FOnClicked::CreateSP(this, &SNanamiGMPanel::PlayHit, Id))];
    }
    Hits->AddSlot().AutoHeight()[Row];
}

TSharedRef<SWidget> SNanamiGMPanel::OrbControls(ENanamiOrbColor Color)
{
    const bool bRed = Color == ENanamiOrbColor::Red;
    auto Step = [this, Color](const TCHAR* ButtonTag, const TCHAR* Text, int32 Delta)
    {
        return Button(ButtonTag, Label(Words(Text), 12, FLinearColor::White, true), FOnClicked::CreateSP(this, &SNanamiGMPanel::ChangeOrb, Color, Delta));
    };
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
        [Label(TAttribute<FText>::CreateLambda([this,bRed]() {
            const auto State = Orbs.IsValid() ? Orbs->GetOrbState() : FNanamiOrbState{};
            return FText::FromString(FString::Printf(TEXT("%s   %d"), bRed ? TEXT("红球") : TEXT("蓝球"), bRed ? State.RedStock : State.BlueStock));
        }), 12, bRed ? FLinearColor(1.f,0.56f,0.53f) : FLinearColor(0.49f,0.78f,1.f), true)]
        + SHorizontalBox::Slot().AutoWidth().Padding(1,0)[Step(bRed ? TEXT("RedMinus") : TEXT("BlueMinus"), TEXT("−"), -1)]
        + SHorizontalBox::Slot().AutoWidth().Padding(1,0)[Step(bRed ? TEXT("RedPlus") : TEXT("BluePlus"), TEXT("+"), 1)];
}

void SNanamiGMPanel::Tick(const FGeometry& Geometry, double Time, float Delta)
{
    SCompoundWidget::Tick(Geometry, Time, Delta);
    if (Form.IsValid() && (Form->GetWeaponForm() == ENanamiWeaponForm::ShieldAxe) != bAxe)
        BuildFormControls();
}

FReply SNanamiGMPanel::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    if (Event.GetKey() != EKeys::Equals) return FReply::Unhandled();
    if (!Event.IsRepeat()) OnClose.ExecuteIfBound();
    return FReply::Handled();
}

FReply SNanamiGMPanel::OnMouseButtonDown(const FGeometry&, const FPointerEvent&)
{
    return FReply::Handled().SetUserFocus(AsShared());
}

void SNanamiGMPanel::Report(bool bSuccess, const FString& Message)
{
    Feedback = FText::FromString(Message);
    FeedbackColor = bSuccess ? Mint : Amber;
    UE_LOG(LogTemp, Display, TEXT("NanamiGM %s | %s"), bSuccess ? TEXT("OK") : TEXT("Rejected"), *Message);
}

FReply SNanamiGMPanel::PlaySkill(FName Action)
{
    FString Message = TEXT("战斗组件不可用。");
    const bool bStarted = Combat.IsValid() && Combat->TryTrainingAction(Action, Message);
    Report(bStarted, Message);
    return FReply::Handled();
}

FReply SNanamiGMPanel::PlayHit(int32 Id)
{
    ACharacter* Target = Controller.IsValid() ? Controller->GetCharacter() : nullptr;
    const bool bPlayed = NanamiTrainingGM::IsAllowed(Target) && UNanamiSourceReaction::TryPlayResolvedHit(Target, Id);
    Report(bPlayed, bPlayed ? FString::Printf(TEXT("已播放受击 · Hit %d（动作 %d）"), Id - 21, Id) :
        TEXT("受击未起播。需角色存活、动作空闲且形态资源可用。"));
    return FReply::Handled();
}

FReply SNanamiGMPanel::ChangeHealth(bool bHeal)
{
    APawn* Target = Controller.IsValid() ? Controller->GetPawn() : nullptr;
    if (NanamiTrainingGM::IsAllowed(Target) && Combat.IsValid() && Combat->GetOwner() == Target)
    {
        const float Before = Combat->GetCurrentLife();
        const float ShieldBefore = Form.IsValid() ? Form->GetFormShield() : 0.f;
        if (bHeal) Combat->RestoreLife(DamageAmount);
        else Target->TakeDamage(DamageAmount, FDamageEvent(), nullptr, nullptr);
        const float After = Combat->GetCurrentLife();
        const float ShieldAfter = Form.IsValid() ? Form->GetFormShield() : 0.f;
        Report(Before != After || ShieldBefore != ShieldAfter,
            FString::Printf(TEXT("生命值 %d → %d    护盾 %d → %d"),
                FMath::CeilToInt(Before), FMath::CeilToInt(After),
                FMath::CeilToInt(ShieldBefore), FMath::CeilToInt(ShieldAfter)));
    }
    return FReply::Handled();
}

FReply SNanamiGMPanel::ChangeOrb(ENanamiOrbColor Color, int32 Delta)
{
    if (Orbs.IsValid())
    {
        const bool bRed = Color == ENanamiOrbColor::Red;
        const auto Before = Orbs->GetOrbState();
        const int32 Count = bRed ? Before.RedStock : Before.BlueStock;
        const bool bChanged = Orbs->SetTrainingStock(Color, Count + Delta);
        const auto After = Orbs->GetOrbState();
        Report(bChanged, bChanged ? FString::Printf(TEXT("%s库存  %d → %d"), bRed ? TEXT("红球") : TEXT("蓝球"), Count, bRed ? After.RedStock : After.BlueStock)
            : TEXT("已达库存边界。"));
    }
    return FReply::Handled();
}
#endif
