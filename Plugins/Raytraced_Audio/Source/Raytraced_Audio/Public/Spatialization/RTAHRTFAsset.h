#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RTAHRTFAsset.generated.h"


USTRUCT()
struct FRTAHRIRMeasurementData
{
	GENERATED_BODY()

	UPROPERTY()
	float Azimuth = 0.f;

	UPROPERTY()
	float Elevation = 0.f;

	UPROPERTY()
	TArray<float> LeftSamples;

	UPROPERTY()
	TArray<float> RightSamples;
};

/** An imported HRTF dataset. Created by the importer, read by the spatializer at startup. */
UCLASS(BlueprintType)
class RAYTRACED_AUDIO_API URTAHRTFAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FRTAHRIRMeasurementData> Measurements;

	UPROPERTY(VisibleAnywhere, Category = "HRTF")
	int32 NumDirections = 0;

	UPROPERTY(VisibleAnywhere, Category = "HRTF")
	int32 HRIRLength = 0;

	UPROPERTY(VisibleAnywhere, Category = "HRTF")
	int32 SampleRate = 0;

	UPROPERTY(VisibleAnywhere, Category = "HRTF")
	float MinElevation = 0.f;

	UPROPERTY(VisibleAnywhere, Category = "HRTF")
	float MaxElevation = 0.f;

	UPROPERTY(VisibleAnywhere, Category = "HRTF")
	FString SourceFileName;

	bool IsValid() const { return Measurements.Num() > 0 && HRIRLength > 0; }

	static bool ParseBinary(TConstArrayView<uint8> Bytes, int32& OutSampleRate, int32& OutLength,
							TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError);

	static bool HeaderMatchesSize(int32 NumDirections, int32 Length, int32 SampleRate, int64 FileSize);

	/** Replaces the asset's data and updates the info fields shown in the editor. */
	void SetData(int32 InSampleRate, int32 InLength, TArray<FRTAHRIRMeasurementData>&& InMeasurements,
				 const FString& InSourceFileName);
	
#if WITH_EDITORONLY_DATA
	UPROPERTY(VisibleAnywhere, Instanced, Category = "Import Settings")
	TObjectPtr<class UAssetImportData> AssetImportData;
#endif
#if WITH_EDITOR
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
#endif

	virtual void PostInitProperties() override;
};