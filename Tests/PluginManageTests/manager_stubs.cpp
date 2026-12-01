// What plugin_manager.cpp and auto_updater.cpp reach for outside the files under
// test. This holds the move hook, the two folder paths (beside the running exe,
// as beside the game's) and the game thread. The logging, UI, version map and
// registry sinks go below as the linker names them; all of them do nothing.
#include "core/startup_utils.h"
#include "utils/game_thread_dispatch.h"
#include "logging/log.h"
#include "logging/logger.h"
#include "logging/logger_interface.h"
#include "config/config_admin.h"
#include "config/config_manager.h"
#include "memory_scanner/hook_scanner_interface.h"
#include "memory_scanner/version_map.h"
#include "memory_scanner/version_feed.h"
#include "network_channel/network_channel.h"
#include "hooks/hooks_interface.h"
#include "hooks/hook_broker.h"
#include "hooks/game/game_menu/game_menu_registry.h"
#include "hooks/input/keybind_registry.h"
#include "hooks/input/mouse_wheel_registry.h"
#include "core/ui_state.h"
#include "console/plugin_console.h"
#include "plugins/pak_registry.h"
#include "plugins/plugin_catalog.h"
#include "plugins/plugin_hook_report.h"
#include "preload/preload_manager.h"
#include "auto_update/feed_fetch.h"
#include "auto_update/http_get.h"
#include "auto_update/mod_index_fetcher.h"
#include "auto_update/mod_index_signed.h"
#include "UI/splash_window.h"
#include "UI/modloader_window.h"
#include "UI/plugin_panel_registry.h"
#include "UI/plugin_widget_registry.h"
#include "UI/image_library.h"
#include "UI/global_settings.h"
#include "UI/toast.h"
#include "UI/update_notice_window.h"
#include "manager_tests.h"
#include <map>

#undef MoveFileExW


namespace
{
	int g_moves = 0;
	int g_failFirst = 0;
	int g_failSecond = 0;
	const void* g_cutQuery = nullptr;
	ConfigAdmin::Source* g_settingsSource = nullptr;
	struct Declared
	{
		std::string name;
		HMODULE module; // null: for whichever plugin has the name
		const ConfigSchema* schema;
	};
	std::vector<Declared> g_schemas;
	std::map<const char*, std::string> g_listed; // by the address of self->name
	bool g_refuseScans = false;
	std::vector<std::string> g_callbackDrops;
	std::vector<std::string> g_nameDrops;

	bool IsFor(const Declared& declared, const IPluginSelf* self, HMODULE module)
	{
		return declared.name == self->name && (!declared.module || declared.module == module);
	}
}

ConfigAdmin::Source* RegisteredSettingsSource()
{
	return g_settingsSource;
}

void DeclareSchema(const char* plugin, const ConfigSchema* schema, HMODULE module)
{
	g_schemas.push_back({ plugin, module, schema });
}

namespace ConfigAdmin { void SetSource(Source* source) { g_settingsSource = source; } }

void RefuseHookScans()
{
	g_refuseScans = true;
}

int ListedAs(const std::string& name)
{
	return static_cast<int>(std::ranges::count_if(g_listed,
		[&name](const auto& listed) { return listed.second == name; }));
}

std::vector<std::string> TakeCallbackDrops()
{
	return std::exchange(g_callbackDrops, {});
}

std::vector<std::string> TakeNameDrops()
{
	return std::exchange(g_nameDrops, {});
}

const void* RegisteredCutQuery()
{
	return g_cutQuery;
}

void FailMoves(int first, int second)
{
	g_moves = 0;
	g_failFirst = first;
	g_failSecond = second;
}

BOOL TestMoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags)
{
	++g_moves;
	if (g_moves == g_failFirst || g_moves == g_failSecond)
	{
		SetLastError(ERROR_SHARING_VIOLATION);
		return FALSE;
	}
	return MoveFileExW(from, to, flags);
}

std::wstring GetExeDir()
{
	wchar_t exe[MAX_PATH]{};
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	const std::wstring path = exe;
	return path.substr(0, path.find_last_of(L'\\') + 1);
}

std::wstring GetModLoaderDirPath(const wchar_t* filename)
{
	return GetExeDir() + L"ModLoader\\" + filename;
}

// The game thread is the thread that asks.
namespace GameThreadDispatch
{
	void PostVoid(std::function<void()> work, HMODULE) { work(); }
	void ForgetModule(HMODULE) {}
}

namespace ModLoaderLogger
{
	void LogInfo(const wchar_t*, ...) {}
	void LogWarn(const wchar_t*, ...) {}
	void LogError(const wchar_t*, ...) {}
	void LogMessage(const wchar_t*, ...) {}
	IPluginConfig* GetPluginConfig() { return nullptr; }
	IPluginLogger* GetPluginLogger() { return nullptr; }
	IPluginHooks* GetPluginHooks()
	{
		static char table;   // handed over, never called through
		return reinterpret_cast<IPluginHooks*>(&table);
	}
	IPluginHookScanner* GetPluginHookScanner() { return nullptr; }
	unsigned SdkGlobalsCallsOnThisThread() { return 0; }
	void ForgetPluginCallbacks(HMODULE) {}
	void PluginDllLoaded(const IPluginSelf* self, HMODULE) { g_listed[self->name] = self->name; }
	void PluginDllGone(const IPluginSelf* self) { g_listed.erase(self->name); }
	void ForgetPluginSchema(const IPluginSelf* self, HMODULE module)
	{
		std::erase_if(g_schemas, [self, module](const Declared& declared) { return IsFor(declared, self, module); });
	}
	const ConfigSchema* GetPluginSchema(const IPluginSelf* self, HMODULE module)
	{
		// As in the config manager: what was declared for no module is not shown
		// to be anyone's, so it counts only while one listed plugin has the name.
		const bool shared = ListedAs(self->name) > 1;
		for (auto it = g_schemas.rbegin(); it != g_schemas.rend(); ++it)
		{
			if (IsFor(*it, self, module) && (it->module || !shared))
				return it->schema;
		}
		return nullptr;
	}
}

