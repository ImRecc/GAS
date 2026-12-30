// Copyright Epic Games, Inc. All Rights Reserved.

#include "CombatJuiceSubsystem.h"

#include "CombatEventBusSubsystem.h"
#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GASAudioSubsystem.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"

namespace CombatJuiceConstants
{
	const FName LayerWeaponWheel(TEXT("WeaponWheel"));
	const FName LayerHitstop(TEXT("Hitstop"));
	constexpr int32 PriorityWeaponWheel = 100;
	constexpr int32 PriorityHitstop = 50;
	constexpr double HitstopCooldownRealSec = 0.12;
}

bool UCombatJuiceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UCombatJuiceSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UCombatEventBusSubsystem* EventBus = InWorld.GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->OnActorDied.AddUniqueDynamic(this, &UCombatJuiceSubsystem::HandleBusActorDied);
		EventBus->OnCombatHitOccurred.AddUniqueDynamic(this, &UCombatJuiceSubsystem::HandleBusCombatHitOccurred);
		EventBus->OnWarningPulseRequested.AddUniqueDynamic(this, &UCombatJuiceSubsystem::HandleBusWarningPulseRequested);
	}
}

void UCombatJuiceSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->OnActorDied.RemoveDynamic(this, &UCombatJuiceSubsystem::HandleBusActorDied);
			EventBus->OnCombatHitOccurred.RemoveDynamic(this, &UCombatJuiceSubsystem::HandleBusCombatHitOccurred);
			EventBus->OnWarningPulseRequested.RemoveDynamic(this, &UCombatJuiceSubsystem::HandleBusWarningPulseRequested);
		}
	}
	ResetAllTransientEffects();
	Super::Deinitialize();
}

void UCombatJuiceSubsystem::HandleBusActorDied(AActor* DeadActor, AActor* KillerActor)
{
	if (!DeadActor)
	{
		return;
	}
	if (const APawn* DeadPawn = Cast<APawn>(DeadActor); DeadPawn && DeadPawn->IsPlayerControlled())
	{
		SetWeaponWheelSlowMo(false);
		return;
	}
	if (!HasActiveDeathDissolve(DeadActor))
	{
		TriggerDeathDissolve(DeadActor, 0.85f);
	}
	if (const APawn* KillerPawn = Cast<APawn>(KillerActor); KillerPawn && KillerPawn->IsPlayerControlled())
	{
		TriggerHitstop(0.045f, 0.06f);
	}
}

void UCombatJuiceSubsystem::HandleBusCombatHitOccurred(
	AActor* InstigatorActor,
	AActor* VictimActor,
	bool bIsWeakspot,
	float EffectiveDamage,
	bool bVictimDiedNow,
	FVector HitLocation,
	FVector HitNormal,
	EPhysicalSurface VictimSurface)
{
	if (!VictimActor || InstigatorActor == VictimActor)
	{
		return;
	}
	if (const APawn* VictimPawn = Cast<APawn>(VictimActor); VictimPawn && VictimPawn->IsPlayerControlled())
	{
		return;
	}
	TriggerHitFlash(VictimActor, bIsWeakspot ? 0.15f : 0.10f, 1.0f);
	if (const APawn* InstPawn = Cast<APawn>(InstigatorActor); InstPawn && InstPawn->IsPlayerControlled())
	{
		if (bIsWeakspot || EffectiveDamage >= 28.0f)
		{
			TriggerHitstop(bIsWeakspot ? 0.025f : 0.028f, 0.06f);
		}
	}
}

void UCombatJuiceSubsystem::HandleBusWarningPulseRequested(AActor* TargetActor, float PulseAlpha)
{
	SetWarningPulseCPD(TargetActor, PulseAlpha);
}

void UCombatJuiceSubsystem::ResetAllTransientEffects()
{
	TimeDilationLayers.Empty();
	ActiveCPDAnims.Empty();
	for (FTransientBeamAnim& Beam : ActiveTransientBeams)
	{
		if (UStaticMeshComponent* Comp = Beam.MeshComp.Get())
		{
			if (IsValid(Comp))
			{
				Comp->DestroyComponent();
			}
		}
	}
	ActiveTransientBeams.Empty();

	for (FTransientLightAnim& Light : ActiveTransientLights)
	{
		if (UPointLightComponent* Comp = Light.LightComp.Get())
		{
			if (IsValid(Comp))
			{
				Comp->DestroyComponent();
			}
		}
	}
	ActiveTransientLights.Empty();
	LastHitstopRealTime = -10.0;

	if (UWorld* World = GetWorld())
	{
		if (!World->bIsTearingDown && World->GetWorldSettings())
		{
			UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
		}
	}
}

