#include "pch.h"
#include "config_notify.h"

#include "plugins/plugin_manager.h"
#include "plugins/plugin_call_gate.h"
#include "plugins/plugin_guard.h"

#include <algorithm>
#include <mutex>
#include <vector>

namespace ConfigNotify
{
	namespace
	{
		// Callbacks are tagged with the registering plugin's stable IPluginSelf*
		// (the pointer passed to PluginInit), so Fire matches by pointer rather
		// than by a plugin-supplied name.
		struct CallbackEntry
		{
			PluginConfigChangedCallback callback;
			const IPluginSelf* self;
		};

		std::mutex s_mutex;
		thread_local int t_firing = 0;
		std::vector<CallbackEntry> s_callbacks;

		// Call with s_mutex held.
		bool Registered(const IPluginSelf* self, PluginConfigChangedCallback callback)
		{
			return std::any_of(s_callbacks.begin(), s_callbacks.end(),
				[&](const CallbackEntry& e) { return e.callback == callback && e.self == self; });
		}
	}

	void Register(const IPluginSelf* self, PluginConfigChangedCallback callback)
	{
		if (!callback) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		if (!Registered(self, callback))
			s_callbacks.push_back({ callback, self });
	}

	void Unregister(const IPluginSelf* self, PluginConfigChangedCallback callback)
	{
		if (!callback) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		std::erase_if(s_callbacks,
			[&](const CallbackEntry& e) { return e.callback == callback && e.self == self; });
	}

	void Forget(const IPluginSelf* self)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		std::erase_if(s_callbacks, [&](const CallbackEntry& e) { return e.self == self; });
	}

	bool Firing()
	{
		return t_firing > 0;
	}

	void Fire(const char* pluginName, const char* section, const char* key, const char* newValue)
	{
		// Resolve the owning plugin to its stable self pointer once, then filter
		// by pointer identity, which also sidesteps any case mismatch in names.
		const IPluginSelf* changedSelf = pluginName ? PluginManager::GetSelfForPlugin(pluginName) : nullptr;

		PluginCallGate::Scope gate;   // before the callbacks are read
		std::vector<PluginConfigChangedCallback> toCall;
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			for (const CallbackEntry& e : s_callbacks)
				if (changedSelf && e.self == changedSelf)
					toCall.push_back(e.callback);
		}
		for (auto cb : toCall)
		{
			{
				// An earlier one, or an unload, may have removed this one.
				std::lock_guard<std::mutex> lock(s_mutex);
				if (!Registered(changedSelf, cb))
					continue;
			}
			++t_firing;   // Invoke returns even when the callback faults
			PluginGuard::Invoke(cb, "config-changed callback", section, key, newValue);
			--t_firing;
		}
	}
}
