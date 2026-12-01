#pragma once

#include "plugins/plugin_interface.h"

// The plugins waiting to hear that one of their own settings changed. One list
// on every build, whichever table a plugin registered through. Safe from any
// thread.
namespace ConfigNotify
{
	// self scopes the callback to that plugin's own settings. Registering the
	// same (self, callback) again does nothing.
	void Register(const IPluginSelf* self, PluginConfigChangedCallback callback);
	void Unregister(const IPluginSelf* self, PluginConfigChangedCallback callback);

	// Drops every callback of self. MUST run before that plugin's DLL is freed.
	void Forget(const IPluginSelf* self);

	// True while this thread is inside a callback that Fire called.
	bool Firing();

	// Calls the callbacks of the plugin named pluginName, on this thread, with
	// no lock held, so a callback may call back in.
	void Fire(const char* pluginName, const char* section, const char* key, const char* newValue);
}
