#include "pch.h"
#include "config_admin.h"

#include "config_edit.h"
#include "config_manager.h"
#include "config_notify.h"
#include "config_value_check.h"
#include "logging/logger.h"
#include "plugins/declared_features_text.h"
#include "utils/game_thread_dispatch.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>

namespace ConfigAdmin
{
	namespace
	{
		std::atomic<Source*> s_source{ nullptr };

		std::wstring Wide(const char* text)
		{
			const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
			std::wstring wide(length > 0 ? length : 1, L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text, -1, wide.data(), length);
			wide.resize(wide.size() - 1);
			return wide;
		}

		// True on the game thread. Anywhere else, warns the first time for who.
		// who can be any text a caller passes, so only the start of it is kept,
		// and only so many warnings are given and remembered.
		bool OnGameThread(const char* call, const char* who)
		{
			if (GameThreadDispatch::IsGameThread())
				return true;

			constexpr size_t kMaxWarnings = 64;
			char name[64];
			ModLoaderLogger::CopyToPlugin(who, name, sizeof(name));

			static std::mutex mutex;
			static std::set<std::string> warned;
			std::lock_guard<std::mutex> lock(mutex);
			if (warned.size() < kMaxWarnings && warned.insert(std::string(call) + '\n' + name).second)
				ModLoaderLogger::LogWarn(L"[ConfigAdmin] %s(%s) refused: call it on the game thread, from Tick",
				                         Wide(call).c_str(), Wide(name).c_str());
			return false;
		}

		// The source, or null before the loader has started the plugins.
		Source* ReadySource()
		{
			Source* source = s_source.load();
			return source && source->Ready() ? source : nullptr;
		}

		// The entry as the value checks take it. Good while setting is.
		ConfigEntry AsEntry(const Setting& setting)
		{
			return { setting.section.c_str(), setting.key.c_str(), setting.type, setting.defaultValue.c_str(),
				setting.description.c_str(), setting.rangeMin, setting.rangeMax };
		}

		// The (section, key) of a running plugin named name, matched without
		// regard to case, as the ini is. Two plugins can report the name: the
		// first that declares the setting gives it. Returns 0 or an error code.
		int Find(const char* name, const char* section, const char* key, std::string& outPlugin, Setting& outSetting)
		{
			Source* source = ReadySource();
			if (!source)
				return PLUGIN_CONFIG_ADMIN_NOT_READY;
			if (!name)
				return PLUGIN_CONFIG_ADMIN_NO_PLUGIN;

			bool named = false;
			for (const Plugin& plugin : source->Running())
			{
				if (_stricmp(plugin.name.c_str(), name) != 0)
					continue;
				named = true;
				for (const Setting& setting : plugin.settings)
					if (section && key && _stricmp(setting.section.c_str(), section) == 0 &&
						_stricmp(setting.key.c_str(), key) == 0)
					{
						outPlugin = plugin.name;
						outSetting = setting;
						return 0;
					}
			}
			return named ? PLUGIN_CONFIG_ADMIN_NO_SETTING : PLUGIN_CONFIG_ADMIN_NO_PLUGIN;
		}

		bool Peek(const std::string& plugin, const Setting& setting, std::string& out)
		{
			return ModLoaderLogger::PeekStringForPlugin(plugin.c_str(), setting.section.c_str(),
				setting.key.c_str(), setting.defaultValue.c_str(), out);
		}

		// A read trims bytes up to a space from both ends, then one pair of
		// matching quotes.
		bool ReadsBackAsGiven(const std::string& text)
		{
			if (text.empty())
				return true;
			if (static_cast<unsigned char>(text.front()) <= 0x20 || static_cast<unsigned char>(text.back()) <= 0x20)
				return false;
			return !(text.size() >= 2 && text.front() == text.back() && (text.front() == '"' || text.front() == '\''));
		}

