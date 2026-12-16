#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class ACharacter;

struct FSumooCandidate
{
    ACharacter* Fighter = nullptr;
    float Distance = 0;
    bool bClearLane = true;
    bool bThreatening = false;
};

// Only observed, eligible opponents are supplied on each update.
struct FSumooTargetMemory
{
    TMap<TWeakObjectPtr<ACharacter>, double> LastThreat;
    TWeakObjectPtr<ACharacter> Challenger;
    double ChallengeSince = 0, LastSample = -1, AcquiredAt = -1;
    ACharacter* Select(TConstArrayView<FSumooCandidate> Candidates, ACharacter* Current,
                       double Now, float LockSeconds, FString& Reason);
};
