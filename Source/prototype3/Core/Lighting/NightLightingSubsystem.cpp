#include "Core/Lighting/NightLightingSubsystem.h"
#include "Core/Lighting/NightLightingSettings.h"
#include "Core/Settings/PrototypeDisplaySettings.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITOR
void UNightLightingSettings::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (UWorld* World = Context.World(); World && World->HasBegunPlay())
			if (auto* Night = World->GetSubsystem<UNightLightingSubsystem>()) Night->ApplyNight();
}
#endif

UNightLightingSubsystem::UNightLightingSubsystem()
{
	static ConstructorHelpers::FObjectFinder<UTextureCube> Cube(TEXT("/Engine/EngineResources/GrayLightTextureCube.GrayLightTextureCube"));
	FlatSky = Cube.Object;
}

bool UNightLightingSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UNightLightingSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	ApplyNight();
}

void UNightLightingSubsystem::RefreshBrightness()
{
	if (!GEngine) return;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (UWorld* World = Context.World())
			if (auto* Night = World->GetSubsystem<UNightLightingSubsystem>()) Night->ApplyBrightness();
}

void UNightLightingSubsystem::ApplyBrightness()
{
	if (!Exposure) return;
	const auto* Settings = GetDefault<UNightLightingSettings>();
	Exposure->Settings.AutoExposureBias = Settings->ExposureCompensation
		+ GetDefault<UPrototypeDisplaySettings>()->ExposureOffset(Settings->PlayerBrightnessRange);
}

void UNightLightingSubsystem::ApplyNight()
{
	UWorld* World = GetWorld();
	if (!World || World->GetOutermost()->GetName().Contains(TEXT("/Variant_"))) return;
	const auto* Settings = GetDefault<UNightLightingSettings>();

	TActorIterator<ADirectionalLight> FoundMoon(World);
	ADirectionalLight* Moon = FoundMoon ? *FoundMoon : World->SpawnActor<ADirectionalLight>();
	if (Moon)
	{
		auto* Light = Moon->GetLightComponent();
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensity(Settings->MoonIntensity);
		Light->SetLightColor(Settings->MoonColor);
		Moon->SetActorRotation(Settings->MoonRotation());
	}

	TActorIterator<ASkyLight> FoundSky(World);
	ASkyLight* Sky = FoundSky ? *FoundSky : World->SpawnActor<ASkyLight>();
	if (Sky)
	{
		auto* Light = Sky->GetLightComponent();
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRealTimeCapture(false);
		Light->SourceType = SLS_SpecifiedCubemap;
		Light->SetCubemap(FlatSky);
		Light->SetIntensity(Settings->SkyIntensity);
		Light->SetLightColor(Settings->SkyColor);
		Light->MarkRenderStateDirty();
	}

	if (!Exposure) Exposure = World->SpawnActor<APostProcessVolume>();
	if (Exposure)
	{
		Exposure->bUnbound = true;
		Exposure->Priority = 100.f;
		FPostProcessSettings& View = Exposure->Settings;
		// Manual exposure stops Unreal from brightening dark scenes until they look like day.
		View.bOverride_AutoExposureMethod = true;
		View.AutoExposureMethod = AEM_Manual;
		View.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		View.AutoExposureApplyPhysicalCameraExposure = false;
		View.bOverride_AutoExposureBias = true;
		ApplyBrightness();
		View.bOverride_LumenSkylightLeaking = true;
		View.LumenSkylightLeaking = Settings->IndoorFill;
		// The project default lifts shadows by itself.
		View.bOverride_LocalExposureShadowContrastScale = true;
		View.LocalExposureShadowContrastScale = 1.f;
	}
}
