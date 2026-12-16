#include "SumooTacticalBrain.h"
#include "SumooArenaSafety.h"

#include "DrawDebugHelpers.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameModeBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
bool Flag(const UObject* Object, FName Name)
{
    const FBoolProperty* Field = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr;
    return Field && Field->GetPropertyValue_InContainer(Object);
}

UObject* Combat(const ACharacter& Pawn)
{
    const FObjectPropertyBase* Field = FindFProperty<FObjectPropertyBase>(Pawn.GetClass(), TEXT("BPC_Combat"));
    return Field ? Field->GetObjectPropertyValue_InContainer(&Pawn) : nullptr;
}

// Blueprint functions may have named out parameters instead of a native return value.
bool Query(UObject& Pawn, FName FunctionName, FName Result, FName Action = NAME_None, FName InputName = TEXT("Action"))
{
    UFunction* Function = Pawn.FindFunction(FunctionName);
    if (!Function) return false;
    FBoolProperty* Output = FindFProperty<FBoolProperty>(Function, Result);
    if (!Output || !Output->HasAnyPropertyFlags(CPF_OutParm | CPF_ReturnParm)) return false;
    FStructOnScope Params(Function);
    if (!Action.IsNone())
    {
        FNameProperty* Input = FindFProperty<FNameProperty>(Function, InputName);
        if (!Input) return false;
        Input->SetPropertyValue_InContainer(Params.GetStructMemory(), Action);
    }
    Pawn.ProcessEvent(Function, Params.GetStructMemory());
    return Output->GetPropertyValue_InContainer(Params.GetStructMemory());
}

bool IsThreateningAirHeavy(ACharacter& Pawn, ACharacter& Opponent);
bool ValidOpponent(ACharacter& Pawn, ACharacter* Target);
bool VisibleThreatTo(ACharacter& Pawn, ACharacter& Other);
    
bool Available(ACharacter& Pawn)
{
    UObject* Actions = Combat(Pawn);
    return Actions && Pawn.GetCharacterMovement()->IsMovingOnGround()
        && Query(Pawn, TEXT("CanAcceptBufferedInput"), TEXT("Accepted"))
        && Query(Pawn, TEXT("CanMoveNow"), TEXT("CanMoveNow"))
        && !Flag(Actions,TEXT("IsAttacking")) && !Flag(Actions,TEXT("IsBlocking"))
        && !Flag(Actions,TEXT("IsRushing")) && !Flag(Actions,TEXT("IsRushInputHeld"));
}
}

USumooTacticalBrain::USumooTacticalBrain()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    AggressivePreferences.Aggression = 1.32f;
    AggressivePreferences.Light = 1.4f;
    AggressivePreferences.Heavy = 1.5f;
    AggressivePreferences.Rush = 1.8f;
    AggressivePreferences.Special = .4f;
    AggressivePreferences.Observe = .45f;
    AggressivePreferences.Defense = .72f;
    AggressivePreferences.Counter = .78f;

    PatientPreferences.Aggression = .48f;
    PatientPreferences.Heavy = .7f;
    PatientPreferences.Rush = .55f;
    PatientPreferences.Special = .65f;
    PatientPreferences.Observe = 5.f;
    PatientPreferences.Range = 1.45f;
    PatientPreferences.Defense = 1.48f;
    PatientPreferences.Block = 2.75f;
    PatientPreferences.Dodge = .55f;
    PatientPreferences.Counter = 1.72f;

    SpacerPreferences.Aggression = .85f;
    SpacerPreferences.Light = .65f;
    SpacerPreferences.Heavy = .50f;
    SpacerPreferences.Rush = .55f;
    SpacerPreferences.Special = 3.f;
    SpacerPreferences.Observe = 2.f;
    SpacerPreferences.Range = 1.65f;
    SpacerPreferences.bCircleClose = true;
    SpacerPreferences.Defense = 1.20f;
    SpacerPreferences.Block = .5f;
    SpacerPreferences.Dodge = 4.f;
}

namespace
{
ESumooPersonality SlotPersonality(const AActor* Owner)
{
    const AGameModeBase* Mode = Owner && Owner->GetWorld() ? Owner->GetWorld()->GetAuthGameMode() : nullptr;
    const auto* Participants = Mode ? FindFProperty<FArrayProperty>(Mode->GetClass(),TEXT("MatchParticipants")) : nullptr;
    const auto* Object = Participants ? CastField<FObjectPropertyBase>(Participants->Inner) : nullptr;
    if (!Object) return ESumooPersonality::Neutral;
    FScriptArrayHelper Entries(Participants,Participants->ContainerPtrToValuePtr<void>(Mode));
    int32 CPU = 0;
    constexpr ESumooPersonality Order[] = {ESumooPersonality::Aggressive, ESumooPersonality::PatientCounterfighter,
        ESumooPersonality::MobileSpacer};
    for (int32 I = 0; I < Entries.Num(); ++I)
    {
        const APawn* Fighter = Cast<APawn>(Object->GetObjectPropertyValue(Entries.GetRawPtr(I)));
        if (!Fighter || Fighter->IsPlayerControlled() || !Fighter->FindComponentByClass<USumooTacticalBrain>()) continue;
        if (Fighter == Owner) return Order[CPU % UE_ARRAY_COUNT(Order)];
        ++CPU;
    }
    return ESumooPersonality::Neutral;
}
}

bool USumooTacticalBrain::ConfigureTactics(FName PersonalityName, FName DifficultyName)
{
    const int64 Profile = StaticEnum<ESumooPersonality>()->GetValueByNameString(PersonalityName.ToString());
    const int64 Level = StaticEnum<ESumooDifficulty>()->GetValueByNameString(DifficultyName.ToString());
    if (Profile < 0 || Profile > int64(ESumooPersonality::MobileSpacer) ||
        Level < 0 || Level > int64(ESumooDifficulty::Expert)) return false;
    Personality = static_cast<ESumooPersonality>(Profile);
    Difficulty = static_cast<ESumooDifficulty>(Level);
    RefreshPreferences();
    ReassessRangeAt = 0;
    return true;
}

