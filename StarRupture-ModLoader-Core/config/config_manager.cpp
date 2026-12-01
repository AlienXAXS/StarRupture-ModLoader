#include "config_manager.h"
#include "config_edit.h"
#include "config_notify.h"
#include "logging/logger.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ModLoaderLogger
{
	static wchar_t g_configDirectory[MAX_PATH] = {};
	// A caller that also holds the plugin manager's lock takes it before this one:
	// nothing that holds g_configLock calls into the plugin manager.
	static CRITICAL_SECTION g_configLock;
	static bool g_configInitialized = false;

	// ---------------------------------------------------------------------------
	// File-mtime cache — eliminates per-frame GetPrivateProfileStringW calls.
	// The mtime of each INI file is checked at most every 500 ms. On change,
	// the cache for that file is cleared so values repopulate on the next read,
	// giving transparent live-reload to all plugins at no per-frame cost.
	// Must always be accessed with g_configLock held.
	// ---------------------------------------------------------------------------

	struct PluginFileCache
	{
		FILETIME lastMtime = {};
		ULONGLONG lastMtimeCheckMs = 0; // GetTickCount64() of last mtime check
		std::unordered_map<std::string, std::string> entries; // "Section\nKey" → value
	};

	static std::unordered_map<std::wstring, PluginFileCache> g_fileCache;
	static constexpr ULONGLONG kMtimeCheckIntervalMs = 500;

	// g_schemaLock guards g_schemas and g_listed and nothing else. It is held only
	// while those are touched, never across file I/O or a call out, so a lookup does not
	// wait for an INI read or write. g_configLock is not taken while it is held.
	// A caller that also holds the plugin manager's lock takes that one first.
	static CRITICAL_SECTION g_schemaLock;
	//
	// Two loaded plugins can report the same name, so an entry also records whose
	// it is. One's registration never replaces the other's, and dropping one's
	// leaves what the name address or the DLL shows to be the other's.
	struct SchemaEntry
	{
		std::string name;
		// self->name as the plugin passed it. The loader gives each plugin its own
		// copy of the name, so the address tells same-named plugins apart. It is
		// only ever compared, never read through.
		const char* nameAddress;
		HMODULE module; // the DLL the schema is in, null if it is in none
		const ConfigSchema* schema;
	};
	static std::vector<SchemaEntry> g_schemas; // oldest registration first

	// A plugin whose DLL is loaded, as the plugin manager lists it.
	struct ListedPlugin
	{
		std::string name;
		const char* nameAddress; // the loader's own self->name, as above
		HMODULE module;
	};
	static std::vector<ListedPlugin> g_listed;

	// The three below are called with g_schemaLock held.
	static bool IsOtherOfName(const ListedPlugin& other, const IPluginSelf* self)
	{
		return other.nameAddress != self->name && other.name == self->name;
	}

	static bool NameIsShared(const IPluginSelf* self)
	{
		return std::ranges::any_of(g_listed,
			[self](const ListedPlugin& other) { return IsOtherOfName(other, self); });
	}

	// Whether the entry is shown to belong to another plugin of self's name.
	static bool IsTiedToOtherOfName(const SchemaEntry& entry, const IPluginSelf* self)
	{
		return std::ranges::any_of(g_listed, [&entry, self](const ListedPlugin& other)
		{
			return IsOtherOfName(other, self)
				&& (entry.nameAddress == other.nameAddress || (entry.module && entry.module == other.module));
		});
	}

	static HMODULE ModuleHolding(const void* address)
	{
		HMODULE module = nullptr;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		                   static_cast<LPCWSTR>(address), &module);
		return module;
	}

	static FILETIME GetFileMtime(const wchar_t* path)
	{
		WIN32_FILE_ATTRIBUTE_DATA info = {};
		GetFileAttributesExW(path, GetFileExInfoStandard, &info);
		return info.ftLastWriteTime;
	}

	// Returns cached string for (path, "Section\nKey"), or nullptr on miss.
	// Invalidates the entire file cache if the file's mtime has changed.
	// Must be called with g_configLock held.
	static const std::string* CacheLookup(PluginFileCache& fc, const wchar_t* path, const std::string& cacheKey)
	{
		const ULONGLONG now = GetTickCount64();
		if (now - fc.lastMtimeCheckMs >= kMtimeCheckIntervalMs)
		{
			fc.lastMtimeCheckMs = now;
			const FILETIME mt = GetFileMtime(path);
			if (mt.dwLowDateTime != fc.lastMtime.dwLowDateTime ||
				mt.dwHighDateTime != fc.lastMtime.dwHighDateTime)
			{
				fc.lastMtime = mt;
				fc.entries.clear(); // file changed on disk — repopulate on demand
			}
		}

		auto it = fc.entries.find(cacheKey);
		return (it != fc.entries.end()) ? &it->second : nullptr;
	}

	// Build path to plugin's config file
	static bool GetPluginConfigPath(const char* pluginName, wchar_t* outPath, int maxLen)
	{
		if (!pluginName || !outPath || maxLen < MAX_PATH)
			return false;

		// Convert plugin name to wide string
		wchar_t wPluginName[256];
		MultiByteToWideChar(CP_UTF8, 0, pluginName, -1, wPluginName, 256);

		// Build path: Plugins\config\PluginName.ini
		swprintf_s(outPath, maxLen, L"%s\\%s.ini", g_configDirectory, wPluginName);
		return true;
	}

	static std::string CacheKey(const char* section, const char* key)
	{
		std::string cacheKey;
		cacheKey.reserve(strlen(section) + 1 + strlen(key));
		cacheKey += section;
		cacheKey += '\n';
		cacheKey += key;
		return cacheKey;
	}

	// The profile read behind both reads below. Must be called with g_configLock
	// held.
	static void ReadIniValue(const wchar_t* configPath, const char* section, const char* key,
	                         const char* defaultValue, wchar_t (&wValue)[1024])
	{
		wchar_t wSection[256], wKey[256];
		MultiByteToWideChar(CP_UTF8, 0, section, -1, wSection, 256);
		MultiByteToWideChar(CP_UTF8, 0, key, -1, wKey, 256);

		wchar_t wDefault[1024] = L"";
		if (defaultValue)
			MultiByteToWideChar(CP_UTF8, 0, defaultValue, -1, wDefault, 1024);

		GetPrivateProfileStringW(wSection, wKey, wDefault, wValue, 1024, configPath);
	}

	static std::string ToUtf8(const wchar_t (&wValue)[1024])
	{
		char value[1024 * 3] = {};
		WideCharToMultiByte(CP_UTF8, 0, wValue, -1, value, sizeof(value), nullptr, nullptr);
		return value;
	}

	void CopyToPlugin(std::string_view value, char* out, int maxLen)
	{
		size_t length = value.size();
		if (length >= static_cast<size_t>(maxLen))
		{
			length = static_cast<size_t>(maxLen) - 1;
			// A continuation byte at the cut belongs to a character that started earlier.
			while (length > 0 && (static_cast<unsigned char>(value[length]) & 0xC0) == 0x80)
				--length;
		}
		value.copy(out, length);
		out[length] = '\0';
	}

	bool PeekStringForPlugin(const char* pluginName, const char* section, const char* key, const char* defaultValue,
	                         std::string& out)
	{
		if (!g_configInitialized || !pluginName || !section || !key)
			return false;

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(pluginName, configPath, MAX_PATH))
			return false;

		EnterCriticalSection(&g_configLock);

		PluginFileCache& fc = g_fileCache[configPath];
		if (const std::string* cached = CacheLookup(fc, configPath, CacheKey(section, key)))
			out = *cached;
		else
		{
			wchar_t wValue[1024];
			ReadIniValue(configPath, section, key, defaultValue, wValue);
			out = ToUtf8(wValue);
		}

		LeaveCriticalSection(&g_configLock);
		return true;
	}

	bool PeekIntForPlugin(const char* pluginName, const char* section, const char* key, int defaultValue, int& out)
	{
		if (!g_configInitialized || !pluginName || !section || !key)
			return false;

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(pluginName, configPath, MAX_PATH))
			return false;

		// Convert to wide strings
		wchar_t wSection[256], wKey[256];
		MultiByteToWideChar(CP_UTF8, 0, section, -1, wSection, 256);
		MultiByteToWideChar(CP_UTF8, 0, key, -1, wKey, 256);

		EnterCriticalSection(&g_configLock);
		out = GetPrivateProfileIntW(wSection, wKey, defaultValue, configPath);
		LeaveCriticalSection(&g_configLock);
		return true;
	}

	// ReadFloat reads this much of a stored value, the terminating NUL included.
	static constexpr int kReadFloatBytes = 32;

	float ReadFloatFromText(const std::string& text)
	{
		char read[kReadFloatBytes];
		CopyToPlugin(text, read, sizeof(read));
		return static_cast<float>(atof(read));
	}

	// Implementation functions
	static bool ConfigReadString(const IPluginSelf* self, const char* section, const char* key, char* outValue,
	                             int maxLen, const char* defaultValue)
	{
		if (!g_configInitialized || !self || !self->name || !section || !key || !outValue || maxLen <= 0)
			return false;

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(self->name, configPath, MAX_PATH))
			return false;

		const std::string cacheKey = CacheKey(section, key);

		EnterCriticalSection(&g_configLock);

		PluginFileCache& fc = g_fileCache[configPath];
		if (const std::string* cached = CacheLookup(fc, configPath, cacheKey))
		{
			CopyToPlugin(*cached, outValue, maxLen);
			LeaveCriticalSection(&g_configLock);
			return true;
		}

		// Cache miss — read from INI, populate cache. The cache keeps the whole
		// value: how much of it this caller has room for is not the next one's.
		wchar_t wValue[1024];
		ReadIniValue(configPath, section, key, defaultValue, wValue);

		const std::string& value = fc.entries[cacheKey] = ToUtf8(wValue);
		CopyToPlugin(value, outValue, maxLen);

		LeaveCriticalSection(&g_configLock);
		return true;
	}

	// The profile API keeps an ini as UTF-16 only if it already starts with that
	// byte order mark. Any other ini it reads and writes in the system code page.
	static bool HasUtf16Bom(const std::string& bytes)
	{
		return bytes.size() >= 2 && bytes[0] == '\xFF' && bytes[1] == '\xFE';
	}

	// shutOut is set when the file is there but could not be opened.
	static std::string ReadFileBytes(const wchar_t* path, bool* shutOut = nullptr)
	{
		errno = 0;
		std::ifstream in(path, std::ios::binary);
		if (shutOut)
			*shutOut = !in && errno != ENOENT;
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}

	template <int N>
	static bool Widen(UINT codePage, const char* text, wchar_t (&out)[N])
	{
		const DWORD flags = codePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
		return MultiByteToWideChar(codePage, flags, text, -1, out, N) > 0;
	}

	// Whether text comes back unchanged from the system code page.
	static bool FitsCodePage(const wchar_t* text)
	{
		char narrow[4096];
		wchar_t back[1024];
		return WideCharToMultiByte(CP_ACP, 0, text, -1, narrow, sizeof(narrow), nullptr, nullptr) > 0 &&
			Widen(CP_ACP, narrow, back) && wcscmp(back, text) == 0;
	}

	// The byte order mark is not enough: the profile API takes an ini as UTF-16
	// only while IsTextUnicode also accepts the file. Otherwise it reads it in
	// the system code page, where every key looks missing, and appends the next
	// write as code page text.
	static bool ReadsAsUtf16(const std::string& bytes)
	{
		return HasUtf16Bom(bytes) &&
			IsTextUnicode(bytes.data(), static_cast<int>(bytes.size()), nullptr);
	}

	struct IniText
	{
		wchar_t section[256];
		wchar_t key[256];
		wchar_t value[1024];
	};

	// Whether text can leave a UTF-16 ini no longer taken as one: it has U+0A0D,
	// U+FFFE or U+FFFF, or a unit in U+0A00 to U+0AFF directly before one whose
	// low byte is 0x0D. next is what counts as following the last unit.
	static bool CanEndUtf16(const wchar_t* text, wchar_t next)
	{
		if (wcspbrk(text, L"\x0A0D\xFFFE\xFFFF"))
			return true;
		for (; *text; ++text)
		{
			const wchar_t after = text[1] ? text[1] : next;
			if ((*text & 0xFF00) == 0x0A00 && (after & 0x00FF) == 0x0D)
				return true;
		}
		return false;
	}

	// The rule for what a UTF-16 ini takes, from trying writes to small files
	// with the profile API. IsTextUnicode judges the whole file, so it also
	// refuses some text that a longer ini would keep. It is not exact: hand-built
	// mixes of byte-swapped control characters can get through. It does not cover
	// the rewrite InitializeFromSchema makes at startup.
	static bool FitsUtf16Ini(const IniText& text)
	{
		// A value is followed by the carriage return that ends its line, a name by
		// '=' or ']', neither of which counts.
		return !CanEndUtf16(text.section, L'\0') && !CanEndUtf16(text.key, L'\0') &&
			!CanEndUtf16(text.value, L'\r');
	}

	// Fills out with what to write and returns Written if the INI at configPath can
	// take it. Must be called with g_configLock held.
	static IniWrite PrepareIniText(const wchar_t* configPath, const char* section, const char* key, const char* value,
	                               IniText& out)
	{
		// A line break would end the value and start another line of the ini.
		if (strpbrk(value, "\r\n") || !Widen(CP_UTF8, section, out.section) || !Widen(CP_UTF8, key, out.key))
			return IniWrite::CannotHold;

		if (!Widen(CP_UTF8, value, out.value))
			return IniWrite::CannotHold;

		bool shutOut = false;
		const bool fits = ReadsAsUtf16(ReadFileBytes(configPath, &shutOut))
			? FitsUtf16Ini(out)
			: FitsCodePage(out.section) && FitsCodePage(out.key) && FitsCodePage(out.value);
		if (fits)
			return IniWrite::Written;
		// What a file that cannot be opened could hold is not known.
		return shutOut ? IniWrite::Failed : IniWrite::CannotHold;
	}

	IniWrite CheckStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value)
	{
		if (!g_configInitialized || !pluginName || !section || !key || !value)
			return IniWrite::Failed;

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(pluginName, configPath, MAX_PATH))
			return IniWrite::Failed;

		IniText text;
		EnterCriticalSection(&g_configLock);
		const IniWrite result = PrepareIniText(configPath, section, key, value, text);
		LeaveCriticalSection(&g_configLock);
		return result;
	}

	IniWrite WriteStringForPlugin(const char* pluginName, const char* section, const char* key, const char* value)
	{
		if (!g_configInitialized || !pluginName || !section || !key || !value)
			return IniWrite::Failed;

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(pluginName, configPath, MAX_PATH))
			return IniWrite::Failed;

		IniText text;
		EnterCriticalSection(&g_configLock);

		IniWrite result = PrepareIniText(configPath, section, key, value, text);
		if (result == IniWrite::Written &&
			!WritePrivateProfileStringW(text.section, text.key, text.value, configPath))
			result = IniWrite::Failed;

		// Invalidate the cached entry so the next read reflects the write immediately,
		// without waiting for the 500 ms mtime check to fire.
		if (result == IniWrite::Written)
		{
			auto it = g_fileCache.find(configPath);
			if (it != g_fileCache.end())
				it->second.entries.erase(CacheKey(section, key));
		}

		LeaveCriticalSection(&g_configLock);

