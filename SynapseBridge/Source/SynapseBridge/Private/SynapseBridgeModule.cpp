// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.

#include "SynapseBridgeModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogSynapseBridge);

void FSynapseBridgeModule::StartupModule()
{
	UE_LOG(LogSynapseBridge, Log, TEXT("SynapseBridge editor module started."));
}

void FSynapseBridgeModule::ShutdownModule()
{
	UE_LOG(LogSynapseBridge, Log, TEXT("SynapseBridge editor module shutting down."));
}

IMPLEMENT_MODULE(FSynapseBridgeModule, SynapseBridge)