void USumooTacticalBrain::RefreshPreferences()
{
    EffectivePersonality = Personality == ESumooPersonality::Auto ? SlotPersonality(GetOwner()) : Personality;
    static const FSumooPersonalityPreferences Neutral;
    const FSumooPersonalityPreferences* Choices = &Neutral;
    switch (EffectivePersonality)
    {
    case ESumooPersonality::Aggressive: Choices = &AggressivePreferences; break;
    case ESumooPersonality::PatientCounterfighter: Choices = &PatientPreferences; break;
    case ESumooPersonality::MobileSpacer: Choices = &SpacerPreferences; break;
    default: break;
    }
    const bool Novice = Difficulty == ESumooDifficulty::Novice;
    const bool Expert = Difficulty == ESumooDifficulty::Expert;
    LightPreference = Choices->Light;
    HeavyPreference = Choices->Heavy;
    RushPreference = Choices->Rush;
    RangePreference = Choices->Range;
    bPreferCircle = Choices->bCircleClose;
    ObservePreference = Choices->Observe;
    EffectiveSpecialWeight = SpecialWeight * Choices->Special;
    EffectiveAggression = FMath::Clamp(Aggression * Choices->Aggression,0.f,1.f);
    EffectiveDefensiveTendency = FMath::Clamp(DefensiveTendency * Choices->Defense,0.f,1.f);
    EffectiveBlockWeight = BlockWeight * Choices->Block;
    EffectiveDodgeWeight = DodgeWeight * Choices->Dodge;
    EffectiveCounterChance = FMath::Clamp(CounterChance * Choices->Counter,0.f,1.f);
    EffectiveReactionDelay = FMath::Max(.18f,ReactionDelay * (Novice ? 1.6f : (Expert ? .68f : 1.f)));
    EffectiveReactionJitter = FMath::Max(0.f,ReactionJitter) * (Novice ? 1.5f : (Expert ? .70f : 1.f));
    EffectiveJudgmentError = Novice ? 30.f : (Expert ? 4.f : (EffectivePersonality == ESumooPersonality::Neutral ? 0.f : 10.f));
    DecisionReliability = Novice ? .72f : (Expert ? .98f : (Choices == &Neutral ? 1.f : .90f));
}

void USumooTacticalBrain::BeginPlay()
{
    Super::BeginPlay();
    RefreshPreferences();
    ResetDecisionSeed(RandomSeed);
}

void USumooTacticalBrain::ResetDecisionSeed(int32 Seed)
{
    RandomSeed = LastSeed = Seed;
    Random.Initialize(Seed ? Seed : GetOwner()->GetUniqueID());
    Move = FVector::ZeroVector;
    LastPosition = GetOwner()->GetActorLocation();
    CurrentTarget = nullptr;
    TargetMemory = {};
    bNeedsReplacement = false;
    VisibleAttackers = VoluntaryTargetSwitches = 0;
    LastTargetSwitchTime = -1;
    NextTargetValidityCheck = 0;
    TargetReason = TEXT("Awaiting first sighting");
    ReassessRangeAt = 0;
    RangeEstimateOffset = 0;
    NextDecision = SidestepUntil = BlockedSeconds = RecoveryUntil = SpacingUntil = 0;
    LastAcceptedAction = PreviousAction = NAME_None;
    bHoldingRange = bComboConsidered = false;
    ForgetCue();
    Side = Random.RandRange(0,1) ? 1.f : -1.f;
}

void USumooTacticalBrain::Choose(FName NewState, FName Action, const TCHAR* Why, FVector Direction)
{
    const auto Spacing = [](FName Value)
    {
        return Value == TEXT("Approach") || Value == TEXT("Adjust") || Value == TEXT("Observe");
    };
    if (Spacing(NewState) && (Action != ChosenAction || NewState != State))
    {
        const double Now = GetWorld()->GetTimeSeconds();
        // Losing a target, a physical obstruction or a safety veto interrupts a stance immediately.
        const bool Interrupt = !CurrentTarget || Action == TEXT("Brake") || Action == TEXT("Sidestep");
        if (!Interrupt && Spacing(State) && Now < SpacingUntil) return;
        SpacingUntil = Now + .30;
    }
    State = NewState;
    ChosenAction = Action;
    Reason = Why;
    Move = Direction;
}