#ifdef MODLOADER_CLIENT_BUILD
		// Keep the loader's own copy of this plugin's values in step, so the
		// Config tab shows what was just written. Not an OnConfigChanged: that
		// is the caller's to fire, if the owner has not applied the change itself.
		if (result == IniWrite::Written)
			ConfigEdit::NoteWritten(pluginName, section, key, value);
#endif
		return result;
	}

	// False while the file is there but cannot be opened, as when another program
	// holds it. The profile API then makes every key look missing.
	static bool CanOpenForRead(const wchar_t* path)
	{
		const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return GetLastError() == ERROR_FILE_NOT_FOUND;
		CloseHandle(file);
		return true;
	}

	bool ReadStoredStringForPlugin(const char* pluginName, const char* section, const char* key,
	                               const char* defaultValue, std::string& out)
	{
		wchar_t configPath[MAX_PATH];
		if (!g_configInitialized || !GetPluginConfigPath(pluginName, configPath, MAX_PATH))
			return false;

		// Room for the longest value a read gets, as UTF-8.
		char value[1024 * 3] = {};

		EnterCriticalSection(&g_configLock);
		bool read = CanOpenForRead(configPath);
		if (read)
		{
			// A cached value can outlast an outside change to the file for a
			// short while.
			g_fileCache.erase(configPath);
			IPluginSelf self = {};
			self.name = pluginName;
			read = ConfigReadString(&self, section, key, value, sizeof(value), defaultValue);
		}
		LeaveCriticalSection(&g_configLock);

		if (read)
			out = value;
		return read;
	}

	static bool ConfigWriteString(const IPluginSelf* self, const char* section, const char* key, const char* value)
	{
		return self && WriteStringForPlugin(self->name, section, key, value) == IniWrite::Written;
	}

	static int ConfigReadInt(const IPluginSelf* self, const char* section, const char* key, int defaultValue)
	{
		int value = defaultValue;
		if (self)
			PeekIntForPlugin(self->name, section, key, defaultValue, value);
		return value;
	}

	static bool ConfigWriteInt(const IPluginSelf* self, const char* section, const char* key, int value)
	{
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%d", value);
		return ConfigWriteString(self, section, key, buffer);
	}

	static float ConfigReadFloat(const IPluginSelf* self, const char* section, const char* key, float defaultValue)
	{
		char defaultStr[32];
		snprintf(defaultStr, sizeof(defaultStr), "%.6f", defaultValue);

		char valueStr[kReadFloatBytes];
		if (!ConfigReadString(self, section, key, valueStr, sizeof(valueStr), defaultStr))
			return defaultValue;

		return ReadFloatFromText(valueStr);
	}

	static bool ConfigWriteFloat(const IPluginSelf* self, const char* section, const char* key, float value)
	{
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%.6f", value);
		return ConfigWriteString(self, section, key, buffer);
	}

	static bool ConfigReadBool(const IPluginSelf* self, const char* section, const char* key, bool defaultValue)
	{
		char buf[16] = {};
		const char* def = defaultValue ? "1" : "0";
		if (!ConfigReadString(self, section, key, buf, sizeof(buf), def))
			return defaultValue;
		return (_stricmp(buf, "true") == 0 ||
			_stricmp(buf, "yes") == 0 ||
			strcmp(buf, "1") == 0);
	}

	static bool ConfigWriteBool(const IPluginSelf* self, const char* section, const char* key, bool value)
	{
		return ConfigWriteInt(self, section, key, value ? 1 : 0);
	}

	// Check if a key exists in the config file
	static bool ConfigKeyExists(const IPluginSelf* self, const char* section, const char* key)
	{
		if (!g_configInitialized || !self || !self->name || !section || !key)
			return false;

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(self->name, configPath, MAX_PATH))
			return false;

		// Convert section and key to wide strings
		wchar_t wSection[256], wKey[256];
		MultiByteToWideChar(CP_UTF8, 0, section, -1, wSection, 256);
		MultiByteToWideChar(CP_UTF8, 0, key, -1, wKey, 256);

		// Use a unique default that's unlikely to be a real value
		auto uniqueDefault = L"__CONFIG_KEY_NOT_FOUND__";
		wchar_t wValue[1024];

		EnterCriticalSection(&g_configLock);
		GetPrivateProfileStringW(wSection, wKey, uniqueDefault, wValue, 1024, configPath);
		LeaveCriticalSection(&g_configLock);

		return wcscmp(wValue, uniqueDefault) != 0;
	}

	// Manually parses an INI file into a "Section\nKey" -> value map, tracking the current
	// section as a simple state machine rather than relying on GetPrivateProfileStringW.
	// This matters because the Win32 profile APIs only ever read keys out of the FIRST
	// occurrence of a given "[Section]" header in the file; if a schema entry's section was
	// ever reordered non-contiguously (see WriteFormattedConfig), earlier ModLoader builds
	// could have written a duplicate "[Section]" header later in the file, stranding that
	// key's value where GetPrivateProfileStringW can never see it. This parser instead walks
	// every line once and lets the last occurrence of a given section+key win, so values in a
	// duplicated section are still recovered when reformatting an existing config.
	// Must be called with g_configLock held.
	static std::unordered_map<std::string, std::string> ParseIniFileRaw(const wchar_t* configPath)
	{
		std::unordered_map<std::string, std::string> result;

		// Without a UTF-16 byte order mark the values are kept as the bytes in
		// the file, whose encoding is not known: decoding and re-encoding them
		// would change any that are not UTF-8.
		std::string text = ReadFileBytes(configPath);
		if (HasUtf16Bom(text))
		{
			const std::wstring wide(reinterpret_cast<const wchar_t*>(text.data() + 2),
			                        (text.size() - 2) / sizeof(wchar_t));
			const int length = static_cast<int>(wide.size());
			std::string utf8(wide.size() * 3, '\0');
			utf8.resize(WideCharToMultiByte(CP_UTF8, 0, wide.data(), length,
				utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr));
			text.swap(utf8);
		}

		std::string currentSection;
		size_t pos = 0;
		while (pos < text.size())
		{
			size_t eol = text.find_first_of("\r\n", pos);
			std::string line = (eol == std::string::npos) ? text.substr(pos) : text.substr(pos, eol - pos);
			pos = (eol == std::string::npos) ? text.size() : eol + 1;

			size_t start = line.find_first_not_of(" \t");
			if (start == std::string::npos)
				continue;
			line = line.substr(start);
			if (line[0] == ';' || line[0] == '#')
				continue;

			if (line[0] == '[')
			{
				size_t close = line.find(']');
				if (close != std::string::npos)
					currentSection = line.substr(1, close - 1);
				continue;
			}

			size_t eq = line.find('=');
			if (eq == std::string::npos || currentSection.empty())
				continue;

			std::string name = line.substr(0, eq);
			while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
				name.pop_back();

			// last occurrence wins across duplicate section headers
			result[currentSection + '\n' + name] = line.substr(eq + 1);
		}

		return result;
	}

	// Write a config file from the schema, with "; description" comment lines above each key.
	// Uses _wfopen directly: preserved values go back as the bytes ParseIniFileRaw
	// read, and a file that was UTF-16 stays UTF-16.
	//
	// overrides: optional map of "Section\nKey" -> raw value string.
	//   When a key is present in the map its existing value is written instead of
	//   the schema default, preserving user settings when reformatting an existing file.
	static void WriteFormattedConfig(const ConfigSchema* schema, const wchar_t* configPath,
	                                 const std::unordered_map<std::string, std::string>* overrides = nullptr)
	{
		std::string content;
		const char* lastSection = nullptr;
		std::unordered_set<std::string> writtenSections;

		for (int i = 0; i < schema->entryCount; ++i)
		{
			const ConfigEntry& entry = schema->entries[i];

			if (!lastSection || strcmp(lastSection, entry.section) != 0)
			{
				// Guard against non-contiguous entries sharing a section name (e.g. schema
				// reordering), which would otherwise emit a duplicate "[Section]" header.
				if (writtenSections.insert(entry.section).second)
				{
					if (lastSection)
						content += "\r\n"; // blank line between sections
					content += "[";
					content += entry.section;
					content += "]\r\n";
				}
				lastSection = entry.section;
			}

			// Determine the value to write: prefer override, fall back to schema default
			std::string valueStr;
			bool preserved = false;
			if (overrides)
			{
				std::string cacheKey = entry.section;
				cacheKey += '\n';
				cacheKey += entry.key;
				auto it = overrides->find(cacheKey);
				// An empty value is a setting of its own only for text and for a
				// keybind (no key). Any other type gets its default back.
				if (it != overrides->end() && (!it->second.empty() ||
					entry.type == ConfigValueType::String || entry.type == ConfigValueType::Keybind))
				{
					valueStr = it->second;
					preserved = true;
				}
			}

			if (!preserved)
			{
				// Numeric defaults are normalised through a small buffer;
				// string (and keybind) defaults are copied whole. They used
				// to go through the same 64-byte buffer, which silently cut
				// an asset path such as
				// "/Game/Chimera/Characters/VehicleAdv/Vehicle/SK_Vehicle.SK_Vehicle"
				// to 63 characters the first time the .ini was written.
				char valueBuf[64] = {};
				switch (entry.type)
				{
				case ConfigValueType::Boolean:
					{
						bool b = (_stricmp(entry.defaultValue, "true") == 0 ||
							_stricmp(entry.defaultValue, "1") == 0 ||
							_stricmp(entry.defaultValue, "yes") == 0);
						snprintf(valueBuf, sizeof(valueBuf), "%d", b ? 1 : 0);
						valueStr = valueBuf;
						break;
					}
				case ConfigValueType::Integer:
					snprintf(valueBuf, sizeof(valueBuf), "%d", atoi(entry.defaultValue));
					valueStr = valueBuf;
					break;
				case ConfigValueType::Float:
					snprintf(valueBuf, sizeof(valueBuf), "%.6f", static_cast<float>(atof(entry.defaultValue)));
					valueStr = valueBuf;
					break;
				default:
					valueStr = entry.defaultValue ? entry.defaultValue : "";
					break;
				}
			}

			// A Choice's description is "<text>|<choice>|<choice>": the text
			// goes on the comment line, the choices on a line of their own.
			std::string comment = entry.description ? entry.description : "";
			std::string choices;
			if (entry.type == ConfigValueType::Choice)
			{
				comment.resize((std::min)(comment.find('|'), comment.size()));
				for (const std::string& choice : ConfigEdit::GetChoices(&entry))
				{
					if (!choices.empty())
						choices += " | ";
					choices += choice;
				}
			}

			if (!comment.empty())
			{
				content += "; ";
				content += comment;
				content += "\r\n";
			}

			if (!choices.empty())
			{
				content += "; Choices: ";
				content += choices;
				content += "\r\n";
			}

			content += entry.key;
			content += "=";
			content += valueStr;
			content += "\r\n";
		}

		EnterCriticalSection(&g_configLock);

		const std::string existing = ReadFileBytes(configPath);
		if (HasUtf16Bom(existing))
		{
			// The schema's text and the values parsed from such a file are UTF-8.
			const int length = static_cast<int>(content.size());
			std::wstring wide(MultiByteToWideChar(CP_UTF8, 0, content.data(), length, nullptr, 0), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, content.data(), length, wide.data(), static_cast<int>(wide.size()));
			content.assign("\xFF\xFE");
			content.append(reinterpret_cast<const char*>(wide.data()), wide.size() * sizeof(wchar_t));
		}

		// Skip the write if the file already matches the generated content
		const bool needsWrite = existing != content;

		if (needsWrite)
		{
			FILE* f = nullptr;
			if (_wfopen_s(&f, configPath, L"wb") == 0 && f)
			{
				fwrite(content.c_str(), 1, content.size(), f);
				fclose(f);
			}
		}

		LeaveCriticalSection(&g_configLock);
	}

	// Helper to convert default value string to appropriate type and write
	static void WriteDefaultValue(const IPluginSelf* self, const ConfigEntry& entry)
	{
		switch (entry.type)
		{
		case ConfigValueType::String:
		case ConfigValueType::Choice:
		case ConfigValueType::Hidden:
			ConfigWriteString(self, entry.section, entry.key, entry.defaultValue);
			break;
		case ConfigValueType::Integer:
			ConfigWriteInt(self, entry.section, entry.key, atoi(entry.defaultValue));
			break;
		case ConfigValueType::Float:
			ConfigWriteFloat(self, entry.section, entry.key, static_cast<float>(atof(entry.defaultValue)));
			break;
		case ConfigValueType::Boolean:
			{
				bool boolVal = (_stricmp(entry.defaultValue, "true") == 0 ||
					_stricmp(entry.defaultValue, "1") == 0 ||
					_stricmp(entry.defaultValue, "yes") == 0);
				ConfigWriteBool(self, entry.section, entry.key, boolVal);
			}
			break;
		}
	}

	// Validate config and add missing entries
	static void ConfigValidateConfig(const IPluginSelf* self, const ConfigSchema* schema)
	{
		if (!g_configInitialized || !self || !self->name || !schema || !schema->entries)
			return;

		wchar_t wPluginName[256];
		MultiByteToWideChar(CP_UTF8, 0, self->name, -1, wPluginName, 256);

		int addedCount = 0;

		for (int i = 0; i < schema->entryCount; ++i)
		{
			const ConfigEntry& entry = schema->entries[i];

			// Check if key exists
			if (!ConfigKeyExists(self, entry.section, entry.key))
			{
				// Key missing - add with default value
				WriteDefaultValue(self, entry);
				addedCount++;

				LogDebug(L"[ConfigManager] Added missing config entry: %S.%S = %S",
				         entry.section, entry.key, entry.defaultValue);
			}
		}

		if (addedCount > 0)
		{
			LogDebug(L"[ConfigManager] Validated config for '%s': added %d missing entries",
			         wPluginName, addedCount);
		}
		else
		{
			LogDebug(L"[ConfigManager] Config for '%s' is complete", wPluginName);
		}
	}

	// Initialize config from schema
	static bool ConfigInitializeFromSchema(const IPluginSelf* self, const ConfigSchema* schema)
	{
		if (!g_configInitialized || !self || !self->name || !schema || !schema->entries)
		{
			LogError(L"[ConfigManager] InitializeFromSchema failed: invalid parameters");
			return false;
		}

		SchemaEntry added{ self->name, self->name, ModuleHolding(schema), schema };
		EnterCriticalSection(&g_schemaLock);
		std::erase_if(g_schemas, [&added](const SchemaEntry& old)
		{
			return old.name == added.name && old.nameAddress == added.nameAddress;
		});
		g_schemas.push_back(std::move(added));
		LeaveCriticalSection(&g_schemaLock);

		wchar_t configPath[MAX_PATH];
		if (!GetPluginConfigPath(self->name, configPath, MAX_PATH))
			return false;

		// Convert plugin name for logging
		wchar_t wPluginName[256];
		MultiByteToWideChar(CP_UTF8, 0, self->name, -1, wPluginName, 256);

		// Check if config file exists
		bool configExists = (GetFileAttributesW(configPath) != INVALID_FILE_ATTRIBUTES);

		if (!configExists)
		{
			LogDebug(L"[ConfigManager] Creating new config for '%s' with %d entries", wPluginName, schema->entryCount);
			WriteFormattedConfig(schema, configPath);
			LogDebug(L"[ConfigManager] Config created: %s", configPath);
			return true;
		}
		// Read all current values from the existing file, then rewrite it with
		// comment lines above each key. This adds comments to existing configs
		// without losing any user-configured values.
		LogDebug(L"[ConfigManager] Reformatting config for '%s' with comments, preserving values...", wPluginName);

		// Parse the raw file once so values stranded in a duplicated "[Section]" header
		// (see ParseIniFileRaw) are still recovered, instead of only reading whatever
		// GetPrivateProfileStringW finds in the first occurrence of each section.
		EnterCriticalSection(&g_configLock);
		std::unordered_map<std::string, std::string> parsedValues = ParseIniFileRaw(configPath);
		LeaveCriticalSection(&g_configLock);

		std::unordered_map<std::string, std::string> currentValues;
		for (int i = 0; i < schema->entryCount; ++i)
		{
			const ConfigEntry& entry = schema->entries[i];
			std::string cacheKey = entry.section;
			cacheKey += '\n';
			cacheKey += entry.key;

			auto it = parsedValues.find(cacheKey);
			if (it != parsedValues.end())
				currentValues[cacheKey] = it->second;
		}

		// Collect modloader-injected keys (e.g. <KeybindKey>Blocking) that are not
		// in the plugin schema. WriteFormattedConfig only emits schema keys, so these
		// would be silently dropped on every reformat without this rescue pass.
		struct ExtraKV { std::wstring section, key, value; };
		std::vector<ExtraKV> extraKeys;
		{
			wchar_t secBuf[4096] = {};
			EnterCriticalSection(&g_configLock);
			GetPrivateProfileSectionNamesW(secBuf, ARRAYSIZE(secBuf), configPath);
			LeaveCriticalSection(&g_configLock);

			for (const wchar_t* sec = secBuf; *sec; sec += wcslen(sec) + 1)
			{
				wchar_t kvBuf[8192] = {};
				EnterCriticalSection(&g_configLock);
				GetPrivateProfileSectionW(sec, kvBuf, ARRAYSIZE(kvBuf), configPath);
				LeaveCriticalSection(&g_configLock);

				for (const wchar_t* kv = kvBuf; *kv; kv += wcslen(kv) + 1)
				{
					const wchar_t* eq = wcschr(kv, L'=');
					if (!eq) continue;
					int keyLen = static_cast<int>(eq - kv);
					// Only keep keys whose name ends in "Blocking"
					static constexpr wchar_t kSuffix[] = L"Blocking";
					static constexpr int kSuffixLen = 8;
					if (keyLen <= kSuffixLen) continue;
					if (wcsncmp(kv + keyLen - kSuffixLen, kSuffix, kSuffixLen) != 0) continue;

					// Skip if it is already a schema entry (shouldn't happen, but be safe)
					char narSec[64] = {}, narKey[128] = {};
					snprintf(narSec, sizeof(narSec), "%ls", sec);
					snprintf(narKey, sizeof(narKey), "%.*ls", keyLen, kv);
					bool inSchema = false;
					for (int i = 0; i < schema->entryCount && !inSchema; ++i)
						if (_stricmp(schema->entries[i].section, narSec) == 0 &&
						    _stricmp(schema->entries[i].key, narKey) == 0)
							inSchema = true;
					if (inSchema) continue;

					ExtraKV ekv;
					ekv.section = sec;
					ekv.key     = std::wstring(kv, keyLen);
					ekv.value   = eq + 1;
					extraKeys.push_back(ekv);
				}
			}
		}

		FILETIME mtimeBefore = GetFileMtime(configPath);
		WriteFormattedConfig(schema, configPath, &currentValues);

		// Restore any extra *Blocking keys that were not part of the schema
		if (!extraKeys.empty())
		{
			EnterCriticalSection(&g_configLock);
			for (const auto& ekv : extraKeys)
				WritePrivateProfileStringW(ekv.section.c_str(), ekv.key.c_str(), ekv.value.c_str(), configPath);
			LeaveCriticalSection(&g_configLock);
		}

		FILETIME mtimeAfter = GetFileMtime(configPath);

		bool fileChanged = (mtimeBefore.dwLowDateTime != mtimeAfter.dwLowDateTime ||
			mtimeBefore.dwHighDateTime != mtimeAfter.dwHighDateTime);

		if (fileChanged)
		{
			// Invalidate the file cache so the next read picks up the rewritten file
			EnterCriticalSection(&g_configLock);
			g_fileCache.erase(configPath);
			LeaveCriticalSection(&g_configLock);
			LogDebug(L"[ConfigManager] Config reformatted for '%s' (%zu values preserved)",
			         wPluginName, currentValues.size());
		}
		else
		{
			LogDebug(L"[ConfigManager] Config for '%s' already up to date, no rewrite needed", wPluginName);
		}
		return true;
	}

	// Global config interface instance
	static IPluginConfig g_pluginConfig = {
		ConfigReadString,
		ConfigWriteString,
		ConfigReadInt,
		ConfigWriteInt,
		ConfigReadFloat,
		ConfigWriteFloat,
		ConfigReadBool,
		ConfigWriteBool,
		ConfigInitializeFromSchema,
		ConfigValidateConfig,
		ConfigNotify::Register,
		ConfigNotify::Unregister
	};

	void InitializeConfigManager()
	{
		InitializeCriticalSection(&g_configLock);
		InitializeCriticalSection(&g_schemaLock);

		// Get the directory of the current executable
		wchar_t exePath[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, exePath, MAX_PATH);

		// Remove the filename to get the directory
		wchar_t* lastSlash = wcsrchr(exePath, L'\\');
		if (lastSlash)
		{
			*lastSlash = L'\0';
		}

		// Build path to config directory
		swprintf_s(g_configDirectory, L"%s\\ModLoader\\Plugins\\config", exePath);

		// Create directory if it doesn't exist (create intermediate dirs first)
		DWORD attribs = GetFileAttributesW(g_configDirectory);
		if (attribs == INVALID_FILE_ATTRIBUTES)
		{
			wchar_t modloaderPath[MAX_PATH]{}, pluginsPath[MAX_PATH]{};
			swprintf_s(modloaderPath, L"%s\\ModLoader", exePath);
			swprintf_s(pluginsPath,   L"%s\\ModLoader\\Plugins", exePath);
			CreateDirectoryW(modloaderPath, nullptr);
			CreateDirectoryW(pluginsPath, nullptr);
			CreateDirectoryW(g_configDirectory, nullptr);
			LogDebug(L"Created config directory: %s", g_configDirectory);
		}

		g_configInitialized = true;
		LogInfo(L"Config manager initialized: %s", g_configDirectory);
	}

	void ShutdownConfigManager()
	{
		g_configInitialized = false;
		EnterCriticalSection(&g_schemaLock);
		g_listed.clear();
		LeaveCriticalSection(&g_schemaLock);
		DeleteCriticalSection(&g_schemaLock);
		DeleteCriticalSection(&g_configLock);
	}

	const wchar_t* GetConfigDirectory()
	{
		return g_configDirectory;
	}

	IPluginConfig* GetPluginConfig()
	{
		return &g_pluginConfig;
	}

	void PluginDllLoaded(const IPluginSelf* self, HMODULE module)
	{
		if (!g_configInitialized || !self || !self->name) return;

		ListedPlugin added{ self->name, self->name, module };
		EnterCriticalSection(&g_schemaLock);
		std::erase_if(g_listed,
			[&added](const ListedPlugin& old) { return old.nameAddress == added.nameAddress; });
		g_listed.push_back(std::move(added));
		LeaveCriticalSection(&g_schemaLock);
	}

	void PluginDllGone(const IPluginSelf* self)
	{
		if (!g_configInitialized || !self || !self->name) return;

		EnterCriticalSection(&g_schemaLock);
		std::erase_if(g_listed,
			[self](const ListedPlugin& listed) { return listed.nameAddress == self->name; });
		LeaveCriticalSection(&g_schemaLock);
	}

	const ConfigSchema* GetPluginSchema(const char* pluginName)
	{
		if (!g_configInitialized || !pluginName) return nullptr;

		const ConfigSchema* schema = nullptr;
		EnterCriticalSection(&g_schemaLock);
		for (auto it = g_schemas.rbegin(); it != g_schemas.rend() && !schema; ++it)
		{
			if (it->name == pluginName)
				schema = it->schema;
		}
		LeaveCriticalSection(&g_schemaLock);
		return schema;
	}

	const ConfigSchema* GetPluginSchema(const IPluginSelf* self, HMODULE module)
	{
		if (!g_configInitialized || !self || !self->name) return nullptr;

		const ConfigSchema* newest = nullptr;
		const ConfigSchema* byAddress = nullptr;
		const ConfigSchema* byModule = nullptr;
		EnterCriticalSection(&g_schemaLock);
		const bool shared = NameIsShared(self);
		for (auto it = g_schemas.rbegin(); it != g_schemas.rend() && !byAddress; ++it)
		{
			if (it->name != self->name)
				continue;
			if (!newest)
				newest = it->schema;
			if (it->nameAddress == self->name)
				byAddress = it->schema;
			// Registered with a name of the plugin's own making, and not with
			// the loader's name for another plugin.
			else if (!byModule && module && it->module == module
				&& std::ranges::none_of(g_listed,
					[&entry = *it](const ListedPlugin& other) { return other.nameAddress == entry.nameAddress; }))
				byModule = it->schema;
		}
		LeaveCriticalSection(&g_schemaLock);
		// With the name to itself, whatever was registered under it is this plugin's.
		if (!shared)
			return newest;
		return byAddress ? byAddress : byModule;
	}

	void ForgetPluginSchema(const IPluginSelf* self, HMODULE module)
	{
		if (!g_configInitialized || !self || !self->name) return;
		const char* const pluginName = self->name;

#ifdef MODLOADER_CLIENT_BUILD
		// A plugin that is loaded again starts with nothing marked as unsaved.
		ConfigEdit::ForgetSaveErrors(pluginName);
#endif

		EnterCriticalSection(&g_schemaLock);
		// By module too, whatever name it was registered under. Anything else under
		// the name goes unless it is shown to be another plugin's, as nothing else
		// says whose memory it is in.
		const bool dropped = std::erase_if(g_schemas, [self, module](const SchemaEntry& entry)
		{
			return entry.nameAddress == self->name || (module && entry.module == module)
				|| (entry.name == self->name && !IsTiedToOtherOfName(entry, self));
		}) != 0;
		LeaveCriticalSection(&g_schemaLock);
		if (!dropped)
			return;

		wchar_t wName[256] = {};
		MultiByteToWideChar(CP_UTF8, 0, pluginName, -1, wName, 256);
		LogDebug(L"[ConfigManager] Dropped cached schema for '%s' (its module is going away)",
		         wName);
	}
}
