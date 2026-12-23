#pragma once

#include "CoreMinimal.h"

namespace NanamiResources
{
    // Fight tables use 20 Hz. Keep deadlines as integers and never count render ticks.
    constexpr int32 Hz = 20;
    inline int64 Frame(double Seconds)
    {
        return FMath::FloorToInt64(Seconds * Hz + UE_KINDA_SMALL_NUMBER);
    }

    struct FEntry
    {
        // 130820 first join, 100033 frame 0..3, 100089 at 0.25 s.
        // 180802 remaps 199960 and 511005 with ONE choice stored in note 18080201.
        // Ordinary type 0/3 grants roll independently (64800).
        int32 Single[5]{};
        int32 ThirdColor = 0;
        int32 TripleMagic = 0;
        int32 Next = 6;

        void Prepare(FRandomStream& Random)
        {
            for (int32& Color : Single) Color = Random.RandRange(1, 2);
            ThirdColor = Random.RandRange(1, 2);
            TripleMagic = Random.RandRange(199958, 199960);
            Next = 0;
        }

        int32 Resolve(int32 Magic, int32 Color, FRandomStream& Random) const
        {
            if (Magic == 199960 || Magic == 511005) return ThirdColor;
            return Color == 0 || Color == 3 ? Random.RandRange(1, 2) : Color;
        }

        void Advance(int64 Now, FRandomStream& Random, TFunctionRef<void(int32, int32)> Add)
        {
            while (Next < 5 && Now >= Next - 1)
            {
                const int32 Index = Next++;
                Add(Single[Index], 1);
            }
            if (Next == 5 && Now >= 5)
            {
                ++Next;
                Add(Resolve(TripleMagic, TripleMagic - 199957, Random), 3);
            }
        }
    };

    struct FHitChain
    {
        int64 Due = -1;
        int64 Last = -1;

        void Hit(int64 Now)
        {
            Last = Now;
            if (Due < 0) Due = Now + 30;
        }

        bool Advance(int64 Now)
        {
            if (Due < 0 || Now < Due) return false;
            // 1171, 1174: compare with the due frame even if a hitch traversed it.
            // 1213 clears the start note. 1168 re-arms on the next OnFrame.
            const bool bAward = Due - Last < Hz;
            Due = bAward ? Due + 1 + 30 : -1;
            if (Due >= 0 && Now >= Due) Due = -1; // no further hits in the skipped interval
            return bAward;
        }
    };

    struct FMatrixPing
    {
        int64 Ready = 0;
        int64 TripleEnd = 0;

        bool CanSpend(int64 Now) const { return Now < TripleEnd; }
        bool Trigger(int64 Now)
        {
            if (Now < Ready) return false;
            Ready = Now + 12 * Hz;       // 34179
            TripleEnd = Now + 10 * Hz;   // 100072
            return true;
        }
        void Refresh(int64 Now)
        {
            if (CanSpend(Now)) TripleEnd = Now + 10 * Hz; // 190833 cannot recreate a spent grant
        }
    };

    // 1015802: create 1308099=1, decrement it, then pay and clear the note.
    // Each of the two damage sections contributes at most 10 payments.
    constexpr int32 FuelUnits(int32 SkillFrame)
    {
        return FMath::Clamp((SkillFrame + 1) / 3, 0, 10);
    }

    inline int32 WeaponBall(int32 Red, int32 Blue, FRandomStream& Random)
    {
        // 64910 calls 64916 twice, reading both stocks again between grants.
        const int32 Difference = Red % 3 - Blue % 3;
        return Difference == 0 ? Random.RandRange(1, 2) : (Difference > 0 ? 1 : 2);
    }
}