void USumooTacticalBrain::TickComponent(float Delta, ELevelTick Tick, FActorComponentTickFunction* Function)
{
    Super::TickComponent(Delta, Tick, Function);
    ACharacter* Pawn = Cast<ACharacter>(GetOwner());
    if (!Pawn || !Pawn->HasAuthority() || !Pawn->GetController() || Pawn->IsPlayerControlled()) return;
    if (!Pawn->IsActorTickEnabled())
    {
        if (GuardStarted >= 0) ReleaseGuard(*Pawn,TEXT("Pawn tick isolated"));
        ForgetCue();
        Choose(TEXT("Locked"), TEXT("Wait"), TEXT("Pawn tick isolated"));
        NextDecision = 0;
        return;
    }
    if (LastSeed != RandomSeed) ResetDecisionSeed(RandomSeed);
    const double Now = GetWorld()->GetTimeSeconds();
    if ((CurrentTarget || bNeedsReplacement) && Now >= NextTargetValidityCheck)
    {
        NextTargetValidityCheck = Now + .15;
        const bool Eligible = Query(*Pawn,TEXT("CanAcceptBufferedInput"),TEXT("Accepted"));
        if (CurrentTarget)
        {
            bool Valid = Eligible && ValidOpponent(*Pawn,CurrentTarget) && CurrentTarget->GetController();
            if (Valid)
            {
                const FVector Here = Pawn->GetActorLocation();
                const FVector There = CurrentTarget->GetActorLocation();
                Valid = FMath::Abs(There.Z - Here.Z) <= 220.f &&
                    (!Pawn->GetCharacterMovement()->IsMovingOnGround() ||
                     SumooArenaSafety::HasSupport(*Pawn,FVector(There.X, There.Y, Here.Z)));
            }
            if (!Valid)
            {
                if (GuardStarted >= 0) ReleaseGuard(*Pawn,TEXT("Guarded opponent unavailable"));
                TargetMemory.LastThreat.Remove(TWeakObjectPtr<ACharacter>(CurrentTarget.Get()));
                TargetMemory.Challenger.Reset();
                CurrentTarget = nullptr;
                VisibleAttackers = 0;
                bNeedsReplacement = Eligible;
                TargetReason = TEXT("Released ineligible or unreachable opponent");
            }
        }
        if (!Eligible) bNeedsReplacement = false;
        // Acquiring a new focus must not steer a committed action or start another one.
        if (bNeedsReplacement && !CurrentTarget && Pawn->GetCharacterMovement()->IsMovingOnGround())
            RefreshTarget(*Pawn,Now);
    }
    if (GuardStarted >= 0)
    {
        UObject* Actions = Combat(*Pawn);
        if (!Flag(Actions,TEXT("IsBlocking")) || !Query(*Pawn,TEXT("CanAcceptBufferedInput"),TEXT("Accepted")) ||
            Flag(Pawn,TEXT("IsStunned")) || !Pawn->GetCharacterMovement()->IsMovingOnGround() || !IsValid(CurrentTarget))
            ReleaseGuard(*Pawn,TEXT("Guard interrupted"));
        else if (Now < NextDecision) return;
        else
        {
            ++Decisions;
            NextDecision = Now + FMath::Clamp(DecisionInterval,.05f,.30f);
            FVector Inward;
            if (SumooArenaSafety::GetRecoveryDirection(*Pawn,65.f,Inward))
                ReleaseGuard(*Pawn,TEXT("Unsafe footing"));
            else if (ReactToOpponent(*Pawn,*CurrentTarget,Now)) return;
        }
    }
    UpdateCommitted(*Pawn, Now);
    if (!Available(*Pawn))
    {
        Choose(TEXT("Locked"), TEXT("Wait"), TEXT("Round, airborne, stun or action gate"));
        if (!Flag(Pawn,TEXT("IsDodging"))) ForgetCue();
        BlockedSeconds = 0;
        NextDecision = 0;
        LastPosition = Pawn->GetActorLocation();
        return;
    }
    if (Now >= NextDecision)
    {
        ++Decisions;
        if (!Move.IsNearlyZero() && FVector::Dist2D(LastPosition, Pawn->GetActorLocation()) < 2.f)
            BlockedSeconds += FMath::Max(.05f, DecisionInterval);
        else
            BlockedSeconds = 0;
        NextDecision = 0;
        LastPosition = Pawn->GetActorLocation();
        NextDecision = Now + FMath::Max(.05f, DecisionInterval);
        Decide(*Pawn, Now);
        if (bDrawDebug)
            DrawDebugString(GetWorld(), Pawn->GetActorLocation()+FVector(0,0,120),
                FString::Printf(TEXT("%s %s / %s\n%s"), *GetNameSafe(CurrentTarget.Get()), *State.ToString(),
                    *ChosenAction.ToString(), *Reason), nullptr, FColor::Yellow, FMath::Max(.05f, DecisionInterval));
    }
    if (!Move.IsNearlyZero())
    {
        const float Speed = Pawn->GetCharacterMovement()->GetMaxSpeed() * Move.Size();
        if (SumooArenaSafety::CanTravel(*Pawn, Move.GetSafeNormal2D(), Speed * Delta, Speed, Delta, 0.f, CurrentTarget))
            Pawn->AddMovementInput(Move.GetSafeNormal2D(), Move.Size());
        else
        {
            ++UnsafeRoutes;
            Choose(TEXT("Recover"), TEXT("Brake"), TEXT("Next movement step lost safe ground"));
        }
    }
}

bool USumooTacticalBrain::RefreshTarget(ACharacter& Pawn, double Now)
{
    const FVector Here = Pawn.GetActorLocation();
    TArray<FSumooCandidate, TInlineAllocator<4>> Candidates;
    VisibleAttackers = 0;
    for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
    {
        ACharacter* Other = *It;
        if (!Other->GetController() || !ValidOpponent(Pawn,Other)) continue;
        const FVector There = Other->GetActorLocation();
        if ((FMath::Abs(There.Z - Here.Z) > 75.f && !IsThreateningAirHeavy(Pawn,*Other)) ||
            !SumooArenaSafety::HasSupport(Pawn, FVector(There.X, There.Y, Here.Z))) continue;
        const bool Threat = VisibleThreatTo(Pawn,*Other);
        VisibleAttackers += Threat ? 1 : 0;
        Candidates.Add({Other,float(FVector::Dist2D(Here,There)),true,Threat});
    }
    if (Candidates.Num() > 1)
    {
        const UCapsuleComponent* Capsule = Pawn.GetCapsuleComponent();
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(),Capsule->GetScaledCapsuleHalfHeight());
        for (auto& Candidate : Candidates)
        {
            FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SumooTargetLane),false,&Pawn);
            QueryParams.AddIgnoredActor(Candidate.Fighter);
            const FVector To = Candidate.Fighter->GetActorLocation();
            Candidate.bClearLane = !GetWorld()->SweepTestByChannel(Here,FVector(To.X,To.Y,Here.Z),FQuat::Identity,
                Capsule->GetCollisionObjectType(),Shape,QueryParams,FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()));
        }
    }
    const bool HadEligibleTarget = Candidates.ContainsByPredicate([&](const FSumooCandidate& C){ return C.Fighter == CurrentTarget; });
    ACharacter* Best = TargetMemory.Select(Candidates,CurrentTarget,Now,TargetSwitchCooldown,TargetReason);
    if (Best && Best != CurrentTarget)
    {
        if (HadEligibleTarget) ++VoluntaryTargetSwitches;
        LastTargetSwitchTime = Now;
    }
    const bool Acquired = CurrentTarget != Best;
    if (Acquired) { if (CueSource.Get() != Best) ForgetCue(); SpacingUntil = 0; bHoldingRange = false; }
    CurrentTarget = Best;
    if (Best) bNeedsReplacement = false;
    return Acquired;
}

