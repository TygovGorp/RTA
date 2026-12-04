#include "RTABinauralConvolver.h"

void FRTABinauralConvolver::Init(int32 InHrirLength, int32 InMaxBlockSize)
{
	HrirLength = InHrirLength;
	MaxBlockSize = InMaxBlockSize;
	Buffer.SetNumZeroed((HrirLength - 1) + MaxBlockSize);   // [history | block], allocated once
}

void FRTABinauralConvolver::Reset()
{
	FMemory::Memzero(Buffer.GetData(), Buffer.Num() * sizeof(float));
}

void FRTABinauralConvolver::Process(const float* In, int32 NumFrames,
	const float* HrirL, const float* HrirR, float* OutInterleaved)
{
	check(NumFrames <= MaxBlockSize);

	const int32 History = HrirLength - 1;
	float* Buf = Buffer.GetData();
	
	FMemory::Memcpy(Buf + History, In, NumFrames * sizeof(float));


	for (int32 n = 0; n < NumFrames; ++n)
	{
		const float* X = Buf + History + n;
		float SumL = 0.f;
		float SumR = 0.f;
		for (int32 m = 0; m < HrirLength; ++m)
		{
			const float S = X[-m];
			SumL += HrirL[m] * S;
			SumR += HrirR[m] * S;
		}
		OutInterleaved[2 * n]     = SumL;
		OutInterleaved[2 * n + 1] = SumR;
	}
	
	FMemory::Memmove(Buf, Buf + NumFrames, History * sizeof(float));
}