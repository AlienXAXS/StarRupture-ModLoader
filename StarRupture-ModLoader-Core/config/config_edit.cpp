#include "pch.h"
#include "config_edit.h"

#include <cstdlib>
#include <cstring>

namespace ConfigEdit
{
    std::vector<std::string> GetChoices(const ConfigEntry* entry)
    {
        std::vector<std::string> choices;
        if (!entry || entry->type != ConfigValueType::Choice || !entry->description)
            return choices;

        const char* part = strchr(entry->description, '|');
        while (part)
        {
            ++part;
            const char* end = strchr(part, '|');
            const char* last = end ? end : part + strlen(part);
            // GetPrivateProfileString trims a value it reads back, so a choice
            // has to be trimmed too or it would never match once stored.
            while (part < last && (*part == ' ' || *part == '\t')) ++part;
            while (last > part && (last[-1] == ' ' || last[-1] == '\t')) --last;
            if (last > part)
                choices.emplace_back(part, static_cast<size_t>(last - part));
            part = end;
        }
        return choices;
    }

    bool SameValue(const char* a, const char* b)
    {
        if (!a) a = "";
        if (!b) b = "";
        if (strcmp(a, b) == 0)
            return true;

        char* endA = nullptr;
        char* endB = nullptr;
        const double x = strtod(a, &endA);
        const double y = strtod(b, &endB);
        return endA != a && *endA == '\0' && endB != b && *endB == '\0' && x == y;
    }
}

#ifdef MODLOADER_CLIENT_BUILD