TStatId UCombatJuiceSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCombatJuiceSubsystem, STATGROUP_Tickables);
}

void UCombatJuiceSubsystem::Tick(float DeltaTime)
{
	const double NowReal = FPlatformTime::Seconds();

	// 1. 推进真实壁钟时间下的顿帧层（不受 0.05x/0.15x 时间膨胀影响）
	bool bLayersChanged = false;
	for (auto It = TimeDilationLayers.CreateIterator(); It; ++It)
	{
		if (It.Value().ExpireRealTime >= 0.0 && NowReal >= It.Value().ExpireRealTime)
		{
			It.RemoveCurrent();
			bLayersChanged = true;
		}
	}
	if (bLayersChanged)
	{
		ApplyResolvedTimeDilation();
	}

	// 2. 推进零 MID CPD 动画（HitFlash / DeathDissolve）、瞬态弹道与瞬态点光源
	if (ActiveCPDAnims.Num() == 0 && ActiveTransientBeams.Num() == 0 && ActiveTransientLights.Num() == 0)
	{
		return;
	}

	const float UnscaledDt = FMath::Clamp(static_cast<float>(FApp::GetDeltaTime()), 0.001f, 0.05f);
	for (int32 i = ActiveCPDAnims.Num() - 1; i >= 0; --i)
	{
		FCPDAnimation& Anim = ActiveCPDAnims[i];
		AActor* Actor = Anim.Actor.Get();
		if (!IsValid(Actor))
		{
			ActiveCPDAnims.RemoveAtSwap(i);
			continue;
		}

		Anim.ElapsedSec += UnscaledDt;
		const float Alpha = FMath::Clamp(Anim.ElapsedSec / FMath::Max(0.01f, Anim.DurationSec), 0.0f, 1.0f);
		const float Value = FMath::Lerp(Anim.StartValue, Anim.EndValue, Alpha);
		WriteActorCPD(Actor, Anim.ChannelIndex, Value);

		if (Alpha >= 1.0f)
		{
			ActiveCPDAnims.RemoveAtSwap(i);
		}
	}

	for (int32 i = ActiveTransientBeams.Num() - 1; i >= 0; --i)
	{
		FTransientBeamAnim& Beam = ActiveTransientBeams[i];
		UStaticMeshComponent* Comp = Beam.MeshComp.Get();
		if (!IsValid(Comp))
		{
			ActiveTransientBeams.RemoveAtSwap(i);
			continue;
		}

		Beam.ElapsedSec += UnscaledDt;
		const float Alpha = FMath::Clamp(Beam.ElapsedSec / FMath::Max(0.01f, Beam.DurationSec), 0.0f, 1.0f);
		if (Beam.bFadeOut)
		{
			Comp->SetCustomPrimitiveDataFloat(3, FMath::Lerp(Beam.StartEmissive, 0.0f, Alpha));
		}

		if (Alpha >= 1.0f)
		{
			Comp->DestroyComponent();
			ActiveTransientBeams.RemoveAtSwap(i);
		}
	}

	for (int32 i = ActiveTransientLights.Num() - 1; i >= 0; --i)
	{
		FTransientLightAnim& Light = ActiveTransientLights[i];
		UPointLightComponent* Comp = Light.LightComp.Get();
		if (!IsValid(Comp))
		{
			ActiveTransientLights.RemoveAtSwap(i);
			continue;
		}

		Light.ElapsedSec += UnscaledDt;
		if (Light.ElapsedSec >= FMath::Max(0.015f, Light.DurationSec))
		{
			Comp->DestroyComponent();
			ActiveTransientLights.RemoveAtSwap(i);
		}
	}
}

void UCombatJuiceSubsystem::SetSlowMoLayer(FName LayerName, float TimeDilation, int32 Priority)
{
	if (LayerName.IsNone())
	{
		return;
	}

	FTimeDilationLayer& Layer = TimeDilationLayers.FindOrAdd(LayerName);
	Layer.Dilation = FMath::Clamp(TimeDilation, 0.01f, 2.0f);
	Layer.Priority = Priority;
	Layer.ExpireRealTime = -1.0;

	ApplyResolvedTimeDilation();
}

void UCombatJuiceSubsystem::ClearSlowMoLayer(FName LayerName)
{
	if (TimeDilationLayers.Remove(LayerName) > 0)
	{
		ApplyResolvedTimeDilation();
	}
}

