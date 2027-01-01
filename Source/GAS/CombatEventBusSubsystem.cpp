// Copyright Epic Games, Inc. All Rights Reserved.

#include "CombatEventBusSubsystem.h"

#include "Engine/World.h"

bool UCombatEventBusSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (const UWorld* World = Cast<UWorld>(Outer))
	{
		return World->IsGameWorld();
	}
	return false;
}

void UCombatEventBusSubsystem::BroadcastActorDied(AActor* DeadActor, AActor* KillerActor)
{
	OnActorDied.Broadcast(DeadActor, KillerActor);
}

void UCombatEventBusSubsystem::BroadcastCombatBark(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale)
{
	OnCombatBarkRequested.Broadcast(SpeakerActor, BarkEvent, VolumeScale);
}

void UCombatEventBusSubsystem::BroadcastBotTacticalEvent(AActor* BotActor, FGameplayTag EventTag, FVector WorldLocation)
{
	OnBotTacticalEvent.Broadcast(BotActor, EventTag, WorldLocation);
}

void UCombatEventBusSubsystem::BroadcastVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg)
{
	OnVisorImpulseRequested.Broadcast(LinearVelocityPx, RollVelocityDeg);
}

void UCombatEventBusSubsystem::BroadcastPlayerLowHealthChanged(bool bIsLowHealth)
{
	OnPlayerLowHealthChanged.Broadcast(bIsLowHealth);
}

void UCombatEventBusSubsystem::BroadcastCombatHit(
	AActor* InstigatorActor,
	AActor* VictimActor,
	bool bIsWeakspot,
	float EffectiveDamage,
	bool bVictimDiedNow,
	FVector HitLocation,
	FVector HitNormal,
	EPhysicalSurface VictimSurface)
{
	OnCombatHitOccurred.Broadcast(InstigatorActor, VictimActor, bIsWeakspot, EffectiveDamage, bVictimDiedNow, HitLocation, HitNormal, VictimSurface);
}

void UCombatEventBusSubsystem::BroadcastGameplaySFX(
	EGASFeedbackEvent EventType,
	FVector Location,
	AActor* ContextActor,
	float VolumeScale,
	float PitchScale)
{
	OnGameplaySFXRequested.Broadcast(EventType, Location, ContextActor, VolumeScale, PitchScale);
}

void UCombatEventBusSubsystem::BroadcastSurfaceFeedback

(
	EGASFeedbackEvent EventType,
	EPhysicalSurface SurfaceType,
	FVector Location,
	FVector Normal,
	AActor* ContextActor,
	float VolumeScale,
	float PitchScale,
	USceneComponent* AttachedTo)
{
	OnSurfaceFeedbackRequested.Broadcast(EventType, SurfaceType, Location, Normal, ContextActor, VolumeScale, PitchScale, AttachedTo);
}

void UCombatEventBusSubsystem::BroadcastManagedLoop(
	AActor* OwnerActor,
	bool bStart,
	EGASFeedbackEvent EventType,
	FName LoopKey,
	bool bAutoDetectSurface,
	EPhysicalSurface OverrideSurface,
	float FadeSeconds,
	float VolumeScale)
{
	OnManagedLoopRequested.Broadcast(OwnerActor, bStart, EventType, LoopKey, bAutoDetectSurface, OverrideSurface, FadeSeconds, VolumeScale);
}

void UCombatEventBusSubsystem::BroadcastManagedLoopModulation(
	AActor* OwnerActor,
	FName LoopKey,
	FName FloatParamName,
	float FloatParamValue,
	float PitchMultiplier,
	float VolumeMultiplier,
	float LowPassCutoffHz)
{
	OnManagedLoopModulationRequested.Broadcast(OwnerActor, LoopKey, FloatParamName, FloatParamValue, PitchMultiplier, VolumeMultiplier, LowPassCutoffHz);
}

void UCombatEventBusSubsystem::BroadcastThreatPriorityDuck(float HoldSeconds, float MusicDuckMult, float PlayerSFXScale)
{
	OnThreatPriorityDuckRequested.Broadcast(HoldSeconds, MusicDuckMult, PlayerSFXScale);
}

void UCombatEventBusSubsystem::BroadcastWarningPulse(AActor* TargetActor, float PulseAlpha)
{
	OnWarningPulseRequested.Broadcast(TargetActor, PulseAlpha);
}

void UCombatEventBusSubsystem::BroadcastEncounterMusicStateChanged(bool bActive, bool bIsClimax)
{
	OnEncounterMusicStateChanged.Broadcast(bActive, bIsClimax);
}

void UCombatEventBusSubsystem::BroadcastMusicDuckRequested(float HoldSeconds, float DuckMultiplier)
{
	OnMusicDuckRequested.Broadcast(HoldSeconds, DuckMultiplier);
}

void UCombatEventBusSubsystem::BroadcastMusicMuffleChanged(FName Reason, bool bEnable)
{
	OnMusicMuffleChanged.Broadcast(Reason, bEnable);
}

void UCombatEventBusSubsystem::BroadcastClearMusicSuppression()
{
	OnMusicSuppressionClearRequested.Broadcast();
}