void USumooTacticalBrain::Decide(ACharacter& Pawn, double Now)
{
    RefreshPreferences();
    if (Now >= ReassessRangeAt)
    {
        RangeEstimateOffset = EffectiveJudgmentError > 0.f ? Random.FRandRange(0.f,EffectiveJudgmentError) : 0.f;
        ReassessRangeAt = Now + .60;
    }
    using namespace SumooArenaSafety;
    const FVector Here = Pawn.GetActorLocation();
    const float Interval = FMath::Max(.05f, DecisionInterval);
    const float MaxSpeed = Pawn.GetCharacterMovement()->GetMaxSpeed();
    const auto SafeStep = [&](FVector Direction, float Scale)
    {
        return CanTravel(Pawn, Direction, MaxSpeed * Scale * Interval, MaxSpeed * Scale, Interval, 0.f, CurrentTarget);
    };
    FVector Inward;
    if (GetRecoveryDirection(Pawn, 65.f, Inward))
    {
        Choose(TEXT("Recover"), TEXT("Inward"), TEXT("Capsule or braking envelope near boundary"), Inward * .45f);
        return;
    }
    if (!HasSupport(Pawn, Here, 12.f))
    {
        Choose(TEXT("Recover"), TEXT("Brake"), TEXT("No supported inward route"));
        return;
    }

    const bool Acquired = RefreshTarget(Pawn,Now);
    ACharacter* Best = CurrentTarget;
    if (!Best)
    {
        ForgetCue();
        Choose(TEXT("Observe"), TEXT("Wait"), TEXT("No visible fighter on reachable ground"));
        return;
    }
    const FVector To = Best->GetActorLocation() - Here;
    const FVector Forward = To.GetSafeNormal2D();
    const float Range = To.Size2D();
    const FRotator Facing = FMath::RInterpConstantTo(Pawn.GetActorRotation(), Forward.Rotation(), Interval, 240.f);
    if (ReactToOpponent(Pawn, *Best, Now)) return;
    if (To.Z > 75.f)
    {
        Choose(TEXT("Observe"),TEXT("Wait"),TEXT("Airborne strike outside grounded engagement band"));
        return;
    }
    Pawn.SetActorRotation(FRotator(0, Facing.Yaw, 0));
    // Close some of the initial gap before settling into a ranged exchange.
    if (Range > 500.f && (Acquired || (State == TEXT("Approach") && Now < SpacingUntil)) && SafeStep(Forward, .8f))
    {
        Choose(TEXT("Approach"), TEXT("Advance"), TEXT("Closing on a newly sighted distant fighter"), Forward * .8f);
        if (Acquired) SpacingUntil = Now + .55;
        return;
    }
    if (TryOffense(Pawn, *Best, Now)) return;
    if (BlockedSeconds >= .65f)
    {
        Side = -Side;
        SidestepUntil = Now + .65;
        BlockedSeconds = 0;
    }
    const float Scale = Range > PreferredRange * 3.f ? .9f : .5f;
    if (Now >= SidestepUntil && SafeStep(Forward, Scale))
    {
        Choose(TEXT("Approach"), TEXT("Advance"), TEXT("Clear ground toward engagement range"), Forward * Scale);
        return;
    }
    ++UnsafeRoutes;
    const FVector Lateral = FVector::CrossProduct(FVector::UpVector, Forward) * Side;
    for (const float Sign : {1.f,-1.f})
    {
        if (SafeStep(Lateral * Sign, .4f))
        {
            Choose(TEXT("Adjust"), TEXT("Sidestep"), TEXT("Direct approach obstructed or stalled"), Lateral * Sign * .4f);
            return;
        }
    }
    Choose(TEXT("Adjust"), TEXT("Brake"), TEXT("No safe approach or lateral route"));
}


bool USumooTacticalBrain::IsRouteSafe(FVector Direction, float TravelCm, float EndSpeed, float LookAheadSeconds) const
{
    const ACharacter* Pawn = Cast<ACharacter>(GetOwner());
    return Pawn && SumooArenaSafety::CanTravel(*Pawn, Direction, TravelCm, EndSpeed, LookAheadSeconds);
}


namespace
{
// Standing center-to-center reach with the current Barb capsule; tune from contact sweeps.
constexpr float LightReach = 225.f;
constexpr float HeavyReach = 250.f;
constexpr float ProjectileSpeed = 3000.f; // DT_AttackData / Special_01


FName Row(const UObject& Object, FName Name)
{
    const FNameProperty* Field = FindFProperty<FNameProperty>(Object.GetClass(), Name);
    return Field ? Field->GetPropertyValue_InContainer(&Object) : NAME_None;
}

float Number(const UObject& Object, FName Name)
{
    const auto* Field = FindFProperty<FNumericProperty>(Object.GetClass(), Name);
    return Field && Field->IsFloatingPoint() ? Field->GetFloatingPointPropertyValue(Field->ContainerPtrToValuePtr<void>(&Object)) : 0.f;
}

bool CanPay(UObject& Actions, FName AttackRow)
{
    return !AttackRow.IsNone() && Query(Actions, TEXT("CanStartAttack"), TEXT("CanStartAttack"), AttackRow, TEXT("AttackName"));
}

void Signal(UObject& Object, FName Name)
{
    if (UFunction* Function = Object.FindFunction(Name); Function && Function->ParmsSize == 0)
        Object.ProcessEvent(Function, nullptr);
}

bool ClearShot(ACharacter& Pawn, ACharacter& Target, const FVector& End)
{
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SumooAttackLane), false, &Pawn);
    Params.AddIgnoredActor(&Target);
    const FVector Start = Pawn.GetMesh()->GetSocketLocation(TEXT("Pelvis"));
    return !Pawn.GetWorld()->LineTraceTestByChannel(Start, End, ECC_Visibility, Params)
        && !Pawn.GetWorld()->LineTraceTestByChannel(Start, End, ECC_Pawn, Params);
}