namespace Splash
{
	void SetSubStatus(const wchar_t*) {}
	void SetSubProgress(float) {}
	void ClearSubBar() {}
}

namespace UI
{
	namespace GlobalSettings
	{
		bool GetRestartCrashedPlugins() { return false; }
		void SetUpdateAvailable(bool) {}
	}
	namespace ModLoaderWindow { void LoadBlockingStateForPlugin(const IPluginSelf*, HMODULE) {} }
	namespace PluginPanelRegistry
	{
		bool ForgetModule(HMODULE, DWORD) { return true; }
		void SetCurrentRegistrationPlugin(const char*) {}
	}
	namespace PluginWidgetRegistry { bool ForgetModule(HMODULE, DWORD) { return true; } }
	namespace Toast { void Show(const std::string&, const std::string&) {} }
	namespace UpdateNoticeWindow
	{
		void AddUpdatedPlugin(const char*, const char*, const char*, const char*) {}
		void SetOnShown(std::function<void()>) {}
		void ShowVortexNotice() {}
	}
}

namespace VersionMap
{
	Exe RunningExe() { return {}; }
	PluginGameBuild ReadPluginGameBuild(const PluginInfo& info)
	{
		PluginGameBuild build{};
		build.mapFlags = info.mapFlags; // carries the load and unload settings
		return build;
	}
	std::string DescribePluginGameBuild(const PluginGameBuild&) { return {}; }
	std::string OffBuildRefusal(const Exe&, int, const PluginGameBuild&, bool) { return {}; }
	std::string LayoutRefusal(const Exe&, int, const PluginGameBuild&) { return {}; }
}

namespace PluginHookReport
{
	void BeginSession(const IPluginSelf*, const char*, const char*, bool, bool) {}
	void EndSession(const IPluginSelf*, bool* refusedOut) { if (refusedOut) *refusedOut = g_refuseScans; }
	void RecordSessionCrash(const IPluginSelf*, const char*) {}
	void ForgetFeatures(const IPluginSelf*) {}
	std::vector<FeatureInfo> Features() { return {}; }
}

namespace PreloadManager
{
	std::vector<Record> GetRecords() { return {}; }
	std::vector<std::string> FindNewDlls() { return {}; }
}

namespace GameMenu::Registry { void ForgetPlugin(const char* name) { g_nameDrops.push_back(std::string("menu ") + name); } }
namespace NetworkChannel { void PluginFeaturesDeclared() {} }
namespace Hooks::Broker { void SetCutQuery(CutQuery query) { g_cutQuery = reinterpret_cast<const void*>(query); } }
namespace Hooks::Input { void ForgetPluginBlocking(const char* name) { g_nameDrops.push_back(std::string("keys ") + name); } }
namespace Hooks::MouseWheel { void ForgetModule(HMODULE) {} }
namespace Hooks::Broker { size_t RetireModule(HMODULE, size_t) { return 0; } }
namespace ImageLibrary { void ForgetPlugin(const IPluginSelf*) {} }
namespace PakRegistry { void ForgetPlugin(const char* name) { g_nameDrops.push_back(std::string("pak ") + name); } }
namespace PluginConsole { void ForgetPlugin(const char* name) { g_nameDrops.push_back(std::string("console ") + name); } }
namespace PluginCatalog { int CopyAccessorText(char*, size_t) { return 0; } }
namespace UIState { void ForgetModule(HMODULE) {} }

// Nothing here reaches the network.
std::string FormatWinHttpError(unsigned long) { return {}; }
std::string HttpGet(const char*, const char*, const HttpGetOptions&) { return {}; }
std::string HttpGetUpdate(const std::string&, const std::string&, UpdateHosts::Owner, const char*) { return {}; }
namespace VersionFeed
{
	const std::vector<PublicKey>& CompiledKeys()
	{
		static const std::vector<PublicKey> none;
		return none;
	}
}
namespace FeedFetch
{
	Result RefreshCatalog(const Config&) { return {}; }
	void Stage3(const Config&) {}
}
namespace ModIndex
{
	FetchFn MakeFetch(Source) { return {}; }
	Fetcher::Fetcher(std::string, FetchFn, std::shared_ptr<const bool>) {}
	Fetcher::~Fetcher() {}
}

#include "config/config_notify.h"
namespace ConfigNotify
{
	void Forget(const IPluginSelf* self)
	{
		if (GetModuleHandleA((std::string(self->name) + ".dll").c_str()))
			g_callbackDrops.push_back(self->name);
	}
}
