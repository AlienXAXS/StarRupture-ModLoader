#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace ConfigAdmin { class Source; }
struct ConfigSchema;

// The DLL file names the plugin updater would check in this Plugins folder.
std::vector<std::string> UpdaterSidecars(const std::wstring& pluginsDir);

// The cut query the plugin manager gave the hook broker, or null.
const void* RegisteredCutQuery();

// The source of settings rows the plugin manager gave the settings interface,
// or null.
ConfigAdmin::Source* RegisteredSettingsSource();

// What the config manager keeps after a plugin's InitializeFromSchema, until the
// plugin manager drops it. With a module, only the plugin in that DLL gets it.
void DeclareSchema(const char* plugin, const ConfigSchema* schema, HMODULE module = nullptr);

// Makes the stand-in hook report refuse every scan from here on.
void RefuseHookScans();

// How many plugins of that name the manager lists as having a DLL loaded.
int ListedAs(const std::string& name);

// The plugins whose OnConfigChanged callbacks the manager dropped while a DLL
// of that name was still mapped, one entry per drop. Clears the list.
std::vector<std::string> TakeCallbackDrops();

// The drops the manager made by plugin name alone: the stand-in registry and the
// name, one entry per drop. Clears the list.
std::vector<std::string> TakeNameDrops();

// Copies the test and its plugin into a folder under root and runs the manager
// steps there, one process per game start. Adds every start's checks to the
// totals; a start that fails or reports no checks adds at least one failure.
void RunManagerTests(const std::wstring& root, int& checks, int& failures);

// One game start, in the copied exe. Returns 0 when every check passed.
int RunManagerStart(const std::string& step);
