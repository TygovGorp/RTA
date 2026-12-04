#pragma once

#include "CoreMinimal.h"

class UFactory;
class FFeedbackContext;
struct FRTAHRIRMeasurementData;

namespace RTA::HRTFImport
{
	using FParseFunction = TFunctionRef<bool(int32& OutSampleRate, int32& OutLength,
		TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError)>;
	
	UObject* Import(UFactory* Factory, UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
		const TCHAR* Type, const FString& SourceFileName, FFeedbackContext* Warn, FParseFunction Parse);
	
	bool ParseSofa(TConstArrayView<uint8> Bytes, int32& OutSampleRate, int32& OutLength,
		TArray<FRTAHRIRMeasurementData>& OutMeasurements, FString& OutError);
}
