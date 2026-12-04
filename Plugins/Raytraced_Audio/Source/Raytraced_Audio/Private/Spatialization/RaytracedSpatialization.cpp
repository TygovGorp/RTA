#include "Spatialization/RaytracedSpatialization.h"
#include "Log.h"
#include "Spatialization/RTAHRTFAsset.h"
#include "Misc/FileHelper.h"
#include "Spatialization/RTASpatializationSettings.h"

static TAutoConsoleVariable<int32> CVarRTASpatializationMode(
	TEXT("rta.SpatializationMode"), 2,
	TEXT("0 = pass-through, 1 = equal-power panning, 2 = head model, 3 = HRTF"));

namespace
{
	/** SOFA uses X forward, Y left, Z up; Unreal uses X forward, Y right, Z up, so Y is negated. */
	FVector3f SofaToUnrealDirection(float AzimuthDegrees, float ElevationDegrees)
	{
		const float Az = FMath::DegreesToRadians(AzimuthDegrees);
		const float El = FMath::DegreesToRadians(ElevationDegrees);
		const float CosEl = FMath::Cos(El);
		return FVector3f(CosEl * FMath::Cos(Az), -CosEl * FMath::Sin(Az), FMath::Sin(El));
	}
	
	using namespace RTA::HeadModel;

	enum class EEar { Left, Right };

	struct FShadowCoeffs { float B0, B1, A1; };

	float LateralAngle(const FVector3f& Dir)
	{
		if (Dir.IsNearlyZero()) return 0.f;
		return FMath::Asin(FMath::Clamp(Dir.Y, -1.f, 1.f));
	}

	float WoodworthITD(float Theta)
	{
		const float T = FMath::Abs(Theta);
		return (HeadRadius / SpeedOfSound) * (T + FMath::Sin(T));
	}

	float ReadDelayed(const float* Buffer, int32 WritePos, float Delay)
	{
		const float ReadPos = WritePos - Delay;
		const int32 I = FMath::FloorToInt32(ReadPos);
		const float Frac = ReadPos - I;
		const float Older = Buffer[I & (DelaySize - 1)];          // negative I wraps correctly
		const float Newer = Buffer[(I + 1) & (DelaySize - 1)];
		return Older + Frac * (Newer - Older);
	}

	float ShadowAlpha(float Theta, EEar Ear)
	{
		const float S = FMath::Sin(Theta);
		return FMath::Max(Ear == EEar::Left ? 1.f - S : 1.f + S, AlphaMin);
	}

	FShadowCoeffs ShadowCoefficients(float Alpha, float SampleRate)
	{
		const float Beta = 2.f * SpeedOfSound / HeadRadius;
		const float K = 2.f * SampleRate;
		return { (Beta + Alpha * K) / (Beta + K),
				 (Beta - Alpha * K) / (Beta + K),
				 (Beta - K)         / (Beta + K) };
	}

	float ShadowProcess(FShadowFilterState& S, float X, const FShadowCoeffs& C)
	{
		const float Y = C.B0 * X + C.B1 * S.X1 - C.A1 * S.Y1;
		S.X1 = X;
		S.Y1 = Y;
		return Y;
	}
	

}

void FRTAHRIRSet::Reset()
{
	Measurements.Empty();
	SampleRate = 0;
	Length = 0;
}

bool FRTAHRIRSet::Load(const FString& Path)
{
	Reset();

	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		UE_LOG(LogRTA, Error, TEXT("HRIR: could not read %s"), *Path);
		return false;
	}

	int32 FileSampleRate = 0;
	int32 FileLength = 0;
	TArray<FRTAHRIRMeasurementData> Parsed;
	FString Error;
	if (!URTAHRTFAsset::ParseBinary(Bytes, FileSampleRate, FileLength, Parsed, Error))
	{
		UE_LOG(LogRTA, Error, TEXT("HRIR: %s: %s"), *Path, *Error);
		return false;
	}

	if (!Init(FileSampleRate, FileLength, Parsed))
	{
		UE_LOG(LogRTA, Error, TEXT("HRIR: %s contains inconsistent data"), *Path);
		return false;
	}

	UE_LOG(LogRTA, Log, TEXT("HRIR: loaded %s (%d directions, %d samples, %d Hz)"),
		*Path, Measurements.Num(), Length, SampleRate);
	return true;
}

bool FRTAHRIRSet::Init(int32 InSampleRate, int32 InLength, const TArray<FRTAHRIRMeasurementData>& InMeasurements)
{
	Reset();

	if (InSampleRate <= 0 || InLength <= 0 || InMeasurements.Num() == 0)
	{
		return false;
	}

	Measurements.SetNum(InMeasurements.Num());
	for (int32 i = 0; i < InMeasurements.Num(); ++i)
	{
		const FRTAHRIRMeasurementData& Src = InMeasurements[i];
		if (Src.LeftSamples.Num() != InLength || Src.RightSamples.Num() != InLength)
		{
			Reset();
			return false;
		}

		FHRIRMeasurement& Dst = Measurements[i];
		Dst.Azimuth = Src.Azimuth;
		Dst.Elevation = Src.Elevation;
		Dst.Direction = SofaToUnrealDirection(Src.Azimuth, Src.Elevation);
		Dst.LeftSamples = Src.LeftSamples;
		Dst.RightSamples = Src.RightSamples;
	}
	
	SampleRate = InSampleRate;
	Length = InLength;
	return true;
}

