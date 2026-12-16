#include "SumooArenaSafety.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
bool FloorAt(const ACharacter& Fighter, UPrimitiveComponent* Base, FVector Center)
{
    const auto* Movement = Fighter.GetCharacterMovement();

    if (!Movement || !Base || !Fighter.GetWorld())
        return false;

    Center.Z -= Fighter.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Offset(0., 0., 10.);
    FHitResult Floor;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SumooFloor), false, &Fighter);
    return Base->LineTraceComponent(Floor, Center + Offset, Center - Offset, Query)
        && Floor.ImpactNormal.Z >= Movement->GetWalkableFloorZ();
}

bool ClearSegment(const ACharacter& Fighter, const FVector& Start, const FVector& End, float Margin, const ACharacter* Opponent)
{
    const UCapsuleComponent* Capsule = Fighter.GetCapsuleComponent();
    const float Radius = Capsule->GetScaledCapsuleRadius();
    const float Height = Capsule->GetScaledCapsuleHalfHeight();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SumooRoute), false, &Fighter);
    if (Opponent) Query.AddIgnoredActor(Opponent);
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, Height);
    if (!Start.Equals(End) && Fighter.GetWorld()->SweepTestByChannel(Start, End, FQuat::Identity,
            Capsule->GetCollisionObjectType(), Shape, Query,
            FCollisionResponseParams(Capsule->GetCollisionResponseToChannels())))
        return false;

    const int32 Samples = FMath::Max(1, FMath::CeilToInt(FVector::Distance(Start, End) / FMath::Max(10.f, Radius)));
    for (int32 Index = 1; Index <= Samples; ++Index)
    {
        const FVector Sample = FMath::Lerp(Start, End, double(Index) / Samples);
        if (!SumooArenaSafety::HasSupport(Fighter, Sample, Margin))
            return false;
    }
    return true;
}
}

static bool FootprintOnBase(const ACharacter& Fighter, UPrimitiveComponent* Base, const FVector& Center, float Margin)
{
    if (!FloorAt(Fighter, Base, Center))
        return false;
    // Circumscribed octagon encloses the footprint on the convex dohyo.
    const double Radius = (Fighter.GetCapsuleComponent()->GetScaledCapsuleRadius() + FMath::Max(0.f, Margin))
        / FMath::Cos(PI / 8.);
    for (int32 Index = 0; Index < 8; ++Index)
    {
        const double Angle = Index * PI / 4.;
        if (!FloorAt(Fighter, Base, Center + Radius * FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.)))
            return false;
    }
    return true;
}

bool SumooArenaSafety::HasSupport(const ACharacter& Fighter, const FVector& Center, float Margin)
{
    return FootprintOnBase(Fighter, Fighter.GetCharacterMovement()->CurrentFloor.HitResult.GetComponent(), Center, Margin);
}

