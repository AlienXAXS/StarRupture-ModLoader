#include "pch.h"
#include "modloader_window.h"

#ifdef MODLOADER_CLIENT_BUILD

#include "imgui/imgui.h"
#include "plugin_panel_registry.h"
#include "plugins/plugin_manager.h"
#include "plugins/plugin_call_gate.h"
#include "plugins/plugin_guard.h"
#include "plugins/plugin_hook_report.h"
#include "core/unknown_build.h"
#include "config/config_manager.h"
#include "config/config_edit.h"
#include "global_settings.h"
#include "image_disk.h"
#include "theme.h"
#include "named_entry_utils.h"
#include "update_notice_window.h"
#include "readme_view.h"
#include "utils/open_page.h"
#include "auto_update/mod_index_fetcher.h"
#include "plugin_scan_window.h"
#include "hook_failure_window.h"
#include "hooks/input/keybind_registry.h"
#include "console_window.h"
#include "logging_tab.h"
#include "tick_profiler_window.h"
#include "wheel_test.h"
#include "network_channel/net_timeout.h"
#include "utils/game_thread_dispatch.h"
#ifdef _DEBUG
#include "hooks/game/debug_draw/debug_draw.h"
#endif
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <vector>
#include <string>
#include <functional>
#include <atomic>
#include <memory>

// Build tag is set by CI; fall back to a local placeholder.
#ifndef MODLOADER_BUILD_TAG
#define MODLOADER_BUILD_TAG "local-build"
#endif

namespace UI::ModLoaderWindow
{
    // -----------------------------------------------------------------------
    // State
    // -----------------------------------------------------------------------
    static bool s_isOpen = false;
    static bool s_closeRequested = false; // Escape while focused; consumed at the top of Render()
    static bool s_escapeWasDown  = false; // last frame's Escape level, for edge-detection below
    static int  s_selectedPlugin = -1;  // index in Plugins tab

    // Indices into the icon tab strip. Named so a cross-tab jump (the Settings
    // tab's "Open Logging" button) does not hard-code a number that silently
    // points at the wrong tab the next time one is inserted.
    enum : int
    {
        kTabPlugins = 0,
        kTabConfig,
        kTabBrowse,
        kTabSettings,
        kTabLogging,
        kTabTheme,
        kTabAbout,
        kTabCount,
    };

    static int  s_activeTab = kTabPlugins;

    // Config tab: per-key editable buffers, copied from ConfigEdit when the
    // selection changes or the plugin's values change, then cached.
    using ConfigKV = ConfigEdit::Entry;
    static std::vector<ConfigKV> s_configEntries;
    static int  s_lastConfigPlugin = -1;  // plugin index for cached entries

    // PluginManager generation the cached entries were read at, so a reload of the
    // plugin already on screen invalidates them. Starts at a value the counter
    // cannot be on the first frame, so the first render always loads.
    static unsigned s_lastConfigGeneration = static_cast<unsigned>(-1);

    // The shown plugin's module, looked up when the cache above is rebuilt, so
    // whether the server denies it can be asked every frame without a lock.
    static HMODULE s_configModule = nullptr;

    // ConfigEdit change counter the cached entries were copied at, so a value
    // a plugin writes itself shows up here without the plugin being reloaded.
    static unsigned s_lastConfigChange = 0;

    struct RebindState
    {
        bool active           = false;
        bool pendingOpen      = false; // set inside a table; OpenPopup deferred to modal site
        char section[64]      = {};
        char cfgKey[64]       = {};   // the INI key name (not keyboard key)
        char pluginName[64]   = {};
        bool waitingForRelease = false;
        int  heldModifierVk    = 0;   // sided VK of a modifier held alone, 0 if none
    };
    static RebindState s_rebind;

    // The Browse tab's Disable or Uninstall prompt. Keyed by file name, not by
    // card position.
    struct BrowseConfirm
    {
        bool                     active      = false;
        bool                     pendingOpen = false;
        PluginManager::ManageOp  op          = PluginManager::ManageOp::Disable;
        std::string              fileName;
        std::string              name;
        std::vector<std::string> neededBy;
        bool                     vortexUnsure = false;
    };
    static BrowseConfirm s_confirm;

    // -----------------------------------------------------------------------
    // Helpers
    // -----------------------------------------------------------------------

    // Copy the plugin's entries out of ConfigEdit into s_configEntries.
    static void RefreshConfigEntries(const char* pluginName)
    {
        s_lastConfigChange = ConfigEdit::Snapshot(pluginName, s_configEntries);

        const ConfigSchema* schema = ModLoaderLogger::GetPluginSchema(pluginName);
        if (schema)
        {
            // <KeybindKey>Blocking is the Block toggle's own on-disk state
            // (ConfigEdit::GetBlocking/SetBlocking), so it has no ConfigEntry
            // of its own. Left in s_configEntries, it would render as an
            // unlabeled second row under the keybind row that already shows
            // it as the "Block" toggle. Drop it once its paired keybind is
            // confirmed to actually be one.
            s_configEntries.erase(
                std::remove_if(s_configEntries.begin(), s_configEntries.end(),
                    [&](const ConfigKV& kv)
                    {
                        if (ConfigEdit::FindSchemaEntry(schema, kv.section, kv.key)) return false;
                        constexpr size_t kSuffixLen = 8; // strlen("Blocking")
                        const size_t keyLen = strlen(kv.key);
                        if (keyLen <= kSuffixLen ||
                            strcmp(kv.key + keyLen - kSuffixLen, "Blocking") != 0)
                            return false;

                        char baseKey[64];
                        snprintf(baseKey, sizeof(baseKey), "%.*s", (int)(keyLen - kSuffixLen), kv.key);
                        const ConfigEntry* base = ConfigEdit::FindSchemaEntry(schema, kv.section, baseKey);
                        return base && base->type == ConfigValueType::Keybind;
                    }),
                s_configEntries.end());
        }
    }

    // Fire config-change notifications for the in-memory value immediately.
    // Call this at the point kv.value actually changes, for every config
    // type -- not just while a slider is mid-drag -- so plugins see the
    // live value right away instead of waiting for CommitConfigChange to
    // flush it to disk. Deliberately does no disk I/O so it is cheap enough
    // to call every frame a value changes (e.g. once per drag frame).
    static void NotifyConfigChangedLive(const char* pluginName, const ConfigKV& kv)
    {
        ConfigEdit::SetLive(pluginName, kv.section, kv.key, kv.value);
    }

    // Write the value ConfigEdit holds for this key back to disk. kv.value is
    // not consulted, so call NotifyConfigChangedLive first: it is what puts a
    // changed value into the table. That also means a handler that clamps the
    // value while being notified has its clamped value persisted. Does NOT
    // fire config-change notifications -- notification timing stays decoupled
    // from, and not gated on, the disk write.
    static void CommitConfigChange(const char* pluginName, const ConfigKV& kv)
    {
        ConfigEdit::Commit(pluginName, kv.section, kv.key);
    }

    // -----------------------------------------------------------------------
    // Tab renderers
    // -----------------------------------------------------------------------

