#include "RTAHRTFImport.h"

#include "Spatialization/RTAHRTFAsset.h"
#include "Editor.h"
#include "EditorFramework/AssetImportData.h"
#include "Factories/Factory.h"
#include "Misc/FeedbackContext.h"
#include "Subsystems/ImportSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "mysofa.h"
THIRD_PARTY_INCLUDES_END

namespace
{
	/** Frees the libmysofa structure on every path out of ParseSofa, including errors. */
	struct FMysofaDeleter
	{
		void operator()(MYSOFA_HRTF* Hrtf) const { mysofa_free(Hrtf); }
	};
	using FMysofaPtr = TUniquePtr<MYSOFA_HRTF, FMysofaDeleter>;

	const TCHAR* MysofaErrorToString(int Err)
	{
		switch (Err)
		{
		case MYSOFA_OK:                                   return TEXT("no error");
		case MYSOFA_INTERNAL_ERROR:                       return TEXT("internal error");
		case MYSOFA_INVALID_FORMAT:                       return TEXT("not a SOFA/HDF5 file");
		case MYSOFA_UNSUPPORTED_FORMAT:                   return TEXT("unsupported SOFA format");
		case MYSOFA_NO_MEMORY:                            return TEXT("out of memory");
		case MYSOFA_READ_ERROR:                           return TEXT("read error");
		case MYSOFA_INVALID_ATTRIBUTES:                   return TEXT("invalid or missing attributes (is it a SimpleFreeFieldHRIR file?)");
		case MYSOFA_INVALID_DIMENSIONS:                   return TEXT("invalid dimensions");
		case MYSOFA_INVALID_DIMENSION_LIST:               return TEXT("invalid dimension list");
		case MYSOFA_INVALID_COORDINATE_TYPE:              return TEXT("invalid coordinate type");
		case MYSOFA_ONLY_EMITTER_WITH_ECI_SUPPORTED:      return TEXT("only one fixed emitter position is supported");
		case MYSOFA_ONLY_DELAYS_WITH_IR_OR_MR_SUPPORTED:  return TEXT("unsupported delay layout");
		case MYSOFA_ONLY_THE_SAME_SAMPLING_RATE_SUPPORTED:return TEXT("all measurements must use the same sample rate");
		case MYSOFA_RECEIVERS_WITH_RCI_SUPPORTED:         return TEXT("only fixed receiver (ear) positions are supported");
		case MYSOFA_RECEIVERS_WITH_CARTESIAN_SUPPORTED:   return TEXT("receiver positions must be cartesian");
		case MYSOFA_INVALID_RECEIVER_POSITIONS:           return TEXT("invalid receiver (ear) positions");
		case MYSOFA_ONLY_SOURCES_WITH_MC_SUPPORTED:       return TEXT("one source position per measurement is required");
		default:                                          return TEXT("unknown error");
		}
	}

	bool HasType(const MYSOFA_ARRAY& Array, const char* ExpectedType)
	{
		char AttributeName[] = "Type";
		const char* Type = mysofa_getAttribute(Array.attributes, AttributeName);
		return Type && FCStringAnsi::Stricmp(Type, ExpectedType) == 0;
	}
}

UObject* RTA::HRTFImport::Import(UFactory* Factory, UClass* InClass, UObject* InParent, FName InName,
	EObjectFlags Flags, const TCHAR* Type, const FString& SourceFileName, FFeedbackContext* Warn, FParseFunction Parse)
{
	if (!Warn)
	{
		Warn = GWarn;
	}

	UImportSubsystem* ImportSubsystem = GEditor ? GEditor->GetEditorSubsystem<UImportSubsystem>() : nullptr;
	if (ImportSubsystem)
	{
		ImportSubsystem->BroadcastAssetPreImport(Factory, InClass, InParent, InName, Type);
	}

	int32 SampleRate = 0;
	int32 Length = 0;
	TArray<FRTAHRIRMeasurementData> Measurements;
	FString Error;

	if (!Parse(SampleRate, Length, Measurements, Error))
	{
		Warn->Logf(ELogVerbosity::Error, TEXT("HRTF import of '%s' failed: %s"), *SourceFileName, *Error);
		if (ImportSubsystem)
		{
			ImportSubsystem->BroadcastAssetPostImport(Factory, nullptr);
		}
		return nullptr;
	}

	URTAHRTFAsset* Asset = NewObject<URTAHRTFAsset>(InParent, InClass, InName, Flags);
	Asset->SetData(SampleRate, Length, MoveTemp(Measurements), SourceFileName);
	
	if (Asset->AssetImportData)
	{
		Asset->AssetImportData->Update(UFactory::GetCurrentFilename());
	}

	if (SampleRate != 48000)
	{
		Warn->Logf(ELogVerbosity::Warning,
			TEXT("HRTF '%s' is recorded at %d Hz. The spatializer expects the engine's sample rate (usually 48000 Hz)."),
			*SourceFileName, SampleRate);
	}
	if (Length > 2048)
	{
		Warn->Logf(ELogVerbosity::Warning,
			TEXT("HRTF '%s' has %d samples per impulse response. Convolution cost grows with this length."),
			*SourceFileName, Length);
	}

	if (ImportSubsystem)
	{
		ImportSubsystem->BroadcastAssetPostImport(Factory, Asset);
	}
	return Asset;
}

