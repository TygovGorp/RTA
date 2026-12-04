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
	// Same as Process, but fades from the old HRIR pair to the new one across the block.
	void ProcessCrossfade(const float* In, int32 NumFrames,
						  const float* OldL, const float* OldR,
						  const float* NewL, const float* NewR,
						  float* OutInterleaved);

private:
	int32 HrirLength = 0;
	TArray<float> Buffer;   // [history (HrirLength - 1) | current block]
	int32 MaxBlockSize;
};