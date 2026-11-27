#pragma once

class FRTABinauralConvolver
{
public:
	void Init(int32 InHrirLength, int32 MaxBlockSize);   // allocate history once
	void Reset();                                        // zero history (new sound)

	// Mono in, interleaved stereo out. HRIRs must have InHrirLength samples.
	void Process(const float* In, int32 NumFrames,
				 const float* HrirL, const float* HrirR,
				 float* OutInterleaved);

private:
	int32 HrirLength = 0;
	TArray<float> Buffer;   // [history (HrirLength - 1) | current block]
	int32 MaxBlockSize;
};