bool SumooArenaSafety::CanFinishAirborne(const ACharacter& Fighter, const ACharacter& Opponent)
{
    const auto* Movement = Fighter.GetCharacterMovement();
    const auto* Capsule = Fighter.GetCapsuleComponent();
    if (!Movement || !Movement->IsFalling() || !Capsule) return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SumooLanding), false, &Fighter);
    Query.AddIgnoredActor(&Opponent);
    FHitResult Floor;
    const FVector Foot = Opponent.GetActorLocation() - FVector::UpVector * Opponent.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    if (!Fighter.GetWorld()->LineTraceSingleByObjectType(Floor, Foot + FVector::UpVector * 15.,
        Foot - FVector::UpVector * 20., FCollisionObjectQueryParams(ECC_WorldStatic), Query)
        || !Floor.GetComponent() || !Movement->IsWalkable(Floor)) return false;

    const FVector Start = Fighter.GetActorLocation();
    const FVector Velocity = Fighter.GetVelocity();
    const double LandingZ = Floor.ImpactPoint.Z + Capsule->GetScaledCapsuleHalfHeight() + 2.;
    const double Height = Start.Z - LandingZ;
    const double Gravity = -Movement->GetGravityZ();
    if (Height < -2. || Gravity <= 0. || Movement->BrakingDecelerationWalking <= 0.f) return false;
    const double FlightTime = (Velocity.Z + FMath::Sqrt(Velocity.Z * Velocity.Z + 2. * Gravity * FMath::Max(0., Height))) / Gravity;
    // The air-heavy montage has no actor root displacement. No steering input is added while committed.
    const FVector Horizontal(Velocity.X, Velocity.Y, 0.);
    const double StopTime = Horizontal.Size() / (2. * Movement->BrakingDecelerationWalking);
    const FVector GroundStart(Start.X, Start.Y, LandingZ);
    const FVector GroundEnd = GroundStart + Horizontal * (FlightTime + StopTime + .15);
    const int32 Samples = FMath::Max(1, FMath::CeilToInt(FVector::Distance(GroundStart, GroundEnd) / Capsule->GetScaledCapsuleRadius()));
    for (int32 Index = 0; Index <= Samples; ++Index)
        if (!FootprintOnBase(Fighter, Floor.GetComponent(), FMath::Lerp(GroundStart, GroundEnd, double(Index) / Samples), 5.f))
            return false;

    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
    const int32 Segments = FMath::Max(1, FMath::CeilToInt(FlightTime / .05));
    FVector Previous = Start;
    for (int32 Index = 1; Index <= Segments + 1; ++Index)
    {
        const double T = FlightTime * Index / Segments;
        const FVector Next = Index > Segments ? GroundEnd : Start + Velocity * T - FVector::UpVector * (.5 * Gravity * T * T);
        if (!Next.Equals(Previous) && Fighter.GetWorld()->SweepTestByChannel(Previous, Next, FQuat::Identity,
            Capsule->GetCollisionObjectType(), Shape, Query, FCollisionResponseParams(Capsule->GetCollisionResponseToChannels())))
            return false;
        Previous = Next;
    }
    return true;
}
bool SumooArenaSafety::CanTravel(const ACharacter& Fighter, const FVector& Direction, float TravelCm,
                                  float EndSpeed, float LookAheadSeconds, float Margin, const ACharacter* Opponent)
{
    const auto* Movement = Fighter.GetCharacterMovement();
    if (!Movement || !Movement->IsMovingOnGround() || !Fighter.GetCharacterMovement()->CurrentFloor.HitResult.GetComponent())
        return false;
    const FVector Origin = Fighter.GetActorLocation();
    const FVector Heading = Direction.GetSafeNormal2D();
    const FVector Velocity = Fighter.GetVelocity() * FVector(1., 1., 0.);
    const float Brake = Movement->GetMaxBrakingDeceleration();
    if ((TravelCm > 0.f && Heading.IsNearlyZero()) || Brake <= 0.f)
        return false;
    const float Delay = FMath::Max(0.f, LookAheadSeconds);
    const FVector Drift = Velocity * (Delay + Velocity.Size() / (2. * Brake));
    const FVector End = Heading * (FMath::Max(0.f, TravelCm) + FMath::Max(0.f, EndSpeed) * Delay
        + FMath::Square(FMath::Max(0.f, EndSpeed)) / (2.f * Brake));
    // Test the intended path and a conservative turn with momentum carried into the new heading.
    return ClearSegment(Fighter, Origin, Origin + End, Margin, Opponent)
        && (Drift.IsNearlyZero() || (ClearSegment(Fighter, Origin, Origin + Drift, Margin, Opponent)
            && ClearSegment(Fighter, Origin + Drift, Origin + Drift + End, Margin, Opponent)));
}

bool SumooArenaSafety::CanDodge(const ACharacter& Fighter, const FVector& Direction, float Strength, float Duration, float Margin)
{
    if (Strength <= 0.f || Duration <= 0.f || Direction.GetSafeNormal2D().IsNearlyZero())
        return false;
    // The montage launches once with XY override. While coasting the pawn brakes;
    // the cooldown is not a period of powered travel. The 1500 cm/s mapped launch
    // stopped within 576 cm (562.5 cm from v²/2a at 2000 cm/s²). Reserve two
    // simulation steps for the launch-to-ground transition and discrete braking.
    // Obstacles include the opponent. A planned evasion cannot rely on passing through them.
    const auto* Movement = Fighter.GetCharacterMovement();
    if (!Movement || !Fighter.GetWorld()) return false;
    const float Step = FMath::Max(Movement->MaxSimulationTimeStep, Fighter.GetWorld()->GetDeltaSeconds());
    return CanTravel(Fighter, Direction, Strength * FMath::Min(Duration, 2.f * Step), Strength, 0.f, Margin);
}

bool SumooArenaSafety::PrimeDodgeDirection(ACharacter& Fighter, const FVector& Direction)
{
    const FVector Heading = Direction.GetSafeNormal2D();
    if (Heading.IsNearlyZero() || Fighter.IsMoveInputIgnored())
        return false;
    // Replace the previous approach intent. Consume via the regular pawn input path so
    // GetDodgeDirection sees this heading immediately, independent of tick order.
    Fighter.ConsumeMovementInputVector();
    Fighter.AddMovementInput(Heading);
    return FVector::DotProduct(Fighter.ConsumeMovementInputVector().GetSafeNormal2D(), Heading) > .999;
}

bool SumooArenaSafety::GetRecoveryDirection(const ACharacter& Fighter, float ProbeCm, FVector& OutDirection)
{
    OutDirection = FVector::ZeroVector;
    auto* Base = Fighter.GetCharacterMovement()->CurrentFloor.HitResult.GetComponent();
    if (!Base || !Fighter.GetCharacterMovement()->IsMovingOnGround())
        return false;
    const FVector Start = Fighter.GetActorLocation();
    const FVector Inward = (Base->Bounds.Origin - Start).GetSafeNormal2D();
    if (Inward.IsNearlyZero() || HasSupport(Fighter, Start - Inward * ProbeCm))
        return false;
    for (const double Angle : {0., 35., -35., 65., -65.})
    {
        const FVector Direction = Inward.RotateAngleAxis(Angle, FVector::UpVector);
        if (CanTravel(Fighter, Direction, ProbeCm, 0.f, 0.f))
        {
            OutDirection = Direction;
            return true;
        }
    }
    return false;
}