		// True if the ini already holds the value stored, so there is nothing to
		// write. current is its text and stored the checked text to store. A
		// number is judged as the owner's ReadInt or ReadFloat gives it, which can
		// differ from what the whole text says. Text that is no number never
		// counts as one, whatever those reads make of it.
		bool AlreadyHolds(const std::string& plugin, const Setting& setting, const std::string& current,
		                  const std::string& stored)
		{
			if (setting.type != ConfigValueType::Integer && setting.type != ConfigValueType::Float)
				return current == stored;

			char* end = nullptr;
			std::strtod(current.c_str(), &end);
			if (end == current.c_str() || *end != '\0')
				return false;

			if (setting.type == ConfigValueType::Float)
				return ModLoaderLogger::ReadFloatFromText(current) == ModLoaderLogger::ReadFloatFromText(stored);

			int read = 0;
			return ModLoaderLogger::PeekIntForPlugin(plugin.c_str(), setting.section.c_str(), setting.key.c_str(),
					atoi(setting.defaultValue.c_str()), read) &&
				read == atoi(stored.c_str());
		}

		std::string Escape(const std::string& text)
		{
			std::string out;
			out.reserve(text.size());
			for (const char c : text)
				switch (c)
				{
				case '\\': out += "\\\\"; break;
				case '\t': out += "\\t"; break;
				case '\r': out += "\\r"; break;
				case '\n': out += "\\n"; break;
				default: out += c; break;
				}
			return out;
		}

		const char* TypeName(ConfigValueType type)
		{
			switch (type)
			{
			case ConfigValueType::Integer: return "integer";
			case ConfigValueType::Float:   return "float";
			case ConfigValueType::Boolean: return "boolean";
			case ConfigValueType::Keybind: return "keybind";
			case ConfigValueType::Choice:  return "choice";
			default:                       return "string";
			}
		}

		std::string Number(float value)
		{
			char text[32];
			snprintf(text, sizeof(text), "%.9g", value);
			return text;
		}

		void AppendRow(std::string& text, const std::string& plugin, const Setting& setting)
		{
			const ConfigEntry entry = AsEntry(setting);
			const ConfigValueCheck::SettingTags tags = ConfigValueCheck::ParseSettingTags(entry.description);
			const bool secret = ConfigValueCheck::IsSecretSetting(entry);

			std::string value;
			Peek(plugin, setting, value);

			std::string flags;
			const auto flag = [&flags](bool set, const char* name)
			{
				if (!set) return;
				if (!flags.empty()) flags += ',';
				flags += name;
			};
			flag(secret, "secret");
			flag(tags.restart, "restart");
			flag(setting.type == ConfigValueType::Keybind, "readonly");
			flag(secret && !value.empty(), "hasvalue");

			const bool ranged = (setting.type == ConfigValueType::Integer || setting.type == ConfigValueType::Float) &&
				setting.rangeMax > setting.rangeMin;

			std::string choices;
			for (const std::string& choice : ConfigEdit::GetChoices(&entry))
			{
				if (!choices.empty()) choices += '|';
				choices += choice;
			}

			for (const std::string& field : {
					std::string("setting"), Escape(plugin), Escape(setting.section), Escape(setting.key),
					std::string(TypeName(setting.type)), flags.empty() ? std::string("-") : flags,
					ranged ? Number(setting.rangeMin) : std::string("-"),
					ranged ? Number(setting.rangeMax) : std::string("-"),
					secret ? std::string() : Escape(setting.defaultValue),
					secret ? std::string() : Escape(value),
					choices.empty() ? std::string("-") : Escape(choices) })
			{
				text += field;
				text += '\t';
			}
			text += Escape(tags.description);
			text += '\n';
		}

		int ListSettings(char* buf, size_t size)
		{
			if (!OnGameThread("ListSettings", "any plugin"))
				return PLUGIN_CONFIG_ADMIN_WRONG_THREAD;
			Source* source = ReadySource();
			if (!source)
				return PLUGIN_CONFIG_ADMIN_NOT_READY;

			std::vector<Plugin> plugins = source->Running();
			std::sort(plugins.begin(), plugins.end(), [](const Plugin& a, const Plugin& b)
				{ return DeclaredFeaturesText::NameLess(a.name, b.name); });

			std::string text = "format\t1\nkind\tconfig-settings\n";
			for (const Plugin& plugin : plugins)
			{
				text += "plugin\t" + Escape(plugin.name) + "\t" + Escape(plugin.version) + "\n";
				for (const Setting& setting : plugin.settings)
					if (setting.type != ConfigValueType::Hidden)
						AppendRow(text, plugin.name, setting);
			}
			if (buf && size > 0)
				ModLoaderLogger::CopyToPlugin(text, buf,
					static_cast<int>(size < INT_MAX ? size : INT_MAX));
			return static_cast<int>(text.size());
		}

