#pragma once

#include "plugins/plugin_interface.h"
#include <string>
#include <vector>

// The calls behind IPluginConfigAdmin: list, read and change the settings the
// running plugins declare. Every build. The rules are on the struct in
// plugin_interface.h.
namespace ConfigAdmin
{
	// A copy of one schema entry, which stays good once its plugin is gone.
	struct Setting
	{
		std::string     section;
		std::string     key;
		ConfigValueType type = ConfigValueType::String;
		std::string     defaultValue;
		std::string     description;
		float           rangeMin = 0.0f;
		float           rangeMax = 0.0f;
	};

	struct Plugin
	{
		std::string          name;
		std::string          version;
		std::vector<Setting> settings;   // in schema order
	};

	// Where the running plugins come from.
	class Source
	{
	public:
		virtual ~Source() = default;

		// False until the loader has started the plugins.
		virtual bool Ready() = 0;

		// Every running plugin that has a schema, in any order. The copies are
		// made under the plugin manager's lock, which is released on return.
		virtual std::vector<Plugin> Running() = 0;
	};

	// Until a source is set, every call answers PLUGIN_CONFIG_ADMIN_NOT_READY.
	// source must outlive the calls.
	void SetSource(Source* source);

	// The table plugins are given.
	IPluginConfigAdmin* Table();
}
