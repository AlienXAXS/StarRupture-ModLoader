// Version object map rows for the dedicated server exe. Compiled into the
// Server build only (memory_scanner/version_map.cpp); the Client build never
// reads it.
//
// Kept by hand: the generated header (version_map.generated.h) is the client's
// and is rewritten whole on every game update, so the server's rows live in a
// file of their own. The records have the shapes the generated header declares,
// and one block per build, so a tool can write this file the same way later.
//
// Every row is for one exe, identified by its CL, PE time stamp and image size
// (the loader serves a row only on an exe that matches all three).
//
// Function rows are addresses (no pattern: a plugin's own pattern stays its
// fallback). A function row is the start of the one PDB symbol with that exact
// name (a key may leave out an outer class, as the client's key does:
// TSharedFragmentsContainer<FConstSharedStruct> is nested in
// FMassEntityManager). Three names have overloads. FName::AppendString has
// three: its row is the FString& one the SDK calls, the start the loader's own
// pattern for it matches. UE::StructUtils::GetStructInstanceCrc32 has two: its
// row is the one taking a UScriptStruct, the struct's bytes and a CRC, which
// the client's pattern for the key matches on this exe (the FConstStructView
// one is a short wrapper that jumps to it). ACrAPHelper::GetBoxCollisionResult
// has three: its row is the one taking two FVectors (min, max), the actor
// array, the actor class array and a bool, as the PDB's type record for the
// function at that address says (the two that take an FBox call it). A global
// row (kind 4, or the loader's scoped GObjects key, kind 6) is the address of
// the variable; the GObjects row is GUObjectArray plus the offset of
// ObjObjects. The loader's own requests for GObjects, GNames,
// FName::AppendString and GWorld read these four rows (the Game-SDK globals it
// hands to plugins); the client's patterns for them match this exe once each
// and land on the same addresses. 15 of the function rows were first found by
// scanning the exe with the plugins' own patterns, and are the same addresses
// as their PDB symbols.
//
// Field rows and size rows (a size row is a class-key row: the key is the class
// name, offset 0) are the layout measured from the server's PDB for the exe. A
// member's size is the size a plugin reads it at, as in the client table:
// FTransform::Translation is a 0x20-byte vector register in the PDB and is read
// as a 0x18-byte FVector, so its row says 0x18. A bool member has bool mask 0xFF.
// A key naming a class and one of its base classes
// (ACrGatherableBaseActor::ICrGatherableInterface) is where that base sits
// inside the class, with the base's size.
//
// Six field rows were not read from the PDB. Three describe plain C++ types.
// FObjectKey::ObjectIndex and FObjectKey::ObjectSerialNumber are the engine's
// two int32 members in declaration order, as FWeakObjectPtr has them in the
// server SDK. TClassMap<EClassRepNodeMapping>::Map is the 0x50-byte TMap at the
// end of the 0x80-byte ClassRepNodePolicies member, behind its TFunction.
// The other three are FCrMinedResource's size and members. The server SDK has
// the 0x10-byte size and ResourceItem at 0x8. Count is an int32 at offset 0 that
// is not reflected (the SDK shows padding there), read from the server build.
#pragma once

#include "hooks/game/version_map_built.h"