    // Small filled dot in front of a plugin's name saying whether it can update
    // itself: green when an auto-update sidecar sits beside the DLL, amber when
    // it does not. A dot rather than a word because it repeats on every row and
    // a column of prose there would swamp the name it is annotating.
    //
    // Drawn over an InvisibleButton rather than as text so it needs no glyph
    // from the icon font and still has a hover rect for the tooltip.
    static void DrawAutoUpdateDot(bool hasManifest)
    {
        const float radius = ImGui::GetFontSize() * 0.26f;
        const float box    = radius * 2.0f;

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##autoupd", ImVec2(box, ImGui::GetTextLineHeight()));

        const ImVec4 col = hasManifest ? ImVec4(0.30f, 0.85f, 0.40f, 1.0f)   // green
                                       : ImVec4(1.00f, 0.65f, 0.10f, 1.0f);  // amber
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(origin.x + radius, origin.y + ImGui::GetTextLineHeight() * 0.5f),
            radius, ImGui::GetColorU32(col));

        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(hasManifest
                ? "This plugin can Auto Update itself"
                : "This plugin cannot Auto Update itself -- it has no update\n"
                  "manifest, so new versions have to be installed by hand.");

        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    }

    // Indexed the same way as RenderPluginsTab's own `statuses[64]` -- true
    // while that row's Unload/Load/Reload is queued or running on the game
    // thread (see PostPluginAction). The row's buttons disable and read
    // "..." for the duration, so a second click can't queue a second
    // Shutdown/Init pass for a plugin whose first one hasn't run yet.
    static bool s_pluginActionPending[64] = {};

    // UNLOAD/LOAD/RELOAD all end up calling PluginShutdown and/or
    // PluginInit (PluginManager::UnloadPlugin/ReloadPlugin), same as the
    // console's own unload/load/reload commands -- which are registered
    // gameThread=true (console_commands.cpp) because a plugin's Shutdown
    // routinely touches engine/UObject state that is only safe to touch
    // from the game thread (see e.g. BetterCheats' player_lookup.h,
    // "Game-thread only -- never from RenderImGui"). This window's Render()
    // runs from inside the D3D Present hook, i.e. the render thread, so
    // calling PluginManager directly from a button handler here has the
    // same exposure the console path already avoids. Posting through
    // GameThreadDispatch, exactly like Dispatch() does for a gameThread
    // command, gives these buttons the same guarantee.
    static void PostPluginAction(int index, std::function<void(int)> action)
    {
        s_pluginActionPending[index] = true;
        GameThreadDispatch::PostVoid([index, action]()
        {
            action(index);
            s_pluginActionPending[index] = false;
        });
    }

    // LOAD NEW: queue state and outcome of the last PluginManager::ScanForNewPlugins
    // pass. The scan runs on the game thread (PluginInit may touch engine state),
    // so the counts cross back to this render-thread window through atomics. The
    // per-plugin lines go to PluginScanWindow, which opens when any of them needs
    // the user. s_scanPending is cleared last, after the result is published.
    static std::atomic<bool> s_scanPending{false};
    static std::atomic<bool> s_scanDone{false};
    static std::atomic<int>  s_scanLoaded{0};
    static std::atomic<int>  s_scanAttention{0};

    static void PostScanForNewPlugins()
    {
        s_scanDone = false;
        s_scanPending = true;
        GameThreadDispatch::PostVoid([]()
        {
            std::vector<PluginManager::ScanResult> results;
            const int loaded = PluginManager::ScanForNewPlugins(&results);
            s_scanLoaded = loaded;
            s_scanAttention = static_cast<int>(std::count_if(results.begin(), results.end(),
                [](const PluginManager::ScanResult& r) { return r.status != PluginManager::ScanStatus::Live; }));
            s_scanDone = true;
            UI::PluginScanWindow::Show(std::move(results));
            s_scanPending = false;
        });
    }

    // The button that picks up plugin DLLs dropped into the Plugins folder after
    // startup, and the short result line beside it (a few seconds, then gone).
    // Drawn on the title line, next to the title; see TitleBarExtras().
    static void RenderLoadNewPlugins()
    {
        static double s_resultShownAt = 0.0;   // render thread only

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 4.0f));

        const bool busy = s_scanPending;
        if (busy) ImGui::BeginDisabled();
        if (ImGui::Button(busy ? "..." : "LOAD NEW"))
            PostScanForNewPlugins();
        if (busy) ImGui::EndDisabled();

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Load plugins added to the Plugins folder since the game started.\n"
                              "Preload plugins still need a restart.");

        if (s_scanDone)
        {
            if (s_resultShownAt == 0.0)
                s_resultShownAt = ImGui::GetTime();

            if (ImGui::GetTime() - s_resultShownAt < 6.0)
            {
                const int loaded = s_scanLoaded;
                const int attention = s_scanAttention;
                char msg[96];
                if (loaded > 0)
                    snprintf(msg, sizeof(msg), "Loaded %d new plugin%s", loaded, loaded == 1 ? "" : "s");
                else
                    snprintf(msg, sizeof(msg), "No new plugins");
                if (attention > 0)
                {
                    const size_t len = strlen(msg);
                    snprintf(msg + len, sizeof(msg) - len, ", %d need%s attention", attention, attention == 1 ? "s" : "");
                }

                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s", msg);
            }
            else
            {
                s_scanDone = false;
                s_resultShownAt = 0.0;
            }
        }
        else
        {
            s_resultShownAt = 0.0;
        }

        ImGui::PopStyleVar();
    }

    // The report as the plugin list and the config page read it, copied again
    // only when PluginHookReport's generation moves (the same cache
    // hook_failure_window.cpp keeps): Snapshot() copies every string, and a
    // config page asks about every row of every frame.
    static const std::vector<PluginHookReport::PluginReport>& CachedReports()
    {
        static std::vector<PluginHookReport::PluginReport> s_reports;
        static unsigned s_generation = 0;
        static bool     s_valid      = false;

        const unsigned generation = PluginHookReport::GetGeneration();
        if (!s_valid || generation != s_generation)
        {
            s_reports    = PluginHookReport::Snapshot();
            s_generation = generation;
            s_valid      = true;
        }
        return s_reports;
    }

    // ConfigOffReason for one config entry, kept per entry for as long as the
    // report has not changed.
    static const std::string& CachedConfigOffReason(const char* plugin, const char* section, const char* key)
    {
        static std::map<std::string, std::string> s_reasons;
        static unsigned s_generation = 0;
        static bool     s_valid      = false;

        const unsigned generation = PluginHookReport::GetGeneration();
        if (!s_valid || generation != s_generation)
        {
            s_reasons.clear();
            s_generation = generation;
            s_valid      = true;
        }

        std::string id = plugin;
        id += '\n';
        id += section;
        id += '\n';
        id += key;
        auto it = s_reasons.find(id);
        if (it == s_reasons.end())
            it = s_reasons.emplace(std::move(id), PluginHookReport::ConfigOffReason(plugin, section, key)).first;
        return it->second;
    }

    // The hover text for a plugin row that has features turned off: which ones,
    // and that the rest of the plugin runs. Built only while the row is hovered.
    // clickable: the item under the pointer opens the failure window when clicked.
    static void FeaturesOffTooltip(const char* plugin, bool clickable)
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Turned off for this game build:");
        for (const PluginHookReport::PluginReport& r : CachedReports())
        {
            if (r.preload || _stricmp(r.plugin.c_str(), plugin) != 0)
                continue;
            for (const PluginHookReport::FeatureOff& f : r.featuresOff)
                ImGui::BulletText("%s", f.title.c_str());
        }
        ImGui::TextDisabled(clickable ? "The rest of the plugin runs. Click for details."
                                      : "The rest of the plugin runs.");
        ImGui::EndTooltip();
    }

    // Passed to BeginChamferedWindow: what sits next to the title. LOAD NEW
    // belongs to the Plugins page, so it shows only there. s_activeTab is last
    // frame's, which a tab click changes later in the same frame.
    static void TitleBarExtras()
    {
        if (s_activeTab == kTabPlugins)
            RenderLoadNewPlugins();
    }

    // 1-5 open Plugins, Config, Settings, Logging and Theme (Browse and About have no number). Only while
    // this window has the focus and nothing is taking keys: a text field, a
    // slider being dragged, the keybind capture. Called inside the window.
    static void HandleTabHotkeys()
    {
        // In key order, 1 first.
        static constexpr int kNumberKeyTabs[] = { kTabPlugins, kTabConfig, kTabSettings, kTabLogging, kTabTheme };
        constexpr int kNumberKeys = static_cast<int>(std::size(kNumberKeyTabs));

        // The keybind capture reads its key with GetAsyncKeyState and ends in the
        // frame the key goes down, while ImGui gets the same press from the
        // WM_KEYDOWN a frame or so later. Left alone, rebinding to 1-5 would open
        // a page. Hold the hotkeys off until the capture is over, its key is up
        // and a few frames have passed.
        static int s_holdFrames = 0;
        if (s_rebind.active)
            s_holdFrames = 3;
        else if (s_holdFrames > 0)
        {
            bool numberKeyDown = false;
            for (int key = 0; key < kNumberKeys; ++key)
                numberKeyDown |= (GetAsyncKeyState('1' + key) & 0x8000) != 0 ||
                                 (GetAsyncKeyState(VK_NUMPAD1 + key) & 0x8000) != 0;
            if (!numberKeyDown)
                --s_holdFrames;
        }

        const ImGuiIO& io = ImGui::GetIO();
        if (s_holdFrames > 0 ||
            !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) ||
            io.WantTextInput || ImGui::IsAnyItemActive() ||
            io.KeyCtrl || io.KeyAlt || io.KeyShift || io.KeySuper)
            return;

        for (int key = 0; key < kNumberKeys; ++key)
        {
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + key), false) ||
                ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_Keypad1 + key), false))
                s_activeTab = kNumberKeyTabs[key];
        }
    }

    static void RenderPluginsTab()
    {
        // The return is the TOTAL record count, not how many were copied --
        // clamp to the buffer before iterating.
        static PluginManager::PluginStatus statuses[64];
        const int total = PluginManager::GetAllPluginStatuses(statuses, 64);
        const int count = total < 64 ? total : 64;

        if (count == 0)
        {
            ImGui::TextDisabled("No plugins found.");
            return;
        }

        ImGuiTableFlags tableFlags =
            ImGuiTableFlags_Borders |
            ImGuiTableFlags_RowBg |
            ImGuiTableFlags_ScrollY |
            ImGuiTableFlags_Resizable |
            ImGuiTableFlags_SizingStretchProp;

        // Padding of the action buttons. The row-click selectable is as tall as
        // those buttons, so it covers the whole row without making it taller.
        const ImVec2 actionPadding(10.0f, 4.0f);
        const float  rowHeight = ImGui::GetTextLineHeight() + actionPadding.y * 2.0f;

        // The Config tab lists only the plugins that finished initialising, by
        // position in this list. A row opens that page only when its plugin is in it.
        static const PluginInfo* configInfos[64];
        const int configTotal = PluginManager::GetLoadedPluginInfos(configInfos, 64);
        const int configCount = configTotal < 64 ? configTotal : 64;

        if (ImGui::BeginTable("##plugins", 5, tableFlags))
        {
            // All columns are stretch-weighted (not fixed) so dragging a
            // header divider adjusts the *ratio* between columns, and the
            // ratios hold when the window is resized. ImGui persists the
            // user's weights per-table in modloader_imgui.ini automatically.
            ImGui::TableSetupColumn("Name",    ImGuiTableColumnFlags_WidthStretch, 2.2f);
            ImGui::TableSetupColumn("Version", ImGuiTableColumnFlags_WidthStretch, 0.8f);
            ImGui::TableSetupColumn("Author",  ImGuiTableColumnFlags_WidthStretch, 1.6f);
            ImGui::TableSetupColumn("Status",  ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthStretch, 2.4f);
            ImGui::TableHeadersRow();

            for (int i = 0; i < count; ++i)
            {
                const PluginManager::PluginStatus& s = statuses[i];
                ImGui::TableNextRow();
                if (s.isLoaded)
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0,
                        ImGui::GetColorU32(UI::Theme::AccentColorVec4(0.10f)));

                ImGui::TableSetColumnIndex(0);
                ImGui::PushID(i);

                // Clicking anywhere on the row opens the plugin's page on the Config
                // tab. Submitted first with AllowOverlap so the dot and the action
                // buttons, which come after it, still take their own clicks.
                for (int c = 0; c < configCount; ++c)
                {
                    if (strcmp(configInfos[c]->name ? configInfos[c]->name : "", s.name) != 0)
                        continue;
                    if (ImGui::Selectable("##open_config", false,
                            ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                            ImVec2(0.0f, rowHeight)))
                    {
                        s_selectedPlugin = c;
                        s_activeTab = kTabConfig;
                    }
                    ImGui::SameLine(0.0f, 0.0f);
                    break;
                }

                DrawAutoUpdateDot(s.hasUpdateManifest);
                ImGui::PopID();
                ImGui::TextUnformatted(s.name[0] ? s.name : "?");
                const int featuresOff = s.isLoaded ? PluginHookReport::GetFeaturesOffCount(s.name) : 0;
                if (featuresOff > 0 && ImGui::IsItemHovered())
                    FeaturesOffTooltip(s.name, false);

                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(s.version[0] ? s.version : "?");

                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(s.author[0] ? s.author : "?");

                ImGui::TableSetColumnIndex(3);
                if (s.isWrongTarget)
                    ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Cannot Load");
                else if (s.hookScanFailed)
                    ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Hooks Failed");
                else if (s.isOutOfDate && !s.awaitingFree)
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.1f, 1.0f), "Needs Update");
                else if (s.isCrashed)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Crashed");
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Crashed: %s\nThe loader calls none of its callbacks %s.", s.crashReason,
                                          s.reloadBlock[0] ? "while it is crashed" : "until it is reloaded or unloaded");
                }
                else if (s.awaitingFree)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.1f, 1.0f), "Shut down");
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Still in memory: a plugin call was running. %s",
                                          s.isDisabled || s.isRemoved || s.reloadBlock[0]
                                              ? "Press UNLOAD again."
                                              : "Press RELOAD or UNLOAD again.");
                }
                else if (s.isLoaded)
                {
                    ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Loaded");
                    if (s.isDenied)
                    {
                        ImGui::SameLine();
                        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.1f, 1.0f), "(off by server)");
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", PluginGuard::kDeniedReason);
                    }
                    else if (featuresOff > 0)
                    {
                        ImGui::SameLine();
                        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.1f, 1.0f), "(%d off)", featuresOff);
                        // The Actions column already has no room for a fourth
                        // button, so the label itself reopens the failure
                        // window at this plugin, as WHY? does for one that
                        // did not load.
                        if (ImGui::IsItemHovered())
                            FeaturesOffTooltip(s.name, true);
                        if (ImGui::IsItemClicked())
                            UI::HookFailureWindow::ShowFor(s.name);
                    }
                }
                else
                    ImGui::TextDisabled(s.isRemoved ? "Uninstalled" : s.isDisabled ? "Disabled" : "Unloaded");

                ImGui::TableSetColumnIndex(4);
                ImGui::PushID(i);

                if (!s.isLoaded && !s.awaitingFree && (s.isDisabled || s.isRemoved))
                {
                    ImGui::TextDisabled(s.isRemoved ? "Restore it on the Browse tab"
                                                    : "Enable it on the Browse tab");
                }
                else if (s.isWrongTarget)
                {
                    ImGui::TextDisabled("You're either trying to load a Server plugin on the Client, or vice versa");
                }
                else if (s.hookScanFailed)
                {
                    // The popup has already been dismissed by the time anyone
                    // comes looking here, so this reopens it, at this plugin,
                    // rather than trying to restate a multi-line report inside
                    // a table cell.
                    if (ImGui::Button("WHY?"))
                        UI::HookFailureWindow::ShowFor(s.name);
                    ImGui::SameLine();
                    ImGui::TextDisabled("A hook it needs could not be found in this game build");
                }
                else if (s.isOutOfDate && !s.awaitingFree)
                {
                    if (s.needsModLoaderUpdate)
                    {
                        char need[160];
                        PluginManager::DescribeLoaderNeed(s.declaredInterface, need, sizeof(need));
                        ImGui::TextDisabled("%s", need);
                    }
                    else
                    {
                        ImGui::TextDisabled("Please Update The Plugin");
                    }
                }
                else if (s.isLoaded ? s.unloadBlock[0] != '\0' : !s.awaitingFree && s.reloadBlock[0] != '\0')
                {
                    // The plugin, or the state of the game, does not allow it
                    // right now (plugins/reload_policy.h). Say why, in place of
                    // the buttons that would be refused.
                    ImGui::TextDisabled("%s", s.isLoaded ? s.unloadBlock : s.reloadBlock);
                }
                else
                {
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, actionPadding);

                    const bool busy = s_pluginActionPending[i];

                    // Unload — active when loaded or still to be freed, and not mid-action
                    const bool canUnload = s.isLoaded || s.awaitingFree;
                    if (!canUnload || busy) ImGui::BeginDisabled();
                    if (ImGui::Button(busy ? "..." : "UNLOAD"))
                        PostPluginAction(i, [](int idx) { PluginManager::UnloadPlugin(idx); });
                    if (!canUnload || busy) ImGui::EndDisabled();

                    ImGui::SameLine();

                    // Load — active only when unloaded, and not mid-action
                    if (canUnload || busy) ImGui::BeginDisabled();
                    if (ImGui::Button(busy ? "..." : "LOAD"))
                        PostPluginAction(i, [](int idx) { PluginManager::ReloadPlugin(idx); });
                    if (canUnload || busy) ImGui::EndDisabled();

                    ImGui::SameLine();

                    // Reload — always active when idle; accented as the
                    // primary action. A loaded plugin that may be unloaded but
                    // not loaded again right now (its load setting) says why
                    // instead.
                    if (s.reloadBlock[0])
                    {
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextDisabled("%s", s.reloadBlock);
                    }
                    else
                    {
                        if (busy) ImGui::BeginDisabled();
                        ImGui::PushStyleColor(ImGuiCol_Button, UI::Theme::AccentColorVec4(0.20f));
                        ImGui::PushStyleColor(ImGuiCol_Text, UI::Theme::AccentColorVec4(1.0f));
                        if (ImGui::Button(busy ? "..." : "RELOAD"))
                            PostPluginAction(i, [](int idx) { PluginManager::ReloadPlugin(idx); });
                        ImGui::PopStyleColor(2);
                        if (busy) ImGui::EndDisabled();
                    }

                    ImGui::PopStyleVar();
                }

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    static void FormatFloat(char* buf, size_t sz, float v)
    {
        snprintf(buf, sz, "%.6f", v);
        char* dot = strchr(buf, '.');
        if (dot)
        {
            char* end = buf + strlen(buf) - 1;
            while (end > dot && *end == '0') *end-- = '\0';
            if (end == dot) *end = '\0';
        }
    }

    // How many decimals a Float entry's own slider/input display should
    // show, decided from its range rather than a flat "%.2f" for every
    // float regardless of what it holds: a wider range needs less
    // precision to be usefully draggable (a 0..20000 speed doesn't gain
    // anything from ".00"), a narrow one needs more (a 0..1 volume
    // multiplier is meaningless rounded to a whole number). Unranged
    // floats have no range to judge from, so they keep the original flat
    // 2 decimals -- the one case this rule doesn't reach.
    static int FloatDisplayDecimals(float rangeMin, float rangeMax)
    {
        if (rangeMax <= rangeMin) return 2; // unranged (InputFloat, not SliderFloat)
        const float span = rangeMax - rangeMin;
        if (span <= 2.0f)   return 2; // e.g. a 0..1 multiplier/volume
        if (span <= 100.0f) return 1; // e.g. a 0..95 FOV
        return 0;                     // e.g. a 0..20000 speed
    }

    // The line under a setting whose last save did not happen, if any. Wraps
    // at the column's edge.
    static void RenderSaveError(const char* text)
    {
        if (!text) return;
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", text);
        ImGui::PopTextWrapPos();
    }

    // Widest single space-delimited word in text, at the current font.
    // RenderConfigTab uses this to floor a section's label column so
    // TextWrapped never has to break a word mid-character to fit it;
    // RenderConfigEntry uses the same measurement to fall back to an
    // unwrapped (clipped, not broken) line for a row whose own widest word
    // still doesn't fit -- see both call sites for why.
    static float WidestWordWidth(const char* text)
    {
        float maxW = 0.0f;
        const char* wordStart = text;
        for (const char* p = text; ; ++p)
        {
            if (*p == ' ' || *p == '\0')
            {
                if (p > wordStart)
                {
                    const float w = ImGui::CalcTextSize(wordStart, p).x;
                    if (w > maxW) maxW = w;
                }
                wordStart = p + 1;
                if (*p == '\0') break;
            }
        }
        return maxW;
    }

    // Render one config row inside an already-open 3-column table:
    //   Col 0 (Label)       -- setting name, wraps to this column's own
    //                          Fixed width (sized in RenderConfigTab to the
    //                          widest label on the page).
    //   Col 1 (Description) -- wraps to this column's own Stretch width;
    //                          empty for an entry with no description. A
    //                          genuine table column now, not text spanning
    //                          under the label -- ImGui's own wrapped-text
    //                          functions (TextWrapped, wrap_pos_x == 0.0)
    //                          already wrap to "the current column's own
    //                          right edge" when called inside a table cell
    //                          (TableBeginCell sets window->WorkRect to the
    //                          column's bounds for every column, Fixed or
    //                          Stretch), so this needs no custom wrap-width
    //                          math or clip-rect override at all.
    //   Col 2 (Control)     -- the editable control, and the reset button
    //                          immediately beside it (not a separate
    //                          right-hand column). Reset is anchored to a
    //                          fixed offset from this column's own left
    //                          edge (controlW + ItemInnerSpacing) on every
    //                          row, so the reset icons form one straight
    //                          line down the page regardless of row type.
    //                          A slider/text-input/keybind's bind-label+
    //                          Rebind fill controlW from the left, same as
    //                          the reset position assumes; a boolean's
    //                          toggle (and a keybind's Block toggle,
    //                          narrower than controlW on their own) are
    //                          instead right-aligned to butt up against
    //                          that same reset position, one
    //                          ItemInnerSpacing before it.
    // No manual per-row centering math: label and description are aligned
    // to the control's own frame height via AlignTextToFramePadding, and
    // the control/reset pair are vertically level with each other by
    // construction (both frame-height items on the same ImGui line). A
    // label or description taller than one line just grows the row
    // downward; ImGui's table row-height (CellPadding-driven) handles that
    // on its own.
    static void RenderConfigEntry(ConfigKV& kv, const ConfigEntry* e, const char* pluginName,
                                   float controlW, float keyColW)
    {
        ImGui::TableNextRow();

        char id[128];
        snprintf(id, sizeof(id), "##%s_%s", kv.section, kv.key);

        bool showReset = e && e->defaultValue && e->defaultValue[0] &&
                         !(strcmp(kv.section, "General") == 0 && strcmp(kv.key, "Enabled") == 0);

        // A feature the plugin declared is off on this game build: its entries
        // stay on the page, but the controls cannot be changed and hovering
        // them says why. The stored value is not touched.
        const std::string& offReason = CachedConfigOffReason(pluginName, kv.section, kv.key);
        const bool        off       = !offReason.empty();

        const bool  isBool       = e && e->type == ConfigValueType::Boolean;
        const bool  isKeybind    = e && e->type == ConfigValueType::Keybind;
        // A Choice's description is followed by its choices, each after a
        // '|'; only the part before the first one is shown. A Choice with no
        // choices falls through to the plain text input below.
        const std::vector<std::string> choices = ConfigEdit::GetChoices(e);
        const int   descLen      = (e && e->description)
            ? static_cast<int>(e->type == ConfigValueType::Choice ? strcspn(e->description, "|") : strlen(e->description))
            : 0;
        const bool  hasDesc      = descLen > 0;
        const float innerSpacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float itemSpacing  = ImGui::GetStyle().ItemSpacing.x;
        const float toggleW      = UI::Theme::ToggleSwitchSize().x;

        // ---- Col 0: label -----------------------------------------------
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        // RenderConfigTab's word floor sizes this section's label column to
        // fit every one of its labels' own widest word, so this ordinarily
        // never has to break one -- the one exception is a single word
        // genuinely wider than that floor was allowed to grow the column
        // (capped so it doesn't eat the whole row): TextWrapped would still
        // break it mid-character to fit, so fall back to a single
        // unwrapped line instead, clipped by the column's own bounds
        // (ImGui's table columns clip by default) rather than broken.
        if (WidestWordWidth(kv.key) > ImGui::GetContentRegionAvail().x)
            ImGui::TextUnformatted(kv.key);
        else
            ImGui::TextWrapped("%s", kv.key);

        // ---- Col 1: description -------------------------------------------
        ImGui::TableSetColumnIndex(1);
        if (hasDesc)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
            ImGui::TextWrapped("%.*s", descLen, e->description);
            ImGui::PopStyleColor();
        }

        // ---- Col 2: control + reset ----------------------------------------
        ImGui::TableSetColumnIndex(2);
        if (off)
        {
            ImGui::BeginGroup();
            ImGui::BeginDisabled();
        }
        const float ctrlColStartX = ImGui::GetCursorPosX();
        const float resetX        = ctrlColStartX + controlW + innerSpacing; // fixed for every row type
        const float rightAlignX   = resetX - innerSpacing - toggleW;          // a right-aligned toggle's own left edge

        bool widgetHovered = false;

        if (isBool)
        {
            // Right-aligned, butting up against the reset position -- not
            // left-aligned like a slider/text input, since a lone toggle
            // is far narrower than controlW and left-aligning it would
            // leave the reset icon trailing right after it instead of in
            // its fixed column position (breaking the straight line every
            // other row type's reset already sits on).
            ImGui::SetCursorPosX(rightAlignX);

            // Accept the same spellings ConfigReadBool does, but always
            // write back "1"/"0": that is what ConfigWriteBool and the
            // schema default writer emit, and plugins that read booleans
            // via ReadInt/ReadString and compare against "1" break when
            // this toggle is the one path that writes "true"/"false".
            bool bval = (_stricmp(kv.value, "true") == 0 ||
                         _stricmp(kv.value, "yes") == 0 ||
                         strcmp(kv.value, "1") == 0);
            char lbl[128];
            snprintf(lbl, sizeof(lbl), "##chk%s", id);
            if (UI::Theme::ToggleSwitch(lbl, &bval))
            {
                strncpy_s(kv.value, bval ? "1" : "0", _TRUNCATE);
                NotifyConfigChangedLive(pluginName, kv);
                CommitConfigChange(pluginName, kv);
            }
            // widgetHovered deliberately left false: the description has
            // its own always-visible column now, not a hover-only tooltip,
            // so a tooltip here would just repeat it.
        }
        else if (e && e->type == ConfigValueType::Integer)
        {
            int ival = atoi(kv.value);
            bool hasRange = e->rangeMax > e->rangeMin;
            if (hasRange)
            {
                // No ImGuiSliderFlags_NoInput passed (here or on the
                // SliderFloat below) -- ImGui's own default already lets
                // Ctrl+Click (or double-click, or Enter once focused) turn
                // this slider into a text field for typing an exact value,
                // no extra code needed for it.
                //
                // Step buttons -- SliderInt has no built-in equivalent of
                // InputInt's own step/step_fast (drawn below), so these are
                // manual, same "-"/"+" shape InputInt's own already use
                // (button_size == frame height, ItemInnerSpacing gaps,
                // held-button repeat via ImGuiItemFlags_ButtonRepeat).
                // Slider width is carved out of controlW to leave room for
                // them, the same way SetNextItemWidth already implicitly
                // does for InputInt's own buttons.
                const float stepBtnSize = ImGui::GetFrameHeight();
                const float sliderW     = controlW - (stepBtnSize + innerSpacing) * 2.0f;
                ImGui::SetNextItemWidth(sliderW > 1.0f ? sliderW : 1.0f);
                if (ImGui::SliderInt(id, &ival, (int)e->rangeMin, (int)e->rangeMax))
                {
                    snprintf(kv.value, sizeof(kv.value), "%d", ival);
                    NotifyConfigChangedLive(pluginName, kv);
                }
                if (ImGui::IsItemDeactivated())
                    CommitConfigChange(pluginName, kv);
                widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

                // 1% of the range per click (min 1), Ctrl+Click for 10% --
                // same fast-step modifier InputInt's own buttons use.
                int intStepFast = (int)((e->rangeMax - e->rangeMin) * 0.1f);
                if (intStepFast < 1) intStepFast = 1;
                ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
                ImGui::SameLine(0.0f, innerSpacing);
                char minusId[160];
                snprintf(minusId, sizeof(minusId), "-##dec_%s_%s", kv.section, kv.key);
                if (ImGui::Button(minusId, ImVec2(stepBtnSize, stepBtnSize)))
                {
                    ival -= ImGui::GetIO().KeyCtrl ? intStepFast : 1;
                    if (ival < (int)e->rangeMin) ival = (int)e->rangeMin;
                    snprintf(kv.value, sizeof(kv.value), "%d", ival);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                ImGui::SameLine(0.0f, innerSpacing);
                char plusId[160];
                snprintf(plusId, sizeof(plusId), "+##inc_%s_%s", kv.section, kv.key);
                if (ImGui::Button(plusId, ImVec2(stepBtnSize, stepBtnSize)))
                {
                    ival += ImGui::GetIO().KeyCtrl ? intStepFast : 1;
                    if (ival > (int)e->rangeMax) ival = (int)e->rangeMax;
                    snprintf(kv.value, sizeof(kv.value), "%d", ival);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                ImGui::PopItemFlag();
            }
            else
            {
                ImGui::SetNextItemWidth(controlW);
                if (ImGui::InputInt(id, &ival, 1, 10))
                {
                    snprintf(kv.value, sizeof(kv.value), "%d", ival);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                if (ImGui::IsItemDeactivatedAfterEdit())
                {
                    snprintf(kv.value, sizeof(kv.value), "%d", ival);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
            }
        }
        else if (e && e->type == ConfigValueType::Float)
        {
            float fval = strtof(kv.value, nullptr);
            bool hasRange = e->rangeMax > e->rangeMin;
            if (hasRange)
            {
                // Decimals from the range (FloatDisplayDecimals), not a
                // flat "%.2f" for every float regardless of what it holds.
                char sliderFmt[8];
                snprintf(sliderFmt, sizeof(sliderFmt), "%%.%df", FloatDisplayDecimals(e->rangeMin, e->rangeMax));

                // Step buttons -- same reasoning as the Integer branch
                // above (SliderFloat has no InputFloat-style step/step_fast
                // of its own); step is 1% of the range per click, 10% with
                // Ctrl+Click.
                const float stepBtnSize = ImGui::GetFrameHeight();
                const float sliderW     = controlW - (stepBtnSize + innerSpacing) * 2.0f;
                ImGui::SetNextItemWidth(sliderW > 1.0f ? sliderW : 1.0f);
                if (ImGui::SliderFloat(id, &fval, e->rangeMin, e->rangeMax, sliderFmt))
                {
                    FormatFloat(kv.value, sizeof(kv.value), fval);
                    NotifyConfigChangedLive(pluginName, kv);
                }
                if (ImGui::IsItemDeactivated())
                    CommitConfigChange(pluginName, kv);
                widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

                const float floatStep     = (e->rangeMax - e->rangeMin) * 0.01f;
                const float floatStepFast = (e->rangeMax - e->rangeMin) * 0.1f;
                ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
                ImGui::SameLine(0.0f, innerSpacing);
                char minusId[160];
                snprintf(minusId, sizeof(minusId), "-##dec_%s_%s", kv.section, kv.key);
                if (ImGui::Button(minusId, ImVec2(stepBtnSize, stepBtnSize)))
                {
                    fval -= ImGui::GetIO().KeyCtrl ? floatStepFast : floatStep;
                    if (fval < e->rangeMin) fval = e->rangeMin;
                    FormatFloat(kv.value, sizeof(kv.value), fval);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                ImGui::SameLine(0.0f, innerSpacing);
                char plusId[160];
                snprintf(plusId, sizeof(plusId), "+##inc_%s_%s", kv.section, kv.key);
                if (ImGui::Button(plusId, ImVec2(stepBtnSize, stepBtnSize)))
                {
                    fval += ImGui::GetIO().KeyCtrl ? floatStepFast : floatStep;
                    if (fval > e->rangeMax) fval = e->rangeMax;
                    FormatFloat(kv.value, sizeof(kv.value), fval);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                ImGui::PopItemFlag();
            }
            else
            {
                ImGui::SetNextItemWidth(controlW);
                // step=0.1/step_fast=1.0 (was 0/0, which suppresses
                // InputFloat's own built-in step buttons entirely) -- the
                // same buttons InputInt already draws for an unranged int,
                // now consistent for an unranged float too. No range here
                // to size a step from (that's what "unranged" means), so
                // this is a flat, generic default rather than
                // FloatDisplayDecimals' own range-derived one.
                if (ImGui::InputFloat(id, &fval, 0.1f, 1.0f, "%.2f"))
                {
                    FormatFloat(kv.value, sizeof(kv.value), fval);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                if (ImGui::IsItemDeactivatedAfterEdit())
                {
                    FormatFloat(kv.value, sizeof(kv.value), fval);
                    NotifyConfigChangedLive(pluginName, kv);
                    CommitConfigChange(pluginName, kv);
                }
                widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
            }
        }
        else if (isKeybind)
        {
            // Key name, Rebind, and Block each sit in their own fixed
            // sub-column within Control now, sized once page-wide
            // (RenderConfigTab's keyColW, and rebindBtnW recomputed here --
            // deterministic from the "Rebind" string and the theme's own
            // FramePadding alone, so it doesn't need threading through as
            // a parameter) -- not left-aligned-then-right-aligned like
            // before, which let a short key name ("E") pull Rebind/Block
            // to a different x than a long one ("Sprint") did on another
            // row. A row with a short bind label just leaves empty space
            // in that sub-column rather than shifting Rebind after it.
            const char* bindLabel  = (kv.value[0] != '\0') ? kv.value : "(none)";
            const float rebindBtnW = ImGui::CalcTextSize("Rebind").x + ImGui::GetStyle().FramePadding.x * 2.0f;
            const float rebindColX = ctrlColStartX + keyColW + itemSpacing;
            const float blockColX  = rebindColX + rebindBtnW + itemSpacing;

            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", bindLabel);
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPosX(rebindColX);
            char rebindId[160];
            snprintf(rebindId, sizeof(rebindId), "Rebind##rb_%s_%s", kv.section, kv.key);
            if (ImGui::SmallButton(rebindId))
            {
                strncpy_s(s_rebind.section,    kv.section, _TRUNCATE);
                strncpy_s(s_rebind.cfgKey,     kv.key,     _TRUNCATE);
                strncpy_s(s_rebind.pluginName, pluginName, _TRUNCATE);
                s_rebind.waitingForRelease = true;
                s_rebind.active            = true;
                s_rebind.pendingOpen       = true; // OpenPopup deferred — called from outside the table
                s_rebind.heldModifierVk    = 0;
            }
            widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

            // Blocking toggle -- given a short visible label rather than
            // just a hover tooltip, so it isn't a second unlabeled control.
            bool bBlocking = ConfigEdit::GetBlocking(pluginName, kv.section, kv.key);
            char chkId[160];
            snprintf(chkId, sizeof(chkId), "##blk_%s_%s", kv.section, kv.key);
            ImGui::SameLine(0.0f, 0.0f); // stay on the bind-label/Rebind line before jumping X
            ImGui::SetCursorPosX(blockColX);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Block");
            ImGui::SameLine(0.0f, innerSpacing);
            if (UI::Theme::ToggleSwitch(chkId, &bBlocking))
                ConfigEdit::SetBlocking(pluginName, kv.section, kv.key, bBlocking);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("Block: when ticked, this combo is consumed by the\n"
                                  "plugin -- the game will not also react to it.\n"
                                  "Enable if the key conflicts with a game action.");
        }
        else if (!choices.empty())
        {
            // The stored value is matched ignoring case. One that is none of
            // the choices shows as the default, which is also what the plugin
            // falls back to; nothing is written until a choice is picked.
            int current = -1;
            for (int i = 0; current < 0 && i < static_cast<int>(choices.size()); ++i)
                if (_stricmp(choices[i].c_str(), kv.value) == 0)
                    current = i;
            for (int i = 0; current < 0 && e->defaultValue && i < static_cast<int>(choices.size()); ++i)
                if (_stricmp(choices[i].c_str(), e->defaultValue) == 0)
                    current = i;

            ImGui::SetNextItemWidth(controlW);
            if (ImGui::BeginCombo(id, current >= 0 ? choices[current].c_str() : kv.value))
            {
                for (int i = 0; i < static_cast<int>(choices.size()); ++i)
                {
                    const bool selected = (i == current);
                    if (ImGui::Selectable(choices[i].c_str(), selected))
                    {
                        strncpy_s(kv.value, choices[i].c_str(), _TRUNCATE);
                        NotifyConfigChangedLive(pluginName, kv);
                        CommitConfigChange(pluginName, kv);
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            else
            {
                widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
            }
        }
        else
        {
            // String or unknown schema entry: plain text input.
            ImGui::SetNextItemWidth(controlW);
            if (ImGui::InputText(id, kv.value, sizeof(kv.value),
                                 ImGuiInputTextFlags_EnterReturnsTrue))
            {
                NotifyConfigChangedLive(pluginName, kv);
                CommitConfigChange(pluginName, kv);
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                NotifyConfigChangedLive(pluginName, kv);
                CommitConfigChange(pluginName, kv);
            }
            widgetHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
        }

        if (hasDesc && widgetHovered)
            ImGui::SetTooltip("%.*s", descLen, e->description);

        // Reset -- fixed column-relative position (resetX), not merely
        // "immediately after whatever was drawn": that is what keeps every
        // row's reset icon in a straight line regardless of row type, and
        // is why a lone toggle/Block toggle above is right-aligned to meet
        // it rather than left-aligned. Vertically centered with the
        // control by construction, since both are frame-height items on
        // the same ImGui line.
        if (showReset)
        {
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPosX(resetX);
            char resetId[160];
            snprintf(resetId, sizeof(resetId), "##r_%s_%s", kv.section, kv.key);
            if (UI::Theme::IconButton(UI::Theme::Icons::Reset, resetId))
            {
                // Commit moves a keybind's registration and blocking, so a
                // reset live-rebinds the same as picking the key by hand.
                strncpy_s(kv.value, e->defaultValue, _TRUNCATE);
                NotifyConfigChangedLive(pluginName, kv);
                CommitConfigChange(pluginName, kv);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("Reset to default: %s", e->defaultValue);
        }

        // Below the row's controls, so it moves none of them.
        if (isKeybind && ConfigEdit::KeybindNeedsReload(pluginName, kv.section, kv.key))
        {
            ImGui::TextDisabled("applies after reload");
        }
        RenderSaveError(ConfigEdit::SaveErrorText(pluginName, kv.section, kv.key));

        if (off)
        {
            ImGui::EndDisabled();
            ImGui::EndGroup();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s\nYour setting is kept and applies again when it is back.", offReason.c_str());
        }
    }

    // Label of the row a section's Hidden entries share, in place of a row each.
    static constexpr const char* kSavedStateLabel = "Saved state";

    // The row a section's Hidden entries (v71) get instead of one each: they
    // are values the plugin saves by itself, so the row offers a single Clear
    // that puts every one back to its default, and names them in its tooltip.
    // Draws nothing for a section without any. Same columns as
    // RenderConfigEntry.
    static void RenderSavedStateRow(size_t sectionStart, size_t sectionEnd, const ConfigSchema* schema,
                                    const char* pluginName)
    {
        bool        any       = false;
        bool        changed   = false;
        const char* saveError = nullptr;
        for (size_t j = sectionStart; j < sectionEnd; ++j)
        {
            const ConfigKV&    kv = s_configEntries[j];
            const ConfigEntry* e  = ConfigEdit::FindSchemaEntry(schema, kv.section, kv.key);
            if (!e || e->type != ConfigValueType::Hidden) continue;

            any = true;
            if (!ConfigEdit::SameValue(kv.value, e->defaultValue))
                changed = true;
            if (!saveError)
                saveError = ConfigEdit::SaveErrorText(pluginName, kv.section, kv.key);
        }
        if (!any)
            return;

        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextWrapped("%s", kSavedStateLabel);

        ImGui::TableSetColumnIndex(1);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::TextWrapped("Values the plugin saves by itself, such as where its windows were dragged.");
        ImGui::PopStyleColor();

        ImGui::TableSetColumnIndex(2);
        ImGui::BeginDisabled(!changed);
        char clearId[160];
        snprintf(clearId, sizeof(clearId), "Clear##clr_%s", s_configEntries[sectionStart].section);
        if (ImGui::Button(clearId))
        {
            for (size_t j = sectionStart; j < sectionEnd; ++j)
            {
                ConfigKV&          kv = s_configEntries[j];
                const ConfigEntry* e  = ConfigEdit::FindSchemaEntry(schema, kv.section, kv.key);
                if (!e || e->type != ConfigValueType::Hidden) continue;
                if (ConfigEdit::SameValue(kv.value, e->defaultValue)) continue;

                strncpy_s(kv.value, e->defaultValue ? e->defaultValue : "", _TRUNCATE);
                NotifyConfigChangedLive(pluginName, kv);
                CommitConfigChange(pluginName, kv);
            }
        }
        ImGui::EndDisabled();

        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
        {
            std::string keys;
            for (size_t j = sectionStart; j < sectionEnd; ++j)
            {
                const ConfigEntry* e = ConfigEdit::FindSchemaEntry(schema, s_configEntries[j].section, s_configEntries[j].key);
                if (!e || e->type != ConfigValueType::Hidden) continue;
                if (!keys.empty()) keys += ", ";
                keys += s_configEntries[j].key;
            }
            ImGui::SetTooltip("Puts these back to their defaults: %s", keys.c_str());
        }
        RenderSaveError(saveError);
    }

    // Returns true if the given VK is a modifier key (Ctrl/Shift/Alt left or right).
    static bool IsModifierVK(int vk)
    {
        return vk == VK_LCONTROL || vk == VK_RCONTROL ||
               vk == VK_LSHIFT   || vk == VK_RSHIFT   ||
               vk == VK_LMENU    || vk == VK_RMENU;
    }

    // Writes comboStr as the new bind for the entry being captured and closes
    // the popup. Shared by the non-modifier scan and the bare-modifier path
    // below, so "Ctrl+F5" and a plain "LeftShift" commit through the same code.
    static void CommitRebindCombo(const char* comboStr)
    {
        ConfigEdit::SetLive(s_rebind.pluginName, s_rebind.section, s_rebind.cfgKey, comboStr);
        ConfigEdit::Commit(s_rebind.pluginName, s_rebind.section, s_rebind.cfgKey);

        s_rebind.active        = false;
        s_rebind.heldModifierVk = 0;
        Hooks::Input::EndKeybindCapture();
        ImGui::CloseCurrentPopup();
    }

    static void RenderRebindModal()
    {
        if (!s_rebind.active)
            return;

        // No keybind fires while the user is picking one -- otherwise pressing
        // the new key also opens whatever menu is already on it.
        Hooks::Input::NoteKeybindCaptureFrame();

        // OpenPopup must be called at the same ID-stack level as BeginPopupModal.
        // The button that sets pendingOpen lives inside a BeginTable, so we defer here.
        if (s_rebind.pendingOpen)
        {
            ImGui::OpenPopup("##rebind_modal");
            s_rebind.pendingOpen = false;
        }

        ImVec2 center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(340, 110), ImGuiCond_Always);

        if (ImGui::BeginPopupModal("##rebind_modal", nullptr,
                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar))
        {
            ImGui::TextUnformatted("Press a key (with optional Ctrl/Shift/Alt), or ESC to cancel.");
            ImGui::Spacing();
            ImGui::TextDisabled("Binding: %s / %s", s_rebind.section, s_rebind.cfgKey);
            ImGui::Spacing();

            // Phase 1: wait for all keys to be released so the button click doesn't register.
            if (s_rebind.waitingForRelease)
            {
                bool anyDown = false;
                for (int vk = 0x01; vk <= 0xFE; ++vk)
                {
                    if (GetAsyncKeyState(vk) & 0x8000) { anyDown = true; break; }
                }
                if (!anyDown)
                    s_rebind.waitingForRelease = false;

                ImGui::TextDisabled("(release keys...)");
                ImGui::EndPopup();
                return;
            }

            // Phase 2: ESC cancels.
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
            {
                s_rebind.active        = false;
                s_rebind.heldModifierVk = 0;
                Hooks::Input::EndKeybindCapture();
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                return;
            }

            // Show live modifier state as feedback while waiting for the base key.
            EModKeyModifiers curMods = Hooks::Input::SampleCurrentModifiers();
            {
                char preview[64] = {};
                if (curMods & EModKeyMod_Ctrl)  { if (preview[0]) strncat_s(preview, " + ", _TRUNCATE); strncat_s(preview, "Ctrl",  _TRUNCATE); }
                if (curMods & EModKeyMod_Shift) { if (preview[0]) strncat_s(preview, " + ", _TRUNCATE); strncat_s(preview, "Shift", _TRUNCATE); }
                if (curMods & EModKeyMod_Alt)   { if (preview[0]) strncat_s(preview, " + ", _TRUNCATE); strncat_s(preview, "Alt",   _TRUNCATE); }
                if (preview[0])
                    strncat_s(preview, " + ...", _TRUNCATE);
                else
                    strncpy_s(preview, "...", _TRUNCATE);
                ImGui::Text("%s", preview);
            }

            // Phase 3: scan for a non-modifier key press.
            for (int vk = 0x01; vk <= 0xFE; ++vk)
            {
                if (vk == VK_ESCAPE)      continue;
                if (IsModifierVK(vk))     continue;
                if (!(GetAsyncKeyState(vk) & 0x8000)) continue;

                EModKey mk = Hooks::Input::VKToModKey(vk);
                if (mk == EModKey::Unknown) continue;

                // Build the combo string and write it to the config entry.
                char comboStr[64];
                Hooks::Input::FormatComboString(mk, curMods, comboStr, sizeof(comboStr));
                CommitRebindCombo(comboStr);
                break;
            }

            // A modifier pressed and released with nothing else pressed in
            // between is itself a valid bind (e.g. "LeftShift") -- the loop
            // above already claims any non-modifier press, so reaching here
            // with s_rebind still active means no combo fired this frame.
            // Tracked by its sided VK (not curMods, which is unsided) so the
            // captured name matches what ResolveSidedVK reports at dispatch
            // time. Two modifiers held together with nothing else is not a
            // combo this picker supports; the first one seen wins.
            if (s_rebind.active)
            {
                int downModifierVk = 0;
                for (int vk : {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU})
                {
                    if (GetAsyncKeyState(vk) & 0x8000) { downModifierVk = vk; break; }
                }

                if (downModifierVk)
                {
                    s_rebind.heldModifierVk = downModifierVk;
                }
                else if (s_rebind.heldModifierVk)
                {
                    EModKey mk = Hooks::Input::VKToModKey(s_rebind.heldModifierVk);
                    s_rebind.heldModifierVk = 0;
                    if (mk != EModKey::Unknown)
                    {
                        char comboStr[64];
                        Hooks::Input::FormatComboString(mk, EModKeyMod_None, comboStr, sizeof(comboStr));
                        CommitRebindCombo(comboStr);
                    }
                }
            }

            ImGui::EndPopup();
        }
        else
        {
            // Popup was closed externally.
            s_rebind.active        = false;
            s_rebind.heldModifierVk = 0;
            Hooks::Input::EndKeybindCapture();
        }
    }

    static void RenderConfigTab(IModLoaderImGui* imgui)
    {
        static const PluginInfo* infos[64];
        int count = PluginManager::GetLoadedPluginInfos(infos, 64);

        if (count == 0)
        {
            ImGui::TextDisabled("No plugins loaded.");
            return;
        }

        // Left panel: plugin list (user-resizable via the splitter below)
        static float s_cfgListWidth = 200.0f;
        const float totalWidth = ImGui::GetContentRegionAvail().x;
        const float minListWidth = 100.0f;
        const float minEditorWidth = 150.0f;
        if (s_cfgListWidth > totalWidth - minEditorWidth)
            s_cfgListWidth = totalWidth - minEditorWidth;
        if (s_cfgListWidth < minListWidth)
            s_cfgListWidth = minListWidth;

        ImGui::BeginChild("##cfg_list", ImVec2(s_cfgListWidth, 0), true);
        for (int i = 0; i < count; ++i)
        {
            const char* name = infos[i]->name ? infos[i]->name : "?";
            bool selected = (s_selectedPlugin == i);
            if (ImGui::Selectable(name, selected))
                s_selectedPlugin = i;
        }
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 0.0f);

        // Draggable splitter between the plugin list and the config editor.
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGui::Button("##cfg_splitter", ImVec2(6.0f, ImGui::GetContentRegionAvail().y));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive())
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemActive())
            s_cfgListWidth += ImGui::GetIO().MouseDelta.x;
        ImGui::PopStyleVar();

        ImGui::SameLine(0.0f, 0.0f);

        // Right panel: config editor
        ImGui::BeginChild("##cfg_editor", ImVec2(0, 0), false);

        if (s_selectedPlugin < 0 || s_selectedPlugin >= count)
        {
            ImGui::TextDisabled("Select a plugin on the left.");
        }
        else
        {
            const PluginInfo* info = infos[s_selectedPlugin];

            // Rebuild the cache when the selection changes OR when any plugin has
            // been loaded/unloaded/reloaded since we last read the file.
            //
            // Selection alone was not enough: reloading the plugin you are already
            // looking at changes no index, so the editor kept showing the .ini as
            // parsed the first time it was opened. A setting added to the schema in
            // the new build stayed invisible until you clicked to another plugin and
            // back, which reads exactly like the loader ignoring the new build.
            const unsigned generation = PluginManager::GetPluginGeneration();

            if (s_lastConfigPlugin != s_selectedPlugin || s_lastConfigGeneration != generation)
            {
                s_lastConfigPlugin     = s_selectedPlugin;
                s_lastConfigGeneration = generation;
                s_configModule         = PluginManager::GetPluginModule(info->name);
                ConfigEdit::Load(info->name);
                RefreshConfigEntries(info->name);
            }
            // A value changed behind the page's back (the plugin wrote its own
            // key). Not while a control is held: the cache holds what is being
            // typed or dragged, and the table has not seen it yet.
            else if (!ImGui::IsAnyItemActive() && ConfigEdit::ChangeCount(info->name) != s_lastConfigChange)
            {
                RefreshConfigEntries(info->name);
            }

            // One indent for every section on this page, "Plugin Tools"
            // included, so its heading lines up with "Drone"/"Interaction"/etc.
            // instead of sitting flush with the window edge while they sit
            // inside a table's own padding.
            const float kSectionIndent = 8.0f;

            // Leading Spacing() before the first SeparatorText, matching
            // every other tab's own top-of-content rhythm (RenderGlobalSettingsTab,
            // RenderThemeTab) -- this child has its own BeginChild, so it
            // doesn't inherit that gap from "##tab_content" the way a
            // non-scrolling tab does.
            ImGui::Spacing();

            // A plugin the joined server denies keeps its page, greyed.
            const bool denied = PluginGuard::IsDenied(s_configModule);
            if (denied)
            {
                ImGui::Indent(kSectionIndent);
                ImGui::TextWrapped("%s", PluginGuard::kDeniedReason);
                ImGui::Unindent(kSectionIndent);
                ImGui::Spacing();
            }
            ImGui::BeginDisabled(denied);

            // Plugin panels button row (shown before config entries)
            ImGui::Indent(kSectionIndent);
            ImGui::SeparatorText("Plugin Tools");
            ImGui::Spacing();
            UI::PluginPanelRegistry::RenderPanelButtons(imgui, info->name);
            ImGui::Unindent(kSectionIndent);
            ImGui::Spacing();

            if (s_configEntries.empty())
            {
                ImGui::TextDisabled("No config file found for this plugin.");
            }
            else
            {
                const ConfigSchema* schema = ModLoaderLogger::GetPluginSchema(info->name);

                ImGui::TextDisabled("Changes are saved immediately.");
                ImGui::Spacing();

                // Every width below is derived from theme.cpp's own style
                // values (Apply(): FramePadding, ItemSpacing, CellPadding --
                // see theme.h/theme.cpp) rather than a second, hand-invented
                // set of constants, so a restyle in one place stays
                // consistent here too.
                const float itemSpacing  = ImGui::GetStyle().ItemSpacing.x;
                const float innerSpacing = ImGui::GetStyle().ItemInnerSpacing.x;
                const float framePadX    = ImGui::GetStyle().FramePadding.x;
                const float fh           = ImGui::GetFrameHeight();
                const float toggleW      = UI::Theme::ToggleSwitchSize().x;
                const float blockLabelW  = ImGui::CalcTextSize("Block").x;
                const float resetW       = fh;

                // A ranged slider caps at sliderMaxW and floors at sliderMinW.
                // Sliders don't shrink past sliderMinW either, so a narrow
                // window squeezes the description column first and only
                // reaches for the slider's own width once that's already as
                // tight as it can usefully go.
                const float sliderMaxW = 240.0f * ImGui::GetStyle().FontScaleMain;
                const float sliderMinW = 120.0f * ImGui::GetStyle().FontScaleMain;

                const float kLabelColMin   = 130.0f; // floor for a very short label
                const float kMinControlW   = 160.0f; // floor for a plain text/int/float input
                const float kMinDescColW   = 150.0f; // below this, shrink the slider toward sliderMinW instead
                // 20% of the page's own available width, not a fixed
                // pixel budget -- scales with whatever room there actually
                // is instead of being proportionally too generous on a
                // narrow window (or needlessly tight on a wide one), which
                // an absolute cap in px, even scaled by FontScaleMain,
                // wouldn't do on its own. This is now purely the outlier
                // *threshold* (see labelColWidth's own loop below), not the
                // resulting column width, so its exact value matters less
                // than it used to -- 30% (the prior pass) was still fine
                // here, but 20% draws the "is this label huge" line closer
                // to where a real label actually gets uncomfortable to read
                // on one row.
                const float kMaxLabelShare = 0.20f;  // past this, a label is an outlier: it wraps, and stops setting the column's width

                // One 3-column table per section -- but BOTH Label's and
                // Control's own widths are computed ONCE, from every entry
                // across the WHOLE page, not per section: sections used to
                // size each independently, which meant "Enabled" (General)
                // and "Max Speed" (Drone) didn't share a column edge (Label
                // fixed first), and separately a section with a ranged
                // slider ("Max Speed", Drone) sized Control wider than a
                // section without one (General), so Description ended at a
                // different x too even after Label matched. Every column
                // edge -- Label's, Description's start AND end, Control's,
                // the reset's -- now lines up top to bottom regardless of
                // section.
                //   Col 0  Label       -- content-bound: the page's widest
                //                         label that ISN'T an outlier (past
                //                         kMaxLabelShare of the page), own
                //                         text width plus CellPadding.
                //                         Never stretches and never gives up
                //                         width to the other two columns. A
                //                         single huge label -- a plugin
                //                         author's long setting name, or the
                //                         harness's own deliberate stress
                //                         case -- wraps onto a second line
                //                         in place instead of dragging this
                //                         column, and every ordinary label
                //                         on the page, out wider than any of
                //                         them actually need.
                //   Col 1  Description -- stretches to fill whatever Label
                //                         and Control don't need; the first
                //                         to shrink when space is tight.
                //   Col 2  Control     -- fixed (widget + its own reset,
                //                         spaced by ItemInnerSpacing -- the
                //                         same gap RenderConfigEntry puts
                //                         between a control and its reset,
                //                         so the column and each row agree),
                //                         sized to whichever entry anywhere
                //                         on the page needs the most room
                //                         (the slider cap, a keybind row's
                //                         Rebind+Block, or the plain-input
                //                         floor). A ranged slider is the
                //                         only part of this that ever
                //                         shrinks, and only after
                //                         Description has already hit
                //                         kMinDescColW -- see below.
                //                         Precedence when space runs out:
                //                         Label keeps its content width,
                //                         Control keeps at least its own
                //                         floor, Description absorbs the
                //                         rest.
                // CellPadding is theme.cpp's own (Apply()), not overridden
                // here -- no reason for these tables to use different cell
                // padding than every other table/frame in the UI.
                const ImGuiTableFlags tblFlags =
                    ImGuiTableFlags_BordersInnerH |
                    ImGuiTableFlags_PadOuterX;

                // pageAvail mirrors what each section's own
                // GetContentRegionAvail().x reads after Indent(kSectionIndent)
                // below -- same window, same constant indent, every section
                // -- computed the same way (subtracting the indent directly)
                // rather than indenting/unindenting here just to measure it.
                const float pageAvail = ImGui::GetContentRegionAvail().x - kSectionIndent;
                const float cellPadX  = ImGui::GetStyle().CellPadding.x;
                float pageOutlierThreshold = pageAvail * kMaxLabelShare;
                if (pageOutlierThreshold < kLabelColMin) pageOutlierThreshold = kLabelColMin;

                // One pass over every entry on the page, gathering what
                // both Label and Control need -- same per-entry scan an
                // earlier, per-section version of this ran once per
                // section; now it runs once, page-wide.
                float labelColWidth   = 0.0f;
                float pageMaxWordW    = 0.0f;
                float keybindRowW     = 0.0f;
                // Widest current bind label ("E", "F8", "Sprint", "(none)")
                // across every keybind row on the page -- its own
                // sub-column within Control, so Rebind/Block/reset all
                // start at one x regardless of how short or long any one
                // row's own key name is. See RenderConfigEntry's keybind
                // branch for how this and rebindBtnW (recomputed there,
                // deterministic from the "Rebind" string alone) combine
                // into the three sub-column x's.
                float keyColW         = 0.0f;
                // Widest Choice dropdown on the page, sized by ImGui's own
                // rule for a combo that fits its preview
                // (ImGuiComboFlags_WidthFitPreview): the arrow, the text and
                // FramePadding either side, taken for the longest choice.
                float choiceW         = 0.0f;
                bool  hasRangedSlider = false;
                for (const ConfigKV& kv : s_configEntries)
                {
                    const ConfigEntry* se = ConfigEdit::FindSchemaEntry(schema, kv.section, kv.key);

                    // A Hidden entry has no row of its own; its section's
                    // Saved state row carries that label instead.
                    const char* label = (se && se->type == ConfigValueType::Hidden) ? kSavedStateLabel : kv.key;
                    const float lw = ImGui::CalcTextSize(label).x + cellPadX;
                    if (lw <= pageOutlierThreshold && lw > labelColWidth)
                        labelColWidth = lw;
                    const float ww = WidestWordWidth(label);
                    if (ww > pageMaxWordW) pageMaxWordW = ww;

                    if (!se) continue;
                    if (se->type == ConfigValueType::Keybind)
                    {
                        const char* bindLabel  = kv.value[0] ? kv.value : "(none)";
                        const float bindLabelW = ImGui::CalcTextSize(bindLabel).x;
                        if (bindLabelW > keyColW) keyColW = bindLabelW;
                        const float rebindBtnW = ImGui::CalcTextSize("Rebind").x + framePadX * 2.0f;
                        const float w = bindLabelW + itemSpacing + rebindBtnW;
                        if (w > keybindRowW) keybindRowW = w;
                    }
                    else if ((se->type == ConfigValueType::Integer || se->type == ConfigValueType::Float) &&
                             se->rangeMax > se->rangeMin)
                    {
                        hasRangedSlider = true;
                    }
                    else if (se->type == ConfigValueType::Choice)
                    {
                        for (const std::string& choice : ConfigEdit::GetChoices(se))
                        {
                            const float w = fh + ImGui::CalcTextSize(choice.c_str()).x + framePadX * 2.0f;
                            if (w > choiceW) choiceW = w;
                        }
                    }
                }
                if (labelColWidth <= 0.0f) labelColWidth = pageOutlierThreshold; // every label on the page was an outlier
                if (labelColWidth < kLabelColMin) labelColWidth = kLabelColMin;
                if (keybindRowW > 0.0f)
                    keybindRowW += itemSpacing + blockLabelW + innerSpacing + toggleW;

                // controlFloor: what Control needs regardless of the
                // slider -- a keybind row's own full width (bind label +
                // Rebind + Block + toggle), a lone toggle or the widest
                // dropdown, whichever is larger anywhere on the page, or the
                // plain-input floor if none applies. The slider (if the page has one) is
                // layered on top of this, and is the only part allowed to
                // shrink below its own max.
                float controlFloor = kMinControlW;
                if (toggleW     > controlFloor) controlFloor = toggleW;
                if (keybindRowW > controlFloor) controlFloor = keybindRowW;
                if (choiceW     > controlFloor) controlFloor = choiceW;

                if (pageMaxWordW > 0.0f)
                {
                    // Same word floor as before -- still capped so a
                    // pathological single word can't blow the column out
                    // for every section, now against the page's real
                    // controlFloor (known at this point, unlike before
                    // Control also became page-wide) instead of the
                    // kMinControlW stand-in that used. Only matters for a
                    // word wider than any real label in this set gets
                    // close to.
                    float wordFloor = pageMaxWordW + cellPadX;
                    const float minControlEver = (hasRangedSlider && sliderMinW > controlFloor) ? sliderMinW : controlFloor;
                    const float maxLabelFloor = pageAvail - kMinDescColW - minControlEver - innerSpacing - resetW;
                    if (wordFloor > maxLabelFloor)
                        wordFloor = maxLabelFloor;
                    if (wordFloor > labelColWidth)
                        labelColWidth = wordFloor;
                }

                float controlW = hasRangedSlider ? sliderMaxW : controlFloor;
                if (controlFloor > controlW) controlW = controlFloor;

                // If Label + Control (at the slider's max) would leave
                // Description under its own floor, shrink the slider's
                // portion of Control toward sliderMinW first -- Control
                // never gives up the non-slider floor computed above, so a
                // keybind/toggle row anywhere on the page still has room
                // regardless of how far the slider itself shrinks. Decided
                // once here, page-wide, same as Label/Control themselves --
                // deciding it per section again would let one section
                // shrink its Control while another didn't, breaking the
                // very alignment this change exists for.
                if (hasRangedSlider)
                {
                    const float wouldBeDescW = pageAvail - labelColWidth - (controlW + innerSpacing + resetW);
                    if (wouldBeDescW < kMinDescColW)
                    {
                        const float shrinkNeeded = kMinDescColW - wouldBeDescW;
                        const float sliderFloor  = sliderMinW > controlFloor ? sliderMinW : controlFloor;
                        const float shrinkable   = controlW - sliderFloor;
                        if (shrinkable > 0.0f)
                            controlW -= (shrinkNeeded < shrinkable ? shrinkNeeded : shrinkable);
                    }
                }

                const float controlColWidth = controlW + innerSpacing + resetW;

                bool firstSection = true;
                size_t i = 0;
                while (i < s_configEntries.size())
                {
                    const char* sectionName = s_configEntries[i].section;
                    const size_t sectionStart = i;
                    while (i < s_configEntries.size() && strcmp(s_configEntries[i].section, sectionName) == 0)
                        ++i;
                    const size_t sectionEnd = i;

                    // Indented first, same as before -- purely for the
                    // visual indent now, since neither Label nor Control is
                    // computed per section anymore (both page-wide above).
                    ImGui::Indent(kSectionIndent);

                    if (!firstSection) ImGui::Spacing();
                    firstSection = false;

                    ImGui::SeparatorText(sectionName);
                    ImGui::Spacing(); // gap below the rule -- the first row must not touch it

                    char tblId[128];
                    snprintf(tblId, sizeof(tblId), "##cfg_%s", sectionName);
                    if (ImGui::BeginTable(tblId, 3, tblFlags))
                    {
                        ImGui::TableSetupColumn("##lbl",  ImGuiTableColumnFlags_WidthFixed, labelColWidth);
                        ImGui::TableSetupColumn("##desc", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("##ctrl", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, controlColWidth);

                        for (size_t j = sectionStart; j < sectionEnd; ++j)
                        {
                            const ConfigEntry* entry = ConfigEdit::FindSchemaEntry(schema, s_configEntries[j].section, s_configEntries[j].key);
                            if (entry && entry->type == ConfigValueType::Hidden)
                                continue; // drawn together by RenderSavedStateRow below
                            RenderConfigEntry(s_configEntries[j], entry, info->name, controlW, keyColW);
                        }
                        RenderSavedStateRow(sectionStart, sectionEnd, schema, info->name);
                        ImGui::EndTable();
                    }
                    // else: table fully clipped (e.g. scrolled out) -- rows skipped, nothing to undo beyond Unindent below.

                    ImGui::Unindent(kSectionIndent);
                }

                ImGui::Spacing(); // gap before the bottom of the scroll region, matching the top
            }

            ImGui::EndDisabled();
        }

        RenderRebindModal();

        ImGui::EndChild();
    }

    static void RenderGlobalSettingsTab()
    {
        ImGui::Spacing();
        ImGui::SeparatorText("HUD Overlays");
        ImGui::TextDisabled("These are prefixed to the ModLoader overlay in the bottom corner of the screen.");
        ImGui::Spacing();

        bool showFPS = UI::GlobalSettings::GetShowFPS();
        if (UI::Theme::ToggleSwitch("Show FPS", &showFPS))
            UI::GlobalSettings::SetShowFPS(showFPS);

        bool showWorld = UI::GlobalSettings::GetShowWorldName();
        if (UI::Theme::ToggleSwitch("Show Current World Name", &showWorld))
            UI::GlobalSettings::SetShowWorldName(showWorld);

        bool showPos = UI::GlobalSettings::GetShowPlayerPosition();
        if (UI::Theme::ToggleSwitch("Show Player Position", &showPos))
            UI::GlobalSettings::SetShowPlayerPosition(showPos);

        bool showDebug = UI::GlobalSettings::GetShowDebugValues();
        if (UI::Theme::ToggleSwitch("ModLoader Debug Values", &showDebug))
            UI::GlobalSettings::SetShowDebugValues(showDebug);
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "Adds the loader's own bookkeeping to the HUD box: which plugins hold\n"
                "input tokens, what input arbitration resolves to this frame, and what\n"
                "ImGui thinks it owns.\n\n"
                "Turn this on if the game stops responding to input while a plugin is\n"
                "loaded. A token still held with no UI on screen is a leak, and this\n"
                "names the plugin responsible.");
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Keyboard");
        ImGui::Spacing();

        bool keyboardNav = UI::GlobalSettings::GetKeyboardNavigation();
        if (UI::Theme::ToggleSwitch("Keyboard navigation", &keyboardNav))
            UI::GlobalSettings::SetKeyboardNavigation(keyboardNav);
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "Move around the loader and plugin windows without the mouse: Tab and\n"
                "Shift+Tab or the arrow keys pick a widget, and Space or Enter uses it.\n"
                "Only while a window is open.");
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Plugins");
        ImGui::Spacing();

        bool restartCrashed = UI::GlobalSettings::GetRestartCrashedPlugins();
        if (UI::Theme::ToggleSwitch("Restart crashed plugins automatically", &restartCrashed))
            UI::GlobalSettings::SetRestartCrashedPlugins(restartCrashed);
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "When a plugin crashes, the loader switches it off so the game keeps\n"
                "running. With this on, it reloads the plugin a few seconds later, up to\n"
                "3 times a session, if the plugin allows a reload right now. Plugins that\n"
                "only reload at the main menu wait for it; plugins that need a game\n"
                "restart stay off until then.");
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Images");
        ImGui::Spacing();

        bool preloadImages = UI::GlobalSettings::GetPreloadImages();
        if (UI::Theme::ToggleSwitch("Preload images from the game", &preloadImages))
            UI::GlobalSettings::SetPreloadImages(preloadImages);
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "Plugins that show item or building images can ask the loader to have\n"
                "them ready before they are drawn. With this on, the loader reads those\n"
                "images from the game in the background, one at a time, and pauses\n"
                "whenever an image on screen is waiting or memory is short. Off, each\n"
                "image is read when it is first drawn. Takes effect at once.");
        }

        if (ImGui::Button("Clear image cache"))
            ImageDisk::ClearCache();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "Deletes the images the loader saved on disk. Images already loaded\n"
                "stay for this session, and the next launch saves them again. Use it\n"
                "if the cache is taking too much space or an image looks wrong.");
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Networking");
        ImGui::Spacing();

        // -1 means "not read yet". The slider owns the value from then on; the
        // commit below is what writes it back.
        static int s_connTimeout = -1;
        if (s_connTimeout < 0)
            s_connTimeout = static_cast<int>(NetTimeout::GetConnectionTimeout());

        // A literal with no format specifier is a legal ImGui slider format, and
        // is how 0 reads as what it means rather than as "0 seconds" -- which
        // would suggest an instant timeout, the opposite of what it does.
        const char* timeoutFmt = (s_connTimeout == 0) ? "Engine default" : "%d s";

        ImGui::SetNextItemWidth(240.0f);
        ImGui::SliderInt("Connection Timeout", &s_connTimeout, 0, 900, timeoutFmt,
                         ImGuiSliderFlags_AlwaysClamp);

        // Committed on release, not per frame: SetConnectionTimeout persists to
        // modloader.ini, and a drag would otherwise write the file every frame.
        if (ImGui::IsItemDeactivatedAfterEdit())
            NetTimeout::SetConnectionTimeout(static_cast<float>(s_connTimeout));

        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "How long a peer may go silent before the connection is dropped.\n\n"
                "Raise this if players are disconnected while the host loads a map:\n"
                "the host's game thread does not tick during a load, so nothing is\n"
                "sent -- not even keepalives -- and the client sees silence for the\n"
                "whole load.\n\n"
                "BOTH ends need the mod loader for this to help. Each side times the\n"
                "other out against its own clock, so the side that gives up is the\n"
                "side that needs the higher value.\n\n"
                "The cost: a genuinely dead connection now holds its player slot for\n"
                "this long instead of a minute.\n\n"
                "0 leaves the engine's own default alone. Applies on the next tick;\n"
                "persisted to modloader.ini.");
        }

        // What the live net driver actually holds -- not what is configured. If
        // someone drops anyway, this is the number the engine timed them out on.
        const float appliedTimeout = NetTimeout::GetAppliedConnectionTimeout();
        if (appliedTimeout > 0.0f)
            ImGui::TextDisabled("Active on the current net driver: %.0f s", appliedTimeout);
        else
            ImGui::TextDisabled("No net driver right now (not in a session).");

        ImGui::Spacing();
        ImGui::SeparatorText("Auto Update");
        ImGui::Spacing();

        // Read the INI once -- the toggle then owns the value and writes back
        // on change. The updater itself re-reads the INI at next startup.
        static bool s_autoUpdateEnabled = []
        {
            const wchar_t* iniPath = UI::GlobalSettings::GetIniPath();
            if (!iniPath || iniPath[0] == L'\0')
                return true;
            return GetPrivateProfileIntW(L"AutoUpdate", L"Enabled", 1, iniPath) != 0;
        }();

        if (UI::Theme::ToggleSwitch("Enable Auto Updates", &s_autoUpdateEnabled))
        {
            const wchar_t* iniPath = UI::GlobalSettings::GetIniPath();
            if (iniPath && iniPath[0] != L'\0')
                WritePrivateProfileStringW(L"AutoUpdate", L"Enabled",
                    s_autoUpdateEnabled ? L"1" : L"0", iniPath);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Controls the modloader update check and plugin auto-updates.\n"
                               "Update checks run at game startup, so this takes effect on the\n"
                               "next launch. Persisted to modloader.ini.");

        ImGui::Spacing();
        ImGui::SeparatorText("Logging");
        ImGui::Spacing();

        ImGui::TextDisabled("Log levels moved to their own tab, which can also set a level per plugin.");
        if (ImGui::Button("Open Logging"))
            s_activeTab = kTabLogging;

        ImGui::Spacing();
        ImGui::SeparatorText("Developer");
        ImGui::Spacing();

        ImGui::TextDisabled("Developer console: press %s to open.",
                            UI::ConsoleWindow::GetOpenKeyName());
        ImGui::SameLine();
        if (ImGui::SmallButton("Open"))
            UI::ConsoleWindow::Open();

        ImGui::Spacing();
        ImGui::SeparatorText("Diagnostics");
        ImGui::Spacing();

        if (ImGui::Button("Open Tick Profiler"))
            UI::TickProfilerWindow::Open();
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Live view of recent tick times and a breakdown of every recorded stutter\n"
                               "(engine tick, dispatch drain, per-plugin callback cost, optional stack\n"
                               "sampling). Stutter logging/sampling toggles live in that window now.");

        ImGui::Spacing();
        ImGui::TextDisabled("Settings are saved to modloader.ini immediately.");

