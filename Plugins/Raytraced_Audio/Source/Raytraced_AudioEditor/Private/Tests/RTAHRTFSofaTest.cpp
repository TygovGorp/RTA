#include "Misc/AutomationTest.h"
#include "RTAHRTFImport.h"
#include "Spatialization/RTAHRTFAsset.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Test files live in <plugin>/Resources/HRTF/TestData/.
	const TCHAR* SofaTestFile = TEXT("RIEC_hrir_subject_080.sofa");
	const TCHAR* BinTestFile = TEXT("riec_080.bin");

	struct FParsedHRTF
	{
		int32 SampleRate = 0;
		int32 Length = 0;
		TArray<FRTAHRIRMeasurementData> Measurements;
	};

	FString TestDataPath(const TCHAR* FileName)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Raytraced_Audio"));
		return Plugin.IsValid()
			? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"), TEXT("HRTF"), TEXT("TestData"), FileName)
			: FString();
	}

	bool LoadTestFile(FAutomationTestBase& Test, const TCHAR* FileName, bool bSofa, FParsedHRTF& Out)
	{
		const FString Path = TestDataPath(FileName);
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
		{
			Test.AddWarning(FString::Printf(TEXT("Skipped: test file not found. Copy %s to %s"), FileName, *Path));
			return false;
		}

		FString Error;
		const bool bParsed = bSofa
			? RTA::HRTFImport::ParseSofa(Bytes, Out.SampleRate, Out.Length, Out.Measurements, Error)
			: URTAHRTFAsset::ParseBinary(Bytes, Out.SampleRate, Out.Length, Out.Measurements, Error);
		if (!bParsed)
		{
			Test.AddError(FString::Printf(TEXT("%s did not parse: %s"), FileName, *Error));
		}
		return bParsed;
	}

	float Energy(const TArray<float>& Samples)
	{
		float Sum = 0.f;
		for (const float S : Samples)
		{
			Sum += S * S;
		}
		return Sum;
	}

	int32 FindDirection(const FParsedHRTF& Hrtf, float Azimuth, float Elevation)
	{
		for (int32 i = 0; i < Hrtf.Measurements.Num(); ++i)
		{
			const float AzDiff = FMath::Abs(FMath::Fmod(Hrtf.Measurements[i].Azimuth - Azimuth + 540.f, 360.f) - 180.f);
			if (AzDiff < 1.f && FMath::Abs(Hrtf.Measurements[i].Elevation - Elevation) < 1.f)
			{
				return i;
			}
		}
		return INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRTAHRTFSofaGarbageTest, "RTA.HRTF.Sofa.RejectsGarbage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRTAHRTFSofaGarbageTest::RunTest(const FString& Parameters)
{
	const TArray<uint8> Garbage = { 'n', 'o', 't', ' ', 'a', ' ', 's', 'o', 'f', 'a', ' ', 'f', 'i', 'l', 'e' };
	int32 SampleRate = 0;
	int32 Length = 0;
	TArray<FRTAHRIRMeasurementData> Measurements;
	FString Error;

	TestFalse(TEXT("Garbage is refused"), RTA::HRTFImport::ParseSofa(Garbage, SampleRate, Length, Measurements, Error));
	TestFalse(TEXT("An error message is given"), Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRTAHRTFSofaMatchesBinTest, "RTA.HRTF.Sofa.MatchesOctaveConversion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRTAHRTFSofaMatchesBinTest::RunTest(const FString& Parameters)
{
	FParsedHRTF Sofa;
	FParsedHRTF Bin;
	if (!LoadTestFile(*this, SofaTestFile, true, Sofa) || !LoadTestFile(*this, BinTestFile, false, Bin))
	{
		return true;
	}

	TestEqual(TEXT("RIEC subject 080 has 865 directions"), Sofa.Measurements.Num(), 865);
	TestEqual(TEXT("RIEC subject 080 has 512 samples"), Sofa.Length, 512);
	TestEqual(TEXT("RIEC subject 080 is 48 kHz"), Sofa.SampleRate, 48000);

	if (!TestEqual(TEXT("Same sample rate"), Sofa.SampleRate, Bin.SampleRate)
		|| !TestEqual(TEXT("Same length"), Sofa.Length, Bin.Length)
		|| !TestEqual(TEXT("Same number of directions"), Sofa.Measurements.Num(), Bin.Measurements.Num()))
	{
		return false;
	}

	for (int32 m = 0; m < Sofa.Measurements.Num(); ++m)
	{
		const FRTAHRIRMeasurementData& S = Sofa.Measurements[m];
		const FRTAHRIRMeasurementData& B = Bin.Measurements[m];

		const float AzDiff = FMath::Abs(FMath::Fmod(S.Azimuth - B.Azimuth + 540.f, 360.f) - 180.f);
		if (AzDiff > 1e-3f || !FMath::IsNearlyEqual(S.Elevation, B.Elevation, 1e-3f))
		{
			AddError(FString::Printf(TEXT("Direction %d differs: SOFA (%f, %f), bin (%f, %f)"),
				m, S.Azimuth, S.Elevation, B.Azimuth, B.Elevation));
			return false;
		}

		for (int32 n = 0; n < Sofa.Length; ++n)
		{
			if (!FMath::IsNearlyEqual(S.LeftSamples[n], B.LeftSamples[n], 1e-6f)
				|| !FMath::IsNearlyEqual(S.RightSamples[n], B.RightSamples[n], 1e-6f))
			{
				AddError(FString::Printf(TEXT("Direction %d, sample %d differs: SOFA (%f, %f), bin (%f, %f)"),
					m, n, S.LeftSamples[n], S.RightSamples[n], B.LeftSamples[n], B.RightSamples[n]));
				return false;
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRTAHRTFSofaEarsTest, "RTA.HRTF.Sofa.LeftEarIsLeft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRTAHRTFSofaEarsTest::RunTest(const FString& Parameters)
{
	FParsedHRTF Sofa;
	if (!LoadTestFile(*this, SofaTestFile, true, Sofa))
	{
		return true;
	}

	const int32 Left = FindDirection(Sofa, 90.f, 0.f);    // SOFA: +90 = left
	const int32 Right = FindDirection(Sofa, 270.f, 0.f);  // = -90, right
	if (!TestTrue(TEXT("Measurement at azimuth +90 exists"), Left != INDEX_NONE)
		|| !TestTrue(TEXT("Measurement at azimuth -90 exists"), Right != INDEX_NONE))
	{
		return false;
	}

	const FRTAHRIRMeasurementData& L = Sofa.Measurements[Left];
	const FRTAHRIRMeasurementData& R = Sofa.Measurements[Right];
	TestTrue(TEXT("Source on the left: left ear is louder"), Energy(L.LeftSamples) > Energy(L.RightSamples));
	TestTrue(TEXT("Source on the right: right ear is louder"), Energy(R.RightSamples) > Energy(R.LeftSamples));
	return true;
}

#endif
