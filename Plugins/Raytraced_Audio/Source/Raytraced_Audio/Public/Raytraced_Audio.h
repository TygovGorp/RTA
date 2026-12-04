#pragma once

#include "Core/AudioPluginListener.h"
#include "Modules/ModuleManager.h"

#include "Occlusion/OcclusionFactory.h"
#include "Tracing/RaytraceManager.h"
#include "Reverb/ReverbFactory.h"
#include "SourceDataOverride/SourceDataOverrideFactory.h"
#include "Spatialization/SpatializationFactory.h"

class FRaytracedAudioModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TMap<FAudioDevice*, TSharedPtr<FRaytraceManager>> RTManagerMap;

	TSharedPtr<FAudioPluginListener> AudioPluginListener;
	FRaytracedSpatializationFactory SpatializationFactory;
	FRaytracedOcclusionFactory OcclusionFactory;
	FRaytracedReverbFactory ReverbFactory;
	FRaytracedSourceDataOverrideFactory SourceDataOverrideFactory;

	TUniquePtr<FAutoConsoleCommand> DumpEchogramCommand;
	TUniquePtr<FAutoConsoleCommand> TestFDNCommand;

	FDelegateHandle WorldInitializedActorsHandle;
	FDelegateHandle WorldBeginTearDownHandle;
};
