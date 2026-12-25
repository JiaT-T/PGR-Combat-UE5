// Included by the existing presentation replay. All keys go through the
// game viewport, and both pointer paths use the live Slate hit grid.
ATrainingPlayerController* FocusPC() const { return CastChecked<ATrainingPlayerController>(PC); }

void FocusKey(FKey Input, EInputEvent Event)
{
    auto* Client = World->GetGameViewport();
    if (!Client || !Client->Viewport) { Check(false, TEXT("Missing game viewport")); return; }
    const auto Args = FInputKeyEventArgs::CreateSimulated(Input, Event, Event == IE_Released ? 0.f : 1.f,
        -1, FInputDeviceId::CreateFromInternalId(0), false, Client->Viewport);
    Check(Client->InputKey(Args), TEXT("Viewport handled focus key"));
}

void FocusTap(FKey Input = EKeys::Tab)
{
    FocusKey(Input, IE_Pressed);
    FocusKey(Input, IE_Released);
}

bool Marker(const TCHAR* Name) const
{
    const auto* Fx = Pawn->FindComponentByClass<UNanamiLocalVfxComponent>();
    return Fx && Fx->IsPlayingFeedback(Name);
}

void CheckFocus(int32 Expected, bool Manual)
{
    const auto& S = FocusPC()->GetSelection();
    Check(S.GetFocus() == Expected && S.IsManual() == Manual,
        *FString::Printf(TEXT("Focus expected=%d actual=%d manual=%d"), Expected, S.GetFocus(), S.IsManual()));
    if (Expected == INDEX_NONE) return;
    const auto* Subject = FocusPC()->GetOpponent(Expected);
    if (!Subject || Subject->IsDefeated()) { Check(false, TEXT("Missing focus subject")); return; }
    Check(FocusPC()->GetDisplayTarget() == Subject, TEXT("Top HP points to the selected receiver"));
}

void FocusCameraProof()
{
    const auto* Subject = FocusPC()->GetFocusTarget();
    if (!Subject) { Check(false, TEXT("No camera subject")); return; }
    int32 W = 0, H = 0;
    PC->GetViewportSize(W, H);
    const auto* Cam = PC->PlayerCameraManager.Get();
    for (const auto& P : {Pawn->GetActorLocation(), Subject->HitCase()})
    {
        FVector2D Screen;
        const bool bVisible = PC->ProjectWorldLocationToScreen(P, Screen) &&
            Screen.X > 0. && Screen.X < W && Screen.Y > 0. && Screen.Y < H;
        Check(bVisible, TEXT("Both combatants visible after camera blend"));
        UE_LOG(LogTemp, Display, TEXT("FOCUS_VIEW slot=%d camera=%s fov=%.2f point=%s screen=%s"),
            Subject->GetSlot(), *Cam->GetCameraLocation().ToString(), Cam->GetFOVAngle(), *P.ToString(), *Screen.ToString());
    }
}

void FocusReady()
{
    Steps.Add([this]() {
        for (int32 I = 0; I < 3; ++I)
        {
            auto* TargetActor = FocusPC()->GetOpponent(I);
            if (!TargetActor || !TargetActor->GetGardener() || !TargetActor->GetGardener()->IsReady()) return false;
        }
        return true;
    });
    Do([this]() {
        FindHud();
        Check(Hud && Hud->GetWidgetFromName(TEXT("FocusButton")) && Hud->GetWidgetFromName(TEXT("FocusIcon")),
            TEXT("Original FocusButton and glyph"));
        CheckFocus(INDEX_NONE, false);
        CheckEnemy(true);
    });
}

