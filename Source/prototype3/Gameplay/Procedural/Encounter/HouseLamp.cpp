#include "Gameplay/Procedural/Encounter/HouseLamp.h"
#include "Core/Lighting/NightLightingSettings.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

AHouseLamp::AHouseLamp()
{
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	auto Part = [this](const TCHAR* Name, UStaticMesh* Mesh)
	{
		auto* Component = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Component->SetupAttachment(GetRootComponent());
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		return Component;
	};
	Stem = Part(TEXT("Stem"), Cylinder.Object);
	Shade = Part(TEXT("Shade"), Cone.Object);
	Bulb = Part(TEXT("Bulb"), Sphere.Object);
	Bulb->SetCastShadow(false);
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(GetRootComponent());
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetVisibility(false);
}

void AHouseLamp::Setup(const FHouseLampPlan& Plan)
{
	const auto* Lighting = GetDefault<UNightLightingSettings>();
	State = Plan.State;
	Random.Initialize(Plan.Seed);
	// Engine shapes are 100 cm across. Roof lamps hang down from the ceiling; desk lamps stand on the surface.
	const float Stand = Plan.bDesk ? 30.f : -35.f;
	Stem->SetRelativeLocation(FVector(0, 0, Stand * .5f));
	Stem->SetRelativeScale3D(FVector(.025f, .025f, FMath::Abs(Stand) / 100.f));
	Shade->SetRelativeLocation(FVector(0, 0, Stand));
	Shade->SetRelativeScale3D(Plan.bDesk ? FVector(.24f, .24f, .16f) : FVector(.45f, .45f, .2f));
	const float Under = Stand - (Plan.bDesk ? 9.f : 11.f);
	Bulb->SetRelativeLocation(FVector(0, 0, Under));
	Bulb->SetRelativeScale3D(FVector(.07f));
	Light->SetRelativeLocation(FVector(0, 0, Under - 7.f));
	Light->SetIntensity(Plan.bDesk ? Lighting->DeskLampIntensity : Lighting->CeilingLampIntensity);
	Light->SetAttenuationRadius(Plan.bDesk ? 500.f : 900.f);
	Light->SetLightColor(Lighting->LampColor);
	for (UStaticMeshComponent* Part : {Stem.Get(), Shade.Get()})
		if (auto* Material = Part->CreateAndSetMaterialInstanceDynamic(0)) Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(.03f, .03f, .028f));
	SetLit(State == EHouseLampState::Steady || State == EHouseLampState::CutsOut);
	if (State == EHouseLampState::CutsOut || State == EHouseLampState::FlashesOn)
		GetWorldTimerManager().SetTimer(Timer, this, &AHouseLamp::Flicker, Random.FRandRange(1.f, 8.f), false);
}

bool AHouseLamp::IsLit() const { return Light->IsVisible(); }
void AHouseLamp::SetLit(bool bLit) { Light->SetVisibility(bLit); }

void AHouseLamp::Flicker()
{
	const bool bRestsOn = State == EHouseLampState::CutsOut;
	if (BurstLeft == 0) BurstLeft = Random.RandRange(1, 4) * 2; // An even count ends in the resting state.
	SetLit(!IsLit());
	--BurstLeft;
	float Next;
	if (BurstLeft == 0) Next = bRestsOn ? Random.FRandRange(2.f, 12.f) : Random.FRandRange(6.f, 25.f);
	else if (IsLit() != bRestsOn && Random.FRand() < .25f) Next = Random.FRandRange(.4f, 1.8f); // Sometimes it holds.
	else Next = Random.FRandRange(.04f, .18f);
	GetWorldTimerManager().SetTimer(Timer, this, &AHouseLamp::Flicker, Next, false);
}
