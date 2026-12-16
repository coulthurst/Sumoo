#include "SumooTargeting.h"
#include "GameFramework/Character.h"

ACharacter* FSumooTargetMemory::Select(TConstArrayView<FSumooCandidate> Candidates, ACharacter* Current,
                                        double Now, float LockSeconds, FString& Reason)
{
    if (Now - LastSample > .45) Challenger.Reset();
    LastSample = Now;
    for (auto It = LastThreat.CreateIterator(); It; ++It)
        if (!It.Key().IsValid() || Now - It.Value() > 1.25) It.RemoveCurrent();

    const FSumooCandidate* Best = nullptr;
    float BestScore = MAX_flt, CurrentScore = MAX_flt;
    for (const auto& Candidate : Candidates)
    {
        const TWeakObjectPtr<ACharacter> Key(Candidate.Fighter);
        if (Candidate.bThreatening) LastThreat.Add(Key, Now);
        const double* Previous = LastThreat.Find(Key);
        const float Memory = Previous ? FMath::Clamp(1.f - float(Now - *Previous) / 1.25f, 0.f, 1.f) : 0.f;
        const float Score = Candidate.Distance + (Candidate.bClearLane ? 0.f : 180.f)
            - (Candidate.bThreatening ? 240.f : 0.f) - 75.f * Memory;
        if (Candidate.Fighter == Current) CurrentScore = Score;
        if (Score < BestScore || (Score == BestScore && Candidate.Fighter == Current))
        {
            Best = &Candidate;
            BestScore = Score;
        }
    }
    if (!Best || CurrentScore == MAX_flt)
    {
        Challenger.Reset();
        AcquiredAt = Best ? Now : -1;
        Reason = Best ? TEXT("Acquired accessible visible fighter") : TEXT("No eligible visible fighter");
        return Best ? Best->Fighter : nullptr;
    }
    if (Best->Fighter == Current || BestScore + 65.f >= CurrentScore)
    {
        Challenger.Reset();
        Reason = TEXT("Current opponent remains competitive");
        return Current;
    }
    if (Challenger.Get() != Best->Fighter)
    {
        Challenger = Best->Fighter;
        ChallengeSince = Now;
    }
    if (Now - AcquiredAt < FMath::Max(1.f, LockSeconds) || Now - ChallengeSince < .30)
    {
        Reason = TEXT("Holding target while challenger advantage develops");
        return Current;
    }
    AcquiredAt = Now;
    Challenger.Reset();
    Reason = Best->bThreatening ? TEXT("Switched to sustained visible attack") : TEXT("Switched for sustained range or accessibility advantage");
    return Best->Fighter;
}