bool IsThreateningAirHeavy(ACharacter& Pawn, ACharacter& Opponent)
{
    const FVector To = Opponent.GetActorLocation() - Pawn.GetActorLocation();
    UObject* Actions = Combat(Opponent);
    return To.Z > 75.f && To.Z <= 205.f && To.Size2D() <= 200.f &&
        Flag(Actions,TEXT("IsAttacking")) && Row(*Actions,TEXT("CurrentAttackRowName")) == TEXT("AirHeavy_39") &&
        FVector::DotProduct(Pawn.GetActorForwardVector(),To.GetSafeNormal2D()) > .15f &&
        FVector::DotProduct(Opponent.GetActorForwardVector(),-To.GetSafeNormal2D()) > .62f &&
        ClearShot(Pawn,Opponent,Opponent.GetActorLocation());
}

bool ValidOpponent(ACharacter& Pawn, ACharacter* Target)
{
    return IsValid(Target) && Target != &Pawn && Target->GetActorEnableCollision() && !Target->IsHidden()
        && Combat(*Target) && Query(*Target, TEXT("CanAcceptBufferedInput"), TEXT("Accepted"))
        && Pawn.GetController()->LineOfSightTo(Target);
}
}

void USumooTacticalBrain::Accept(FName Action)
{
    ++AcceptedAttacks;
    PreviousAction = LastAcceptedAction;
    LastAcceptedAction = Action;
    bWasCommitted = true;
    CommittedOpponent = CurrentTarget.Get();
    Choose(TEXT("Opening"), Action, TEXT("Predicted contact and shared combat gate accepted"));
}

void USumooTacticalBrain::UpdateCommitted(ACharacter& Pawn, double Now)
{
    UObject* Actions = Combat(Pawn);
    if (!Actions) return;
    const bool Attacking = Flag(Actions, TEXT("IsAttacking"));
    if (bOwnAim)
    {
        if (auto* Camera = Pawn.FindComponentByClass<UCameraComponent>())
        {
            if (Attacking)
                Camera->SetWorldRotation((AimPoint - Camera->GetComponentLocation()).Rotation());
            else
                Camera->SetRelativeRotation(SavedCameraRotation);
        }
        if (!Attacking)
        {
            Signal(Pawn, TEXT("ExitAimMode"));
            bOwnAim = false;
        }
    }
    ACharacter* Original = CommittedOpponent.Get();
    if (RushStart >= 0)
    {
        const float Speed = Number(*Actions,TEXT("RushBurst"));
        const float Interval = Number(*Actions,TEXT("RushTickInterval"));
        const bool WindingUp = !Flag(Actions,TEXT("IsRushing"));
        const bool UnsafeWindup = WindingUp && !SumooArenaSafety::CanTravel(Pawn,Pawn.GetActorForwardVector(),
            4.f*Speed*Interval,Speed,.035f,0,Original);
        if (!Attacking || Now-RushStart > 2.5 || UnsafeWindup || (Original != CurrentTarget || !ValidOpponent(Pawn, Original)))
        {
            Signal(*Actions, TEXT("EndRush"));
            RushStart = BurstStart = -1;
        }
        else if (Flag(Actions, TEXT("IsRushing")))
        {
            if (BurstStart < 0) BurstStart = Now;
            const float Tick = Number(*Actions, TEXT("RushTickInterval"));
            if (Now-BurstStart >= 3.f * Tick + .015)
            {
                Signal(*Actions, TEXT("EndRush"));
                RushStart = BurstStart = -1;
            }
        }
    }
    if (Attacking)
    {
        const FName ActiveRow = Row(*Actions,TEXT("CurrentAttackRowName"));
        const bool Window = Flag(Actions, TEXT("IsComboWindowOpen"));
        if (ActiveRow != ComboRow)
        {
            ComboRow = ActiveRow;
            bComboConsidered = Window;
        }
        if (!Window) bComboConsidered = false;
        if (Window && !bComboConsidered && !Flag(Actions,TEXT("HasQueuedAttack")) && Original == CurrentTarget && ValidOpponent(Pawn, Original) &&
            Query(Pawn, TEXT("CanAcceptBufferedInput"), TEXT("Accepted")))
        {
            bComboConsidered = true;
            const FVector Delta = Original->GetActorLocation() + Original->GetVelocity()*.14 - Pawn.GetActorLocation();

            const FName NextRow = ActiveRow == TEXT("Light_01") ? FName(TEXT("Light_02"))
                : ActiveRow == TEXT("Light_02") ? FName(TEXT("Light_03")) : NAME_None;
            if (Delta.Size2D() <= LightReach && FMath::Abs(Delta.Z) < 65 && FVector::DotProduct(Pawn.GetActorForwardVector(), Delta.GetSafeNormal2D()) > .84
                && CanPay(*Actions, NextRow) && ClearShot(Pawn,*Original,Original->GetActorLocation())
                && SumooArenaSafety::CanTravel(Pawn,Pawn.GetActorForwardVector(),35,0,.12f,0,Original)
                && Random.FRand() < EffectiveAggression)
            {
                ++AttackAttempts;
                if (Query(Pawn,TEXT("TryExecuteInputAction"),TEXT("Executed"),TEXT("Light"))) Accept(TEXT("Combo"));
            }
        }
        return;
    }
    if (bWasCommitted)
    {
        RecoveryUntil = Now + Random.FRandRange(.28f,.58f);
        bWasCommitted = bComboConsidered = false;
        ComboRow = NAME_None;
    }
    if (!Pawn.GetCharacterMovement()->IsFalling() || Now < RecoveryUntil || Now < NextDecision ||
        !Query(Pawn,TEXT("CanAcceptBufferedInput"),TEXT("Accepted")) || !Query(Pawn,TEXT("CanMoveNow"),TEXT("CanMoveNow"))
        || !CanPay(*Actions,TEXT("AirHeavy_39"))) return;

    for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
    {
        ACharacter* Other = *It;
        if (CurrentTarget && Other != CurrentTarget) continue;
        const FVector To = Other->GetActorLocation() - Pawn.GetActorLocation();
        if (To.Z > -35 || To.Z < -205 ||
            !ValidOpponent(Pawn, Other) || !SumooArenaSafety::CanFinishAirborne(Pawn,*Other) || !ClearShot(Pawn,*Other,Other->GetActorLocation())) continue;
        const FVector Predicted = To + (Other->GetVelocity() - Pawn.GetVelocity()) * .70;
        if (Predicted.Size2D() > 200.f || FVector::DotProduct(Pawn.GetActorForwardVector(),To.GetSafeNormal2D()) < .65) continue;
        NextDecision = Now + DecisionInterval;
        ++AttackAttempts;
        if (Query(Pawn,TEXT("TryExecuteInputAction"),TEXT("Executed"),TEXT("Heavy")))
        {
            if (!CurrentTarget)
            {
                CurrentTarget = Other;
                TargetMemory.AcquiredAt = LastTargetSwitchTime = Now;
                TargetMemory.Challenger.Reset();
                TargetReason = TEXT("Acquired visible opponent on safe landing route");
            }
            Accept(TEXT("AirHeavy"));
        }
        return;
    }
}

