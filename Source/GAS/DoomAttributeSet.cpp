#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "CombatEventBusSubsystem.h"
#include "EnemyCombatDirector.h"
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

				// 严格原子清场顺序 1 -> 7：先上锁 State.Dead + 取消全部 GA + 停 AI 大脑 -> 通知音效/导演/总线 -> 再触发死亡表现，绝不覆写长溶解
				FGameplayTag DeathTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"));
				UAbilitySystemComponent* OwningASC = OwningActor->FindComponentByClass<UAbilitySystemComponent>();
				if (OwningASC)
				{
					OwningASC->AddLooseGameplayTag(DeathTag);
					OwningASC->CancelAllAbilities();
				}

				FGameplayEventData Payload;
				Payload.Instigator = Data.EffectSpec.GetEffectContext().GetOriginalInstigator();
				AActor* Killer = Payload.Instigator ? const_cast<AActor*>(Payload.Instigator.Get()) : nullptr;
				UWorld* World = OwningActor->GetWorld();
				UCombatEventBusSubsystem* EventBus = World ? World->GetSubsystem<UCombatEventBusSubsystem>() : nullptr;

				if (DoomChar)
				{
					if (!DoomChar->IsPlayerControlled())
					{
						if (AAIController* AIC = Cast<AAIController>(DoomChar->GetController()))
						{
							AIC->StopMovement();
							AIC->ClearFocus(EAIFocusPriority::Gameplay);
							if (UBrainComponent* Brain = AIC->GetBrainComponent())
							{
								Brain->StopLogic(TEXT("ActorDied"));
							}
						}
						DoomChar->ClearPostShotCoverWindow();
						if (UEnemyCombatDirector* Director = World ? World->GetSubsystem<UEnemyCombatDirector>() : nullptr)
						{
							Director->NotifyAllyDied(OwningActor);
						}
					}

					UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(OwningActor, DeathTag, Payload);
					DoomChar->OnCharacterDeath(Killer);
					DoomChar->OnCharacterDied.Broadcast(DoomChar, Killer);

					// 最后广播 EventBus::OnActorDied，确保 PrepareUnifiedDeath 已先启动 Masked 溶解（Audio/Juice 单向订阅处理）
					if (EventBus)
					{
						EventBus->BroadcastActorDied(DoomChar, Killer);
					}
				}
				else
				{
					UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(OwningActor, DeathTag, Payload);
				}
			}
		}

		// 玩家低血量压闷联动（< 30% HP 压低音乐低通，回血后自动恢复）
		if (APawn* OwningPawn = Cast<APawn>(GetOwningActor()))
		{
			if (OwningPawn->IsPlayerControlled())
			{
				if (UCombatEventBusSubsystem* EventBus = OwningPawn->GetWorld() ? OwningPawn->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
				{
					const float MaxHp = FMath::Max(1.0f, GetMaxHealth());
					const float CurHp = GetHealth();
					const bool bLowHealth = (CurHp > 0.0f) && ((CurHp / MaxHp) < 0.30f);
					EventBus->BroadcastPlayerLowHealthChanged(bLowHealth);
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