void UCombatJuiceSubsystem::SetWeaponWheelSlowMo(bool bActive, float SlowMoScale)
{
	if (bActive)
	{
		// 武器轮盘为高优先级，自动覆盖正在播放的短暂 Hitstop
		SetSlowMoLayer(CombatJuiceConstants::LayerWeaponWheel, SlowMoScale, CombatJuiceConstants::PriorityWeaponWheel);
	}
	else
	{
		ClearSlowMoLayer(CombatJuiceConstants::LayerWeaponWheel);
	}
}

bool UCombatJuiceSubsystem::TriggerHitstop(float DurationRealSec, float HitstopTimeScale)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return false;
	}

	const double NowReal = FPlatformTime::Seconds();
	if ((NowReal - LastHitstopRealTime) < CombatJuiceConstants::HitstopCooldownRealSec)
	{
		return false;
	}

	// 若已存在更高优先级的慢动作层（如武器轮盘），绝不抢占时间膨胀
	for (const auto& Pair : TimeDilationLayers)
	{
		if (Pair.Value.Priority > CombatJuiceConstants::PriorityHitstop)
		{
			return false;
		}
	}

	// 兼容保护：即使武器轮盘蓝图暂未接入 SetWeaponWheelSlowMo，压闷+极低全局时速下也绝不覆盖
	if (const UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		if (AudioSub->IsMusicMuffled() && UGameplayStatics::GetGlobalTimeDilation(World) <= 0.25f)
		{
			return false;
		}
	}

	LastHitstopRealTime = NowReal;

	FTimeDilationLayer& Layer = TimeDilationLayers.FindOrAdd(CombatJuiceConstants::LayerHitstop);
	Layer.Dilation = FMath::Clamp(HitstopTimeScale, 0.01f, 0.5f);
	Layer.Priority = CombatJuiceConstants::PriorityHitstop;
	Layer.ExpireRealTime = NowReal + static_cast<double>(FMath::Clamp(DurationRealSec, 0.015f, 0.15f));

	ApplyResolvedTimeDilation();
	return true;
}

void UCombatJuiceSubsystem::ApplyResolvedTimeDilation()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	float TargetDilation = 1.0f;
	int32 BestPriority = MIN_int32;

	for (const auto& Pair : TimeDilationLayers)
	{
		if (Pair.Value.Priority >= BestPriority)
		{
			BestPriority = Pair.Value.Priority;
			TargetDilation = Pair.Value.Dilation;
		}
	}

	UGameplayStatics::SetGlobalTimeDilation(World, TargetDilation);
}

void UCombatJuiceSubsystem::WriteActorCPD(AActor* TargetActor, int32 ChannelIndex, float Value)
{
	if (!IsValid(TargetActor) || ChannelIndex < 0)
	{
		return;
	}

	TInlineComponentArray<UMeshComponent*> Meshes(TargetActor);
	for (UMeshComponent* Mesh : Meshes)
	{
		if (Mesh)
		{
			Mesh->SetCustomPrimitiveDataFloat(ChannelIndex, Value);
		}
	}
}

void UCombatJuiceSubsystem::UpsertCPDAnimation(AActor* TargetActor, int32 ChannelIndex, float DurationSec, float StartValue, float EndValue)
{
	if (!IsValid(TargetActor))
	{
		return;
	}

	WriteActorCPD(TargetActor, ChannelIndex, StartValue);

	for (FCPDAnimation& Existing : ActiveCPDAnims)
	{
		if (Existing.Actor.Get() == TargetActor && Existing.ChannelIndex == ChannelIndex)
		{
			Existing.ElapsedSec = 0.0f;
			Existing.DurationSec = FMath::Max(0.01f, DurationSec);
			Existing.StartValue = StartValue;
			Existing.EndValue = EndValue;
			return;
		}
	}

	FCPDAnimation NewAnim;
	NewAnim.Actor = TargetActor;
	NewAnim.ChannelIndex = ChannelIndex;
	NewAnim.ElapsedSec = 0.0f;
	NewAnim.DurationSec = FMath::Max(0.01f, DurationSec);
	NewAnim.StartValue = StartValue;
	NewAnim.EndValue = EndValue;
	ActiveCPDAnims.Add(NewAnim);
}

void UCombatJuiceSubsystem::TriggerHitFlash(AActor* TargetActor, float DurationSec, float PeakIntensity)
{
	UpsertCPDAnimation(TargetActor, CPD_HitFlashIndex, DurationSec, PeakIntensity, 0.0f);
}