#ifdef _DEBUG
        ImGui::Spacing();
        ImGui::SeparatorText("Debug");
        ImGui::Spacing();

        if (ImGui::Button("Test Plugin Update Notice"))
            UI::UpdateNoticeWindow::PopulateTestData();
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Populates the plugin-updated popup with fake\n"
                              "entries and opens it. Debug builds only.");

        if (ImGui::Button("Test Hook Failure Notice"))
            UI::HookFailureWindow::PopulateTestData();
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Populates the failed-hooks popup with fake\n"
                              "entries and opens it. Debug builds only.");

        if (ImGui::Button("Crash Game (YOLO)"))
        {
            // Deliberate null-pointer write -- raises a real SEH access violation
            // so it flows through the engine's crash reporting thread exactly
            // like an organic crash, exercising the CrashReporter hook.
            volatile int* crashPtr = nullptr;
            *crashPtr = 1;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Immediately crashes the game with a null pointer write, to\n"
                              "verify the CrashReporter hook shows its own dialog instead of\n"
                              "spawning CrashReportClient.exe. Debug builds only.");

        // Debug draw exercises hooks->HUD->DebugDraw. This runs on the render
        // thread (ImGui is drawn from the Present hook), so both actions have
        // to be handed to the game thread before they touch the line batchers.
        if (ImGui::Button("Test Debug Draw"))
            GameThreadDispatch::PostVoid([]() { Hooks::DebugDraw::DrawTestScene(); });
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Draws one of every in-world debug primitive in a labelled row\n"
                              "roughly 7m in front of your character. Stays until you press\n"
                              "Clear Debug Draw. Needs a loaded world with a pawn.\n"
                              "Debug builds only.");

        ImGui::SameLine();
        if (ImGui::Button("Clear Debug Draw"))
            GameThreadDispatch::PostVoid([]()
            {
                Hooks::DebugDraw::FlushPersistentLines();
                Hooks::DebugDraw::ClearAllStrings();
            });
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Clears both persistent line batchers and every world-anchored\n"
                              "debug string, for every plugin -- not just the test scene.");

        ImGui::Spacing();
        UI::WheelTest::DrawControls();
