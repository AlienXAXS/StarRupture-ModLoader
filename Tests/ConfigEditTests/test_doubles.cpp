// Stand-ins for the loader pieces ConfigEdit and the callback registry sit on,
// so the tests run as a plain console program with no game and no plugin DLLs.
//
// The code under test is compiled from the loader source as it is:
//   config/config_admin.cpp, config/config_edit.cpp, config/config_manager.cpp,
//   config/config_value_check.cpp, config/config_notify.cpp,
//   UI/plugin_panel_registry.cpp
// Only what those reach outward to is replaced here.
#include "test_doubles.h"

#include "plugins/plugin_manager.h"
#include "hooks/input/keybind_registry.h"
#include "logging/logger.h"
#include "theme.h"

#include <cstring>
#include "hooks/hook_broker.h"

// The tests run on one thread, which stands for the game thread.
namespace GameThreadDispatch { bool IsGameThread() { return true; } }

namespace TestDoubles
{
    std::vector<BlockingCall> blockingCalls;
    std::vector<RebindCall>   rebindCalls;
    std::vector<ReloadQuery>  reloadQueries;
    bool                      needsReloadAnswer = false;
    bool                      hasPendingAnswer = true;

    static const IPluginSelf* s_selves[2] = {};

    void ResetRecordedCalls()
    {
        blockingCalls.clear();
        rebindCalls.clear();
        reloadQueries.clear();
        needsReloadAnswer = false;
        hasPendingAnswer = true;
    }

    void SetPluginSelves(const IPluginSelf* a, const IPluginSelf* b)
    {
        s_selves[0] = a;
        s_selves[1] = b;
    }
}

// config_manager.cpp logs through these; the tests do not need the output.
namespace ModLoaderLogger
{
    void LogDebug(const wchar_t*, ...) {}
    void LogInfo(const wchar_t*, ...) {}
    void LogWarn(const wchar_t*, ...) {}
    void LogError(const wchar_t*, ...) {}
}

namespace Hooks::Input
{
    void SetComboBlocking(const char* owner, const char* comboStr, bool blocking)
    {
        TestDoubles::blockingCalls.push_back({ owner, comboStr, blocking });
    }

    static std::string Joined(const std::vector<KeybindSetting>& settings)
    {
        std::string out;
        for (const KeybindSetting& s : settings)
            out += s.id + "=" + s.value + ";";
        return out;
    }

    void UpdateKeybindByName(const char* pluginName, const char* settingId,
                             const char* oldCombo, const char* newCombo,
                             const std::vector<KeybindSetting>& otherSettings)
    {
        TestDoubles::rebindCalls.push_back({ pluginName, settingId, oldCombo, newCombo, Joined(otherSettings) });
    }

    bool HasKeybindPending(const char*) { return TestDoubles::hasPendingAnswer; }

    bool KeybindNeedsReload(const char* pluginName, const char* settingId, bool blank,
                            const std::vector<KeybindSetting>& otherSettings)
    {
        TestDoubles::reloadQueries.push_back({ pluginName, settingId, blank, Joined(otherSettings) });
        return TestDoubles::needsReloadAnswer;
    }
}

// FireConfigChanged resolves the changed plugin to its self pointer through here.
namespace PluginManager
{
    const IPluginSelf* GetSelfForPlugin(const char* pluginName)
    {
        for (const IPluginSelf* s : TestDoubles::s_selves)
            if (s && pluginName && _stricmp(s->name, pluginName) == 0)
                return s;
        return nullptr;
    }

    // RegisterPanel asks which interface the owning plugin declared; no test registers one.
    int GetInterfaceVersionForModule(HMODULE)
    {
        return 0;
    }
}

// plugin_panel_registry.cpp draws panel windows through these; nothing here
// renders.
namespace UI::Theme
{
    bool BeginChamferedWindow(const char*, const char*, bool*, const char*, ImGuiWindowFlags, bool, void (*)())
    {
        return false;
    }

    void EndChamferedWindow() {}
}

namespace Hooks::Broker { size_t RetireModule(HMODULE, size_t) { return 0; } }
