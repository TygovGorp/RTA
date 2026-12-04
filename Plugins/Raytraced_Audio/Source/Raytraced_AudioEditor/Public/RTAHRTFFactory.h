#pragma once

#include "CoreMinimal.h"
#include "EditorReimportHandler.h"
#include "Factories/Factory.h"
#include "RTAHRTFFactory.generated.h"


UCLASS(hidecategories = Object)
class URTAHRTFBinFactory : public UFactory
{
	GENERATED_BODY()

public:
	URTAHRTFBinFactory();

	/** .bin is a generic extension, so only files whose header matches their size are claimed. */
	virtual bool FactoryCanImport(const FString& Filename) override;

	virtual UObject* FactoryCreateBinary(
		UClass* InClass,
		UObject* InParent,
		FName InName,
		EObjectFlags Flags,
		UObject* Context,
		const TCHAR* Type,
		const uint8*& Buffer,
		const uint8* BufferEnd,
		FFeedbackContext* Warn) override;
};

UCLASS(hidecategories = Object)
class URTAHRTFSofaFactory : public UFactory, public FReimportHandler
{
	GENERATED_BODY()

public:
	URTAHRTFSofaFactory();

	virtual UObject* FactoryCreateBinary(
		UClass* InClass,
		UObject* InParent,
		FName InName,
		EObjectFlags Flags,
		UObject* Context,
		const TCHAR* Type,
		const uint8*& Buffer,
		const uint8* BufferEnd,
		FFeedbackContext* Warn) override;


	virtual bool CanReimport(UObject* Obj, TArray<FString>& OutFilenames) override;
	virtual EReimportResult::Type Reimport(UObject* Obj) override;
	virtual int32 GetPriority() const override { return ImportPriority; }
};
