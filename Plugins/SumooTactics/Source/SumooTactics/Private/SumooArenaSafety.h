#pragma once

#include "CoreMinimal.h"

class ACharacter;

namespace SumooArenaSafety
{
    // Locations use capsule-center coordinates in world centimeters.
    bool HasSupport(const ACharacter& Fighter, const FVector& CapsuleCenter, float Margin = 0.f);
    // TravelCm covers the entire requested stride or committed motion before braking.
    bool CanTravel(const ACharacter& Fighter, const FVector& Direction, float TravelCm,
                   float EndSpeed, float LookAheadSeconds, float Margin = 0.f, const ACharacter* Opponent = nullptr);
    // Grounded route through launch, commitment window and braking.
    bool CanDodge(const ACharacter& Fighter, const FVector& Direction, float Strength, float Duration, float Margin = 5.f);
    // Prepare the movement direction consumed by TryDodge, immediately before calling the shared event.
    bool PrimeDodgeDirection(ACharacter& Fighter, const FVector& Direction);
    // Check an unpowered airborne strike through landing and ground braking on the opponent's floor.
    bool CanFinishAirborne(const ACharacter& Fighter, const ACharacter& Opponent);
    // True only when edge recovery is needed and a traversable recovery route exists.
    bool GetRecoveryDirection(const ACharacter& Fighter, float ProbeCm, FVector& OutDirection);
}