#include "config_manager.h"
#include "UI/plugin_panel_registry.h"
#include "hooks/input/keybind_registry.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace ConfigEdit
{
    namespace
    {
        // Plugin names compare the way FireConfigChanged and the INI file
        // system do: ignoring case.
        struct NameLess
        {
            bool operator()(const std::string& a, const std::string& b) const
            {
                return _stricmp(a.c_str(), b.c_str()) < 0;
            }
        };

        struct Table
        {
            std::vector<Entry> entries;
            unsigned           changeCount = 0;
        };

        // A save by Commit or SetBlocking that did not happen. A Keybind's
        // Block toggle is kept apart from its key, under the key's name.
        struct SaveError
        {
            std::string               plugin;
            std::string               section;
            std::string               key;
            bool                      blockToggle;
            ModLoaderLogger::IniWrite cause;
        };

        std::mutex                                 s_mutex;
        std::map<std::string, Table, NameLess>     s_tables;
        std::vector<SaveError>                     s_saveErrors; // empty unless a save failed

        // INI section and key names are case-insensitive.
        bool SameEntry(const Entry& e, const char* section, const char* key)
        {
            return _stricmp(e.section, section) == 0 && _stricmp(e.key, key) == 0;
        }

        Entry* FindEntry(std::vector<Entry>& entries, const char* section, const char* key)
        {
            for (Entry& e : entries)
                if (SameEntry(e, section, key))
                    return &e;
            return nullptr;
        }

        Entry* FindEntry(Table& t, const char* section, const char* key)
        {
            return FindEntry(t.entries, section, key);
        }

        void BlockingKeyName(const char* key, char* out, size_t outLen)
        {
            snprintf(out, outLen, "%sBlocking", key);
        }

        bool ToBool(const char* value)
        {
            return atoi(value) != 0;
        }

        bool SameSetting(const SaveError& e, const char* pluginName, const char* section, const char* key)
        {
            return _stricmp(e.plugin.c_str(), pluginName) == 0 &&
                   _stricmp(e.section.c_str(), section) == 0 && _stricmp(e.key.c_str(), key) == 0;
        }

        // Drops a setting's errors: the key's and its Block toggle's, or only
        // the toggle's with toggleOnly. Call with s_mutex held.
        void ClearSaveErrorLocked(const char* pluginName, const char* section, const char* key,
                                  bool toggleOnly = false)
        {
            std::erase_if(s_saveErrors, [&](const SaveError& e)
            {
                return (e.blockToggle || !toggleOnly) && SameSetting(e, pluginName, section, key);
            });
        }

        void ClearSaveError(const char* pluginName, const char* section, const char* key,
                            bool toggleOnly = false)
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            ClearSaveErrorLocked(pluginName, section, key, toggleOnly);
        }

        void NoteSaveError(const char* pluginName, const char* section, const char* key,
                           bool blockToggle, ModLoaderLogger::IniWrite cause)
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            for (SaveError& e : s_saveErrors)
                if (e.blockToggle == blockToggle && SameSetting(e, pluginName, section, key))
                {
                    e.cause = cause;
                    return;
                }
            s_saveErrors.push_back({pluginName, section, key, blockToggle, cause});
        }

        std::string SettingId(const char* section, const char* key)
        {
            return std::string(section) + "|" + key;
        }

        // Copies a value, cutting one that is too long without splitting a UTF-8
        // character.
        void CopyValue(char* out, size_t outLen, const char* text)
        {
            size_t length = strlen(text);
            if (length >= outLen)
            {
                length = outLen - 1;
                while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
                    --length;
            }
            memcpy(out, text, length);
            out[length] = '\0';
        }

        // The plugin's Keybind entries other than (section, key), as they are
        // now. Reads the table only.
        std::vector<Hooks::Input::KeybindSetting> OtherKeybinds(const char* pluginName,
                                                                const char* section, const char* key)
        {
            std::vector<Hooks::Input::KeybindSetting> others;
            const ConfigSchema* schema = ModLoaderLogger::GetPluginSchema(pluginName);
            for (int i = 0; schema && i < schema->entryCount; ++i)
            {
                const ConfigEntry& e = schema->entries[i];
                if (e.type != ConfigValueType::Keybind || !e.section || !e.key) continue;
                if (_stricmp(e.section, section) == 0 && _stricmp(e.key, key) == 0) continue;

                // A key the ini lacks reads as the default to the plugin too.
                char value[sizeof(Entry::value)] = {};
                if (!Get(pluginName, e.section, e.key, value, sizeof(value)) && e.defaultValue)
                    CopyValue(value, sizeof(value), e.defaultValue);
                others.push_back({SettingId(e.section, e.key), value});
            }
            return others;
        }

        // The table holds UTF-8, as the plugin's own reads and writes do.
        std::string ToUtf8(const wchar_t* text, size_t length)
        {
            std::string out(length * 3, '\0');
            out.resize(WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length),
                out.data(), static_cast<int>(out.size()), nullptr, nullptr));
            return out;
        }

        // Parses every section + key=value pair of the plugin's INI, in file
        // order. Reads the disk, so never call it with s_mutex held.
        std::vector<Entry> ReadIni(const char* pluginName)
        {
            std::vector<Entry> out;

            wchar_t iniPath[MAX_PATH];
            if (!GetIniPath(pluginName, iniPath, MAX_PATH))
                return out;

            // Enumerate section names (double-NUL terminated list)
            wchar_t sectionBuf[4096] = {};
            GetPrivateProfileSectionNamesW(sectionBuf, ARRAYSIZE(sectionBuf), iniPath);

            for (const wchar_t* sec = sectionBuf; *sec; sec += wcslen(sec) + 1)
            {
                // Read all key=value pairs in this section
                wchar_t kvBuf[8192] = {};
                GetPrivateProfileSectionW(sec, kvBuf, ARRAYSIZE(kvBuf), iniPath);

                for (const wchar_t* kv = kvBuf; *kv; kv += wcslen(kv) + 1)
                {
                    const wchar_t* eq = wcschr(kv, L'=');
                    if (!eq) continue;

                    Entry entry = {};
                    const std::string key = ToUtf8(kv, static_cast<size_t>(eq - kv));
                    if (key.empty() || key.size() >= sizeof(entry.key)) continue;
                    strncpy_s(entry.section, ToUtf8(sec, wcslen(sec)).c_str(), _TRUNCATE);
                    strncpy_s(entry.key, key.c_str(), _TRUNCATE);
                    CopyValue(entry.value, sizeof(entry.value), ToUtf8(eq + 1, wcslen(eq + 1)).c_str());

                    out.push_back(entry);
                }
            }
            return out;
        }

        // Loads the plugin's table if it has none yet.
        void EnsureLoaded(const char* pluginName)
        {
            {
                std::lock_guard<std::mutex> lock(s_mutex);
                if (s_tables.find(pluginName) != s_tables.end())
                    return;
            }
            Load(pluginName);
        }

        // Stores value into the table, adding the entry if the plugin's INI
        // did not have it. A new entry goes after the last one of its section,
        // which is where the INI file itself would put it. Returns true if
        // the table changed. Call with s_mutex held.
        bool Store(Table& t, const char* section, const char* key, const char* value)
        {
            if (!section || !key || !value) return false;
            if (!key[0] || strlen(key) >= sizeof(Entry::key)) return false;

            if (Entry* e = FindEntry(t, section, key))
            {
                if (strcmp(e->value, value) == 0)
                    return false;
                CopyValue(e->value, sizeof(e->value), value);
            }
            else
            {
                Entry entry = {};
                strncpy_s(entry.section, section, _TRUNCATE);
                strncpy_s(entry.key, key, _TRUNCATE);
                CopyValue(entry.value, sizeof(entry.value), value);

                auto pos = t.entries.end();
                for (auto it = t.entries.end(); it != t.entries.begin();)
                {
                    --it;
                    if (_stricmp(it->section, entry.section) == 0)
                    {
                        pos = it + 1;
                        break;
                    }
                }
                t.entries.insert(pos, entry);
            }
            ++t.changeCount;
            return true;
        }

        // What the plugin reads for this entry from the INI as it is now, which
        // is the default where the INI lacks the key. False, leaving out alone,
        // while the INI cannot be read.
        bool ReadStored(const char* pluginName, const char* section, const char* key, std::string& out)
        {
            const ConfigEntry* entry = FindSchemaEntry(ModLoaderLogger::GetPluginSchema(pluginName), section, key);
            return ModLoaderLogger::ReadStoredStringForPlugin(pluginName, section, key,
                                                              entry ? entry->defaultValue : "", out);
        }

        // SetLive has already passed the typed text on. Where the plugin reads
        // something else after a save, the table and the plugin get that.
        void PassOnStored(const char* pluginName, const char* section, const char* key, const char* stored)
        {
            {
                std::lock_guard<std::mutex> lock(s_mutex);
                Store(s_tables[pluginName], section, key, stored);
            }
            UI::PluginPanelRegistry::FireConfigChanged(pluginName, section, key, stored);
        }
    }

    bool GetIniPath(const char* pluginName, wchar_t* outPath, size_t outLen)
    {
        const wchar_t* configDir = ModLoaderLogger::GetConfigDirectory();
        if (!configDir || !pluginName) return false;
        swprintf_s(outPath, outLen, L"%s\\%S.ini", configDir, pluginName);
        return true;
    }

    const ConfigEntry* FindSchemaEntry(const ConfigSchema* schema, const char* section, const char* key)
    {
        if (!schema) return nullptr;
        for (int i = 0; i < schema->entryCount; ++i)
        {
            const ConfigEntry& e = schema->entries[i];
            if (strcmp(e.section, section) == 0 && strcmp(e.key, key) == 0)
                return &e;
        }
        return nullptr;
    }

    void SetEntryBlocking(const char* pluginName, const char* section, const char* key,
                          const char* combo, bool blocking)
    {
        char owner[256];
        snprintf(owner, sizeof(owner), "%s|%s|%s", pluginName, section, key);
        Hooks::Input::SetComboBlocking(owner, combo, blocking);
    }

    void Load(const char* pluginName)
    {
        if (!pluginName) return;

        std::vector<Entry> entries = ReadIni(pluginName);

        {
            std::lock_guard<std::mutex> lock(s_mutex);
            Table& t = s_tables[pluginName];
            t.entries = entries;
            ++t.changeCount;
        }

        // Apply the companion <key>Blocking flag of every Keybind entry, so
        // the runtime blocking state is current whenever a UI opens the plugin.
        const ConfigSchema* schema = ModLoaderLogger::GetPluginSchema(pluginName);
        if (!schema) return;

        // Walk the schema rather than the INI, and look the values up the way
        // the INI does, ignoring case: a hand-edited [input] or boost still
        // applies.
        for (int i = 0; i < schema->entryCount; ++i)
        {
            const ConfigEntry& sch = schema->entries[i];
            if (sch.type != ConfigValueType::Keybind) continue;
            if (!sch.section || !sch.key) continue;

            const Entry* combo = FindEntry(entries, sch.section, sch.key);
            if (!combo || !combo->value[0]) continue;

            char blockingKey[128];
            BlockingKeyName(sch.key, blockingKey, sizeof(blockingKey));
            const Entry* flag = FindEntry(entries, sch.section, blockingKey);
            SetEntryBlocking(pluginName, sch.section, sch.key, combo->value,
                             flag && ToBool(flag->value));
        }
    }

    unsigned Snapshot(const char* pluginName, std::vector<Entry>& out)
    {
        out.clear();
        if (!pluginName) return 0;
        EnsureLoaded(pluginName);

        std::lock_guard<std::mutex> lock(s_mutex);
        auto it = s_tables.find(pluginName);
        if (it == s_tables.end()) return 0;
        out = it->second.entries;
        return it->second.changeCount;
    }

    unsigned ChangeCount(const char* pluginName)
    {
        if (!pluginName) return 0;
        std::lock_guard<std::mutex> lock(s_mutex);
        auto it = s_tables.find(pluginName);
        return (it != s_tables.end()) ? it->second.changeCount : 0;
    }

    bool Get(const char* pluginName, const char* section, const char* key, char* out, size_t outLen)
    {
        if (!pluginName || !section || !key || !out || outLen == 0) return false;
        EnsureLoaded(pluginName);

        std::lock_guard<std::mutex> lock(s_mutex);
        auto it = s_tables.find(pluginName);
        if (it == s_tables.end()) return false;
        const Entry* e = FindEntry(it->second, section, key);
        if (!e) return false;
        CopyValue(out, outLen, e->value);
        return true;
    }

    void SetLive(const char* pluginName, const char* section, const char* key, const char* value)
    {
        if (!pluginName || !section || !key || !value) return;
        EnsureLoaded(pluginName);

        char stored[sizeof(Entry::value)];
        CopyValue(stored, sizeof(stored), value);
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            Store(s_tables[pluginName], section, key, stored);
            // Also when the table already says this: after a failed save that is
            // the file's value again, and picking it leaves nothing unsaved.
            ClearSaveErrorLocked(pluginName, section, key);
        }

        // Outside the lock: a handler is allowed to call back in.
        UI::PluginPanelRegistry::FireConfigChanged(pluginName, section, key, stored);
    }

    void Commit(const char* pluginName, const char* section, const char* key)
    {
        if (!pluginName || !section || !key) return;
        EnsureLoaded(pluginName);

        char value[sizeof(Entry::value)];
        wchar_t iniPath[MAX_PATH];
        if (!Get(pluginName, section, key, value, sizeof(value)) || !GetIniPath(pluginName, iniPath, MAX_PATH))
        {
            NoteSaveError(pluginName, section, key, false, ModLoaderLogger::IniWrite::Failed);
            return;
        }

        wchar_t wsec[64] = {}, wkey[64] = {};
        MultiByteToWideChar(CP_UTF8, 0, section, -1, wsec, ARRAYSIZE(wsec));
        MultiByteToWideChar(CP_UTF8, 0, key, -1, wkey, ARRAYSIZE(wkey));

        // Nothing to write if the file already says this.
        static const wchar_t kAbsent[] = L"\x1f<absent>\x1f";
        wchar_t onDisk[1024] = {};
        GetPrivateProfileStringW(wsec, wkey, kAbsent, onDisk, ARRAYSIZE(onDisk), iniPath);
        const bool wasOnDisk = wcscmp(onDisk, kAbsent) != 0;
        // Compared as the table would show it: saving a value that is shown cut,
        // without a change, must not cut it in the file.
        char oldValue[sizeof(Entry::value)] = {};
        if (wasOnDisk)
        {
            CopyValue(oldValue, sizeof(oldValue), ToUtf8(onDisk, wcslen(onDisk)).c_str());
            if (strcmp(oldValue, value) == 0)
                return;
        }

        std::string stored;
        const ModLoaderLogger::IniWrite written =
            ModLoaderLogger::WriteStringForPlugin(pluginName, section, key, value);
        if (written != ModLoaderLogger::IniWrite::Written)
        {
            // No key binding moves. While the INI cannot be read either, what it
            // holds is not known, so nothing more is shown or passed on.
            if (ReadStored(pluginName, section, key, stored))
                PassOnStored(pluginName, section, key, stored.c_str());

            // Noted last: a handler that writes back the value it is passed
            // must not end the line. So the line also stays if the handler
            // writes a different value while being told the stored one.
            NoteSaveError(pluginName, section, key, false, written);
            return;
        }

        ClearSaveError(pluginName, section, key);

        // What the plugin reads from here on. The profile API reads some text
        // back differently than it was written: spaces at either end, quotes
        // around it, control characters.
        stored = value;
        ReadStored(pluginName, section, key, stored);

        // A Keybind whose value changed: live-rebind any active keybind
        // registrations for this plugin and transfer blocking state.
        const ConfigEntry* entry = FindSchemaEntry(ModLoaderLogger::GetPluginSchema(pluginName), section, key);
        if (entry && entry->type == ConfigValueType::Keybind)
        {
            // With the key missing from the ini (it could not be written, or
            // was taken out since), the plugin read the default and is on it.
            if (!wasOnDisk && entry->defaultValue)
                CopyValue(oldValue, sizeof(oldValue), entry->defaultValue);

            // Transfer blocking state from the old combo to the new one.
            // Read from INI (the ground truth) rather than the runtime map so this
            // works correctly even if the map entry was never explicitly set.
            wchar_t wblkKey[128];
            swprintf_s(wblkKey, L"%sBlocking", wkey);
            const bool wasBlocking = (GetPrivateProfileIntW(wsec, wblkKey, 0, iniPath) != 0);

            // Withdraw only THIS entry's claim on the old combo -- another
            // plugin still bound to it keeps its own blocking.
            SetEntryBlocking(pluginName, section, key, oldValue, false);
            SetEntryBlocking(pluginName, section, key, stored.c_str(), wasBlocking);

            Hooks::Input::UpdateKeybindByName(pluginName, SettingId(section, key).c_str(), oldValue, stored.c_str(),
                                              OtherKeybinds(pluginName, section, key));
        }

        // Last, so a handler that saves again finds this save finished.
        if (stored != value)
            PassOnStored(pluginName, section, key, stored.c_str());
    }

    bool KeybindNeedsReload(const char* pluginName, const char* section, const char* key)
    {
        if (!pluginName || !section || !key) return false;

        // Asked for every keybind row every frame, so build nothing unless
        // something of this plugin's could need the answer.
        if (!Hooks::Input::HasKeybindPending(pluginName)) return false;

        char value[sizeof(Entry::value)] = {};
        const bool blank = Get(pluginName, section, key, value, sizeof(value)) && !value[0];

        // The other entries only matter for a blank one.
        std::vector<Hooks::Input::KeybindSetting> others;
        if (blank)
            others = OtherKeybinds(pluginName, section, key);
        return Hooks::Input::KeybindNeedsReload(pluginName, SettingId(section, key).c_str(), blank, others);
    }

    const char* SaveErrorText(const char* pluginName, const char* section, const char* key)
    {
        if (!pluginName || !section || !key) return nullptr;

        std::lock_guard<std::mutex> lock(s_mutex);
        const SaveError* found = nullptr;
        for (const SaveError& e : s_saveErrors)
            if ((!found || !e.blockToggle) && SameSetting(e, pluginName, section, key))
                found = &e;
        if (!found) return nullptr;

        return found->cause == ModLoaderLogger::IniWrite::CannotHold
            ? "Not saved: this text can't be stored in the settings file."
            : "Not saved: the settings file couldn't be written.";
    }

    void ForgetSaveErrors(const char* pluginName)
    {
        if (!pluginName) return;

        std::lock_guard<std::mutex> lock(s_mutex);
        std::erase_if(s_saveErrors, [&](const SaveError& e)
        {
            return _stricmp(e.plugin.c_str(), pluginName) == 0;
        });
    }

    bool GetBlocking(const char* pluginName, const char* section, const char* key)
    {
        char blockingKey[128];
        BlockingKeyName(key, blockingKey, sizeof(blockingKey));

        char value[sizeof(Entry::value)];
        return Get(pluginName, section, blockingKey, value, sizeof(value)) && ToBool(value);
    }

    void SetBlocking(const char* pluginName, const char* section, const char* key, bool blocking)
    {
        char combo[sizeof(Entry::value)] = {};
        Get(pluginName, section, key, combo, sizeof(combo));

        char blockingKey[128];
        BlockingKeyName(key, blockingKey, sizeof(blockingKey));

        // A toggle that cannot be saved stays as it was.
        const ModLoaderLogger::IniWrite written =
            ModLoaderLogger::WriteStringForPlugin(pluginName, section, blockingKey, blocking ? "1" : "0");
        if (written != ModLoaderLogger::IniWrite::Written)
        {
            NoteSaveError(pluginName, section, key, true, written);
            return;
        }
        // Only the toggle's: the key beside it may still be unsaved.
        ClearSaveError(pluginName, section, key, true);

        {
            std::lock_guard<std::mutex> lock(s_mutex);
            Store(s_tables[pluginName], section, blockingKey, blocking ? "1" : "0");
        }

        SetEntryBlocking(pluginName, section, key, combo, blocking);
    }

    void NoteWritten(const char* pluginName, const char* section, const char* key, const char* value)
    {
        if (!pluginName || !section || !key) return;

        // A plugin nobody has opened has no table to keep current; Load reads
        // the INI, which already has this value.
        std::lock_guard<std::mutex> lock(s_mutex);
        auto it = s_tables.find(pluginName);
        if (it != s_tables.end())
            Store(it->second, section, key, value);
        // The file has the key as the plugin wants it, changed or not.
        ClearSaveErrorLocked(pluginName, section, key);
    }
}

#endif // MODLOADER_CLIENT_BUILD