#endif
    }

    // Long rectangular swatch -- click anywhere on the bar to open the
    // color picker popup (hue wheel + saturation triangle). No inline
    // RGB/hex sliders, unlike a plain ImGui::ColorEdit4.
    static void ColorBar(const char* label, ImVec4* color, float width = -1.0f)
    {
        ImGui::PushID(label);

        if (width < 0.0f)
            width = ImGui::CalcItemWidth();
        const float height = ImGui::GetFrameHeight();

        if (ImGui::ColorButton("##swatch", *color,
                ImGuiColorEditFlags_NoTooltip, ImVec2(width, height)))
            ImGui::OpenPopup("##picker");

        if (ImGui::BeginPopup("##picker"))
        {
            ImGui::ColorPicker4("##picker_widget", reinterpret_cast<float*>(color),
                ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview);
            ImGui::EndPopup();
        }

        const char* hash = strstr(label, "##");
        if (hash != label)
        {
            ImGui::SameLine();
            ImGui::TextUnformatted(label, hash);
        }

        ImGui::PopID();
    }

    // True if `name` is safe to use as a Themes\<name>.ini file name -- no
    // path separators or other characters Windows rejects in a file name,
    // and not empty. Deliberately permissive otherwise: this is a local,
    // single-user text field, not untrusted input. Thin wrapper around
    // UI::NamedEntryUtils::IsValidEntryName, factored out for reuse by any
    // other named-entry field this UI grows.
    static bool IsValidThemeFileName(const char* name)
    {
        return UI::NamedEntryUtils::IsValidEntryName(name);
    }

    static void RenderThemeTab()
    {
        ImGui::Spacing();
        ImGui::SeparatorText("Theme");
        ImGui::Spacing();

        // Cached, not re-scanned every frame: GetAvailableThemes() hits the
        // filesystem (FindFirstFileW over ModLoader\Themes\*.ini), and this
        // tab is rendered every frame it's open. Rescanned only when the
        // list can actually have changed -- first render, the combo popup
        // opening, or right after Save As/Delete/Reload below -- never on a
        // frame where nothing asked for it.
        static char s_themeNames[34][64];
        static int  s_themeCount = -1; // -1 = not scanned yet
        auto rescanThemes = []() { s_themeCount = UI::Theme::GetAvailableThemes(s_themeNames, 34); };
        if (s_themeCount < 0)
            rescanThemes();

        const char* curTheme = UI::GlobalSettings::GetTheme();
        if (!curTheme || !curTheme[0]) curTheme = "Default";
        const bool isBuiltin = UI::Theme::IsBuiltinTheme(curTheme);

        if (ImGui::BeginCombo("Active Theme", curTheme))
        {
            if (ImGui::IsWindowAppearing())
                rescanThemes(); // popup just opened this frame -- pick up any file added/removed since last time

            for (int i = 0; i < s_themeCount; ++i)
            {
                bool selected = (strcmp(s_themeNames[i], curTheme) == 0);
                if (ImGui::Selectable(s_themeNames[i], selected))
                {
                    // Applies immediately, no restart -- persist first so a
                    // crash mid-switch doesn't leave the ini pointing at the
                    // old theme while the screen already shows the new one.
                    UI::GlobalSettings::SetTheme(s_themeNames[i]);
                    UI::Theme::ApplyTheme(s_themeNames[i]);
                }
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        ImGui::BeginDisabled(isBuiltin);
        if (ImGui::Button("Save", ImVec2(90.0f, 0.0f)))
            UI::Theme::SaveUserTheme(curTheme);
        ImGui::EndDisabled();
        if (isBuiltin && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("\"%s\" is built in -- use Save As to make an editable copy.", curTheme);
        ImGui::SameLine();

        static char s_saveAsName[64] = {};
        if (ImGui::Button("Save As...", ImVec2(90.0f, 0.0f)))
        {
            strncpy_s(s_saveAsName, isBuiltin ? "" : curTheme, _TRUNCATE);
            ImGui::OpenPopup("Save Theme As");
        }
        ImGui::SameLine();

        ImGui::BeginDisabled(isBuiltin);
        if (ImGui::Button("Delete", ImVec2(90.0f, 0.0f)))
            ImGui::OpenPopup("Delete Theme?");
        ImGui::EndDisabled();
        ImGui::SameLine();

        if (ImGui::Button("Reload", ImVec2(90.0f, 0.0f)))
        {
            UI::Theme::ApplyTheme(curTheme);
            rescanThemes();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Switching themes applies immediately, no restart.\n"
                              "Save/Save As/Delete write to ModLoader\\Themes\\<name>.ini --\n"
                              "share a file with someone else to share the theme.\n"
                              "\"Default\" and \"Star Rupture\" are built in and read-only.");

        if (ImGui::BeginPopupModal("Save Theme As", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Save the current colors as a new theme:");
            ImGui::SetNextItemWidth(240.0f);
            bool enter = ImGui::InputText("##save_as_name", s_saveAsName, sizeof(s_saveAsName),
                                          ImGuiInputTextFlags_EnterReturnsTrue);

            const bool nameTaken = UI::Theme::IsBuiltinTheme(s_saveAsName);
            const bool validName = IsValidThemeFileName(s_saveAsName) && !nameTaken;
            if (s_saveAsName[0] && !validName)
                ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f),
                                   nameTaken ? "That name is reserved for a built-in theme."
                                             : "Name can't be empty or contain \\ / : * ? \" < > |");

            ImGui::Spacing();
            ImGui::BeginDisabled(!validName);
            if ((ImGui::Button("Save", ImVec2(100.0f, 0.0f)) || (enter && validName)) && validName)
            {
                UI::Theme::SaveUserTheme(s_saveAsName);
                UI::GlobalSettings::SetTheme(s_saveAsName);
                UI::Theme::ApplyTheme(s_saveAsName);
                rescanThemes(); // new file on disk -- pick it up for the combo
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (ImGui::BeginPopupModal("Delete Theme?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Text("Delete theme \"%s\"? This cannot be undone.", curTheme);
            ImGui::Spacing();
            if (ImGui::Button("Delete", ImVec2(100.0f, 0.0f)))
            {
                UI::Theme::DeleteUserTheme(curTheme);
                UI::GlobalSettings::SetTheme("Default");
                UI::Theme::ApplyTheme("Default");
                rescanThemes(); // file removed from disk -- drop it from the combo
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f)))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Font");
        ImGui::Spacing();

        // Slide over a discrete step index rather than the raw percent -- SliderInt always
        // yields whole integers, so the grab is genuinely limited to these stops while
        // dragging instead of only snapping once the mouse stops moving.
        static const int s_minPercent  = 75;
        static const int s_stepPercent = 25;
        static const int s_maxPercent  = 500;
        static const int s_stepCount   = (s_maxPercent - s_minPercent) / s_stepPercent;

        int curIdx = static_cast<int>(roundf((UI::GlobalSettings::GetFontScale() * 100.0f - s_minPercent) / s_stepPercent));
        if (curIdx < 0)           curIdx = 0;
        if (curIdx > s_stepCount) curIdx = s_stepCount;

        char idxLabel[16];
        snprintf(idxLabel, sizeof(idxLabel), "%d%%", s_minPercent + curIdx * s_stepPercent);

        if (ImGui::SliderInt("Text Size", &curIdx, 0, s_stepCount, idxLabel))
            UI::GlobalSettings::SetFontScale((s_minPercent + curIdx * s_stepPercent) / 100.0f);

        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Scales all ImGui window text. Takes effect immediately.");

        if (s_minPercent + curIdx * s_stepPercent >= s_maxPercent)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.0f, 1.0f), "Castle56 Mode Enabled");
        }

        ImGui::Spacing();

        // Font family combo -- only show entries whose font file exists on disk.
        struct FontOption { const char* iniKey; const char* displayName; const wchar_t* primaryPath; };
        static const FontOption s_fontOptions[] =
        {
            { "Default",  "Default (built-in)",   nullptr                              },
            { "Arial",    "Arial",                 L"C:\\Windows\\Fonts\\arial.ttf"    },
            { "YaHei",    "Microsoft YaHei",       L"C:\\Windows\\Fonts\\msyh.ttc"     },
            { "Meiryo",   "Meiryo",                L"C:\\Windows\\Fonts\\meiryo.ttc"   },
            { "Malgun",   "Malgun Gothic",         L"C:\\Windows\\Fonts\\malgun.ttf"   },
            { "ArialCJK", "Arial + CJK (merged)",  L"C:\\Windows\\Fonts\\arial.ttf"   },
        };
        static const int s_fontOptionCount = static_cast<int>(sizeof(s_fontOptions) / sizeof(s_fontOptions[0]));

        // Build the list of available fonts once (file existence check).
        static int  s_availableIdx[8]   = {};
        static int  s_availableCount    = 0;
        static bool s_fontsEnumerated   = false;
        if (!s_fontsEnumerated)
        {
            for (int i = 0; i < s_fontOptionCount; ++i)
            {
                if (s_fontOptions[i].primaryPath == nullptr ||
                    GetFileAttributesW(s_fontOptions[i].primaryPath) != INVALID_FILE_ATTRIBUTES)
                {
                    s_availableIdx[s_availableCount++] = i;
                }
            }
            s_fontsEnumerated = true;
        }

        const char* curFamily = UI::GlobalSettings::GetFontFamily();
        int curFamilyAvail = 0;
        for (int i = 0; i < s_availableCount; ++i)
            if (strcmp(s_fontOptions[s_availableIdx[i]].iniKey, curFamily) == 0) { curFamilyAvail = i; break; }

        if (ImGui::BeginCombo("Font Family", s_fontOptions[s_availableIdx[curFamilyAvail]].displayName))
        {
            for (int i = 0; i < s_availableCount; ++i)
            {
                const FontOption& opt = s_fontOptions[s_availableIdx[i]];
                bool selected = (i == curFamilyAvail);
                if (ImGui::Selectable(opt.displayName, selected))
                    UI::GlobalSettings::SetFontFamily(opt.iniKey);
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Choose the font used for all overlay text.\n"
                "CJK fonts include Chinese/Japanese and are larger (~5MB atlas).\n"
                "Takes effect immediately.");

        ImGui::Spacing();
        ImGui::SeparatorText("Accent Colors");
        ImGui::TextDisabled("Values: toggle-on, sliders, checkmarks -- things you set, not select.");
        ImGui::Spacing();

        ColorBar("Accent",        UI::Theme::AccentBasePtr());
        ColorBar("Accent Hover",  UI::Theme::AccentHoverPtr());
        ColorBar("Accent Active", UI::Theme::AccentActivePtr());

        ImGui::Spacing();
        ImGui::SeparatorText("Highlight Colors");
        ImGui::TextDisabled("Hover/selected: the active sidebar tab, and any other selected state.");
        ImGui::Spacing();

        ColorBar("Highlight",        UI::Theme::HighlightBasePtr());
        ColorBar("Highlight Hover",  UI::Theme::HighlightHoverPtr());
        ColorBar("Highlight Active", UI::Theme::HighlightActivePtr());

        ImGui::Spacing();
        ImGui::SeparatorText("Panel Border");
        ImGui::TextDisabled("The window's own frame -- the chamfered border and title-bar square.");
        ImGui::Spacing();

        ColorBar("Panel Border", UI::Theme::PanelBorderPtr());

        ImGui::Spacing();
        ImGui::SeparatorText("All UI Colors");
        ImGui::TextDisabled("Every ImGui style color used across the modloader and plugin panels.");
        ImGui::Spacing();

        ImGuiStyle& style = ImGui::GetStyle();
        ImGui::BeginChild("##theme_colors", ImVec2(0, 360), true);
        for (int i = 0; i < ImGuiCol_COUNT; ++i)
        {
            const char* name = ImGui::GetStyleColorName(i);
            if (!name) continue;
            char id[64];
            snprintf(id, sizeof(id), "##col_%d", i);
            ColorBar(id, &style.Colors[i], 220.0f);
            ImGui::SameLine();
            ImGui::TextUnformatted(name);
        }
        ImGui::EndChild();

        ImGui::Spacing();
        ImGui::TextDisabled("Edits above apply immediately but are not saved to disk until "
                            "you use Save/Save As under Theme, at the top of this tab.");
    }

    // One card of the Browse list: an index entry, an installed plugin, or both.
    struct BrowseCard
    {
        const ModIndex::Entry*              entry  = nullptr; // null: not in the mod index
        const PluginManager::ManagedPlugin* plugin = nullptr; // null: no files of it here
        PluginManage::CardFacts             facts;
        bool                                showFileName = false; // another card has this name
    };

    // What a row needs besides its own card to offer Install.
    struct BrowseList
    {
        const std::vector<ModIndex::Entry>&   entries;
        const PluginManager::ManageSnapshot&  managed;
        bool                                  signedList;
    };

    static std::string BrowseName(const BrowseCard& card)
    {
        if (card.plugin && !card.plugin->name.empty())
            return card.plugin->name;
        return card.entry ? card.entry->name : card.plugin->fileName;
    }

    // Every plugin the loader knows and every entry in the index: first the
    // installed ones the index does not list, then the index in its own order.
    static std::vector<BrowseCard> BuildBrowseCards(const std::vector<ModIndex::Entry>& entries,
                                                    const PluginManager::ManageSnapshot& managed)
    {
        std::vector<const PluginManager::ManagedPlugin*> known;
        for (const PluginManager::ManagedPlugin& p : managed.plugins)
        {
            const PluginManage::CardFacts& f = p.facts;
            const bool failed = p.lastResult != PluginManager::ManageResult::None &&
                                p.lastResult != PluginManager::ManageResult::Done;
            if (f.inPlugins || f.running || f.hasBackup || f.working || failed)
                known.push_back(&p);
        }

        std::vector<BrowseCard> cards;
        for (const PluginManager::ManagedPlugin* p : known)
        {
            bool listed = false;
            for (const ModIndex::Entry& e : entries)
                listed = listed || PluginManager::ListingMatches(e, *p);
            if (!listed)
                cards.push_back({ nullptr, p, p->facts });
        }

        std::vector<bool> placed(known.size(), false);
        for (const ModIndex::Entry& e : entries)
        {
            const bool preload = ModIndex::IsInstalled(e, managed.preloadNames);
            bool any = false;
            for (size_t i = 0; i < known.size(); ++i)
            {
                if (placed[i] || !PluginManager::ListingMatches(e, *known[i]))
                    continue;
                placed[i] = true;
                any = true;
                cards.push_back({ &e, known[i], known[i]->facts });
                cards.back().facts.asPreload = preload;
            }
            if (!any)
            {
                cards.push_back({ &e, nullptr, {} });
                cards.back().facts.asPreload = preload;
            }
        }

        for (BrowseCard& card : cards)
        {
            if (!card.plugin)
                continue;
            const std::string name = BrowseName(card);
            for (const BrowseCard& other : cards)
                if (&other != &card && other.plugin && BrowseName(other) == name)
                    card.showFileName = true;
        }
        return cards;
    }

    // Whether a card passes the search box. A card with both an entry and a
    // plugin matches on either one's name.
    static bool BrowseCardMatches(const BrowseCard& card, const std::vector<std::string>& words)
    {
        if (words.empty())
            return true;
        const ModIndex::Entry* e = card.entry;
        if (e && ModIndex::MatchesSearch(words, *e))
            return true;
        const std::string& author = e ? e->author : card.plugin->author;
        return ModIndex::MatchesSearch(words, BrowseName(card), author, e ? e->summary : std::string());
    }

    // The installed, enabled plugins whose index entry says they need this one.
    static std::vector<std::string> BrowseNeededBy(const BrowseCard& target, const std::vector<BrowseCard>& cards)
    {
        const std::string id = target.entry ? target.entry->id : BrowseName(target);
        std::vector<std::string> names;
        for (const BrowseCard& card : cards)
        {
            if (&card == &target || !card.entry || !card.plugin ||
                !card.facts.inPlugins || card.facts.listedDisabled)
                continue;
            for (const std::string& required : card.entry->requiredIds)
                if (ModIndex::detail::EqualsNoCase(required, id))
                {
                    names.push_back(BrowseName(card));
                    break;
                }
        }
        return names;
    }

    static const char* const kVortexLine =
        "Vortex installed this mod. Uninstall it in Vortex, or it may come back. You can still disable it here.";

    // What to say about the last thing asked for this file; empty when the
    // card's own state already says it.
    static std::string BrowseResultText(const PluginManager::ManagedPlugin& p, const std::string& name)
    {
        using Op     = PluginManager::ManageOp;
        using Result = PluginManager::ManageResult;
        if (p.lastOp == Op::Install)
        {
            if (p.lastResult == Result::None || p.lastResult == Result::Done)
                return {};
            if (p.lastResult == Result::AfterRestart)
                return "Installed. It will be on after you restart the game.";
            return p.message;
        }
        const std::string verb = p.lastOp == Op::Disable   ? "disable"
                               : p.lastOp == Op::Enable    ? "enable"
                               : p.lastOp == Op::Uninstall ? "uninstall"
                                                           : "restore";
        switch (p.lastResult)
        {
        case Result::None:
        case Result::Done:
            return {};
        case Result::AfterRestart:
            if (p.lastOp == Op::Disable)
                return name + (p.shutDown ? " is shut down but still in memory." : " can't stop right now.") +
                       " It will be off after you restart the game.";
            if (p.lastOp == Op::Uninstall)
                return "Moved. " + name + (p.shutDown ? " is shut down but stays in memory"
                                                      : " keeps running") +
                       " until you restart the game.";
            return "It will be on after you restart the game.";
        case Result::NotReady:
            return "Plugins are still starting. Try again in a moment.";
        case Result::Vortex:
            return kVortexLine;
        case Result::AlreadyInstalled:
            return p.message; // names the other file, when the loader knows it
        case Result::SaveFailed:
            return "Couldn't save the change. Nothing was changed.";
        case Result::MoveFailed:
            if (p.lastOp == Op::Uninstall)
                return "Couldn't uninstall " + name +
                       ". Nothing was changed. Restart the game and try again, or delete it by hand.";
            return "Couldn't " + verb + " " + name + ". Nothing was changed.";
        case Result::RollbackFailed:
            return std::string(p.lastOp == Op::Restore ? "Restore" : "Uninstall") +
                   " only partly worked. Check ModLoader\\Plugins and ModLoader\\Removed.";
        case Result::Failed:
            break;
        }
        return "Couldn't " + verb + " " + name + (p.message.empty() ? ". See ModLoader.log." : ".");
    }

    static void DrawBrowseState(const PluginManage::Card& state, const BrowseCard& card)
    {
        using State = PluginManage::CardState;
        const ImVec4 green(0.4f, 1.0f, 0.4f, 1.0f);
        const ImVec4 orange(1.0f, 0.5f, 0.1f, 1.0f);
        switch (state.state)
        {
        case State::NotInstalled:
        case State::Working:
            return;
        case State::Running:
            if (card.plugin && !card.plugin->version.empty())
                ImGui::TextColored(green, "Installed v%s", card.plugin->version.c_str());
            else
                ImGui::TextColored(green, "Installed");
            break;
        case State::Preload:            ImGui::TextColored(green, "Installed");               break;
        case State::NotRunning:         ImGui::TextColored(orange, "Installed, not running"); break;
        case State::Disabled:           ImGui::TextDisabled("Disabled");                      break;
        case State::DisablePending:     ImGui::TextColored(orange, "Off after restart");      break;
        case State::EnablePending:      ImGui::TextColored(orange, "On after restart");       break;
        case State::Uninstalled:        ImGui::TextDisabled("Uninstalled");                   break;
        case State::UninstalledRunning: ImGui::TextColored(orange, "Gone after you restart"); break;
        }
        ImGui::SameLine();
    }

    static void AskBrowseConfirm(PluginManager::ManageOp op, const BrowseCard& card,
                                 std::vector<std::string> neededBy)
    {
        s_confirm.active       = true;
        s_confirm.pendingOpen  = true; // OpenPopup deferred: called from inside the table
        s_confirm.op           = op;
        s_confirm.fileName     = card.plugin->fileName;
        s_confirm.name         = BrowseName(card);
        s_confirm.neededBy     = std::move(neededBy);
        s_confirm.vortexUnsure = card.plugin->vortexUnsure;
    }

    // The buttons PluginManage::DeriveCard allows for this card's state. Each
    // is followed by SameLine, so the page buttons share the line.
    static void DrawBrowseManageButtons(const PluginManage::Card& state, const BrowseCard& card,
                                        const std::vector<BrowseCard>& cards)
    {
        using Op = PluginManager::ManageOp;
        if (state.state == PluginManage::CardState::Working)
        {
            ImGui::BeginDisabled();
            ImGui::Button(card.plugin && card.plugin->lastOp == Op::Install ? "Installing..." : "...");
            ImGui::EndDisabled();
            ImGui::SameLine();
            return;
        }
        if (!card.plugin)
            return;

        if (state.buttons & PluginManage::kEnable)
        {
            if (ImGui::Button("Enable"))
                PluginManager::RequestPluginChange(Op::Enable, card.plugin->fileName);
            ImGui::SameLine();
        }
        if (state.buttons & PluginManage::kDisable)
        {
            ImGui::BeginDisabled(state.disableGreyed);
            if (ImGui::Button("Disable"))
            {
                std::vector<std::string> neededBy = BrowseNeededBy(card, cards);
                if (neededBy.empty())
                    PluginManager::RequestPluginChange(Op::Disable, card.plugin->fileName);
                else
                    AskBrowseConfirm(Op::Disable, card, std::move(neededBy));
            }
            ImGui::EndDisabled();
            if (state.disableGreyed && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("A mod with a comma or two dots in a row in its file name can't be disabled.");
            ImGui::SameLine();
        }
        if (state.buttons & PluginManage::kUninstall)
        {
            if (ImGui::Button("Uninstall"))
                AskBrowseConfirm(Op::Uninstall, card, BrowseNeededBy(card, cards));
            ImGui::SameLine();
        }
        if (state.buttons & PluginManage::kRestore)
        {
            if (ImGui::Button("Restore"))
                PluginManager::RequestPluginChange(Op::Restore, card.plugin->fileName);
            ImGui::SameLine();
        }
    }

    // The Install button, for a listed mod with a download that is not installed
    // (or was uninstalled). Greyed, with the reason on hover and below, while
    // InstallBlockedReason says no, and returns that reason. Followed by SameLine,
    // like the buttons above.
    static std::string DrawBrowseInstall(const PluginManage::Card& state, const BrowseCard& card,
                                  const BrowseList& list)
    {
        const ModIndex::Entry* e = card.entry;
        if (!e || !ModIndex::detail::IsInstallDllName(e->install.dllFile))
            return {};
        if (state.state != PluginManage::CardState::NotInstalled &&
            state.state != PluginManage::CardState::Uninstalled)
            return {};

        const std::string why = PluginManager::InstallBlockedReason(*e, list.entries, list.managed);
        ImGui::BeginDisabled(!why.empty());
        if (ImGui::Button("Install"))
            PluginManager::RequestPluginInstall(*e, list.entries, list.signedList);
        ImGui::EndDisabled();
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", why.c_str());
        ImGui::SameLine();
        return why;
    }

    // One card: the name with its version and author, the summary, then one line
    // with the state, the ModLoader version the entry was last tried on and the
    // buttons, then anything the player has to be told.
    static void DrawBrowseRow(const BrowseCard& card, const std::vector<BrowseCard>& cards,
                              const BrowseList& list)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);

        const ModIndex::Entry* e = card.entry;
        const std::string name = BrowseName(card);
        const std::string& version = e ? e->version : card.plugin->version;
        const std::string& author  = e ? e->author : card.plugin->author;

        ImGui::TextUnformatted(e ? e->name.c_str() : name.c_str());
        if (!version.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", version.c_str());
        }
        if (!author.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("by %s", author.c_str());
        }
        if (card.showFileName)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", card.plugin->fileName.c_str());
        }
        if (e && e->serverOnly)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(Server)");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Runs on a dedicated server");
        }
        if (e && !e->summary.empty())
            ImGui::TextWrapped("%s", e->summary.c_str());

        const PluginManage::Card state = PluginManage::DeriveCard(card.facts);
        ImGui::AlignTextToFramePadding();
        DrawBrowseState(state, card);
        if (e && e->interfaceVersionMin > PLUGIN_INTERFACE_VERSION_MAX)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.1f, 1.0f), "Needs a newer ModLoader");
            ImGui::SameLine();
        }
        else if (e && !e->testedLoader.empty())
        {
            ImGui::TextDisabled("Tested on %s", e->testedLoader.c_str());
            ImGui::SameLine();
        }
        DrawBrowseManageButtons(state, card, cards);
        const std::string notInstallable = DrawBrowseInstall(state, card, list);
        if (e)
        {
            if (ImGui::Button("Open page"))
                OpenPage::Open(e->pageUrl);
            if (!e->readmeUrl.empty())
            {
                ImGui::SameLine();
                if (ImGui::Button("README"))
                    UI::ReadmeView::Open(*e);
            }
        }
        else
            ImGui::NewLine(); // ends the line the state or last button left open

        // While another install runs every Install is greyed for that one reason:
        // the hover says it, the cards do not repeat it.
        if (!notInstallable.empty() && !list.managed.installing)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", notInstallable.c_str());
            ImGui::PopStyleColor();
        }
        if (state.uninstallInVortex)
            ImGui::TextWrapped("%s", kVortexLine);
        if (card.plugin && state.state != PluginManage::CardState::Working &&
            !(state.uninstallInVortex && card.plugin->lastResult == PluginManager::ManageResult::Vortex))
        {
            const std::string said = BrowseResultText(*card.plugin, name);
            if (!said.empty())
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.5f, 0.1f, 1.0f));
                ImGui::TextWrapped("%s", said.c_str());
                ImGui::PopStyleColor();
                // The reason, where the line above does not already give it. For
                // the other results the loader's message says the same thing.
                const bool hasReason = card.plugin->lastResult == PluginManager::ManageResult::AfterRestart ||
                                       card.plugin->lastResult == PluginManager::ManageResult::Failed;
                if (hasReason && !card.plugin->message.empty() && said.find(card.plugin->message) == std::string::npos)
                    ImGui::TextWrapped("%s", card.plugin->message.c_str());
            }
        }
    }

    static void RenderBrowseConfirm()
    {
        if (!s_confirm.active)
            return;

        // OpenPopup must be called at the same ID-stack level as BeginPopupModal.
        if (s_confirm.pendingOpen)
        {
            ImGui::OpenPopup("##browse_confirm");
            s_confirm.pendingOpen = false;
        }

        const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(440, 0), ImGuiCond_Always);

        if (!ImGui::BeginPopupModal("##browse_confirm", nullptr,
                                    ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar))
        {
            s_confirm.active = false;
            return;
        }

        const bool uninstall = s_confirm.op == PluginManager::ManageOp::Uninstall;
        const char* name = s_confirm.name.c_str();
        ImGui::TextWrapped("%s %s?", uninstall ? "Uninstall" : "Disable", name);
        ImGui::Spacing();
        for (const std::string& other : s_confirm.neededBy)
            ImGui::TextWrapped("%s needs %s. Without it, %s may not work right.",
                               other.c_str(), name, other.c_str());
        if (uninstall)
        {
            ImGui::TextWrapped("This moves the mod's files to ModLoader\\Removed. Your settings and save data stay. "
                               "You can restore it here.");
            if (s_confirm.vortexUnsure)
                ImGui::TextWrapped("If you use Vortex, uninstall it there instead, or it may come back.");
        }
        ImGui::Spacing();

        const char* go = !uninstall ? "Disable anyway"
                       : s_confirm.neededBy.empty() ? "Uninstall" : "Uninstall anyway";
        bool close = false;
        if (ImGui::Button(go))
        {
            PluginManager::RequestPluginChange(s_confirm.op, s_confirm.fileName);
            close = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            close = true;
        if (close)
        {
            s_confirm.active = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // The mod index (auto_update/mod_index_fetcher.h) and the installed plugins.
    // The index is downloaded once on a worker thread and the plugin snapshot is
    // a copy of what the loader holds in memory: this only reads the two.
    static void RenderBrowseTab()
    {
        if (UI::ReadmeView::IsOpen())
        {
            UI::ReadmeView::Draw();
            return;
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Browse");
        ImGui::TextDisabled("Install a plugin from the list, or open its page. Manage the ones you have here.");
        ImGui::Spacing();

        // Search: every word has to match, in any order (ModIndex::MatchesSearch).
        // The words are split again only when the text changes.
        static char s_search[64] = "";
        static std::string s_searchText;
        static std::vector<std::string> s_searchWords;
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##browse_search", "Search by name, author or description", s_search, sizeof(s_search));
        if (s_searchText != s_search)
        {
            s_searchText = s_search;
            s_searchWords = ModIndex::SearchTokens(s_searchText);
        }
        ImGui::Spacing();

        ModIndex::Fetcher& index = ModIndex::Instance();
        const std::shared_ptr<const ModIndex::Snapshot> snap = index.Get();

        // The installed plugins are listed below whatever the index is doing.
        static const std::vector<ModIndex::Entry> noEntries;
        const std::vector<ModIndex::Entry>* entries = &noEntries;
        switch (snap->state)
        {
        case ModIndex::State::Idle:
            index.RequestFirstLoad();
            ImGui::TextDisabled("Loading...");
            break;
        case ModIndex::State::Loading:
            ImGui::TextDisabled("Loading...");
            break;
        case ModIndex::State::Failed:
            ImGui::TextUnformatted(snap->error.c_str());
            if (ImGui::Button("Retry"))
                index.Retry();
            break;
        case ModIndex::State::Ready:
            entries = &snap->entries;
            if (snap->entries.empty())
            {
                ImGui::TextUnformatted("The mod list is empty right now.");
                if (ImGui::Button("Retry"))
                    index.Retry();
            }
            if (!snap->signatureVerified && !snap->entries.empty())
                ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.1f, 1.0f), "This list isn't signed. It comes from the address you set yourself. Nothing can be installed from it.");
            if (snap->skipped > 0)
                ImGui::TextDisabled("%d entries in the list were left out because they could not be read.", snap->skipped);
            if (snap->truncated)
                ImGui::TextDisabled("The list is long, so not every plugin is shown.");
            break;
        }

        const PluginManager::ManageSnapshot managed = PluginManager::GetManageSnapshot();
        const std::vector<BrowseCard> cards = BuildBrowseCards(*entries, managed);
        const BrowseList list{ *entries, managed, snap->signatureVerified };

        std::vector<size_t> shown;
        for (size_t i = 0; i < cards.size(); ++i)
            if (BrowseCardMatches(cards[i], s_searchWords))
                shown.push_back(i);
        if (!cards.empty() && shown.empty())
            ImGui::TextDisabled("No mods match.");

        ImGuiTableFlags tableFlags =
            ImGuiTableFlags_Borders |
            ImGuiTableFlags_RowBg |
            ImGuiTableFlags_ScrollY |
            ImGuiTableFlags_Resizable |
            ImGuiTableFlags_SizingStretchProp;

        if (!shown.empty() && ImGui::BeginTable("##browse", 1, tableFlags))
        {
            ImGui::TableSetupColumn("Plugin", ImGuiTableColumnFlags_WidthStretch);

            for (const size_t i : shown)
            {
                ImGui::PushID(cards[i].plugin ? cards[i].plugin->fileName.c_str() : cards[i].entry->id.c_str());
                DrawBrowseRow(cards[i], cards, list);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        RenderBrowseConfirm();
    }

    static void RenderAboutTab()
    {
        ImGui::Spacing();
        ImGui::TextUnformatted("StarRupture ModLoader By AlienX");
        ImGui::Spacing();
        ImGui::TextUnformatted("  Thanks for using my ModLoader!");
        ImGui::Spacing();
        ImGui::TextDisabled("Build: " MODLOADER_BUILD_TAG);
        if (UnknownBuild::Active())
            ImGui::TextDisabled("Unknown build: CL-%u, on checked values from CL-%u",
                                UnknownBuild::RunningCL(), UnknownBuild::NewestCL());

        char imguiVer[64];
        snprintf(imguiVer, sizeof(imguiVer), "Dear ImGui %s", ImGui::GetVersion());
        ImGui::TextDisabled("%s", imguiVer);

        ImGui::Spacing();
        ImGui::SeparatorText("Loaded Plugins");

        static const PluginInfo* infos[64];
        int count = PluginManager::GetLoadedPluginInfos(infos, 64);
        for (int i = 0; i < count; ++i)
        {
            const PluginInfo* info = infos[i];
            char line[256];
            snprintf(line, sizeof(line), "%s v%s by %s",
                info->name    ? info->name    : "?",
                info->version ? info->version : "?",
                info->author  ? info->author  : "?");
            ImGui::TextUnformatted(line);
            if (info->description && info->description[0])
            {
                ImGui::TextDisabled("  %s", info->description);
            }
        }
        if (count == 0)
            ImGui::TextDisabled("(none)");
    }

    // -----------------------------------------------------------------------
    // Public API
    // -----------------------------------------------------------------------

    void Toggle()
    {
        s_isOpen = !s_isOpen;

        // Seed the edge-detector with whatever Escape is doing right now, so
        // opening the window on a keypress that happens to leave Escape held
        // (or opening it programmatically while the player is mid-press for
        // some unrelated reason) doesn't read as a fresh Escape next frame
        // and instantly close the window it just opened.
        if (s_isOpen)
            s_escapeWasDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    }

    bool IsOpen()
    {
        return s_isOpen;
    }

    // Called by plugin_manager after each plugin's PluginInit completes so that
    // blocking state is active from the very first key event, not deferred until
    // the user opens the config panel for that plugin.
    void LoadBlockingStateForPlugin(const IPluginSelf* self, HMODULE module)
    {
        if (!self || !self->name || !*self->name) return;

        ConfigEdit::Load(self->name, ModLoaderLogger::GetPluginSchema(self, module));
    }

    void Render(IModLoaderImGui* imgui)
    {
        // Before the early return below: a README page ends here when it was not
        // drawn last frame (another tab, the window closed or collapsed).
        UI::ReadmeView::BeginFrame();

        if (!s_isOpen)
            return;

        // Deferred by a frame (see the Escape check below): closing here, not
        // inside the same keypress that requested it, means input capture --
        // already decided for this frame before Render runs -- can't flip out
        // from under Escape's own WM_KEYUP. Checked before Begin so closing
        // just means skipping Begin/End entirely, same as the window never
        // having opened this frame.
        if (s_closeRequested)
        {
            s_closeRequested = false;
            Toggle(); // s_isOpen is true here (guarded above), so this closes it -- same path the open/close keybind uses
            return;
        }

        // The tabs read plugin info and config schemas, which live in plugin
        // DLLs, so no DLL is freed while this draws.
        const PluginCallGate::Scope gate;   // before plugin info or a schema is read

        ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowSize(ImVec2(860, 640), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(
            ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
            ImGuiCond_FirstUseEver,
            ImVec2(0.5f, 0.5f));

        // NoScrollbar on the outer window -- the title bar (drawn by
        // BeginChamferedWindow) must stay fixed, so scrolling happens only
        // inside the nav column and tab content children below, each
        // independently, rather than the whole window scrolling as one unit.
        if (!UI::Theme::BeginChamferedWindow("Mod Loader##main", "MOD LOADER", &s_isOpen,
                                              "BUILD " MODLOADER_BUILD_TAG, ImGuiWindowFlags_NoScrollbar,
                                              true, TitleBarExtras))
            return;

        HandleTabHotkeys();

        // Snapshot before the tabs render below: RenderConfigTab -> Render-
        // RebindModal can cancel an in-progress capture this same frame, which
        // flips s_rebind.active to false partway through. Reading the live
        // value in the Escape check further down would let the very press
        // that just cancelled a capture also close the window -- this keeps
        // that check looking at whether a capture was active when the frame
        // started, not whether one is still active by the time it finishes.
        const bool wasCapturingThisFrame = s_rebind.active || s_confirm.active;

        static const char* s_tabIcons[kTabCount] =
        {
            UI::Theme::Icons::Plugins,
            UI::Theme::Icons::Config,
            UI::Theme::Icons::Browse,
            UI::Theme::Icons::Settings,
            UI::Theme::Icons::Logging,
            UI::Theme::Icons::Theme,
            UI::Theme::Icons::About,
        };

        // Drawn under the icon -- one short word each so they fit the nav
        // column at the default font scale. The sentence explaining what the
        // tab actually does lives in the tooltip below.
        static const char* s_tabLabels[kTabCount] =
        {
            "Plugins",
            "Config",
            "Browse",
            "Settings",
            "Logging",
            "Theme",
            "About",
        };
        static const char* s_tabTooltips[kTabCount] =
        {
            "Plugins (1) -- load, unload and reload installed plugins",
            "Plugin Config (2) -- edit each plugin's own settings and keybinds",
            "Browse -- plugins that work with the ModLoader, and where to get them",
            "Settings (3) -- HUD overlays, auto-update and diagnostics",
            "Logging (4) -- log levels for the loader, the game and each plugin",
            "Theme (5) -- font, text size and every UI color",
            "About -- build tag and the plugins currently loaded",
        };

        const float navSize  = 64.0f;
        // IconTabBar widens a cell past navSize to fit its own label in
        // full once the UI text size makes it wider than that -- ask it for
        // the width it's about to use so this column isn't narrower than
        // what it's about to draw (that just moves the clip from IconTabBar's
        // own cell onto this BeginChild's edge instead of fixing it).
        const float navWidth = UI::Theme::IconTabBarWidth(s_tabLabels, kTabCount, navSize) + 8.0f;
        ImVec2 avail    = ImGui::GetContentRegionAvail();
        ImVec2 navStart = ImGui::GetCursorScreenPos();

        ImGui::BeginChild("##nav_col", ImVec2(navWidth, avail.y), false);
        s_activeTab = UI::Theme::IconTabBar(s_tabIcons, kTabCount, s_activeTab, navSize,
                                            /*vertical=*/true, s_tabLabels, s_tabTooltips);
        ImGui::EndChild();

        // Vertical divider between the icon column and the tab content,
        // spanning the height shared by both child regions.
        float sepX = navStart.x + navWidth;
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(sepX, navStart.y),
            ImVec2(sepX, navStart.y + avail.y),
            ImGui::GetColorU32(ImGuiCol_Separator));

        ImGui::SetCursorScreenPos(ImVec2(sepX + 16.0f, navStart.y));
        ImGui::BeginChild("##tab_content", ImVec2(0, avail.y), false);
        switch (s_activeTab)
        {
        case kTabPlugins:  RenderPluginsTab();        break;
        case kTabConfig:   RenderConfigTab(imgui);    break;
        case kTabSettings: RenderGlobalSettingsTab(); break;
        case kTabLogging:  UI::LoggingTab::Render();  break;
        case kTabTheme:    RenderThemeTab();          break;
        case kTabBrowse:   RenderBrowseTab();         break;
        case kTabAbout:    RenderAboutTab();          break;
        default: break;
        }
        if (s_activeTab != kTabBrowse)
            s_confirm.active = false;
        ImGui::EndChild();

        // Escape closes the window whenever it's open -- deliberately not
        // gated on ImGui focus. With several loader/plugin windows open at
        // once (e.g. two plugin panels together), the one that should close
        // is often not the currently-focused one, and a focus gate here just
        // means Escape does nothing. The only thing that still holds it back
        // is the rebind picker: if it was capturing when this frame started
        // (wasCapturingThisFrame above), Escape already meant "cancel the
        // capture" there, and that same press must not also close the
        // window. The close itself is deferred to next frame; see the top
        // of Render().
        //
        // Also edge-triggered, not level-triggered: GetAsyncKeyState reports
        // Escape held down for every frame of one physical press, not just
        // the first. s_escapeWasDown is updated every frame the window
        // renders, even while the picker is active, so the same press that
        // just cancelled a capture reads as still-held (not a fresh press)
        // on every later frame too, instead of closing the window the first
        // moment s_rebind.active catches up to false.
        const bool escapeDownNow = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        const bool escapePressed = escapeDownNow && !s_escapeWasDown;
        s_escapeWasDown = escapeDownNow;

        if (escapePressed && !wasCapturingThisFrame)
        {
            s_closeRequested = true;
        }

        UI::Theme::EndChamferedWindow();
    }
}

#endif // MODLOADER_CLIENT_BUILD
