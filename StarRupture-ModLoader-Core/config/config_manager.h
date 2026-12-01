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

	// Writes one value, given as UTF-8, to the named plugin's INI. The next read
	// of it, and the Config tab, see the new value. Fires no OnConfigChanged.
	// Returns false, leaving the file as it was, when the value cannot be stored
	// so that it reads back as given: it is not UTF-8, it has a line break, it is
	// too long, or the INI is not UTF-16 and the system code page lacks one of its
	// characters. As with any INI, a read trims surrounding blanks and one pair of
	// surrounding quotes.
	bool WriteStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value);

	// True if WriteStringForPlugin would find the INI able to hold this text.
	// Writes nothing.
	bool CanStoreStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value);

	// Fills a plugin's buffer of maxLen > 0 bytes, always terminated, as
	// ReadString does: a value that does not fit is cut after a whole UTF-8
	// character.
	void CopyToPlugin(const std::string& value, char* out, int maxLen);

	// Gives what the named plugin's own ReadString would, with a buffer large
	// enough for the whole value and defaultValue as its default. Unlike a
	// plugin's read, it adds nothing to the value cache.
	bool PeekStringForPlugin(const char* pluginName, const char* section, const char* key, const char* defaultValue,
	                         std::string& out);

	// Drops the values cached from the named plugin's INI, so that the next read
	// of each comes from the file. A cached value can otherwise outlast an outside
	// change to the file for a short while.
	void ForgetCachedValues(const char* pluginName);

	// Gives what the named plugin's own ReadInt would, with defaultValue as its
	// default.
	bool PeekIntForPlugin(const char* pluginName, const char* section, const char* key, int defaultValue, int& out);

	// The number ReadFloat makes of a stored value. It only reads as much of the
	// text as its buffer holds.
	float ReadFloatFromText(const std::string& text);

	// Returns the ConfigSchema registered by the plugin, or nullptr if none.
	// The pointer is only good while the plugin stays loaded.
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