void FRaytracedSpatialization::Initialize(const FAudioPluginInitializationParams InitializationParams)
{

	SampleRate   = InitializationParams.SampleRate;
	BufferLength = InitializationParams.BufferLength;
	NumSources   = InitializationParams.NumSources;

	HeadModelStates.SetNum(NumSources);
	MonoScratch.SetNumZeroed(NumSources * BufferLength);
	
	if (!LoadHRTFFromSettings())
	{
		UE_LOG(LogRTA, Warning, TEXT("Spatialization: no HRTF loaded, HRTF mode falls back to the head model"));
	}
	if (HRIRSet.IsValid())
	{
		if (HRIRSet.SampleRate != SampleRate)
		{
			UE_LOG(LogRTA, Warning, TEXT("Spatialization: HRIR sample rate %d differs from engine rate %d"),
				HRIRSet.SampleRate, SampleRate);
		}

		Convolvers.SetNum(NumSources);
		for (FRTABinauralConvolver& Convolver : Convolvers)
		{
			Convolver.Init(HRIRSet.Length, BufferLength);
		}
		PrevHRIRIndices.Init(INDEX_NONE, NumSources);
	}

	bInitialized = true;
	UE_LOG(LogRTA, Log, TEXT("Spatialization initialised"));
}

bool FRaytracedSpatialization::CreateSpatializationEffect(uint32 SourceId)
{
	return true;
}


void FRaytracedSpatialization::OnInitSource(const uint32 SourceId, const FName& AudioComponentUserId,
	const uint32 NumChannels, USpatializationPluginSourceSettingsBase* InSettings)
{
	if (HeadModelStates.IsValidIndex(SourceId))
		HeadModelStates[SourceId] = RTA::HeadModel::FState();
	if (Convolvers.IsValidIndex(SourceId))
		Convolvers[SourceId].Reset();
	if (PrevHRIRIndices.IsValidIndex(SourceId))
		PrevHRIRIndices[SourceId] = INDEX_NONE; 
}

void FRaytracedSpatialization::OnReleaseSource(const uint32 SourceId)
{
	//TODO
}

void FRaytracedSpatialization::ProcessAudio(const FAudioPluginSourceInputData& InputData,
	FAudioPluginSourceOutputData& OutputData)
{
	const float* In = InputData.AudioBuffer->GetData();
	float* Out = OutputData.AudioBuffer.GetData();
	const int32 NumChannels = InputData.NumChannels;
	const int32 NumFrames = NumChannels > 0 ? InputData.AudioBuffer->Num() / NumChannels : 0;
	const int32 SourceId = InputData.SourceId;

	const bool bValid = (NumChannels == 1 || NumChannels == 2)
		&& OutputData.AudioBuffer.Num() == 2 * NumFrames
		&& NumFrames <= BufferLength
		&& HeadModelStates.IsValidIndex(SourceId);

	if (!bValid)
	{
		// Unexpected layout: pass through stereo as-is, duplicate mono, never write out of bounds.
		if (NumChannels == 2 && InputData.AudioBuffer->Num() == OutputData.AudioBuffer.Num())
		{
			FMemory::Memcpy(Out, In, OutputData.AudioBuffer.Num() * sizeof(float));
		}
		else if (NumChannels == 1)
		{
			const int32 Frames = FMath::Min(NumFrames, OutputData.AudioBuffer.Num() / 2);
			for (int32 n = 0; n < Frames; ++n) { Out[2 * n] = Out[2 * n + 1] = In[n]; }
		}
		return;
	}

	const float* Mono = In;
	if (NumChannels == 2)
	{
		float* Scratch = MonoScratch.GetData() + SourceId * BufferLength;
		for (int32 n = 0; n < NumFrames; ++n)
		{
			Scratch[n] = 0.5f * (In[2 * n] + In[2 * n + 1]);
		}
		Mono = Scratch;
	}

	const FVector3f Dir = FVector3f(InputData.SpatializationParams->EmitterPosition).GetSafeNormal();
	const int32 Mode = CVarRTASpatializationMode.GetValueOnAnyThread();

	if (Mode == 3 && Convolvers.IsValidIndex(SourceId))
	{
		const int32 Index = HRIRSet.FindNearest(Dir);
		if (Index != INDEX_NONE)
		{
			int32& PrevIndex = PrevHRIRIndices[SourceId];
			const FHRIRMeasurement& New = HRIRSet.Measurements[Index];

			if (PrevIndex == INDEX_NONE || PrevIndex == Index)
			{
				Convolvers[SourceId].Process(Mono, NumFrames,
					New.LeftSamples.GetData(), New.RightSamples.GetData(), Out);
			}
			else
			{
				const FHRIRMeasurement& Old = HRIRSet.Measurements[PrevIndex];
				Convolvers[SourceId].ProcessCrossfade(Mono, NumFrames,
					Old.LeftSamples.GetData(), Old.RightSamples.GetData(),
					New.LeftSamples.GetData(), New.RightSamples.GetData(), Out);
			}

			PrevIndex = Index;
			return;
		}
		// No HRIR (source exactly at the listener): fall through to the head model.
	}

	if (Mode == 1)
	{
		const float Theta = LateralAngle(Dir);
		const float P = (Theta / HALF_PI + 1.f) * 0.5f;
		const float GainL = FMath::Cos(P * HALF_PI);
		const float GainR = FMath::Sin(P * HALF_PI);
		for (int32 n = 0; n < NumFrames; ++n)
		{
			Out[2 * n]     = Mono[n] * GainL;
			Out[2 * n + 1] = Mono[n] * GainR;
		}
		return;
	}

	if (Mode == 0)
	{
		for (int32 n = 0; n < NumFrames; ++n) { Out[2 * n] = Out[2 * n + 1] = Mono[n]; }
		return;
	}

	ProcessHeadModel(HeadModelStates[SourceId], Mono, Out, NumFrames, Dir);
}

