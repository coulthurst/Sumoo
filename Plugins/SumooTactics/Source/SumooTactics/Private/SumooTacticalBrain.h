#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SumooTargeting.h"
#include "SumooTacticalBrain.generated.h"

class ACharacter;

UENUM(BlueprintType)
enum class ESumooPersonality : uint8
{
    Auto, Neutral, Aggressive, PatientCounterfighter, MobileSpacer
};

UENUM(BlueprintType)
enum class ESumooDifficulty : uint8
{
    Novice, Standard, Expert
};

// Multipliers apply to the existing decision settings only. Zero suppresses a choice.
USTRUCT(BlueprintType)
struct FSumooPersonalityPreferences
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offense", meta=(ClampMin="0")) float Aggression = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offense", meta=(ClampMin="0")) float Light = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offense", meta=(ClampMin="0")) float Heavy = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offense", meta=(ClampMin="0")) float Rush = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offense", meta=(ClampMin="0")) float Special = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spacing", meta=(ClampMin="0")) float Range = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spacing", meta=(ClampMin="0")) float Observe = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spacing") bool bCircleClose = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float Defense = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float Block = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float Dodge = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float Counter = 1.f;
};

UCLASS(ClassGroup=(Sumoo), meta=(BlueprintSpawnableComponent))
class USumooTacticalBrain : public UActorComponent
{
    GENERATED_BODY()
public:
    USumooTacticalBrain();
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") ESumooPersonality Personality = ESumooPersonality::Auto;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") ESumooDifficulty Difficulty = ESumooDifficulty::Standard;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Personalities") FSumooPersonalityPreferences AggressivePreferences;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Personalities") FSumooPersonalityPreferences PatientPreferences;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Personalities") FSumooPersonalityPreferences SpacerPreferences;
    UFUNCTION(BlueprintCallable, Category="Tactics") bool ConfigureTactics(FName PersonalityName, FName DifficultyName);
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") ESumooPersonality EffectivePersonality = ESumooPersonality::Neutral;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveReactionDelay = .32f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveJudgmentError = 0.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveAggression = .75f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveDodgeWeight = 1.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveBlockWeight = 3.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveSpecialWeight = 2.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") float EffectiveCounterChance = .55f;
    UFUNCTION(BlueprintCallable, Category="Tactics") void ResetDecisionSeed(int32 Seed);
    UFUNCTION(BlueprintPure, Category="Tactics") bool IsRouteSafe(FVector Direction, float TravelCm, float EndSpeed, float LookAheadSeconds) const;
    virtual void BeginPlay() override;
    virtual void TickComponent(float Delta, ELevelTick Tick, FActorComponentTickFunction* Function) override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics", meta=(ClampMin="0.05")) float DecisionInterval = 0.18f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics", meta=(ClampMin="0")) float ReactionDelay = 0.32f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") float PreferredRange = 140.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics", meta=(ClampMin="0", ClampMax="1")) float Aggression = 0.75f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics", meta=(ClampMin="0", ClampMax="1")) float DefensiveTendency = 0.65f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics", meta=(ClampMin="0")) float LightWeight = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") float HeavyWeight = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") float SpecialWeight = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") float RushWeight = 2.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") FName LastAcceptedAction;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics", meta=(ClampMin="0")) float ObserveWeight = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") int32 RandomSeed = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tactics") bool bDrawDebug = false;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") TObjectPtr<ACharacter> CurrentTarget;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Targeting", meta=(ClampMin="1")) float TargetSwitchCooldown = 1.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Targeting") int32 VoluntaryTargetSwitches = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Targeting") int32 VisibleAttackers = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Targeting") double LastTargetSwitchTime = -1;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Targeting") FString TargetReason;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") FName State;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") FName ChosenAction;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") FString Reason;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") int32 Decisions = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") int32 AttackAttempts = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") int32 AcceptedAttacks = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Tactics") int32 UnsafeRoutes = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float ReactionJitter = .16f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float BlockWeight = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float DodgeWeight = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0",ClampMax="1")) float CounterChance = .55f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0")) float DefenseStaminaReserve = 12.f;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") int32 BlockStarts = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") int32 BlockReleases = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") int32 DodgeStarts = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") int32 UnsafeDodgeRoutes = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") int32 CounterStarts = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") FName LastDefenseAction;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") FVector LastDodgeDirection;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") double LastCueTime = -1;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") double LastDefenseTime = -1;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Defense") double LastCounterTime = -1;
private:
    FSumooTargetMemory TargetMemory;
    TWeakObjectPtr<ACharacter> CommittedOpponent;
    bool bNeedsReplacement = false;
    bool RefreshTarget(ACharacter& Pawn, double Now);
    double NextTargetValidityCheck = 0;
    void RefreshPreferences();
    float EffectiveReactionJitter = .16f, EffectiveDefensiveTendency = .65f;
    float LightPreference = 1.f, HeavyPreference = 1.f, RushPreference = 1.f, ObservePreference = 1.f;
    float RangePreference = 1.f, DecisionReliability = 1.f, RangeEstimateOffset = 0.f;
    bool bPreferCircle = false;
    double ReassessRangeAt = 0;
    TWeakObjectPtr<ACharacter> CueSource;
    FName CueRow;
    double RespondAfter = 0, CounterAfter = -1, GuardStarted = -1;
    bool bTriedDefense = false, bCounterConsidered = false;
    void ForgetCue();
    void ReleaseGuard(ACharacter& Pawn, const TCHAR* Why);
    bool ReactToOpponent(ACharacter& Pawn, ACharacter& Target, double Now);
    bool TryEvade(ACharacter& Pawn, const FVector& Toward, double Now);
    FRandomStream Random;
    FVector Move = FVector::ZeroVector;
    FVector LastPosition = FVector::ZeroVector;
    double NextDecision = 0, SidestepUntil = 0;
    float BlockedSeconds = 0, Side = 1;
    int32 LastSeed = 0;
    FName PreviousAction, ComboRow;
    double RecoveryUntil = 0, SpacingUntil = 0, RushStart = -1, BurstStart = -1;
    bool bHoldingRange = false, bComboConsidered = false, bWasCommitted = false, bOwnAim = false;
    FRotator SavedCameraRotation;
    FVector AimPoint;
    void UpdateCommitted(ACharacter& Pawn, double Now);
    bool TryOffense(ACharacter& Pawn, ACharacter& Target, double Now);
    void Accept(FName Action);
    void Decide(ACharacter& Pawn, double Now);
    void Choose(FName NewState, FName Action, const TCHAR* Why, FVector Direction = FVector::ZeroVector);
};