bool RTA::HRTFImport::ParseSofa(TConstArrayView<uint8> Bytes, int32& OutSampleRate, int32& OutLength,
	TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError)
{
	if (Bytes.Num() == 0)
	{
		OutError = TEXT("the file is empty");
		return false;
	}

	int Err = MYSOFA_OK;
	FMysofaPtr Hrtf(mysofa_load_data(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()), &Err));
	if (!Hrtf || Err != MYSOFA_OK)
	{
		OutError = FString::Printf(TEXT("libmysofa could not read the file: %s (%d)"), MysofaErrorToString(Err), Err);
		return false;
	}

	Err = mysofa_check(Hrtf.Get());
	if (Err != MYSOFA_OK)
	{
		OutError = FString::Printf(TEXT("not a supported HRTF file: %s (%d)"), MysofaErrorToString(Err), Err);
		return false;
	}

	const uint32 M = Hrtf->M;
	const uint32 R = Hrtf->R;
	const uint32 N = Hrtf->N;

	if (R != 2)
	{
		OutError = FString::Printf(TEXT("expected 2 receivers (ears), found %u"), R);
		return false;
	}
	if (M == 0 || N == 0 || M > uint32(MAX_int32) || N > uint32(MAX_int32))
	{
		OutError = FString::Printf(TEXT("invalid dimensions (%u measurements of %u samples)"), M, N);
		return false;
	}
	if (!Hrtf->DataIR.values || uint64(Hrtf->DataIR.elements) != uint64(M) * R * N)
	{
		OutError = TEXT("the impulse response data does not match the file's dimensions");
		return false;
	}

	// Sample rate
	if (!Hrtf->DataSamplingRate.values || Hrtf->DataSamplingRate.elements < 1 || !(Hrtf->DataSamplingRate.values[0] > 0.f))
	{
		OutError = TEXT("the file has no valid sample rate");
		return false;
	}
	const int32 SampleRate = FMath::RoundToInt32(Hrtf->DataSamplingRate.values[0]);

	// Separate per-ear delays: the convolver expects the delay (the ITD) inside the impulse responses.
	if (Hrtf->DataDelay.values)
	{
		for (uint32 i = 0; i < Hrtf->DataDelay.elements; ++i)
		{
			if (Hrtf->DataDelay.values[i] != 0.f)
			{
				OutError = TEXT("files with separate per-ear delays (Data.Delay) are not supported yet");
				return false;
			}
		}
	}

	// Ears: the receiver with positive y is the left ear (SOFA: x forward, y left, z up).
	if (!Hrtf->ReceiverPosition.values || Hrtf->ReceiverPosition.elements < 2 * 3 || !HasType(Hrtf->ReceiverPosition, "cartesian"))
	{
		OutError = TEXT("receiver (ear) positions are missing or not cartesian");
		return false;
	}
	const float Y0 = Hrtf->ReceiverPosition.values[1];
	const float Y1 = Hrtf->ReceiverPosition.values[3 + 1];
	if (!((Y0 > 0.f && Y1 < 0.f) || (Y0 < 0.f && Y1 > 0.f)))
	{
		OutError = FString::Printf(TEXT("cannot tell the ears apart (receiver y positions %f and %f)"), Y0, Y1);
		return false;
	}
	const uint32 LeftReceiver = Y0 > 0.f ? 0 : 1;
	const uint32 RightReceiver = 1 - LeftReceiver;

	// Directions as azimuth/elevation in degrees. Convert only when the file stores cartesian positions.
	if (Hrtf->C != 3 || !Hrtf->SourcePosition.values || uint64(Hrtf->SourcePosition.elements) != uint64(M) * 3)
	{
		OutError = TEXT("source positions are missing or have an unexpected layout");
		return false;
	}
	if (HasType(Hrtf->SourcePosition, "cartesian"))
	{
		mysofa_tospherical(Hrtf.Get());
	}
	else if (!HasType(Hrtf->SourcePosition, "spherical"))
	{
		OutError = TEXT("source positions are neither cartesian nor spherical");
		return false;
	}

	TArray<FRTAHRIRMeasurementData> Measurements;
	Measurements.SetNum(int32(M));
	const float* Positions = Hrtf->SourcePosition.values;
	const float* IR = Hrtf->DataIR.values;

	for (int32 m = 0; m < int32(M); ++m)
	{
		FRTAHRIRMeasurementData& D = Measurements[m];
		D.Azimuth = Positions[m * 3 + 0];
		D.Elevation = Positions[m * 3 + 1];

		if (!FMath::IsFinite(D.Azimuth) || !FMath::IsFinite(D.Elevation) || FMath::Abs(D.Elevation) > 90.f)
		{
			OutError = FString::Printf(TEXT("measurement %d has an invalid direction (azimuth %f, elevation %f)"),
				m, D.Azimuth, D.Elevation);
			return false;
		}

		// DataIR layout: [measurement][receiver][sample]
		const float* Left = IR + (uint64(m) * R + LeftReceiver) * N;
		const float* Right = IR + (uint64(m) * R + RightReceiver) * N;
		D.LeftSamples.SetNumUninitialized(int32(N));
		D.RightSamples.SetNumUninitialized(int32(N));

		for (uint32 n = 0; n < N; ++n)
		{
			if (!FMath::IsFinite(Left[n]) || !FMath::IsFinite(Right[n]))
			{
				OutError = FString::Printf(TEXT("measurement %d contains invalid sample values"), m);
				return false;
			}
			D.LeftSamples[n] = Left[n];
			D.RightSamples[n] = Right[n];
		}
	}

	OutSampleRate = SampleRate;
	OutLength = int32(N);
	OutMeasurements = MoveTemp(Measurements);
	return true;
}