void FocusSmart()
{
    const bool bAudio = FParse::Param(FCommandLine::Get(), TEXT("StrikeMix"));
    if (bAudio) StartMix();
    GardenReady();
    Do([this]() {
        FindHud();
        CheckFocus(INDEX_NONE, false);
        Check(FocusPC()->GetSelection().GetCandidate() == 0, TEXT("Idle candidate, free camera"));
        CheckEnemy(true);
    });
    Shot(TEXT("smart-before"));
    Tap(EKeys::J, TEXT("Attack01"));
    Do([this]() {
        CheckFocus(0, false);
        const auto Delta = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(Delta, Pawn->GetActorForwardVector()) > .995, TEXT("Cast faces offset enemy"));
    });
    Wait(.12);
    Do([this]() { Check(Marker(TEXT("FxSuodibiaoji")), TEXT("Smart entrance")); });
    Shot(TEXT("smart-on"));
    Wait(.52);
    Do([this]() {
        Check(!Marker(TEXT("FxSuodibiaoji")) && !Marker(TEXT("FxSuodibiaojiLoop")), TEXT("Separate prefab lifetime and buff delay"));
    });
    Wait(.76);
    Do([this]() {
        CheckFocus(0, false);
        Check(Marker(TEXT("FxSuodibiaojiLoop")), TEXT("Smart loop"));
        FocusCameraProof();
    });
    Shot(TEXT("smart-loop"));
    Idle();
    Wait(4.1);
    Do([this]() {
        CheckFocus(INDEX_NONE, false);
        Check(!Marker(TEXT("FxSuodibiaojiLoop")), TEXT("Smart timeout removes loop"));
    });
    Wait(1.58);
    Shot(TEXT("smart-released"));
    if (bAudio) EndMix();
}

