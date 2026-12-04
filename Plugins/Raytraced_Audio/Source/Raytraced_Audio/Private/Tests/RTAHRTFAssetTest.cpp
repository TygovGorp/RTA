#include "Misc/AutomationTest.h"
#include "Spatialization/RTAHRTFAsset.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Builds a .bin in memory, in the same layout convert_sofa.m writes.
	TArray<uint8> MakeBin(int32 NumDirections, int32 Length, int32 SampleRate)
	{
		TArray<uint8> Bytes;
		auto Append = [&Bytes](const void* Data, int32 NumBytes)
		{
			Bytes.Append(static_cast<const uint8*>(Data), NumBytes);
		};

		const int32 Header[3] = { NumDirections, Length, SampleRate };
		Append(Header, sizeof(Header));

		for (int32 d = 0; d < NumDirections; ++d)
		{
			const float Azimuth = 10.f * d;
			const float Elevation = -30.f + 20.f * d;
			Append(&Azimuth, sizeof(float));
			Append(&Elevation, sizeof(float));
			for (int32 i = 0; i < Length; ++i) { const float V = d + 0.01f * i;  Append(&V, sizeof(float)); }   // left
			for (int32 i = 0; i < Length; ++i) { const float V = -d - 0.01f * i; Append(&V, sizeof(float)); }   // right
		}
		return Bytes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRTAHRTFParseTest, "RTA.HRTF.ParseBinary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRTAHRTFParseTest::RunTest(const FString& Parameters)
{
	int32 SampleRate = 0;
	int32 Length = 0;
	TArray<FRTAHRIRMeasurementData> Measurements;
	FString Error;

	// A valid file parses with every value in the right place.
	const TArray<uint8> Valid = MakeBin(3, 4, 48000);
	TestTrue(TEXT("Valid file parses"), URTAHRTFAsset::ParseBinary(Valid, SampleRate, Length, Measurements, Error));
	TestEqual(TEXT("Sample rate"), SampleRate, 48000);
	TestEqual(TEXT("Length"), Length, 4);
	if (!TestEqual(TEXT("Directions"), Measurements.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("Azimuth of direction 2"), Measurements[2].Azimuth, 20.f);
	TestEqual(TEXT("Elevation of direction 2"), Measurements[2].Elevation, 10.f);
	TestEqual(TEXT("Left sample 3 of direction 1"), Measurements[1].LeftSamples[3], 1.03f);
	TestEqual(TEXT("Right sample 3 of direction 1"), Measurements[1].RightSamples[3], -1.03f);

	// A truncated file is refused instead of read past its end.
	TArray<uint8> Truncated = Valid;
	Truncated.SetNum(Truncated.Num() - 1);
	TestFalse(TEXT("Truncated file is refused"), URTAHRTFAsset::ParseBinary(Truncated, SampleRate, Length, Measurements, Error));

	// A header that claims far more data than the file holds is refused.
	TArray<uint8> HugeHeader = Valid;
	const int32 Huge = MAX_int32;
	FMemory::Memcpy(HugeHeader.GetData(), &Huge, sizeof(int32));
	TestFalse(TEXT("Oversized header is refused"), URTAHRTFAsset::ParseBinary(HugeHeader, SampleRate, Length, Measurements, Error));

	// Something that is not an HRTF file at all.
	const TArray<uint8> Garbage = { 1, 2, 3, 4, 5 };
	TestFalse(TEXT("Garbage is refused"), URTAHRTFAsset::ParseBinary(Garbage, SampleRate, Length, Measurements, Error));

	return true;
}

#endif