namespace VersionMap
{

// The server's build here is the one the loader's start check was written for.
static_assert(kBuiltCL == 127004, "the server table is measured on CL-127004; move it with kBuiltCL");

inline constexpr std::array<Build, 1> kServerBuilds = {{
	{ 127004, 0x2E3595FF, 0x0E2A8000, "server steam_build 25642172" },
}};

inline constexpr std::array<FunctionRow, 46> kServerFunctionRows = {{
	// ACrAPHelper::GetBoxCollisionResult
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06DBB230, nullptr },
	// ACrAPHelperActorCustom::CheckMainMeshCollision
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06DAEB70, nullptr },
	// ACrAPHelperActorCustom::CheckStability
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06DB1D60, nullptr },
	// ACrAPHelperDynamicPillar::CheckStability
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06DEE3C0, nullptr },
	// ACrGameModeBase::GetProfessionForNewPlayer
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06E7DBB0, nullptr },
	// ACrGameModeBase::PreLogin
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06E92390, nullptr },
	// ACrGameStateBase::UpdatePause
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06EA2AF0, nullptr },
	// ACrGatherableBaseActor::DepleteResource
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06F3D960, nullptr },
	// ACrTechnologyKeeper::CheckAvailableBuildings
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06EB1D90, nullptr },
	// FCrCraftingFragment::StaticStruct
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06B89D90, nullptr },
	// FCrMassEntityReplicationHelper::FCrMassEntityReplicationHelper
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05E015D0, nullptr },
	// FJsonObjectConverter::UStructToJsonObjectString
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x02945D00, nullptr },
	// FMassEntityConfig::DestroyEntityTemplate
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05D869E0, nullptr },
	// FMassEntityConfig::GetOrCreateEntityTemplate
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05D89CA0, nullptr },
	// FMassEntityManager::InternalGetFragmentDataPtr
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x03C24BC0, nullptr },
	// FMassEntityManager::IsEntityValid
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x03C250C0, nullptr },
	// FName::AppendString
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x0142A250, nullptr },
	// FPaths::ProjectSavedDir
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x013F7D90, nullptr },
	// FWeakObjectPtr::operator=(FObjectPtr)
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x0173D680, nullptr },
	// GNames (NamePoolData)
	{ 127004, 0x2E3595FF, 0x0E2A8000, 4, 0x00000000, false, nullptr, 0, -1, -1, 0x0D2BD600, nullptr },
	// GWorld
	{ 127004, 0x2E3595FF, 0x0E2A8000, 4, 0x00000000, false, nullptr, 0, -1, -1, 0x0D50EE38, nullptr },
	// ModLoader/GObjects (GUObjectArray.ObjObjects)
	{ 127004, 0x2E3595FF, 0x0E2A8000, 6, 0xD7B4F6BF, false, nullptr, 0, -1, -1, 0x0D3A1A50, nullptr },
	// TSharedFragmentsContainer<FConstSharedStruct>::FindOrAdd
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x03C16DB0, nullptr },
	// UAuItemsComponent::AddNewItem
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05FD95A0, nullptr },
	// UCrBaseCoreSubsystem::GetBaseCoresRangedBuilding
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06CD5E40, nullptr },
	// UCrBuildingComponent::GetPlacementResourceConditionResult
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06D2F610, nullptr },
	// UCrBuildingCustomNameSubsystem::GetBuildingCustomNameByReplicationHelper
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06D28640, nullptr },
	// UCrBuildingFunctionLibrary::AddTemperatureToEntity
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06D16DE0, nullptr },
	// UCrBuildingStabilitySubsystem::IsSocketFree
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06D37990, nullptr },
	// UCrDedicatedServerSettingsComp::ParseSettings
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06E8F2B0, nullptr },
	// UCrMassEnviroWaveSubsystem::AddEntitiesToWave
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06EFA200, nullptr },
	// UCrMassEnviroWaveSubsystem::RemoveEntitiesFromWave
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06F16310, nullptr },
	// UCrMassPersistentIDSubsystem::GetOrAddIDForHandle
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05DF5410, nullptr },
	// UCrMassPersistentIDSubsystem::SetIDHandlePair
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05DF77C0, nullptr },
	// UCrSaveSubsystem::GetSaveData
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06EC3B30, nullptr },
	// UCrSaveSubsystem::OnPreLoadMap
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06ED29E0, nullptr },
	// UCrSaveSubsystem::SaveNextSaveGame
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06EDB070, nullptr },
	// UCrSocketSnapPlacementMethod::GetSnappedSocket
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06D90860, nullptr },
	// UE::StructUtils::GetStructInstanceCrc32
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x015600D0, nullptr },
	// UMassActorSubsystem::GetEntityHandleFromActor
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x06C92C50, nullptr },
	// UMassSignalSubsystem::SignalEntities
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05D7E340, nullptr },
	// UMassSignalSubsystem::SignalEntity
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05D7E6C0, nullptr },
	// UObject::ProcessEvent
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x016F4C00, nullptr },
	// UReplicationGraph::AddNetworkActor
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05AD7530, nullptr },
	// UReplicationGraph::RemoveNetworkActor
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x05AF2730, nullptr },
	// UWorld::GetSubsystem<UMassEntitySubsystem>
	{ 127004, 0x2E3595FF, 0x0E2A8000, 1, 0x00000000, false, nullptr, 0, -1, -1, 0x03BE9E90, nullptr },
}};

