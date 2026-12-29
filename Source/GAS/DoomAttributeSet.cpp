#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "CombatJuiceSubsystem.h"
#include "EnemyCombatDirector.h"
#include "GASAudioSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffectExtension.h"
#include "GameplayTagsModule.h"
#include "AbilitySystemBlueprintLibrary.h"

UDoomAttributeSet::UDoomAttributeSet()
{
	// 默认赋予健康的初始属性，确保任何新创建的角色（敌人/玩家）一出生就拥有 100 满血！
	InitHealth(100.0f);
	InitMaxHealth(100.0f);
	InitJumpCount(1.0f);
	InitMaxJumpCount(1.0f);
	InitDashCount(2.0f);
	InitMaxDashCount(2.0f);
}

void UDoomAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	// Clamp Health so that UI queries never show values outside [0, MaxHealth]
	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxHealth());
	}
	else if (Attribute == GetJumpCountAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxJumpCount());
	}
	else if (Attribute == GetDashCountAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.f, GetMaxDashCount());
	}
}

void UDoomAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	// --- Health clamping & death ---
	if (Data.EvaluatedData.Attribute == GetHealthAttribute())
	{
		SetHealth(FMath::Clamp(GetHealth(), 0.f, GetMaxHealth()));

		if (GetHealth() <= 0.f)
		{
			// Broadcast a GameplayEvent so Blueprints can react to death
			if (AActor* OwningActor = GetOwningActor())
			{
				ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(OwningActor);
				if (DoomChar)
				{
					if (DoomChar->bIsDead)
					{
						return;
					}
					DoomChar->bIsDead = true;
				}

				FGameplayTag DeathTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"));
				FGameplayEventData Payload;
				Payload.Instigator = Data.EffectSpec.GetEffectContext().GetOriginalInstigator();
				UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(OwningActor, DeathTag, Payload);

				// 直接调用 Character 的死亡实现事件，省去蓝图监听 GameplayEvent 的繁琐
				AActor* Killer = Payload.Instigator ? const_cast<AActor*>(Payload.Instigator.Get()) : nullptr;
				if (DoomChar)
				{
					DoomChar->OnCharacterDeath(Killer);
					DoomChar->OnCharacterDied.Broadcast(DoomChar, Killer);

					if (UGASAudioSubsystem* AudioSub = OwningActor->GetWorld() ? OwningActor->GetWorld()->GetSubsystem<UGASAudioSubsystem>() : nullptr)
					{
						AudioSub->NotifyCombatKill(Killer, OwningActor);
						AudioSub->StopAllManagedLoopsForActor(OwningActor, 0.1f);
					}

					if (!DoomChar->IsPlayerControlled())
					{
						if (UEnemyCombatDirector* Director = OwningActor->GetWorld() ? OwningActor->GetWorld()->GetSubsystem<UEnemyCombatDirector>() : nullptr)
						{
							Director->NotifyAllyDied(OwningActor);
						}
						if (UCombatJuiceSubsystem* JuiceSub = OwningActor->GetWorld() ? OwningActor->GetWorld()->GetSubsystem<UCombatJuiceSubsystem>() : nullptr)
						{
							JuiceSub->TriggerDeathDissolve(DoomChar, 0.85f);
							if (const APawn* KillerPawn = Cast<APawn>(Killer); KillerPawn && KillerPawn->IsPlayerControlled())
							{
								JuiceSub->TriggerHitstop(0.045f, 0.06f);
							}
						}
					}
				}

				// 将 State.Dead 挂载到 ASC 上作为物理门锁标签
				if (UAbilitySystemComponent* ASC = OwningActor->FindComponentByClass<UAbilitySystemComponent>())
				{
					ASC->AddLooseGameplayTag(DeathTag);
				}
			}
		}

		// 玩家低血量压闷联动（< 30% HP 压低音乐低通，回血后自动恢复）
		if (APawn* OwningPawn = Cast<APawn>(GetOwningActor()))
		{
			if (OwningPawn->IsPlayerControlled())
			{
				if (UGASAudioSubsystem* AudioSub = OwningPawn->GetWorld() ? OwningPawn->GetWorld()->GetSubsystem<UGASAudioSubsystem>() : nullptr)
				{
					const float MaxHp = FMath::Max(1.0f, GetMaxHealth());
					const float CurHp = GetHealth();
					const bool bLowHealth = (CurHp > 0.0f) && ((CurHp / MaxHp) < 0.30f);
					AudioSub->SetMusicMuffled(bLowHealth, FName(TEXT("LowHealth")));
				}
			}
		}
	}
	// --- JumpCount clamping ---
	else if (Data.EvaluatedData.Attribute == GetJumpCountAttribute())
	{
		SetJumpCount(FMath::Clamp(GetJumpCount(), 0.f, GetMaxJumpCount()));
	}
	// --- DashCount clamping ---
	else if (Data.EvaluatedData.Attribute == GetDashCountAttribute())
	{
		SetDashCount(FMath::Clamp(GetDashCount(), 0.f, GetMaxDashCount()));
	}
}
