// Copyright Epic Games, Inc. All Rights Reserved.

#include "GAS.h"
#include "Modules/ModuleManager.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "GASGameplayDebuggerCategory.h"
#include "GameplayDebugger.h"
#endif

class FGASModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FDefaultGameModuleImpl::StartupModule();
#if WITH_GAMEPLAY_DEBUGGER
		if (IGameplayDebugger::IsAvailable())
		{
			IGameplayDebugger& Debugger = IGameplayDebugger::Get();
			Debugger.RegisterCategory(
				FName("GASAI"),
				IGameplayDebugger::FOnGetCategory::CreateStatic(&FGameplayDebuggerCategory_GASAI::MakeInstance),
				EGameplayDebuggerCategoryState::EnabledInGameAndSimulate,
				5
			);
			Debugger.NotifyCategoriesChanged();
		}
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_GAMEPLAY_DEBUGGER
		if (IGameplayDebugger::IsAvailable())
		{
			IGameplayDebugger& Debugger = IGameplayDebugger::Get();
			Debugger.UnregisterCategory(FName("GASAI"));
			Debugger.NotifyCategoriesChanged();
		}
#endif
		FDefaultGameModuleImpl::ShutdownModule();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FGASModule, GAS, "GAS");
