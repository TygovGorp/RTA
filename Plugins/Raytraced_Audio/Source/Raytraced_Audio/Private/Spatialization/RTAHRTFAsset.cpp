#include "Spatialization/RTAHRTFAsset.h"

#include "EditorFramework/AssetImportData.h"

namespace
{
	constexpr int64 HeaderBytes = 3 * sizeof(int32);
}

bool URTAHRTFAsset::HeaderMatchesSize(int32 NumDirections, int32 Length, int32 SampleRate, int64 FileSize)
{
	if (NumDirections <= 0 || Length <= 0 || SampleRate <= 0 || FileSize < HeaderBytes)
	{
		return false;
	}

	// Per direction: azimuth + elevation, then left and right samples.
	const int64 BytesPerDirection = (2 + 2 * int64(Length)) * int64(sizeof(float));
	const int64 Payload = FileSize - HeaderBytes;
	return Payload % BytesPerDirection == 0 && Payload / BytesPerDirection == NumDirections;
}

bool URTAHRTFAsset::ParseBinary(TConstArrayView<uint8> Bytes, int32& OutSampleRate, int32& OutLength,
	TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError)
{
	const int64 Size = Bytes.Num();
	if (Size < HeaderBytes)
	{
		OutError = FString::Printf(TEXT("file is too small to contain a header (%lld bytes)"), Size);
		return false;
	}

	int32 Header[3];
	FMemory::Memcpy(Header, Bytes.GetData(), HeaderBytes);
	const int32 NumDirections = Header[0];
	const int32 Length = Header[1];
	const int32 SampleRate = Header[2];

	if (NumDirections <= 0 || Length <= 0 || SampleRate <= 0)
	{
		OutError = FString::Printf(TEXT("invalid header (directions %d, length %d, sample rate %d)"),
			NumDirections, Length, SampleRate);
		return false;
	}

	if (!HeaderMatchesSize(NumDirections, Length, SampleRate, Size))
	{
		OutError = FString::Printf(TEXT("file is %lld bytes, which does not match %d directions of %d samples. Was it written by convert_sofa.m?"),
			Size, NumDirections, Length);
		return false;
	}

	TArray<FRTAHRIRMeasurementData> Measurements;
	Measurements.SetNum(NumDirections);

	const uint8* Cursor = Bytes.GetData() + HeaderBytes;
	auto Read = [&Cursor](void* Dest, int64 NumBytes)
	{
		FMemory::Memcpy(Dest, Cursor, NumBytes);
		Cursor += NumBytes;
	};

	for (FRTAHRIRMeasurementData& M : Measurements)
	{
		Read(&M.Azimuth, sizeof(float));
		Read(&M.Elevation, sizeof(float));

		if (!FMath::IsFinite(M.Azimuth) || !FMath::IsFinite(M.Elevation) || FMath::Abs(M.Elevation) > 90.f)
		{
			OutError = FString::Printf(TEXT("invalid direction (azimuth %f, elevation %f)"), M.Azimuth, M.Elevation);
			return false;
		}

		M.LeftSamples.SetNumUninitialized(Length);
		M.RightSamples.SetNumUninitialized(Length);
		Read(M.LeftSamples.GetData(), int64(Length) * sizeof(float));
		Read(M.RightSamples.GetData(), int64(Length) * sizeof(float));
	}

	OutSampleRate = SampleRate;
	OutLength = Length;
	OutMeasurements = MoveTemp(Measurements);
	return true;
}

void URTAHRTFAsset::SetData(int32 InSampleRate, int32 InLength, TArray<FRTAHRIRMeasurementData>&& InMeasurements,
	const FString& InSourceFileName)
{
	Measurements = MoveTemp(InMeasurements);
	SampleRate = InSampleRate;
	HRIRLength = InLength;
	NumDirections = Measurements.Num();
	SourceFileName = InSourceFileName;

	MinElevation = 0.f;
	MaxElevation = 0.f;
	if (Measurements.Num() > 0)
	{
		MinElevation = MaxElevation = Measurements[0].Elevation;
		for (const FRTAHRIRMeasurementData& M : Measurements)
		{
			MinElevation = FMath::Min(MinElevation, M.Elevation);
			MaxElevation = FMath::Max(MaxElevation, M.Elevation);
		}
	}
}


#if WITH_EDITOR
void URTAHRTFAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	if (AssetImportData)
	{
		Context.AddTag(FAssetRegistryTag(SourceFileTagName(), AssetImportData->GetSourceData().ToJson(),
			FAssetRegistryTag::TT_Hidden));
	}
	Super::GetAssetRegistryTags(Context);
}
#endif

void URTAHRTFAsset::PostInitProperties()
{
	Super::PostInitProperties();

#if WITH_EDITORONLY_DATA
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		AssetImportData = NewObject<UAssetImportData>(this, TEXT("AssetImportData"));
	}
#endif
}
