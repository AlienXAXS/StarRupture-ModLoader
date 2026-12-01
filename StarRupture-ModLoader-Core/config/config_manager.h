#pragma once

#include <windows.h>
#include <string>
#include <string_view>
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
		CannotHold, // the text cannot be stored
		Failed      // the file could not be written
	};

	// IPluginConfig::WriteString for the plugin of that name, taking UTF-8. The
	// next read of the value, and the Config tab, see it. Fires no
	// OnConfigChanged. The file is left as it was unless it returns Written.
	// CannotHold: the text is not UTF-8, the value has a line break, the text is
	// too long, or the INI cannot hold it. In a UTF-16 INI a value, key or section
	// name is refused if it could stop the file being read as UTF-16. That rule
	// was measured on small files: hand-built mixes of byte-swapped control
	// characters can get through, and it does not cover the startup rewrite. Any
	// other INI takes only the characters of the system code page. As with any
	// INI, a read trims surrounding blanks and one pair of surrounding quotes.
	IniWrite WriteStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value);

	// What WriteStringForPlugin would answer from the text and the INI as it is:
	// Written if the INI can hold the text. Failed, not CannotHold, when the file
	// cannot be opened and the text is outside the system code page. Writes
	// nothing, so a write that fails only on writing still checks as Written.
	IniWrite CheckStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value);

	// Fills a buffer of maxLen > 0 bytes, always terminated, as a plugin's
	// ReadString does: a value that does not fit is cut after a whole UTF-8
	// character.
	void CopyToPlugin(std::string_view value, char* out, int maxLen);

	// Gives what the named plugin's own ReadString would, with a buffer large
	// enough for the whole value and defaultValue as its default. Unlike a
	// plugin's read, it adds nothing to the value cache.
	bool PeekStringForPlugin(const char* pluginName, const char* section, const char* key, const char* defaultValue,
	                         std::string& out);

	// What the named plugin's own ReadString would give for the file as it is
	// now, past any cached value. False, leaving out alone, while the file cannot
	// be read.
	bool ReadStoredStringForPlugin(const char* pluginName, const char* section, const char* key,
	                               const char* defaultValue, std::string& out);

	// Gives what the named plugin's own ReadInt would, with defaultValue as its
	// default.
	bool PeekIntForPlugin(const char* pluginName, const char* section, const char* key, int defaultValue, int& out);

	// The number ReadFloat makes of a stored value. It only reads as much of the
	// text as its buffer holds.
	float ReadFloatFromText(const std::string& text);

	// The plugin manager lists each plugin from before it first hands the DLL
	// its self until just before it frees that DLL, so that the two calls below
	// can tell plugins of one name apart. Until that free goes ahead the DLL
	// stays listed. One that never got its self is never listed. self is the
	// loader's own for the plugin. PluginDllGone comes after the plugin's last
	// ForgetPluginSchema.
	void PluginDllLoaded(const IPluginSelf* self, HMODULE module);
	void PluginDllGone(const IPluginSelf* self);

	// Returns the ConfigSchema registered by the plugin, or nullptr if none.
	// The schema is the plugin's own memory, and the lookup does not keep its DLL
	// loaded: the caller does, from before this call until its last read of the
	// schema. The Config tab does it with the PluginCallGate::Scope that
	// ModLoaderWindow::Render holds. Any other caller takes a scope of its own.
	//
	// Two loaded plugins can report the same name. This gives the newest schema
	// registered under it, whichever of them that is, so only a caller holding a
	// scope may read it.
	const ConfigSchema* GetPluginSchema(const char* pluginName);

	// The schema registered by this plugin. self is the loader's own for the
	// plugin, module its DLL. While no other listed plugin reports the name, this
	// is the newest schema registered under it. While one does, it is only a
	// schema shown to be this plugin's: registered with the loader's name for it,
	// or lying in its DLL and not registered with the loader's name for another.
	//
	// The caller keeps the DLL loaded as above. LoadBlockingStateForPlugin does it
	// by running, on whichever thread is loading the plugin, under the plugin
	// manager's lock, which another thread needs to start unloading it. The plugin
	// manager's RunningSettings::Running, reached on the game thread from a
	// plugin's own call, holds that same lock from before this call until it has
	// copied the last string, looks up running plugins only, and hands out those
	// copies.
	const ConfigSchema* GetPluginSchema(const IPluginSelf* self, HMODULE module);

	// Drops the cached schema pointers for a plugin, and any that lie in its DLL.
	// MUST be called before that DLL is unloaded. self and module as above. Every
	// other entry under the name goes too, unless its name address or its DLL is
	// that of another listed plugin of the name.
	//
	// A registered ConfigSchema lives in the plugin's own module: the entry array
	// and every section, key and description string in it are static data inside
	// the DLL, and the manager stores only the pointer. Once FreeLibrary has run,
	// reading any of it is a read from unmapped memory. That survived unnoticed
	// because Windows often leaves the pages readable for a while, which turns a
	// crash into stale text on screen -- arguably the worse outcome, since it looks
	// like the config UI working.
	void ForgetPluginSchema(const IPluginSelf* self, HMODULE module);
}
