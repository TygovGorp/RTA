#include "Misc/AutomationTest.h"
#include "Spatialization/RTABinauralConvolver.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
    TArray<float> ReferenceConvolve(const TArray<float>& X, const TArray<float>& H)
    {
        TArray<float> Y;
        Y.SetNumZeroed(X.Num() + H.Num() - 1);
        for (int32 n = 0; n < X.Num(); ++n)
        {
            for (int32 m = 0; m < H.Num(); ++m)
            {
                Y[n + m] += X[n] * H[m];
            }
        }
        return Y;
    }
    
    TArray<float> RunInBlocks(FRTABinauralConvolver& Convolver, const TArray<float>& X, int32 BlockSize,
                              const TArray<float>& HrirL, const TArray<float>& HrirR)
    {
        TArray<float> Out;
        Out.SetNumZeroed(2 * X.Num());
        for (int32 Start = 0; Start < X.Num(); Start += BlockSize)
        {
            const int32 NumFrames = FMath::Min(BlockSize, X.Num() - Start);
            Convolver.Process(X.GetData() + Start, NumFrames, HrirL.GetData(), HrirR.GetData(),
                              Out.GetData() + 2 * Start);
        }
        return Out;
    }
}

// Test 1: an impulse returns the HRIR exactly, even across a block boundary.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRTAConvolverImpulseTest, "RTA.Convolver.Impulse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRTAConvolverImpulseTest::RunTest(const FString& Parameters)
{
    const TArray<float> HrirL = { 1.f, 0.5f, -0.25f, 0.125f, 0.f, 0.3f, -0.1f, 0.05f };
    const TArray<float> HrirR = { 0.2f, -0.4f, 0.6f, -0.8f, 1.f, 0.f, 0.1f, -0.2f };
    const int32 BlockSize = 4;

    FRTABinauralConvolver Convolver;
    Convolver.Init(HrirL.Num(), BlockSize);
    
    TArray<float> X;
    X.SetNumZeroed(16);
    const int32 ImpulseAt = BlockSize - 1;
    X[ImpulseAt] = 1.f;

    const TArray<float> Out = RunInBlocks(Convolver, X, BlockSize, HrirL, HrirR);

    for (int32 n = 0; n < X.Num(); ++n)
    {
        const int32 k = n - ImpulseAt;
        const float ExpectedL = (k >= 0 && k < HrirL.Num()) ? HrirL[k] : 0.f;
        const float ExpectedR = (k >= 0 && k < HrirR.Num()) ? HrirR[k] : 0.f;

        if (!FMath::IsNearlyEqual(Out[2 * n], ExpectedL, 1e-6f) ||
            !FMath::IsNearlyEqual(Out[2 * n + 1], ExpectedR, 1e-6f))
        {
            AddError(FString::Printf(TEXT("Sample %d: got (%f, %f), expected (%f, %f)"),
                n, Out[2 * n], Out[2 * n + 1], ExpectedL, ExpectedR));
            return false;
        }
    }
    return true;
}

// Test 2: random input in blocks matches whole-signal convolution, at real HRIR length.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRTAConvolverBlockTest, "RTA.Convolver.BlocksMatchReference",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRTAConvolverBlockTest::RunTest(const FString& Parameters)
{
    FRandomStream Random(12345);
    auto RandomSignal = [&Random](int32 Num)
    {
        TArray<float> S;
        S.SetNumUninitialized(Num);
        for (float& V : S) { V = Random.FRandRange(-1.f, 1.f); }
        return S;
    };

    const TArray<float> HrirL = RandomSignal(512);
    const TArray<float> HrirR = RandomSignal(512);
    const TArray<float> X = RandomSignal(5000);
    const int32 BlockSize = 1000;

    FRTABinauralConvolver Convolver;
    Convolver.Init(HrirL.Num(), BlockSize);
    const TArray<float> Out = RunInBlocks(Convolver, X, BlockSize, HrirL, HrirR);

    const TArray<float> RefL = ReferenceConvolve(X, HrirL);
    const TArray<float> RefR = ReferenceConvolve(X, HrirR);

    for (int32 n = 0; n < X.Num(); ++n)
    {
        // 512 terms summed in a different order: allow for float rounding.
        if (!FMath::IsNearlyEqual(Out[2 * n], RefL[n], 1e-4f) ||
            !FMath::IsNearlyEqual(Out[2 * n + 1], RefR[n], 1e-4f))
        {
            AddError(FString::Printf(TEXT("Sample %d (block %d, offset %d): got (%f, %f), expected (%f, %f)"),
                n, n / BlockSize, n % BlockSize, Out[2 * n], Out[2 * n + 1], RefL[n], RefR[n]));
            return false;
        }
    }
    return true;
}

#endif