inline constexpr std::array<FieldRow, 123> kServerFieldRows = {{
	// AActor::Owner
	{ 127004, 0x158, 0x8, 0x00, nullptr },
	// AActor::bAlwaysRelevant
	{ 127004, 0x58, 0x1, 0x08, nullptr },
	// ACrGameStateBase::WaveTimerActor
	{ 127004, 0x318, 0x8, 0x00, nullptr },
	// ACrGatherableBaseActor::ICrGatherableInterface
	{ 127004, 0x2B0, 0x8, 0x00, nullptr },
	// ACrGatherableSpawnersRepActor::RepEnviroWaveStageChange
	{ 127004, 0x2AD, 0x1, 0x00, nullptr },
	// ACrGatherableSpawnersRepActor::RepEnviroWaveTypeChange
	{ 127004, 0x2AC, 0x1, 0x00, nullptr },
	// ACrGatherableSpawnersRepActor::RepGlobalGatherablePCGSeed
	{ 127004, 0x2A8, 0x4, 0x00, nullptr },
	// ACrPCGActorBase::LocalSeed
	{ 127004, 0x2B8, 0x4, 0x00, nullptr },
	// ACrPCGGatherableSpawnerVolume::LocalSeed
	{ 127004, 0x2E8, 0x4, 0x00, nullptr },
	// ACrPCGVolume::LocalSeed
	{ 127004, 0x2E8, 0x4, 0x00, nullptr },
	// ACrTechnologyKeeper::bUnlockAllBuildings
	{ 127004, 0x3A8, 0x1, 0xFF, nullptr },
	// ACrWaveTimerActor::NextPhase
	{ 127004, 0x2AC, 0x4, 0x00, nullptr },
	// ACrWaveTimerActor::NextTime
	{ 127004, 0x2A8, 0x4, 0x00, nullptr },
	// ACrWaveTimerActor::bPause
	{ 127004, 0x2B0, 0x1, 0xFF, nullptr },
	// AGameStateBase::PlayerArray
	{ 127004, 0x2C0, 0x10, 0x00, nullptr },
	// APlayerController::PlayerState
	{ 127004, 0x2B0, 0x8, 0x00, nullptr },
	// APlayerState::CompressedPing
	{ 127004, 0x2B0, 0x1, 0x00, nullptr },
	// APlayerState::PlayerNamePrivate
	{ 127004, 0x348, 0x10, 0x00, nullptr },
	// AWorldSettings::TimeDilation
	{ 127004, 0x3E0, 0x4, 0x00, nullptr },
	// AuItemRecipeData_GetOutputItem
	{ 127004, 0x0, 0x30, 0x00, nullptr },
	// AuItemRecipeData_GetOutputItem::ReturnValue
	{ 127004, 0x0, 0x30, 0x00, nullptr },
	// FAuAPMassFragment
	{ 127004, 0x0, 0x50, 0x00, nullptr },
	// FAuSimpleItem
	{ 127004, 0x0, 0x30, 0x00, nullptr },
	// FAuSimpleItem::Count
	{ 127004, 0x28, 0x4, 0x00, nullptr },
	// FAuSimpleItem::ItemDataBase
	{ 127004, 0x20, 0x8, 0x00, nullptr },
	// FBaseCoreReplicationSaveData
	{ 127004, 0x0, 0x38, 0x00, nullptr },
	// FBuildingCustomNameSaveData
	{ 127004, 0x0, 0x58, 0x00, nullptr },
	// FCrAntennaSaveData
	{ 127004, 0x0, 0x50, 0x00, nullptr },
	// FCrBaseCoreSaveData
	{ 127004, 0x0, 0x28, 0x00, nullptr },
	// FCrBuildingGraphData::NodeDatas
	{ 127004, 0x50, 0x50, 0x00, nullptr },
	// FCrBuildingStabilitySubsystemState::BuildingFoundationData
	{ 127004, 0x150, 0x50, 0x00, nullptr },
	// FCrBuildingStabilitySubsystemState::GraphData
	{ 127004, 0x0, 0xB0, 0x00, nullptr },
	// FCrCharacterPlayerBaseSaveDataPerPlayer
	{ 127004, 0x0, 0x6F0, 0x00, nullptr },
	// FCrCharacterPlayersBaseSaveData
	{ 127004, 0x0, 0x50, 0x00, nullptr },
	// FCrCraftingFragment::CraftingMultiplier
	{ 127004, 0x70, 0x4, 0x00, nullptr },
	// FCrCraftingFragment::CurrentRecipe
	{ 127004, 0x8, 0x8, 0x00, nullptr },
	// FCrCraftingFragment::SelectedRecipe
	{ 127004, 0x0, 0x8, 0x00, nullptr },
	// FCrEntitySaveData
	{ 127004, 0x0, 0x90, 0x00, nullptr },
	// FCrEntitySaveData::FragmentValues
	{ 127004, 0x80, 0x10, 0x00, nullptr },
	// FCrEntitySaveData::Tags
	{ 127004, 0x70, 0x10, 0x00, nullptr },
	// FCrEnviroWaveSettings
	{ 127004, 0x0, 0x2C, 0x00, nullptr },
	// FCrEnviroWaveSettings::PreWaveDuration
	{ 127004, 0xC, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveEndPosition
	{ 127004, 0x8, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveFadeoutBurningDuration
	{ 127004, 0x14, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveFadeoutFadingDuration
	{ 127004, 0x18, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveFadeoutFireWaveDuration
	{ 127004, 0x10, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveGrowbackMoonPhaseDuration
	{ 127004, 0x1C, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveGrowbackRegrowthDuration
	{ 127004, 0x24, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveGrowbackRegrowthStartDuration
	{ 127004, 0x20, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WavePreWaveExplosionDuration
	{ 127004, 0x28, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveSpeed
	{ 127004, 0x0, 0x4, 0x00, nullptr },
	// FCrEnviroWaveSettings::WaveStartPosition
	{ 127004, 0x4, 0x4, 0x00, nullptr },
	// FCrGameVersion
	{ 127004, 0x0, 0xC, 0x00, nullptr },
	// FCrGridEntityHandle
	{ 127004, 0x0, 0x18, 0x00, nullptr },
	// FCrGridEntityHandle::Data
	{ 127004, 0x8, 0x10, 0x00, nullptr },
	// FCrGridEntityHandle::EntityHandle
	{ 127004, 0x0, 0x8, 0x00, nullptr },
	// FCrMassActorReplicationHelper
	{ 127004, 0x0, 0x18, 0x00, nullptr },
	// FCrMassActorReplicationHelper::Actor
	{ 127004, 0xC, 0x8, 0x00, nullptr },
	// FCrMassEntityReplicationHelper
	{ 127004, 0x0, 0x18, 0x00, nullptr },
	// FCrMassSaveData::StabilitySubsystemState
	{ 127004, 0x50, 0x1A0, 0x00, nullptr },
	// FCrMassTemperatureFragment::CurrentHeat
	{ 127004, 0x0, 0x4, 0x00, nullptr },
	// FCrMassTemperatureFragment::LastUpdateTime
	{ 127004, 0x78, 0x4, 0x00, nullptr },
	// FCrMinedResource
	{ 127004, 0x0, 0x10, 0x00, nullptr },
	// FCrMinedResource::Count
	{ 127004, 0x0, 0x4, 0x00, nullptr },
	// FCrMinedResource::ResourceItem
	{ 127004, 0x8, 0x8, 0x00, nullptr },
	// FCrPlayersMapMenuState
	{ 127004, 0x0, 0x50, 0x00, nullptr },
	// FCrSaveGameData
	{ 127004, 0x0, 0xE0, 0x00, nullptr },
	// FCrSaveGameData::GameVersion
	{ 127004, 0xB0, 0xC, 0x00, nullptr },
	// FCrSaveGameData::Level
	{ 127004, 0x50, 0x10, 0x00, nullptr },
	// FCrSaveGameData::Timestamp
	{ 127004, 0xA0, 0x10, 0x00, nullptr },
	// FCrSaveGameData::WorldAudioTimeSeconds
	{ 127004, 0x78, 0x8, 0x00, nullptr },
	// FCrSaveGameData::WorldRealTimeSeconds
	{ 127004, 0x70, 0x8, 0x00, nullptr },
	// FCrSaveGameData::WorldTimeSeconds
	{ 127004, 0x60, 0x8, 0x00, nullptr },
	// FCrSaveGameData::WorldUnpausedTimeSeconds
	{ 127004, 0x68, 0x8, 0x00, nullptr },
	// FCrZiplineReplicatorSaveData
	{ 127004, 0x0, 0x50, 0x00, nullptr },
	// FCrZiplineSaveData
	{ 127004, 0x0, 0x50, 0x00, nullptr },
	// FGameStateSaveData
	{ 127004, 0x0, 0x490, 0x00, nullptr },
	// FHttpServerRequest::Verb
	{ 127004, 0x20, 0x2, 0x00, nullptr },
	// FMassActorFragment::Actor
	{ 127004, 0x0, 0x8, 0x00, nullptr },
	// FMassEnemyHealthFragment::HP
	{ 127004, 0x0, 0x4, 0x00, nullptr },
	// FMassEntityManager::ConstSharedFragmentsContainer
	{ 127004, 0x120, 0xB0, 0x00, nullptr },
	// FObjectKey::ObjectIndex
	{ 127004, 0x0, 0x4, 0x00, nullptr },
	// FObjectKey::ObjectSerialNumber
	{ 127004, 0x4, 0x4, 0x00, nullptr },
	// FTransform::Translation
	{ 127004, 0x20, 0x18, 0x00, nullptr },
	// FTransformFragment::Transform
	{ 127004, 0x0, 0x60, 0x00, nullptr },
	// FUObjectItem::SerialNumber
	{ 127004, 0x10, 0x4, 0x00, nullptr },
	// TClassMap<EClassRepNodeMapping>::Map
	{ 127004, 0x30, 0x50, 0x00, nullptr },   // inside ClassRepNodePolicies, after its TFunction
	// UAuItemDataBase::ItemName
	{ 127004, 0x2E0, 0x10, 0x00, nullptr },
	// UAuItemDataBase::UniqueItemName
	{ 127004, 0x2F0, 0x8, 0x00, nullptr },
	// UAuItemDataBaseSubsystem::ItemDataBaseArray
	{ 127004, 0x30, 0x10, 0x00, nullptr },
	// UCrDedicatedServerSettingsComp::SaveGameInterval
	{ 127004, 0xD8, 0x4, 0x00, nullptr },
	// UCrDedicatedServerSettingsComp::SaveGameName
	{ 127004, 0xC8, 0x10, 0x00, nullptr },
	// UCrDedicatedServerSettingsComp::SessionName
	{ 127004, 0xB8, 0x10, 0x00, nullptr },
	// UCrDedicatedServerSettingsComp::bLoadSavedGame
	{ 127004, 0xDD, 0x1, 0xFF, nullptr },
	// UCrDedicatedServerSettingsComp::bStartNewGame
	{ 127004, 0xDC, 0x1, 0xFF, nullptr },
	// UCrEnviroWaveSubsystem::CurrentFadeoutSubstage
	{ 127004, 0x160, 0x1, 0x00, nullptr },
	// UCrEnviroWaveSubsystem::CurrentGrowbackSubstage
	{ 127004, 0x180, 0x1, 0x00, nullptr },
	// UCrEnviroWaveSubsystem::CurrentPreWaveSubstage
	{ 127004, 0x1A0, 0x1, 0x00, nullptr },
	// UCrEnviroWaveTimerSubsystem::NextWaveTimer
	{ 127004, 0x7C, 0x4, 0x00, nullptr },
	// UCrEnviroWaveTimerSubsystem::TimerActor
	{ 127004, 0x90, 0x8, 0x00, nullptr },
	// UCrEnviroWaveTimerSubsystem::bStopWaves
	{ 127004, 0x83, 0x1, 0xFF, nullptr },
	// UCrEnviroWaveTimerSubsystem::bWaitingForNextWave
	{ 127004, 0x80, 0x1, 0xFF, nullptr },
	// UCrGameInstance::ServerSessionName
	{ 127004, 0x290, 0x10, 0x00, nullptr },
	// UCrMassPersistentIDSubsystem::HandleIDMap
	{ 127004, 0x80, 0x50, 0x00, nullptr },
	// UCrMassPersistentIDSubsystem::IDHandleMap
	{ 127004, 0x30, 0x50, 0x00, nullptr },
	// UCrMassPersistentIDSubsystem::MaxID
	{ 127004, 0xD0, 0x4, 0x00, nullptr },
	// UCrReplicationGraph::ClassRepNodePolicies
	{ 127004, 0x5E0, 0x80, 0x00, nullptr },   // the whole TClassMap: the TMap inside it starts 0x30 on
	// UCrSaveSubsystem::OnAfterSave
	{ 127004, 0x1D8, 0x18, 0x00, nullptr },
	// UCrSaveSubsystem::OnPreSaveStart
	{ 127004, 0x160, 0x18, 0x00, nullptr },
	// UCrSaveSubsystem::SaveData
	{ 127004, 0x30, 0xE0, 0x00, nullptr },
	// UMassActorSubsystem::ActorManager
	{ 127004, 0x38, 0x10, 0x00, nullptr },
	// UMassEntitySubsystem::EntityManager
	{ 127004, 0x38, 0x10, 0x00, nullptr },
	// UMassSignalSubsystem::CachedWorld
	{ 127004, 0xB0, 0x8, 0x00, nullptr },
	// UNetDriver::ClientConnections
	{ 127004, 0x100, 0x10, 0x00, nullptr },
	// UObject::ClassPrivate
	{ 127004, 0x10, 0x8, 0x00, nullptr },
	// UObject::InternalIndex
	{ 127004, 0xC, 0x4, 0x00, nullptr },
	// UObject::OuterPrivate
	{ 127004, 0x20, 0x8, 0x00, nullptr },
	// UWorld::AudioTimeSeconds
	{ 127004, 0x850, 0x8, 0x00, nullptr },
	// UWorld::GameState
	{ 127004, 0x1B0, 0x8, 0x00, nullptr },
	// UWorld::NetDriver
	{ 127004, 0x38, 0x8, 0x00, nullptr },
	// UWorld::RealTimeSeconds
	{ 127004, 0x848, 0x8, 0x00, nullptr },
	// UWorld::TimeSeconds
	{ 127004, 0x838, 0x8, 0x00, nullptr },
	// UWorld::UnpausedTimeSeconds
	{ 127004, 0x840, 0x8, 0x00, nullptr },
}};

inline constexpr std::array<Index, 46> kServerFunctions = {{
	{ "ACrAPHelper::GetBoxCollisionResult", 0, 1 },
	{ "ACrAPHelperActorCustom::CheckMainMeshCollision", 1, 1 },
	{ "ACrAPHelperActorCustom::CheckStability", 2, 1 },
	{ "ACrAPHelperDynamicPillar::CheckStability", 3, 1 },
	{ "ACrGameModeBase::GetProfessionForNewPlayer", 4, 1 },
	{ "ACrGameModeBase::PreLogin", 5, 1 },
	{ "ACrGameStateBase::UpdatePause", 6, 1 },
	{ "ACrGatherableBaseActor::DepleteResource", 7, 1 },
	{ "ACrTechnologyKeeper::CheckAvailableBuildings", 8, 1 },
	{ "FCrCraftingFragment::StaticStruct", 9, 1 },
	{ "FCrMassEntityReplicationHelper::FCrMassEntityReplicationHelper", 10, 1 },
	{ "FJsonObjectConverter::UStructToJsonObjectString", 11, 1 },
	{ "FMassEntityConfig::DestroyEntityTemplate", 12, 1 },
	{ "FMassEntityConfig::GetOrCreateEntityTemplate", 13, 1 },
	{ "FMassEntityManager::InternalGetFragmentDataPtr", 14, 1 },
	{ "FMassEntityManager::IsEntityValid", 15, 1 },
	{ "FName::AppendString", 16, 1 },
	{ "FPaths::ProjectSavedDir", 17, 1 },
	{ "FWeakObjectPtr::operator=(FObjectPtr)", 18, 1 },
	{ "GNames (NamePoolData)", 19, 1 },
	{ "GWorld", 20, 1 },
	{ "ModLoader/GObjects (GUObjectArray.ObjObjects)", 21, 1 },
	{ "TSharedFragmentsContainer<FConstSharedStruct>::FindOrAdd", 22, 1 },
	{ "UAuItemsComponent::AddNewItem", 23, 1 },
	{ "UCrBaseCoreSubsystem::GetBaseCoresRangedBuilding", 24, 1 },
	{ "UCrBuildingComponent::GetPlacementResourceConditionResult", 25, 1 },
	{ "UCrBuildingCustomNameSubsystem::GetBuildingCustomNameByReplicationHelper", 26, 1 },
	{ "UCrBuildingFunctionLibrary::AddTemperatureToEntity", 27, 1 },
	{ "UCrBuildingStabilitySubsystem::IsSocketFree", 28, 1 },
	{ "UCrDedicatedServerSettingsComp::ParseSettings", 29, 1 },
	{ "UCrMassEnviroWaveSubsystem::AddEntitiesToWave", 30, 1 },
	{ "UCrMassEnviroWaveSubsystem::RemoveEntitiesFromWave", 31, 1 },
	{ "UCrMassPersistentIDSubsystem::GetOrAddIDForHandle", 32, 1 },
	{ "UCrMassPersistentIDSubsystem::SetIDHandlePair", 33, 1 },
	{ "UCrSaveSubsystem::GetSaveData", 34, 1 },
	{ "UCrSaveSubsystem::OnPreLoadMap", 35, 1 },
	{ "UCrSaveSubsystem::SaveNextSaveGame", 36, 1 },
	{ "UCrSocketSnapPlacementMethod::GetSnappedSocket", 37, 1 },
	{ "UE::StructUtils::GetStructInstanceCrc32", 38, 1 },
	{ "UMassActorSubsystem::GetEntityHandleFromActor", 39, 1 },
	{ "UMassSignalSubsystem::SignalEntities", 40, 1 },
	{ "UMassSignalSubsystem::SignalEntity", 41, 1 },
	{ "UObject::ProcessEvent", 42, 1 },
	{ "UReplicationGraph::AddNetworkActor", 43, 1 },
	{ "UReplicationGraph::RemoveNetworkActor", 44, 1 },
	{ "UWorld::GetSubsystem<UMassEntitySubsystem>", 45, 1 },
}};

inline constexpr std::array<Index, 123> kServerFields = {{
	{ "AActor::Owner", 0, 1 },
	{ "AActor::bAlwaysRelevant", 1, 1 },
	{ "ACrGameStateBase::WaveTimerActor", 2, 1 },
	{ "ACrGatherableBaseActor::ICrGatherableInterface", 3, 1 },
	{ "ACrGatherableSpawnersRepActor::RepEnviroWaveStageChange", 4, 1 },
	{ "ACrGatherableSpawnersRepActor::RepEnviroWaveTypeChange", 5, 1 },
	{ "ACrGatherableSpawnersRepActor::RepGlobalGatherablePCGSeed", 6, 1 },
	{ "ACrPCGActorBase::LocalSeed", 7, 1 },
	{ "ACrPCGGatherableSpawnerVolume::LocalSeed", 8, 1 },
	{ "ACrPCGVolume::LocalSeed", 9, 1 },
	{ "ACrTechnologyKeeper::bUnlockAllBuildings", 10, 1 },
	{ "ACrWaveTimerActor::NextPhase", 11, 1 },
	{ "ACrWaveTimerActor::NextTime", 12, 1 },
	{ "ACrWaveTimerActor::bPause", 13, 1 },
	{ "AGameStateBase::PlayerArray", 14, 1 },
	{ "APlayerController::PlayerState", 15, 1 },
	{ "APlayerState::CompressedPing", 16, 1 },
	{ "APlayerState::PlayerNamePrivate", 17, 1 },
	{ "AWorldSettings::TimeDilation", 18, 1 },
	{ "AuItemRecipeData_GetOutputItem", 19, 1 },
	{ "AuItemRecipeData_GetOutputItem::ReturnValue", 20, 1 },
	{ "FAuAPMassFragment", 21, 1 },
	{ "FAuSimpleItem", 22, 1 },
	{ "FAuSimpleItem::Count", 23, 1 },
	{ "FAuSimpleItem::ItemDataBase", 24, 1 },
	{ "FBaseCoreReplicationSaveData", 25, 1 },
	{ "FBuildingCustomNameSaveData", 26, 1 },
	{ "FCrAntennaSaveData", 27, 1 },
	{ "FCrBaseCoreSaveData", 28, 1 },
	{ "FCrBuildingGraphData::NodeDatas", 29, 1 },
	{ "FCrBuildingStabilitySubsystemState::BuildingFoundationData", 30, 1 },
	{ "FCrBuildingStabilitySubsystemState::GraphData", 31, 1 },
	{ "FCrCharacterPlayerBaseSaveDataPerPlayer", 32, 1 },
	{ "FCrCharacterPlayersBaseSaveData", 33, 1 },
	{ "FCrCraftingFragment::CraftingMultiplier", 34, 1 },
	{ "FCrCraftingFragment::CurrentRecipe", 35, 1 },
	{ "FCrCraftingFragment::SelectedRecipe", 36, 1 },
	{ "FCrEntitySaveData", 37, 1 },
	{ "FCrEntitySaveData::FragmentValues", 38, 1 },
	{ "FCrEntitySaveData::Tags", 39, 1 },
	{ "FCrEnviroWaveSettings", 40, 1 },
	{ "FCrEnviroWaveSettings::PreWaveDuration", 41, 1 },
	{ "FCrEnviroWaveSettings::WaveEndPosition", 42, 1 },
	{ "FCrEnviroWaveSettings::WaveFadeoutBurningDuration", 43, 1 },
	{ "FCrEnviroWaveSettings::WaveFadeoutFadingDuration", 44, 1 },
	{ "FCrEnviroWaveSettings::WaveFadeoutFireWaveDuration", 45, 1 },
	{ "FCrEnviroWaveSettings::WaveGrowbackMoonPhaseDuration", 46, 1 },
	{ "FCrEnviroWaveSettings::WaveGrowbackRegrowthDuration", 47, 1 },
	{ "FCrEnviroWaveSettings::WaveGrowbackRegrowthStartDuration", 48, 1 },
	{ "FCrEnviroWaveSettings::WavePreWaveExplosionDuration", 49, 1 },
	{ "FCrEnviroWaveSettings::WaveSpeed", 50, 1 },
	{ "FCrEnviroWaveSettings::WaveStartPosition", 51, 1 },
	{ "FCrGameVersion", 52, 1 },
	{ "FCrGridEntityHandle", 53, 1 },
	{ "FCrGridEntityHandle::Data", 54, 1 },
	{ "FCrGridEntityHandle::EntityHandle", 55, 1 },
	{ "FCrMassActorReplicationHelper", 56, 1 },
	{ "FCrMassActorReplicationHelper::Actor", 57, 1 },
	{ "FCrMassEntityReplicationHelper", 58, 1 },
	{ "FCrMassSaveData::StabilitySubsystemState", 59, 1 },
	{ "FCrMassTemperatureFragment::CurrentHeat", 60, 1 },
	{ "FCrMassTemperatureFragment::LastUpdateTime", 61, 1 },
	{ "FCrMinedResource", 62, 1 },
	{ "FCrMinedResource::Count", 63, 1 },
	{ "FCrMinedResource::ResourceItem", 64, 1 },
	{ "FCrPlayersMapMenuState", 65, 1 },
	{ "FCrSaveGameData", 66, 1 },
	{ "FCrSaveGameData::GameVersion", 67, 1 },
	{ "FCrSaveGameData::Level", 68, 1 },
	{ "FCrSaveGameData::Timestamp", 69, 1 },
	{ "FCrSaveGameData::WorldAudioTimeSeconds", 70, 1 },
	{ "FCrSaveGameData::WorldRealTimeSeconds", 71, 1 },
	{ "FCrSaveGameData::WorldTimeSeconds", 72, 1 },
	{ "FCrSaveGameData::WorldUnpausedTimeSeconds", 73, 1 },
	{ "FCrZiplineReplicatorSaveData", 74, 1 },
	{ "FCrZiplineSaveData", 75, 1 },
	{ "FGameStateSaveData", 76, 1 },
	{ "FHttpServerRequest::Verb", 77, 1 },
	{ "FMassActorFragment::Actor", 78, 1 },
	{ "FMassEnemyHealthFragment::HP", 79, 1 },
	{ "FMassEntityManager::ConstSharedFragmentsContainer", 80, 1 },
	{ "FObjectKey::ObjectIndex", 81, 1 },
	{ "FObjectKey::ObjectSerialNumber", 82, 1 },
	{ "FTransform::Translation", 83, 1 },
	{ "FTransformFragment::Transform", 84, 1 },
	{ "FUObjectItem::SerialNumber", 85, 1 },
	{ "TClassMap<EClassRepNodeMapping>::Map", 86, 1 },
	{ "UAuItemDataBase::ItemName", 87, 1 },
	{ "UAuItemDataBase::UniqueItemName", 88, 1 },
	{ "UAuItemDataBaseSubsystem::ItemDataBaseArray", 89, 1 },
	{ "UCrDedicatedServerSettingsComp::SaveGameInterval", 90, 1 },
	{ "UCrDedicatedServerSettingsComp::SaveGameName", 91, 1 },
	{ "UCrDedicatedServerSettingsComp::SessionName", 92, 1 },
	{ "UCrDedicatedServerSettingsComp::bLoadSavedGame", 93, 1 },
	{ "UCrDedicatedServerSettingsComp::bStartNewGame", 94, 1 },
	{ "UCrEnviroWaveSubsystem::CurrentFadeoutSubstage", 95, 1 },
	{ "UCrEnviroWaveSubsystem::CurrentGrowbackSubstage", 96, 1 },
	{ "UCrEnviroWaveSubsystem::CurrentPreWaveSubstage", 97, 1 },
	{ "UCrEnviroWaveTimerSubsystem::NextWaveTimer", 98, 1 },
	{ "UCrEnviroWaveTimerSubsystem::TimerActor", 99, 1 },
	{ "UCrEnviroWaveTimerSubsystem::bStopWaves", 100, 1 },
	{ "UCrEnviroWaveTimerSubsystem::bWaitingForNextWave", 101, 1 },
	{ "UCrGameInstance::ServerSessionName", 102, 1 },
	{ "UCrMassPersistentIDSubsystem::HandleIDMap", 103, 1 },
	{ "UCrMassPersistentIDSubsystem::IDHandleMap", 104, 1 },
	{ "UCrMassPersistentIDSubsystem::MaxID", 105, 1 },
	{ "UCrReplicationGraph::ClassRepNodePolicies", 106, 1 },
	{ "UCrSaveSubsystem::OnAfterSave", 107, 1 },
	{ "UCrSaveSubsystem::OnPreSaveStart", 108, 1 },
	{ "UCrSaveSubsystem::SaveData", 109, 1 },
	{ "UMassActorSubsystem::ActorManager", 110, 1 },
	{ "UMassEntitySubsystem::EntityManager", 111, 1 },
	{ "UMassSignalSubsystem::CachedWorld", 112, 1 },
	{ "UNetDriver::ClientConnections", 113, 1 },
	{ "UObject::ClassPrivate", 114, 1 },
	{ "UObject::InternalIndex", 115, 1 },
	{ "UObject::OuterPrivate", 116, 1 },
	{ "UWorld::AudioTimeSeconds", 117, 1 },
	{ "UWorld::GameState", 118, 1 },
	{ "UWorld::NetDriver", 119, 1 },
	{ "UWorld::RealTimeSeconds", 120, 1 },
	{ "UWorld::TimeSeconds", 121, 1 },
	{ "UWorld::UnpausedTimeSeconds", 122, 1 },
}};

inline constexpr std::array<AbsentField, 0> kServerAbsentFields = {};

}