bool USumooTacticalBrain::TryOffense(ACharacter& Pawn, ACharacter& Target, double Now)
{
    UObject& Actions = *Combat(Pawn);
    const FVector Here = Pawn.GetActorLocation(), There = Target.GetActorLocation();
    const FVector To = There-Here;
    const float Range = To.Size2D();
    const FVector Forward = Pawn.GetActorForwardVector();
    const FVector TargetVelocity = Target.GetVelocity();
    const auto Fits = [&](float Reach, float Delay)
    {
        const FVector Predicted = To + TargetVelocity * Delay;
        return Range <= Reach && Predicted.Size2D() + RangeEstimateOffset <= Reach && FMath::Abs(Predicted.Z) < 70.f &&
            FVector::DotProduct(Forward,Predicted.GetSafeNormal2D()) > .85f;
    };
    const float Radius = Target.GetCapsuleComponent()->GetScaledCapsuleRadius();
    const float Enter = FMath::Clamp(PreferredRange * RangePreference, LightReach - Radius*.5f, LightReach);
    const float Exit = Enter + Radius*.32f;
    if (Range > Exit) bHoldingRange = false;
    if (Range <= Enter) bHoldingRange = true;

    if (Now < RecoveryUntil)
    {
        const FVector Away = -To.GetSafeNormal2D();
        if (Range < Enter && SumooArenaSafety::CanTravel(Pawn,Away,24,150,.12,0,&Target))
        {
            Choose(TEXT("Adjust"),TEXT("Separate"),TEXT("Creating space after exchange"),Away*.28f);
        }
        else Choose(TEXT("Observe"),TEXT("Wait"),TEXT("Brief exchange recovery"));
        return true;
    }
    struct FCandidate { FName Name; float Weight; };
    TArray<FCandidate, TInlineAllocator<4>> Choices;
    float WeightSum = 0;
    const auto Add = [&](FName Name, FName RowProperty, float Weight)
    {
        if (Name == LastAcceptedAction) Weight *= .23f;
        if (Name == PreviousAction) Weight *= .6f;
        Weight *= EffectiveAggression;
        if (Weight > 0 && CanPay(Actions, Row(Actions,RowProperty)))
        {
            Choices.Add({Name, Weight});
            WeightSum += Weight;
        }
    };
    if (ClearShot(Pawn,Target,There) && SumooArenaSafety::CanTravel(Pawn,Forward,35,0,.15f,0,&Target))
    {
        if (Fits(LightReach,.34f)) Add(TEXT("Light"),TEXT("DefaultLightAttack"),LightWeight * LightPreference);
        if (Fits(HeavyReach,1.05f) && !Flag(Combat(Target),TEXT("IsAttacking")))
            Add(TEXT("Heavy"),TEXT("DefaultHeavyAttack"),HeavyWeight * HeavyPreference);
    }
    const float Burst = Number(Actions,TEXT("RushBurst"));
    const float Tick = Number(Actions,TEXT("RushTickInterval"));
    const float BurstTravel = Burst * Tick;
    if (BurstTravel > 0 && Range > LightReach && Fits(3.f * BurstTravel + LightReach,.85f) &&
        SumooArenaSafety::CanTravel(Pawn,Forward,BurstTravel * 4,Burst,.035f,0,&Target))
        Add(TEXT("Rush"),TEXT("DefaultRushAttack"),RushWeight * RushPreference);

    const FVector Lead = There + TargetVelocity * (.25 + Range/ProjectileSpeed);
    auto* Camera = Pawn.FindComponentByClass<UCameraComponent>();
    if (Camera && Range > HeavyReach && Range <= ProjectileSpeed * .45f &&
        FVector::DotProduct(Forward,(Lead-Here).GetSafeNormal2D()) > .9f && ClearShot(Pawn,Target,Lead))
        Add(TEXT("Special"),TEXT("DefaultSpecialAttack"),EffectiveSpecialWeight);
    if (!Choices.IsEmpty() && DecisionReliability < 1.f && Random.FRand() > DecisionReliability)
    {
        Choose(TEXT("Observe"),TEXT("Wait"),TEXT("Hesitated at an available opening"));
        return true;
    }
    float Draw = Random.FRand() * (WeightSum + FMath::Max(0.f,ObserveWeight) * ObservePreference);
    for (const FCandidate& Choice : Choices)
    {
        Draw -= Choice.Weight;
        if (Draw > 0) continue;
        if (Choice.Name == TEXT("Special"))
        {
            AimPoint = Lead;
            SavedCameraRotation = Camera->GetRelativeRotation();
            Signal(Pawn,TEXT("EnterAimMode"));
            Pawn.GetController()->SetControlRotation(Forward.Rotation());
            Camera->SetWorldRotation((Lead-Camera->GetComponentLocation()).Rotation());
            bOwnAim = true;
        }
        ++AttackAttempts;
        if (Query(Pawn,TEXT("TryExecuteInputAction"),TEXT("Executed"),Choice.Name))
        {
            Accept(Choice.Name);
            if (Choice.Name == TEXT("Rush")) RushStart = Now;
            return true;
        }
        break;
    }
    if (bHoldingRange && Range <= Exit)
    {
        if (bPreferCircle && Range < Enter && Now >= SpacingUntil)
        {
            const FVector Circle = (FVector::CrossProduct(FVector::UpVector,To.GetSafeNormal2D()) * Side
                - To.GetSafeNormal2D() * .45).GetSafeNormal2D();
            if (SumooArenaSafety::CanTravel(Pawn,Circle,40,180,.16f,0.f,&Target))
            {
                Choose(TEXT("Adjust"),TEXT("Circle"),TEXT("Stepping around the opponent into preferred range"),Circle*.36f);
                return true;
            }
        }
        Choose(TEXT("Observe"),TEXT("Wait"),TEXT("Holding measured engagement band"));
        return true;
    }
    return false;
}









