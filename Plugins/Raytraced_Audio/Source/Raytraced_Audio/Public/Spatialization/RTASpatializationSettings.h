#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RTASpatializationSettings.generated.h"

class URTAHRTFAsset;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Raytraced Audio Spatialization"))
class RAYTRACED_AUDIO_API URTASpatializationSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "HRTF")
	TSoftObjectPtr<URTAHRTFAsset> HRTF;

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
};
