#pragma once

#include <windows.h>
#include <string>
#include "plugins/plugin_interface.h"  // Use the global interface definition

namespace ModLoaderLogger
{
	// Initialize the config manager
	void InitializeConfigManager();

	// Shutdown the config manager
	void ShutdownConfigManager();

	// Get the config directory path
	const wchar_t* GetConfigDirectory();

	// Get the global config interface (uses the interface from plugin_interface.h)
	IPluginConfig* GetPluginConfig();

	enum class IniWrite
	{
		Written,
		CannotHold, // the INI cannot hold the text
		Failed      // the file could not be written
	};

	// IPluginConfig::WriteString for the plugin of that name, taking UTF-8. Nothing
	// is written unless it returns Written. In a UTF-16 INI a value, key or
	// section name is refused if it could stop the file being read as UTF-16. That
	// rule was measured on small files: hand-built mixes of byte-swapped control
	// characters can get through, and it does not cover the startup rewrite. Any
	// other INI takes only the characters of the system code page.
	IniWrite WriteStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value);

	// What the named plugin's own ReadString would give for the file as it is
	// now, past any cached value. False, leaving out alone, while the file cannot
	// be read.
	bool ReadStoredStringForPlugin(const char* pluginName, const char* section, const char* key,
	                               const char* defaultValue, std::string& out);

	// Returns the ConfigSchema registered by the plugin, or nullptr if none.
	// The schema is the plugin's own memory, and the lookup does not keep its DLL
	// loaded: the caller does, from before this call until its last read of the
	// schema. The Config tab does it with the PluginCallGate::Scope that
	// ModLoaderWindow::Render holds. LoadBlockingStateForPlugin does it by
	// running, on whichever thread is loading the plugin, under the plugin
	// manager's lock, which another thread needs to start unloading it. Any other
	// caller takes a scope of its own.
	const ConfigSchema* GetPluginSchema(const char* pluginName);

	// Drops the cached schema pointer for a plugin. MUST be called before that
	// plugin's DLL is unloaded.
	//
	// A registered ConfigSchema lives in the plugin's own module: the entry array
	// and every section, key and description string in it are static data inside
	// the DLL, and the manager stores only the pointer. Once FreeLibrary has run,
	// reading any of it is a read from unmapped memory. That survived unnoticed
	// because Windows often leaves the pages readable for a while, which turns a
	// crash into stale text on screen -- arguably the worse outcome, since it looks
	// like the config UI working.
	void ForgetPluginSchema(const char* pluginName);
}