void FocusGroup()
{
    const bool bAudio = FParse::Param(FCommandLine::Get(), TEXT("StrikeMix"));
    if (bAudio) StartMix();
    FocusReady();
    Shot(TEXT("before"));
    Tap(EKeys::J, TEXT("Attack01"));
    Wait(.16);
    Do([this]() { CheckFocus(0, false); });
    Shot(TEXT("auto"));
    Wait(1.3);
    Do([this]() {
        Check(Marker(TEXT("FxSuodibiaojiLoop")), TEXT("Blue loop before pinning"));
        FocusCameraProof();
    });
    Shot(TEXT("smart"));
    Idle();
    Do([this]() {
        FocusTap();
        CheckFocus(0, true);
        FocusKey(EKeys::Tab, IE_Repeat);
        CheckFocus(0, true);
    });
    Wait(.14);
    Do([this]() {
        Check(Marker(TEXT("FxSuodibiaojiRed")) && !Marker(TEXT("FxSuodibiaojiLoop")), TEXT("Pin replaces smart marker"));
    });
    Shot(TEXT("manual-on"));
    Wait(1.29);
    Do([this]() { Check(Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Manual loop")); });
    Shot(TEXT("manual"));
    Do([this]() {
        // The first lunge moved us past the side target. The remaining
        // forward target beats it on dot product despite being farther.
        const auto Rank = [this](int32 Slot) {
            const FVector V = FocusPC()->GetOpponent(Slot)->GetActorLocation() - Pawn->GetActorLocation();
            return FVector::DotProduct(Pawn->GetActorForwardVector(), V.GetSafeNormal2D()) - V.Size2D() / 500.;
        };
        Check(Rank(2) > Rank(1), TEXT("New facing and position favor the farther target"));
        FocusTap();
    });
    Wait(1.5);
    Do([this]() {
        CheckFocus(2, true);
        CheckEnemy(true);
        FocusCameraProof();
        Check(Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Loop followed second receiver"));
    });
    Shot(TEXT("second"));
    Tap(EKeys::J, TEXT("Attack01"));
    Do([this]() {
        CheckFocus(2, true);
        const FVector Before = Pawn->GetActorForwardVector();
        Check(FVector::DotProduct(Before, (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D()) > .995,
            TEXT("Attack aimed at selected enemy"));
        FocusTap();
        CheckFocus(1, true);
        Check(Before.Equals(Pawn->GetActorForwardVector()), TEXT("Tap never redirects an active basic attack"));
    });
    Wait(.32);
    Do([this]() { Check(FocusPC()->GetOpponent(2)->GetHitCount() > 0, TEXT("Original aimed receiver hit")); });
    Wait(1.15);
    Do([this]() { CheckFocus(1, true); CheckEnemy(true); FocusCameraProof(); });
    Shot(TEXT("third"));
    Do([this]() { FocusTap(EKeys::Tilde); CheckFocus(INDEX_NONE, false); });
    Wait(.28);
    Do([this]() {
        Check(!Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("BackQuote releases and clears marker"));
        FocusKey(EKeys::Tab, IE_Pressed);
        Check(FocusPC()->GetFocusTarget() != nullptr, TEXT("Tab acts on press"));
    });
    Wait(.26);
    Do([this]() {
        CheckFocus(INDEX_NONE, false);
        FocusKey(EKeys::Tab, IE_Released);
        CheckFocus(INDEX_NONE, false);
    });
    Wait(1.55);
    Shot(TEXT("released"));
    if (bAudio) EndMix();
}

void FocusPointerEvent(bool Down, bool Touch)
{
    RouteHudPointer(TEXT("FocusButton"), Down, Touch);
}

void RouteHudPointer(FName Name, bool Down, bool Touch)
{
    auto* Button = Cast<UButton>(Hud->GetWidgetFromName(Name));
    if (!Button) { Check(false, *Name.ToString()); return; }
    const auto& Geometry = Button->GetCachedGeometry();
    const FVector2D Pos = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f);
    auto& Slate = FSlateApplication::Get();
    const auto Path = Slate.LocateWindowUnderMouse(Pos, Slate.GetInteractiveTopLevelWindows(), false, 0);
    const auto Widget = Button->GetCachedWidget();
    if (!Widget || !Path.IsValid() || !Path.ContainsWidget(Widget.Get()))
    {
        Check(false, *FString::Printf(TEXT("%s was not the hit target"), *Name.ToString()));
        return;
    }
    TSet<FKey> Pressed;
    if (Down) Pressed.Add(EKeys::LeftMouseButton);
    const FPointerEvent Mouse(0, Pos, Pos, Pressed, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
    const FPointerEvent Finger(0, 1, Pos, Pos, Down ? 1.f : 0.f, Down);
    const auto& Event = Touch ? Finger : Mouse;
    if (!Touch && Down) Slate.RoutePointerMoveEvent(Path, Event, false);
    const auto Reply = Down ? Slate.RoutePointerDownEvent(Path, Event) : Slate.RoutePointerUpEvent(Path, Event);
    Check(Reply.IsEventHandled() && Button->IsPressed() == Down && !Widget->HasKeyboardFocus(),
        Touch ? TEXT("Touch hit the original button") : TEXT("Alt pointer hit the original button"));
}

void FocusPointer()
{
    FocusReady();
    Do([this]() { Key(EKeys::LeftAlt, true); });
    Wait(.1);
    Do([this]() { FocusPointerEvent(true, false); });
    Wait(.08);
    Do([this]() { CheckFocus(INDEX_NONE, false); FocusPointerEvent(false, false); });
    Wait(.24);
    Do([this]() { CheckFocus(0, true); });
    Shot(TEXT("mouse"));
    Do([this]() {
        const auto* Button = Cast<UButton>(Hud->GetWidgetFromName(TEXT("FocusButton")));
        const auto* Icon = Cast<UImage>(Hud->GetWidgetFromName(TEXT("FocusIcon")));
        Check(Button && Button->GetBackgroundColor().A <= .02f && Icon && Icon->IsVisible() &&
            Icon->GetCachedGeometry().GetLocalSize().Equals(FVector2D(56., 56.), .1f),
            TEXT("Released focus glyph fills the original 80/120 area on a faint background"));
        FocusPointerEvent(true, false);
    });
    Wait(.12);
    Do([this]() {
        const auto* Button = Cast<UButton>(Hud->GetWidgetFromName(TEXT("FocusButton")));
        Check(Button && Button->GetBackgroundColor().Equals(FLinearColor::FromSRGBColor(FColor(15, 112, 188, 40)), .001f),
            TEXT("Focus press restores the original blue tint"));
    });
    Shot(TEXT("pressed"));
    Wait(.15);
    Do([this]() { CheckFocus(INDEX_NONE, false); FocusPointerEvent(false, false); Key(EKeys::LeftAlt, false); });
    Wait(.22);
    Do([this]() { CheckFocus(INDEX_NONE, false); FocusPointerEvent(true, true); });
    Wait(.06);
    Do([this]() { FocusPointerEvent(false, true); });
    Wait(.24);
    Do([this]() { CheckFocus(0, true); FocusPointerEvent(true, true); });
    Wait(.27);
    Do([this]() { CheckFocus(INDEX_NONE, false); FocusPointerEvent(false, true); });
    Wait(.2);
    Do([this]() { CheckFocus(INDEX_NONE, false); Check(Action().IsNone(), TEXT("Pointer never fell through to basic attack")); });
}

void MoveEnemy(int32 Slot, FVector Lane, double Range)
{
    auto* Receiver = FocusPC()->GetOpponent(Slot);
    auto* Actor = Receiver ? Receiver->GetGardener() : nullptr;
    if (!Actor) { Check(false, TEXT("Missing gardener")); return; }
    const FVector Destination = Pawn->GetActorLocation() + Lane.GetSafeNormal2D() * Range;
    Actor->SetActorLocation(FVector(Destination.X, Destination.Y, Actor->GetActorLocation().Z));
    Actor->SetActorRotation((-Lane.GetSafeNormal2D()).Rotation());
}

void FocusArea()
{
    FocusReady();
    Do([this]() {
        const FVector Forward = Pawn->GetActorForwardVector();
        MoveEnemy(1, Forward.RotateAngleAxis(-25., FVector::UpVector), 210.);
        MoveEnemy(2, Forward, 790.);
        Check(!Combat->GetUltimateSP(), TEXT("Starts with zero SP"));
    });
    Wait(.18);
    Tap(EKeys::J, TEXT("Attack01"));
    Wait(.34);
    Do([this]() {
        CheckFocus(0, false);
        const auto* A = FocusPC()->GetOpponent(0);
        auto* B = FocusPC()->GetOpponent(1);
        const auto* C = FocusPC()->GetOpponent(2);
        Check(A->GetLostHealth() == 720 && B->GetLostHealth() == 720 && C->GetLostHealth() == 0 &&
            A->GetHitCount() == 1 && B->GetHitCount() == 1 && C->GetHitCount() == 0,
            TEXT("Original opener overlaps two receivers exactly once"));
        Check(Combat->GetUltimateSP() == 1, TEXT("Attacker has a single SP payment"));
        Check(A->GetStatus().ArmorLeft > 0. && B->GetStatus().ArmorLeft > 0. &&
            !C->GetStatus().ArmorLeft && B->ObserveArmorAffix(106175, true),
            TEXT("Debuffs are per receiver"));
        FocusTap();
    });
    Wait(.2);
    Do([this]() {
        CheckFocus(0, true);
        CheckEnemy(true);
        Check(!AffixVisible(TEXT("EnemySpecialAffix")), TEXT("Other plate hidden"));
        FocusTap();
    });
    Wait(.22);
    Do([this]() {
        CheckFocus(1, true);
        Check(AffixVisible(TEXT("EnemySpecialAffix")) && AffixVisible(TEXT("EnemyArmorAffix")),
            TEXT("Selected receiver's separate slots follow the pin"));
    });
    Shot(TEXT("pair"));
    Do([this]() { FocusTap(); });
    Wait(.2);
    Do([this]() {
        CheckFocus(2, true);
        CheckEnemy(true);
        Check(!AffixVisible(TEXT("EnemySpecialAffix")) && !AffixVisible(TEXT("EnemyArmorAffix")),
            TEXT("Fresh HP and no stale debuffs on the untouched subject"));
        FocusTap();
        Check(FocusPC()->GetFocusTarget() && FocusPC()->GetSelection().GetFocus() != 2, TEXT("Wrap excludes previous subject"));
    });
}

void FocusLoss()
{
    FocusReady();
    Do([this]() { FocusTap(); CheckFocus(0, true); });
    Wait(1.4);
    Do([this]() { Check(Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Mark before defeating the pinned enemy")); });
    Tap(EKeys::J, TEXT("Attack01"));
    Wait(.38);
    Do([this]() {
        Check(FocusPC()->GetOpponent(0)->IsDefeated(), TEXT("Pinned enemy defeated"));
        CheckFocus(INDEX_NONE, true);
        Check(!Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Marker released on the lethal hit"));
        Check(FocusPC()->GetDisplayTarget() && FocusPC()->GetDisplayTarget()->GetSlot() != 0,
            TEXT("Next live receiver feeds the HUD without taking the camera"));
        CheckEnemy(true);
        FocusTap();
        Check(FocusPC()->GetFocusTarget() && FocusPC()->GetSelection().GetFocus() != 0, TEXT("No cycling to a dead target"));
    });
    Wait(2.16);
    Do([this]() {
        Check(!FocusPC()->GetOpponent(0)->IsDefeated() && !FocusPC()->GetOpponent(0)->GetLostHealth(),
            TEXT("First opponent fully respawned"));
        Check(FocusPC()->GetFocusTarget() && FocusPC()->GetSelection().GetFocus() != 0 &&
            Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Respawn never clears or steals another pin"));
    });
    Shot(TEXT("respawn"));
    Idle();
    Do([this]() { Key(EKeys::Y, true); Key(EKeys::Y, false); });
    Wait(.35);
    Do([this]() {
        CheckFocus(INDEX_NONE, false);
        CheckEnemy(true);
        Check(!Marker(TEXT("FxSuodibiaojiRedLoop")) && !Target()->GetLostHealth() && Defense()->Readout().Numbers().IsEmpty(),
            TEXT("Y resets all three sessions and pending cues"));
        FocusKey(EKeys::Tab, IE_Pressed);
        Key(EKeys::T, true);
        Key(EKeys::T, false);
    });
    Wait(.32);
    Do([this]() {
        Check(!Target() && !FocusPC()->GetOpponent(1) && !FocusPC()->GetOpponent(2), TEXT("T removed the formation"));
        CheckFocus(INDEX_NONE, false);
        FocusKey(EKeys::Tab, IE_Released);
        CheckEnemy(false);
        Check(!Marker(TEXT("FxSuodibiaojiRed")) && !Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("No dangling marker"));
        Key(EKeys::T, true);
        Key(EKeys::T, false);
    });
    Wait(.44);
    FocusReady();
}

void FocusModes()
{
    GardenReady();
    Do([this]() {
        const auto& Selection = FocusPC()->GetSelection();
        const bool Manual = Selection.GetMode() == NanamiTargeting::EMode::Manual;
        Check(Selection.GetMode() != NanamiTargeting::EMode::Advanced, TEXT("Override mode active"));
        CheckFocus(INDEX_NONE, Manual);
        FocusTap();
        CheckFocus(Manual ? 0 : INDEX_NONE, Manual);
    });
    Tap(EKeys::J, TEXT("Attack01"));
    Idle();
    Wait(4.32);
    Do([this]() {
        const bool Manual = FocusPC()->GetSelection().GetMode() == NanamiTargeting::EMode::Manual;
        CheckFocus(Manual ? 0 : INDEX_NONE, Manual);
        FocusTap(EKeys::Tilde);
        CheckFocus(INDEX_NONE, Manual);
    });
}

void FocusCinema()
{
    GardenReady();
    Do([this]() { FindHud(); Combat->SetUltimateSP(Combat->GetUltimateSPCost()); FocusTap(); });
    Wait(1.37);
    Do([this]() { Check(Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Marker before cinematic")); });
    Tap(EKeys::R, TEXT("Attack51"));
    Frame(1.8f, TEXT("close"));
    Do([this]() {
        CheckFocus(0, true);
        CheckPlayerLayer(false);
        CheckEnemy(true);
        Check(Form->IsInUltimateCloseUp() && !Marker(TEXT("FxSuodibiaojiRedLoop")),
            TEXT("Cinematic camera keeps target and hides marker"));
    });
    Frame(6.4f, TEXT("recover"));
    Do([this]() {
        CheckFocus(0, true);
        CheckPlayerLayer(true);
        Check(!Form->IsInUltimateCloseUp() && Marker(TEXT("FxSuodibiaojiRedLoop")),
            TEXT("Recovered marker after the close-up"));
    });
    Idle();
    Wait(.7);
    Do([this]() { CheckFocus(0, true); FocusCameraProof(); });
}

void FocusPad()
{
    FocusReady();
    Do([this]() { Key(EKeys::Gamepad_LeftTrigger, true); });
    Wait(.09);
    Do([this]() {
        Check(PC->IsInputKeyDown(EKeys::Gamepad_LeftTrigger), TEXT("Trigger modifier down"));
        FocusTap(EKeys::Gamepad_RightThumbstick);
        CheckFocus(0, true);
    });
    Wait(.18);
    Do([this]() {
        FocusTap(EKeys::Gamepad_LeftThumbstick);
        CheckFocus(INDEX_NONE, false);
        Key(EKeys::Gamepad_LeftTrigger, false);
    });
    Wait(.12);
    Do([this]() {
        PC->SetControlRotation(PC->GetControlRotation() + FRotator(0., 75., 0.));
        FocusTap();
        CheckFocus(0, true);
    });
    Wait(.8);
    Do([this]() {
        const FVector Delta = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(PC->GetControlRotation().Vector().GetSafeNormal2D(), Delta) < .92,
            TEXT("Focus leaves the player's chosen orbit intact"));
        FocusTap(EKeys::Gamepad_RightThumbstick);
    });
    Wait(1.28);
    Do([this]() {
        CheckFocus(0, true);
        const FVector Delta = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(PC->GetControlRotation().Vector().GetSafeNormal2D(), Delta) > .995,
            TEXT("Right stick recenters the camera on the pinned subject"));
        FocusCameraProof();
    });
}

void FocusDirection()
{
    FocusReady();
    Do([this]() {
        const FVector Ahead = PC->GetControlRotation().Vector().GetSafeNormal2D();
        MoveEnemy(0, Ahead, 230.);
        MoveEnemy(1, Ahead.RotateAngleAxis(-90., FVector::UpVector), 340.);
        MoveEnemy(2, Ahead.RotateAngleAxis(90., FVector::UpVector), 360.);
    });
    Wait(.18);
    Do([this]() {
        Check(FocusPC()->GetSelection().GetCandidate() == 0, TEXT("Nearest when stationary"));
        Key(EKeys::A, true);
    });
    Wait(.1);
    Do([this]() {
        Check(FocusPC()->GetSelection().GetCandidate() == 1, TEXT("Left input favors farther opponent"));
        CheckFocus(INDEX_NONE, false);
    });
    Tap(EKeys::J, TEXT("Attack01"));
    Do([this]() {
        Key(EKeys::A, false);
        CheckFocus(1, false);
        Check(FVector::DotProduct(Pawn->GetActorForwardVector(),
            (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D()) > .995, TEXT("Attack faces the left target"));
    });
    Idle();
    Do([this]() {
        FocusTap();
        CheckFocus(1, true);
        Key(EKeys::D, true);
    });
    Wait(.21);
    Do([this]() {
        CheckFocus(1, true);
        Check(FocusPC()->GetSelection().GetCandidate() == 1, TEXT("Opposite input cannot steal manual pin"));
        Key(EKeys::D, false);
    });
    Wait(.42);
    Do([this]() { CheckFocus(1, true); FocusCameraProof(); });
    Shot(TEXT("pinned"));
}

void FocusRange()
{
    GardenReady();
    Do([this]() { FindHud(); MoveEnemy(0, Pawn->GetActorForwardVector(), 2050.); });
    Wait(.18);
    Do([this]() {
        Check(FocusPC()->GetSelection().GetCandidate() < 0, TEXT("Far enemy cannot be acquired automatically"));
        FocusTap();
        CheckFocus(INDEX_NONE, true);
        FocusTap(EKeys::Tilde);
        MoveEnemy(0, Pawn->GetActorForwardVector(), 1650.);
    });
    Wait(.22);
    Do([this]() {
        Check(FocusPC()->GetSelection().GetCandidate() < 0, TEXT("16.5m outside automatic range"));
        FocusTap();
        CheckFocus(0, true);
    });
    Wait(1.32);
    Do([this]() { FocusCameraProof(); CheckEnemy(true); });
    Shot(TEXT("far"));
    Do([this]() { MoveEnemy(0, -PC->GetControlRotation().Vector(), 450.); });
    Wait(1.15);
    Do([this]() {
        CheckFocus(0, true);
        FocusCameraProof();
        MoveEnemy(0, PC->GetControlRotation().Vector().GetSafeNormal2D().RotateAngleAxis(90., FVector::UpVector), 920.);
    });
    Wait(1.15);
    Do([this]() { CheckFocus(0, true); FocusCameraProof(); });
    Shot(TEXT("flank"));
}

void FocusHeavy()
{
    GardenReady();
    Do([this]() { Form->AddStarlight(100.f); });
    Tap(EKeys::Three, TEXT("YellowSwordToAxe"));
    Idle();
    Do([this]() {
        FocusTap();
        CheckFocus(0, true);
        Key(EKeys::J, true);
    });
    Steps.Add([this]() { return Action() == TEXT("Attack42"); });
    Do([this]() { Key(EKeys::J, false); });
    // 13084624 drags the receiver toward the original lane through frame 14.
    Frame(.84f, TEXT("first"));
    Do([this]() {
        MoveEnemy(0, Pawn->GetActorForwardVector().RotateAngleAxis(74., FVector::UpVector), 480.);
    });
    Frame(1.06f, TEXT("before"));
    Do([this]() {
        const FVector Direction = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(Direction, Pawn->GetActorForwardVector()) < .65, TEXT("No continuous steering between Turn keys"));
    });
    // Capture after the turn but before the frame 27 gather (13084625).
    Frame(1.30f, TEXT("second"));
    Do([this]() {
        const FVector Direction = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(Direction, Pawn->GetActorForwardVector()) > .98, TEXT("Second turn at heavy frame 24"));
        CheckFocus(0, true);
    });
}

void FocusBlue()
{
    GardenReady();
    Tap(EKeys::Two, TEXT("Attack21"));
    Frame(.1f, TEXT("first"));
    Do([this]() {
        MoveEnemy(0, Pawn->GetActorForwardVector().RotateAngleAxis(-63., FVector::UpVector), 370.);
    });
    Frame(.27f, TEXT("before"));
    Do([this]() {
        const FVector Direction = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(Direction, Pawn->GetActorForwardVector()) < .73, TEXT("No continuous steering before DynamicTurn"));
    });
    Frame(.64f, TEXT("after"));
    Do([this]() {
        const FVector Direction = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(Direction, Pawn->GetActorForwardVector()) > .98, TEXT("Blue attack reacquires at frame 7"));
        CheckFocus(0, false);
    });
}

void FocusTravel()
{
    GardenReady();
    Do([this]() { MoveEnemy(0, Pawn->GetActorForwardVector(), 940.); });
    Wait(.23);
    Tap(EKeys::One, TEXT("Attack11"));
    Frame(.24f, TEXT("dash"));
    Do([this]() {
        CheckFocus(0, false);
        const double Distance = FVector::Dist2D(Pawn->GetActorLocation(), Target()->GetActorLocation());
        UE_LOG(LogTemp, Display, TEXT("FOCUS_RANGE red distance=%.3f"), Distance);
        Check(Distance < 790. && Distance >= 109., TEXT("Targeted Move key applied without crossing the target"));
    });
    Idle();
    Wait(.35);
    Do([this]() {
        MoveEnemy(0, Pawn->GetActorForwardVector(), 1250.);
        FocusTap(EKeys::Tilde);
    });
    Wait(.21);
    Tap(EKeys::Two, TEXT("Attack21"));
    Do([this]() {
        CheckFocus(0, false);
        Check(FVector::DotProduct(Pawn->GetActorForwardVector(),
            (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D()) > .99, TEXT("Faces target before the 10m skill gate"));
    });
    Frame(.14f, TEXT("at-range"));
    Do([this]() {
        MoveEnemy(0, Pawn->GetActorForwardVector().RotateAngleAxis(-72., FVector::UpVector), 650.);
    });
    Frame(.65f, TEXT("unbound"));
    Do([this]() {
        const FVector Lane = (Target()->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
        Check(FVector::DotProduct(Lane, Pawn->GetActorForwardVector()) < .6, TEXT("Free cast beyond range has no live turn target"));
    });
}

void BackgroundTouch(bool Down, bool Touch, FVector2D Normalized, bool ExpectFocus)
{
    const auto& Geometry = Hud->GetCachedGeometry();
    const FVector2D Pos = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * Normalized);
    auto& Slate = FSlateApplication::Get();
    const auto Path = Slate.LocateWindowUnderMouse(Pos, Slate.GetInteractiveTopLevelWindows(), false, 0);
    if (!Path.IsValid()) { Check(false, TEXT("Missing hit path for the viewport")); return; }
    TSet<FKey> Buttons;
    if (Down) Buttons.Add(EKeys::LeftMouseButton);
    const FPointerEvent Mouse(0, Pos, Pos, Buttons, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
    const FPointerEvent Finger(0, 1, Pos, Pos, Down ? 1.f : 0.f, Down);
    const auto& Pointer = Touch ? Finger : Mouse;
    if (!Touch && Down) Slate.RoutePointerMoveEvent(Path, Pointer, false);
    const auto Reply = Down ? Slate.RoutePointerDownEvent(Path, Pointer) : Slate.RoutePointerUpEvent(Path, Pointer);
    if (ExpectFocus)
        Check(Reply.IsEventHandled() && Path.ContainsWidget(Hud->GetCachedWidget().Get()), TEXT("Blank input routed to the HUD"));
}

void FocusBlank()
{
    GardenReady();
    Do([this]() {
        FindHud();
        Check(Hud && !Hud->GetWidgetFromName(TEXT("FocusButton")), TEXT("Optional blank-screen mode"));
        CheckFocus(INDEX_NONE, false);
        Key(EKeys::LeftAlt, true);
    });
    Wait(.1);
    Do([this]() {
        BackgroundTouch(true, true, {.1, .8}, false);
        BackgroundTouch(false, true, {.1, .8}, false);
    });
    Wait(.14);
    Do([this]() {
        CheckFocus(INDEX_NONE, false);
        BackgroundTouch(true, true, {.43, .32}, true);
    });
    Wait(.06);
    Do([this]() { BackgroundTouch(false, true, {.43, .32}, true); });
    Wait(.18);
    Do([this]() {
        CheckFocus(0, true);
        BackgroundTouch(true, false, {.43, .32}, true);
    });
    Wait(.28);
    Do([this]() {
        CheckFocus(INDEX_NONE, false);
        BackgroundTouch(false, false, {.43, .32}, true);
        Key(EKeys::LeftAlt, false);
    });
    Wait(.2);
    Do([this]() { CheckFocus(INDEX_NONE, false); Check(Action().IsNone(), TEXT("No stray attack from the blank area")); });
    Shot(TEXT("blank"));
}

void FocusKnockout()
{
    FocusReady();
    Do([this]() { FocusTap(); CheckFocus(0, true); });
    Wait(1.42);
    Pulse();
    Steps.Add([this]() { return Defense()->IsDefeated(); });
    Wait(.16);
    Do([this]() {
        CheckFocus(INDEX_NONE, false);
        Check(!Marker(TEXT("FxSuodibiaojiRedLoop")) && !FocusPC()->GetDisplayTarget(),
            TEXT("Lethal incoming hit clears all owner bindings"));
        CheckEnemy(false);
    });
    Steps.Add([this]() { return !Defense()->IsDefeated(); });
    Wait(.32);
    FocusReady();
    Do([this]() {
        Check(Combat->GetCurrentLife() == Combat->GetMaxLife(), TEXT("Full player reset"));
        for (int32 Slot = 0; Slot < 3; ++Slot)
        {
            const auto* Enemy = FocusPC()->GetOpponent(Slot);
            Check(Enemy->GetPlacementSerial() > 1 && !Enemy->GetGardener()->ActiveOriginalSkill,
                TEXT("Reset all formation members after player death"));
        }
    });
}

void FocusSpar()
{
    FocusReady();
    Do([this]() {
        FocusTap();
        CheckFocus(0, true);
        Key(EKeys::U, true);
        Key(EKeys::U, false);
    });
    Wait(.22);
    Do([this]() {
        for (int32 Slot = 0; Slot < 3; ++Slot)
            Check(FocusPC()->GetOpponent(Slot)->IsSparring(), TEXT("AI active for every gardener"));
    });
    Steps.Add([this]() {
        for (int32 Slot = 0; Slot < 3; ++Slot)
            if (FocusPC()->GetOpponent(Slot)->GetGardener()->GetContactCount()) return true;
        return false;
    });
    Wait(.2);
    Do([this]() {
        CheckFocus(0, true);
        FocusTap();
        Check(FocusPC()->GetFocusTarget() && FocusPC()->GetSelection().GetFocus() != 0,
            TEXT("Manual switch while AI attacks"));
    });
    Wait(1.42);
    Do([this]() {
        Check(Combat->GetCurrentLife() > 0.f && Combat->GetCurrentLife() < Combat->GetMaxLife(), TEXT("Damage received"));
        Check(Marker(TEXT("FxSuodibiaojiRedLoop")), TEXT("Manual marker follows moving gardener"));
        FocusCameraProof();
        CheckEnemy(true);
        Key(EKeys::U, true);
        Key(EKeys::U, false);
    });
    Wait(.35);
    Do([this]() {
        for (int32 Slot = 0; Slot < 3; ++Slot)
        {
            const auto* Enemy = FocusPC()->GetOpponent(Slot);
            Check(!Enemy->IsSparring() && !Enemy->GetGardener()->ActiveOriginalSkill, TEXT("AI paused as a group"));
        }
    });
    Shot(TEXT("spar"));
}
