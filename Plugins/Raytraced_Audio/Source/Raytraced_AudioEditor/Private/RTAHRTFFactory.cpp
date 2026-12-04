#include "RTAHRTFFactory.h"

#include "RTAHRTFImport.h"
#include "EditorFramework/AssetImportData.h"
#include "Spatialization/RTAHRTFAsset.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace
{
	bool ToByteView(const uint8* Buffer, const uint8* BufferEnd, TConstArrayView<uint8>& OutBytes, FString& OutError)
	{
		const int64 Size = BufferEnd - Buffer;
		if (Size < 0 || Size > MAX_int32)
		{
			OutError = TEXT("the file is larger than 2 GB");
			return false;
		}
		OutBytes = TConstArrayView<uint8>(Buffer, static_cast<int32>(Size));
		return true;
	}
}

URTAHRTFBinFactory::URTAHRTFBinFactory()
{
	SupportedClass = URTAHRTFAsset::StaticClass();
	bCreateNew = false;
	bEditorImport = true;
	bText = false;
	Formats.Add(TEXT("bin;RTA HRTF data (converted with convert_sofa.m)"));
}

bool URTAHRTFBinFactory::FactoryCanImport(const FString& Filename)
{
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Filename));
	if (!Reader)
	{
		return false;
	}

	const int64 Size = Reader->TotalSize();
	if (Size < 3 * int64(sizeof(int32)))
	{
		return false;
	}

	int32 Header[3] = {};
	Reader->Serialize(Header, sizeof(Header));
	return URTAHRTFAsset::HeaderMatchesSize(Header[0], Header[1], Header[2], Size);
}

UObject* URTAHRTFBinFactory::FactoryCreateBinary(
	UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* /*Context*/,
	const TCHAR* Type, const uint8*& Buffer, const uint8* BufferEnd, FFeedbackContext* Warn)
{
	return RTA::HRTFImport::Import(this, InClass, InParent, InName, Flags, Type,
		FPaths::GetCleanFilename(GetCurrentFilename()), Warn,
		[Buffer, BufferEnd](int32& OutSampleRate, int32& OutLength, TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError)
		{
			TConstArrayView<uint8> Bytes;
			return ToByteView(Buffer, BufferEnd, Bytes, OutError)
				&& URTAHRTFAsset::ParseBinary(Bytes, OutSampleRate, OutLength, OutMeasurements, OutError);
		});
}

URTAHRTFSofaFactory::URTAHRTFSofaFactory()
{
	SupportedClass = URTAHRTFAsset::StaticClass();
	bCreateNew = false;
	bEditorImport = true;
	bText = false;
	Formats.Add(TEXT("sofa;SOFA HRTF (SimpleFreeFieldHRIR)"));
}

UObject* URTAHRTFSofaFactory::FactoryCreateBinary(
	UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* /*Context*/,
	const TCHAR* Type, const uint8*& Buffer, const uint8* BufferEnd, FFeedbackContext* Warn)
{
	return RTA::HRTFImport::Import(this, InClass, InParent, InName, Flags, Type,
		FPaths::GetCleanFilename(GetCurrentFilename()), Warn,
		[Buffer, BufferEnd](int32& OutSampleRate, int32& OutLength, TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError)
		{
			TConstArrayView<uint8> Bytes;
			return ToByteView(Buffer, BufferEnd, Bytes, OutError)
				&& RTA::HRTFImport::ParseSofa(Bytes, OutSampleRate, OutLength, OutMeasurements, OutError);
		});
}

bool URTAHRTFSofaFactory::CanReimport(UObject* Obj, TArray<FString>& OutFilenames)
{
	const URTAHRTFAsset* Asset = Cast<URTAHRTFAsset>(Obj);
	if (!Asset || !Asset->AssetImportData)
	{
		return false;
	}

	Asset->AssetImportData->ExtractFilenames(OutFilenames);

	return OutFilenames.Num() > 0
		&& FPaths::GetExtension(OutFilenames[0]).Equals(TEXT("sofa"), ESearchCase::IgnoreCase);
}

EReimportResult::Type URTAHRTFSofaFactory::Reimport(UObject* Obj)
{
	URTAHRTFAsset* Asset = Cast<URTAHRTFAsset>(Obj);
	if (!Asset || !Asset->AssetImportData)
	{
		return EReimportResult::Failed;
	}

	const FString Filename = Asset->AssetImportData->GetFirstFilename();
	if (Filename.IsEmpty() || !FPaths::FileExists(Filename))
	{
		UE_LOG(LogTemp, Warning, TEXT("HRTF reimport: source file not found: %s"), *Filename);
		return EReimportResult::Failed;
	}
	
	bool bCanceled = false;
	UObject* Result = ImportObject(Asset->GetClass(), Asset->GetOuter(), Asset->GetFName(),
		Asset->GetFlags(), Filename, nullptr, bCanceled);

	if (bCanceled)
	{
		return EReimportResult::Cancelled;
	}
	if (!Result)
	{
		return EReimportResult::Failed;
	}

	Result->MarkPackageDirty();
	return EReimportResult::Succeeded;
}
