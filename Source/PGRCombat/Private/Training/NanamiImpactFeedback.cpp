#include "Training/NanamiTrainingTarget.h"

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

void ANanamiTrainingTarget::PlayImpact(const NanamiStrike::FWindow& W)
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
}
