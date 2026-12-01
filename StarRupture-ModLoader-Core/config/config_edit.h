#pragma once

#include "plugins/plugin_interface.h"
#include <cstddef>
#include <string>
#include <vector>

// Schema helpers the config writer uses too, so built for the server as well.
namespace ConfigEdit
{
    // The room, with its NUL, for one value in the Config tab's table: a longer
    // one is not shown whole. 255 bytes of an INI can take three times as many
    // as UTF-8.
    constexpr size_t kValueBytes = 768;

    // A Choice entry's choices: the '|'-separated parts of its description
    // after the first, which is the description itself. Each is trimmed, and
    // empty parts are skipped. Empty for an entry of any other type.
    std::vector<std::string> GetChoices(const ConfigEntry* entry);

    // Whether two stored values say the same thing: the same text, or two
    // numbers of equal value, so "-1.000000" (what WriteFloat writes) equals
    // a default of "-1".
    bool SameValue(const char* a, const char* b);
}

#ifdef MODLOADER_CLIENT_BUILD

#include <cstddef>

// ---------------------------------------------------------------------------
// ConfigEdit
//
// The loader's in-memory copy of each plugin's INI values, and the one path a
// UI uses to change them. The Config tab in the mod loader window draws from
// it; the plugin's own IPluginConfig::Write* calls feed it, so a value a
// plugin writes shows up on the page without the plugin being reloaded.
//
//   Load        read a plugin's INI into the table (replaces what was there).
//   SetLive     change the in-memory value and fire OnConfigChanged. No disk
//               I/O, so it is cheap enough to call on every frame of a drag.
//   Commit      write the value to the INI if it differs from what is on disk,
//               and move the keybind registration and Blocking state when the
//               entry is a Keybind that changed.
//   NoteWritten a value written past the table, by the plugin itself
//               (IPluginConfig::Write*) or the settings interface. Updates the
//               table without firing OnConfigChanged: that is the writer's.
//   SaveErrorText
//               the line a UI shows at a setting whose save did not happen.
//   ForgetSaveErrors
//               drops a plugin's lines when it is unloaded.
//   Get/Snapshot/ChangeCount
//               read side. ChangeCount goes up whenever a plugin's table
//               changes, so a UI that cached a Snapshot knows when to re-read.
//
// Thread-safe. The internal mutex is never held while OnConfigChanged callbacks
// run, so a handler may call back into ConfigEdit (for example to clamp the
// value it was just told about).
// ---------------------------------------------------------------------------

namespace ConfigEdit
{
    // One INI value, as UTF-8. Fixed-size so a UI can hand `value` straight to
    // an ImGui text input. A read gives up to 1023 UTF-16 units, so a longer
    // value than `value` holds is cut after a whole character.
    struct Entry
    {
        char section[64];
        char key[64];
        char value[kValueBytes];
    };

    // <configDir>\<pluginName>.ini
    bool GetIniPath(const char* pluginName, wchar_t* outPath, size_t outLen);

    // Returns the ConfigEntry for (section, key) from schema, or nullptr.
    const ConfigEntry* FindSchemaEntry(const ConfigSchema* schema, const char* section, const char* key);

    // Blocking owner for one keybind config entry. Per entry rather than per
    // plugin, so two binds in the same plugin that share a combo cannot clear
    // each other's blocking either.
    void SetEntryBlocking(const char* pluginName, const char* section, const char* key,
                          const char* combo, bool blocking);

    // Re-reads the plugin's INI into the table and applies the <key>Blocking
    // flag of every Keybind entry in its schema, so the runtime blocking state
    // is current whenever a UI opens the plugin.
    void Load(const char* pluginName);

    // The same, with the schema of the one plugin meant, where another loaded
    // plugin may have its name. Null applies no flags.
    void Load(const char* pluginName, const ConfigSchema* schema);

    // Copies the plugin's entries, in INI order, into out. Returns the change
    // counter as of the copy.
    unsigned Snapshot(const char* pluginName, std::vector<Entry>& out);

    // Per-plugin change counter. 0 for a plugin that has not been loaded.
    unsigned ChangeCount(const char* pluginName);

    // Copies the current value of (section, key) into out. False if the key is
    // not in the plugin's INI.
    bool Get(const char* pluginName, const char* section, const char* key, char* out, size_t outLen);

    void SetLive(const char* pluginName, const char* section, const char* key, const char* value);
    void Commit(const char* pluginName, const char* section, const char* key);

    // The line to show at a setting whose last save by Commit or SetBlocking did
    // not happen, or null. It stays until the setting is saved, SetLive is called
    // for it (also with the value it already shows), the plugin or the settings
    // interface writes it, or ForgetSaveErrors. No file I/O and no allocation.
    const char* SaveErrorText(const char* pluginName, const char* section, const char* key);
    void ForgetSaveErrors(const char* pluginName);

    // True while a new key for this Keybind entry applies only after the plugin
    // is loaded again. No file I/O once the plugin's table is loaded.
    bool KeybindNeedsReload(const char* pluginName, const char* section, const char* key);

    // The <key>Blocking toggle of a Keybind entry. SetBlocking writes the INI
    // straight away, the same as the toggle always has.
    bool GetBlocking(const char* pluginName, const char* section, const char* key);
    void SetBlocking(const char* pluginName, const char* section, const char* key, bool blocking);

    // See the header comment. Called by WriteStringForPlugin for every
    // successful write.
    void NoteWritten(const char* pluginName, const char* section, const char* key, const char* value);
}

#endif // MODLOADER_CLIENT_BUILD
