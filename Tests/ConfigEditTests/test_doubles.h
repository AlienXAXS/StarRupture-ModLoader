#pragma once

#include "plugins/plugin_interface.h"
#include <string>
#include <vector>

// What the test doubles in test_doubles.cpp recorded, so a test can check the
// calls ConfigEdit made into the keybind registry.
namespace TestDoubles
{
    struct BlockingCall
    {
        std::string owner;
        std::string combo;
        bool        blocking;
    };

    // `others` is the plugin's other Keybind settings, as "id=value;" each.
    struct RebindCall
    {
        std::string plugin;
        std::string settingId;
        std::string oldCombo;
        std::string newCombo;
        std::string others;
    };

    struct ReloadQuery
    {
        std::string plugin;
        std::string settingId;
        bool        blank;
        std::string others;
    };

    extern std::vector<BlockingCall> blockingCalls;
    extern std::vector<RebindCall>   rebindCalls;
    extern std::vector<ReloadQuery>  reloadQueries;

    // What the HasKeybindPending stand-in answers.
    extern bool hasPendingAnswer;

    // What the KeybindNeedsReload stand-in answers.
    extern bool needsReloadAnswer;

    void ResetRecordedCalls();

    // The plugins PluginManager::GetSelfForPlugin resolves by name.
    void SetPluginSelves(const IPluginSelf* a, const IPluginSelf* b = nullptr);
}