void UCombatJuiceSubsystem::TriggerDeathDissolve(AActor* DeadActor, float DurationSec)
{
	UpsertCPDAnimation(DeadActor, CPD_DeathDissolveIndex, DurationSec, 0.0f, 1.0f);
}

void UCombatJuiceSubsystem::SetWarningPulseCPD(AActor* TargetActor, float PulseAlpha)
{
	WriteActorCPD(TargetActor, CPD_WarningPulseIndex, FMath::Clamp(PulseAlpha, 0.0f, 1.0f));
}

void UCombatJuiceSubsystem::SetRimLightIntensityCPD(AActor* TargetActor, float RimIntensity)
{
	WriteActorCPD(TargetActor, CPD_RimIntensityIndex, FMath::Clamp(RimIntensity, 0.0f, 5.0f));
}

void UCombatJuiceSubsystem::RegisterTransientBeam(UStaticMeshComponent* BeamComp, float DurationSec, float StartEmissive, bool bFadeOut)
{
	if (!IsValid(BeamComp))
	{
		return;
	}

	FTransientBeamAnim Anim;
	Anim.MeshComp = BeamComp;
	Anim.ElapsedSec = 0.0f;
	Anim.DurationSec = FMath::Max(0.015f, DurationSec);
	Anim.StartEmissive = StartEmissive;
	Anim.bFadeOut = bFadeOut;
	ActiveTransientBeams.Add(Anim);
}

void UCombatJuiceSubsystem::RegisterTransientLight(UPointLightComponent* LightComp, float DurationSec)
{
	if (!IsValid(LightComp))
	{
		return;
	}

	FTransientLightAnim Anim;
	Anim.LightComp = LightComp;
	Anim.ElapsedSec = 0.0f;
	Anim.DurationSec = FMath::Max(0.015f, DurationSec);
	ActiveTransientLights.Add(Anim);
}

void UCombatJuiceSubsystem::ApplyBotColorTheme(AActor* TargetActor, FLinearColor ArmorTint, float TintStrength, FLinearColor AccentEmissive)
{
	if (!IsValid(TargetActor))
	{
		return;
	}

	const float ClampedStrength = FMath::Clamp(TintStrength, 0.0f, 1.0f);
	TInlineComponentArray<UMeshComponent*> Meshes(TargetActor);
	for (UMeshComponent* Mesh : Meshes)
	{
		if (!Mesh)
		{
			continue;
		}
		Mesh->SetCustomPrimitiveDataFloat(CPD_ArmorTintRIndex, ArmorTint.R);
		Mesh->SetCustomPrimitiveDataFloat(CPD_ArmorTintGIndex, ArmorTint.G);
		Mesh->SetCustomPrimitiveDataFloat(CPD_ArmorTintBIndex, ArmorTint.B);
		Mesh->SetCustomPrimitiveDataFloat(CPD_ArmorTintStrengthIndex, ClampedStrength);
		Mesh->SetCustomPrimitiveDataFloat(CPD_AccentRIndex, AccentEmissive.R);
		Mesh->SetCustomPrimitiveDataFloat(CPD_AccentGIndex, AccentEmissive.G);
		Mesh->SetCustomPrimitiveDataFloat(CPD_AccentBIndex, AccentEmissive.B);
	}
}

bool UCombatJuiceSubsystem::HasActiveDeathDissolve(const AActor* TargetActor) const
{
	if (!TargetActor)
	{
		return false;
	}
	for (const FCPDAnimation& Anim : ActiveCPDAnims)
	{
		if (Anim.Actor.Get() == TargetActor && Anim.ChannelIndex == CPD_DeathDissolveIndex)
		{
			return true;
		}
	}
	return false;
}

void UCombatJuiceSubsystem::ApplyDeathDissolveOverlay(AActor* DeadActor, UMaterialInterface* DissolveMaterial, float DurationSec)
{
	if (!IsValid(DeadActor))
	{
		return;
	}

	if (DissolveMaterial)
	{
		TInlineComponentArray<UMeshComponent*> Meshes(DeadActor);
		for (UMeshComponent* Mesh : Meshes)
		{
			if (!Mesh || Mesh->bHiddenInGame)
			{
				continue;
			}
			const int32 NumMats = Mesh->GetNumMaterials();
			for (int32 SlotIdx = 0; SlotIdx < NumMats; ++SlotIdx)
			{
				Mesh->SetMaterial(SlotIdx, DissolveMaterial);
			}
		}
	}

	TriggerDeathDissolve(DeadActor, DurationSec);
}