		int GetSetting(const char* plugin, const char* section, const char* key, char* out, size_t size)
		{
			if (!OnGameThread("GetSetting", plugin ? plugin : "?"))
				return PLUGIN_CONFIG_ADMIN_WRONG_THREAD;

			std::string owner;
			Setting setting;
			if (const int error = Find(plugin, section, key, owner, setting))
				return error;
			if (ConfigValueCheck::IsSecretSetting(AsEntry(setting)))
				return PLUGIN_CONFIG_ADMIN_REFUSED;

			std::string value;
			if (!Peek(owner, setting, value))
				return PLUGIN_CONFIG_ADMIN_NOT_READY;
			if (out && size > 0)
				ModLoaderLogger::CopyToPlugin(value, out,
					static_cast<int>(size < INT_MAX ? size : INT_MAX));
			return static_cast<int>(value.size());
		}

		int SetSetting(const IPluginSelf* caller, const char* plugin, const char* section, const char* key,
		               const char* value, unsigned flags)
		{
			const char* who = caller && caller->name ? caller->name : "?";
			if (!OnGameThread("SetSetting", who))
				return PLUGIN_CONFIG_ADMIN_WRONG_THREAD;
			if (flags & ~PLUGIN_CONFIG_SET_CHECK_ONLY)
				return PLUGIN_CONFIG_ADMIN_REFUSED;
			if (ConfigNotify::Firing())
				return PLUGIN_CONFIG_ADMIN_BUSY;

			std::string owner;
			Setting setting;
			if (const int error = Find(plugin, section, key, owner, setting))
				return error;
			if (setting.type == ConfigValueType::Keybind || setting.type == ConfigValueType::Hidden)
				return PLUGIN_CONFIG_ADMIN_REFUSED;

			std::string stored;
			if (!value || !ReadsBackAsGiven(value) ||
				!ConfigValueCheck::CheckSettingValue(AsEntry(setting), value, stored) ||
				!ReadsBackAsGiven(stored))
				return PLUGIN_CONFIG_ADMIN_BAD_VALUE;
			const ModLoaderLogger::IniWrite fits = ModLoaderLogger::CheckStringForPlugin(owner.c_str(),
				setting.section.c_str(), setting.key.c_str(), stored.c_str());
			if (fits != ModLoaderLogger::IniWrite::Written)
				return fits == ModLoaderLogger::IniWrite::CannotHold ? PLUGIN_CONFIG_ADMIN_BAD_VALUE
				                                                    : PLUGIN_CONFIG_ADMIN_WRITE_FAILED;

			std::string current;
			if (!Peek(owner, setting, current))
				return PLUGIN_CONFIG_ADMIN_NOT_READY;
			// For a secret that answer would let a caller confirm a guess.
			if (!ConfigValueCheck::IsSecretSetting(AsEntry(setting)) &&
				AlreadyHolds(owner, setting, current, stored))
				return 1;
			if (flags & PLUGIN_CONFIG_SET_CHECK_ONLY)
				return 0;

			if (ModLoaderLogger::WriteStringForPlugin(owner.c_str(), setting.section.c_str(),
					setting.key.c_str(), stored.c_str()) != ModLoaderLogger::IniWrite::Written)
				return PLUGIN_CONFIG_ADMIN_WRITE_FAILED;

			ModLoaderLogger::LogInfo(L"[ConfigAdmin] %s changed %s %s.%s", Wide(who).c_str(),
				Wide(owner.c_str()).c_str(), Wide(setting.section.c_str()).c_str(), Wide(setting.key.c_str()).c_str());
			ConfigNotify::Fire(owner.c_str(), setting.section.c_str(), setting.key.c_str(), stored.c_str());
			return 0;
		}

		IPluginConfigAdmin s_table = { ListSettings, GetSetting, SetSetting };
	}

	void SetSource(Source* source)
	{
		s_source.store(source);
	}

	IPluginConfigAdmin* Table()
	{
		return &s_table;
	}
}
