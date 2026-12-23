#include "Training/NanamiTrainingTarget.h"

#include "Training/NanamiDefenseComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"

void UNanamiImpactCamera::Kick(const NanamiStrike::FWindow& W)
{
    if (W.ShakeMs <= 0 || !W.Shake) return;
    Duration = W.ShakeMs * .001f;
    Remaining = Duration;
    Intensity = W.Shake * .0025f;
    Hz = W.Frequency;
}

bool UNanamiImpactCamera::ModifyCamera(float DeltaTime, FMinimalViewInfo& POV)
{
    if (Remaining <= 0.f) return false;
    const float Phase = (Duration - Remaining) * Hz * UE_TWO_PI;
    const float Amplitude = Intensity * FMath::Square(Remaining / Duration);
    POV.Rotation.Pitch += Amplitude * FMath::Cos(Phase);
    POV.Rotation.Yaw += Amplitude * .6f * FMath::Sin(Phase);
    Remaining -= DeltaTime;
    return false;
}

void ANanamiTrainingTarget::PlayImpact(const NanamiStrike::FWindow& W, int32 Index, int32 Applied, bool bMark)
{
    const double Now = GetWorld()->GetTimeSeconds();
    if (Camera.IsValid()) Camera->Kick(W);
    // The hit effect chooses a cue, not a list of simultaneous sounds. Debounce rapid contacts only.
    if (W.HitCue && Now - LastSound >= .065)
    {
        const int32 Choice = W.HitCue == 15024046 ? 4 + SoundIndex % 2 : SoundIndex % 4;
        if (USoundWave* Sound = HitSounds[Choice])
        {
            UGameplayStatics::PlaySound2D(this, Sound, .68f);
            ++SoundIndex;
            LastSound = Now;
            UE_LOG(LogTemp, Display, TEXT("STRIKE sound missile=%d cue=%d name=%s"), W.Missile, W.HitCue, *Sound->GetName());
        }
    }
    // Brief, local hit-stop on the contact montage only. Never slow world timers,
    // channelled attacks, cinematic cameras, or the next montage after a cancel.
    if (bMark || Index != 1 || !W.Shake || W.Skill == 130831 || W.Skill == 130834 || Now - LastStop < .14) return;
    if (Defense.IsValid() && W.Skill != 130836 && W.Skill != 130837 && W.Skill != 130839)
    {
        LastStop = Now;
        Defense->HitStop(.018 + .028 * FMath::Clamp(Applied / 12000.f, .25f, 1.f));
    }
}