namespace
{
float Stamina(const ACharacter& Pawn)
{
    const auto* Field = FindFProperty<FObjectPropertyBase>(Pawn.GetClass(),TEXT("BPC_Resources"));
    const UObject* Resources = Field ? Field->GetObjectPropertyValue_InContainer(&Pawn) : nullptr;
    return Resources ? Number(*Resources,TEXT("CurrentStamina")) : 0.f;
}

// These are estimates of visible strike and follow-through from the measured contact windows.
// A fighter seeing the animation late starts its estimate late as well.
struct FThreatWindow
{
    float Reach;
    float FollowThrough;
    bool CanCounter;
};

FThreatWindow ObserveStrike(FName Attack, float Range)
{
    if (Attack == TEXT("Heavy_01")) return {250.f,1.32f,true};
    if (Attack == TEXT("Light_01") || Attack == TEXT("Light_02") || Attack == TEXT("Light_03"))
        return {225.f,.63f,true};
    if (Attack == TEXT("Rush_01")) return {850.f,2.1f,false};
    if (Attack == TEXT("Special_01")) return {1350.f,.4f + Range / ProjectileSpeed,false};
    if (Attack == TEXT("AirHeavy_39")) return {200.f,.8f,true};
    return {0.f,0.f,false};
}

bool VisibleThreatTo(ACharacter& Pawn, ACharacter& Other)
{
    // The candidate loop already checked sight. Read only a facing fighter's active strike.
    const FVector Toward = Other.GetActorLocation() - Pawn.GetActorLocation();
    const FVector Heading = Toward.GetSafeNormal2D();
    if (FVector::DotProduct(Pawn.GetActorForwardVector(),Heading) < -.15f ||
        FVector::DotProduct(Other.GetActorForwardVector(),-Heading) < .62f) return false;
    UObject* Actions = Combat(Other);
    if (!Flag(Actions,TEXT("IsAttacking"))) return false;
    const FName Attack = Row(*Actions,TEXT("CurrentAttackRowName"));
    const float Range = Toward.Size2D();
    return Range <= ObserveStrike(Attack,Range).Reach &&
        FMath::Abs(Toward.Z) <= (Attack == TEXT("AirHeavy_39") ? 205.f : 70.f) &&
        ClearShot(Pawn,Other,Other.GetActorLocation());
}
}

void USumooTacticalBrain::ForgetCue()
{
    CueSource.Reset();
    CueRow = NAME_None;
    CounterAfter = -1;
    bTriedDefense = bCounterConsidered = false;
}

void USumooTacticalBrain::ReleaseGuard(ACharacter& Pawn, const TCHAR* Why)
{
    if (GuardStarted < 0) return;
    if (UObject* Actions = Combat(Pawn)) Signal(*Actions,TEXT("StopBlock"));
    GuardStarted = -1;
    ++BlockReleases;
    Choose(TEXT("Threat"),TEXT("ReleaseBlock"),Why);
}

bool USumooTacticalBrain::TryEvade(ACharacter& Pawn, const FVector& Toward, double Now)
{
    if (EffectiveDodgeWeight <= 0 || !Query(Pawn,TEXT("CanStartDodge"),TEXT("CanStartDodge")) ||
        Stamina(Pawn) < DefenseStaminaReserve + Number(Pawn,TEXT("DodgeStaminaCost"))) return false;

    const float Speed = Number(Pawn,TEXT("DodgeStrength"));
    const float Hold = Number(Pawn,TEXT("DodgeCooldown"));
    const FVector Sideways = FVector::CrossProduct(FVector::UpVector,Toward) * Side;
    const FVector Directions[] = {Sideways,-Sideways,(Sideways-Toward).GetSafeNormal2D(),
        (-Sideways-Toward).GetSafeNormal2D(),-Toward};
    for (const FVector& Candidate : Directions)
    {
        if (!SumooArenaSafety::CanDodge(Pawn,Candidate,Speed,Hold))
        {
            ++UnsafeDodgeRoutes;
            continue;
        }
        if (!SumooArenaSafety::PrimeDodgeDirection(Pawn,Candidate)) return false;
        Signal(Pawn,TEXT("TryDodge"));
        if (!Flag(&Pawn,TEXT("IsDodging"))) return false;
        Side = -Side;
        ++DodgeStarts;
        LastDodgeDirection = Candidate;
        LastDefenseAction = TEXT("Dodge");
        LastDefenseTime = Now;
        Choose(TEXT("Threat"),TEXT("Dodge"),TEXT("Observed strike, safe escape and shared dodge gate"));
        return true;
    }
    return false;
}

