#pragma once
#include "AudioDevice.h"
#include "Tracing/RaytraceManager.h"
#include "Occlusion/RTAOcclusionSourceSettings.h"

class FRaytracedOcclusionFactory : public IAudioOcclusionFactory
{
public:
		virtual FString GetDisplayName() override { return TEXT("RaytracedOcclusion"); }
	virtual bool SupportsPlatform(const FString& PlatformName) override { return true; }
	virtual TAudioOcclusionPtr CreateNewOcclusionPlugin(FAudioDevice* OwningDevice) override;
	
	virtual UClass* GetCustomOcclusionSettingsClass() const override
	{
		return URTAOcclusionSourceSettings::StaticClass();
	}
	
	void SetAudioPluginListenerPtr(TAudioPluginListenerPtr Ptr) { AudioPluginListenerPtr = Ptr; }
	void SetRTManagerMapPtr(TMap<FAudioDevice*, TSharedPtr<FRaytraceManager>>* Ptr) { RTManagerMapPtr = Ptr; }
	
private:
	TAudioPluginListenerPtr AudioPluginListenerPtr = nullptr;
	TMap<FAudioDevice*, TSharedPtr<FRaytraceManager>>* RTManagerMapPtr = nullptr;
};