void FRaytracedSpatialization::OnAllSourcesProcessed()
{
	//TODO
}

void FRaytracedSpatialization::Shutdown()
{
	//TODO
}

void FRaytracedSpatialization::OnDeviceShutdown(FAudioDevice* AudioDevice)
{
	//TODO
}


void* FRaytracedSpatialization::GetSpatializationEffect(uint32 SourceId)
{
	return nullptr;
}

bool FRaytracedSpatialization::IsSpatializationEffectInitialized() const
{
	return bInitialized;
}

void FRaytracedSpatialization::ProcessHeadModel(RTA::HeadModel::FState& State, const float* In,
	float* OutInterleaved, int32 NumFrames, const FVector3f& Dir) const
{
	const float Theta = LateralAngle(Dir);
	const float ItdSamples = WoodworthITD(Theta) * SampleRate;
	const float TargetDelayL = Theta > 0.f ? ItdSamples : 0.f;   // source right -> left ear is far
	const float TargetDelayR = Theta > 0.f ? 0.f : ItdSamples;

	const FShadowCoeffs CoeffsL = ShadowCoefficients(ShadowAlpha(Theta, EEar::Left),  SampleRate);
	const FShadowCoeffs CoeffsR = ShadowCoefficients(ShadowAlpha(Theta, EEar::Right), SampleRate);

	for (int32 n = 0; n < NumFrames; ++n)
	{
		State.WritePos = (State.WritePos + 1) & (DelaySize - 1);
		State.Buffer[State.WritePos] = In[n];

		const float T = float(n + 1) / float(NumFrames);       // ramp delays across the block
		const float DelayL = FMath::Lerp(State.PrevDelayL, TargetDelayL, T);
		const float DelayR = FMath::Lerp(State.PrevDelayR, TargetDelayR, T);

		const float Left  = ReadDelayed(State.Buffer, State.WritePos, DelayL);
		const float Right = ReadDelayed(State.Buffer, State.WritePos, DelayR);

		OutInterleaved[2 * n]     = ShadowProcess(State.ShadowL, Left,  CoeffsL) * HeadModelGain;
		OutInterleaved[2 * n + 1] = ShadowProcess(State.ShadowR, Right, CoeffsR) * HeadModelGain;
	}

	State.PrevDelayL = TargetDelayL;
	State.PrevDelayR = TargetDelayR;
}

bool FRaytracedSpatialization::LoadHRTFFromSettings()
{
	const URTASpatializationSettings* Settings = GetDefault<URTASpatializationSettings>();
	if (Settings->HRTF.IsNull())
	{
		UE_LOG(LogRTA, Warning, TEXT("Spatialization: no HRTF selected (Project Settings > Plugins > Raytraced Audio Spatialization)"));
		return false;
	}

	if (!IsInGameThread())
	{
		UE_LOG(LogRTA, Error, TEXT("Spatialization: Initialize is not on the game thread, cannot load %s"),
			*Settings->HRTF.ToString());
		return false;
	}

	const URTAHRTFAsset* Asset = Settings->HRTF.LoadSynchronous();
	if (!Asset || !Asset->IsValid())
	{
		UE_LOG(LogRTA, Error, TEXT("Spatialization: could not load HRTF %s"), *Settings->HRTF.ToString());
		return false;
	}

	if (!HRIRSet.Init(Asset->SampleRate, Asset->HRIRLength, Asset->Measurements))
	{
		UE_LOG(LogRTA, Error, TEXT("Spatialization: HRTF %s contains inconsistent data"), *Asset->GetPathName());
		return false;
	}

	UE_LOG(LogRTA, Log, TEXT("Spatialization: loaded HRTF %s (%d directions, %d samples, %d Hz)"),
		*Asset->GetPathName(), HRIRSet.Measurements.Num(), HRIRSet.Length, HRIRSet.SampleRate);
	return true;
}