bool USumooTacticalBrain::ReactToOpponent(ACharacter& Pawn, ACharacter& Target, double Now)
{
    const FVector Delta = Target.GetActorLocation() - Pawn.GetActorLocation();
    const float Range = Delta.Size2D();
    const FVector Toward = Delta.GetSafeNormal2D();
    const float Facing = FVector::DotProduct(Pawn.GetActorForwardVector(),Toward);
    const float EnemyFacing = FVector::DotProduct(Target.GetActorForwardVector(),-Toward);
    UObject* TheirActions = Combat(Target);
    const FName Attack = TheirActions ? Row(*TheirActions,TEXT("CurrentAttackRowName")) : NAME_None;
    const FThreatWindow Window = ObserveStrike(Attack,Range);
    // Sample an already-playing action on a visible fighter. No input queue, candidate attack or cooldown is inspected.
    const bool VisibleAction = ValidOpponent(Pawn,&Target) && Flag(TheirActions,TEXT("IsAttacking")) &&
        Window.Reach > 0 && FMath::Abs(Delta.Z) <= (Attack == TEXT("AirHeavy_39") ? 205.f : 70.f) &&
        Facing > .15f && ClearShot(Pawn,Target,Target.GetActorLocation());
    const bool Immediate = VisibleAction && Range <= Window.Reach &&
        EnemyFacing > (Attack == TEXT("Special_01") ? .92f : .62f);
    const bool Tracked = VisibleAction && CueSource.Get() == &Target && CueRow == Attack &&
        Range <= Window.Reach + 250.f;
    if (!Immediate)
    {
        ReleaseGuard(Pawn,TEXT("Strike ended or left the threat lane"));
        if (!Tracked) ForgetCue();
        if (!Tracked || Now-LastCueTime < Window.FollowThrough) return false;
    }
    if (CueSource.Get() != &Target || CueRow != Attack)
    {
        ForgetCue();
        CueSource = &Target;
        CueRow = Attack;
        LastCueTime = Now;
        RespondAfter = Now + EffectiveReactionDelay + Random.FRandRange(0.f,EffectiveReactionJitter);
    }
    const bool FollowThrough = Now - LastCueTime >= Window.FollowThrough;
    const float Reserve = FMath::Max(0.f,DefenseStaminaReserve);
    if (GuardStarted >= 0)
    {
        if (!FollowThrough && Facing > .50f && Stamina(Pawn) > Reserve && Now-GuardStarted < 1.6)
        {
            Choose(TEXT("Threat"),TEXT("Block"),TEXT("Holding against an observed frontal strike"));
            return true;
        }
        ReleaseGuard(Pawn,FollowThrough ? TEXT("Observed strike entered follow-through") : TEXT("Guard reserve or facing limit"));
    }
    if (FollowThrough)
    {
        if (!Window.CanCounter || bCounterConsidered || Range > LightReach || Facing < .85f || Now < RecoveryUntil) return false;
        if (CounterAfter < 0)
            CounterAfter = Now + EffectiveReactionDelay + Random.FRandRange(0.f,EffectiveReactionJitter);
        if (Now < CounterAfter)
        {
            Choose(TEXT("Observe"),TEXT("ReadRecovery"),TEXT("Evaluating a visible follow-through"));
            return true;
        }
        bCounterConsidered = true;
        const FVector Predicted = Delta + Target.GetVelocity() * .34;
        UObject* OwnActions = Combat(Pawn);
        if (Random.FRand() >= EffectiveCounterChance || !Available(Pawn) || Predicted.Size2D() + RangeEstimateOffset > LightReach || FMath::Abs(Predicted.Z) > 70.f ||
            !CanPay(*OwnActions,Row(*OwnActions,TEXT("DefaultLightAttack"))) ||
            !SumooArenaSafety::CanTravel(Pawn,Toward,35.f,0.f,.15f,0.f,&Target)) return false;
        ++AttackAttempts;
        if (!Query(Pawn,TEXT("TryExecuteInputAction"),TEXT("Executed"),TEXT("Light"))) return false;
        Accept(TEXT("Light"));
        ++CounterStarts;
        LastCounterTime = Now;
        LastDefenseAction = TEXT("Counter");
        Choose(TEXT("Opening"),TEXT("Counter"),TEXT("Delayed light against a visible follow-through"));
        return true;
    }
    if (Now < RespondAfter || bTriedDefense) return false;
    bTriedDefense = true;
    if (Random.FRand() >= EffectiveDefensiveTendency) return false;
    UObject* OwnActions = Combat(Pawn);
    const bool CanGuard = EffectiveBlockWeight > 0 && Facing > .5f &&
        Stamina(Pawn) > Reserve + Number(*OwnActions,TEXT("BlockStaminaDrainPerSecond")) * .25f;
    const bool EvadeFirst = !CanGuard || Random.FRand() * (EffectiveBlockWeight + FMath::Max(0.f,EffectiveDodgeWeight)) >= EffectiveBlockWeight;
    if (EvadeFirst && TryEvade(Pawn,Toward,Now)) return true;
    if (CanGuard)
    {
        Signal(*OwnActions,TEXT("StartBlock"));
        if (Flag(OwnActions,TEXT("IsBlocking")))
        {
            ++BlockStarts;
            GuardStarted = LastDefenseTime = Now;
            NextDecision = FMath::Min(NextDecision,Now + .30);
            LastDefenseAction = TEXT("Block");
            Choose(TEXT("Threat"),TEXT("Block"),TEXT("Observed frontal attack and sustainable guard"));
            return true;
        }
    }
    return !EvadeFirst && TryEvade(Pawn,Toward,Now);
}



