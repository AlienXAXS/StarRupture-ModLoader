// The plugin the manager steps load. Copies of this one DLL stand for several
// plugins: each takes its name from its file name, up to any '~' (so A~new.dll
// is a renamed copy of A), and one whose name starts with "Stuck" can only be
// unloaded by restarting. Read without running DllMain, as the loader reads a
// DLL it has not loaded, it says it is A. What happens to it is appended to
// events.log in the folder of the running exe.
#include "plugins/plugin_interface.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
	char g_name[MAX_PATH]{};
	wchar_t g_path[MAX_PATH]{};
	PluginInfo g_info{ "A", "1.0", "test", "test plugin", PLUGIN_INTERFACE_VERSION, PLUGIN_TARGET_CLIENT };

	void Note(const char* what)
	{
		wchar_t exe[MAX_PATH]{};
		GetModuleFileNameW(nullptr, exe, MAX_PATH);
		std::wstring log = exe;
		log = log.substr(0, log.find_last_of(L'\\') + 1) + L"events.log";
		FILE* file = nullptr;
		if (_wfopen_s(&file, log.c_str(), L"ab") == 0 && file)
		{
			fprintf(file, "%s %s\n", what, g_name);
			fclose(file);
		}
	}
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID)
{
	if (reason == DLL_PROCESS_ATTACH)
	{
		GetModuleFileNameW(module, g_path, MAX_PATH);
		const std::wstring path = g_path;
		std::wstring stem = path.substr(path.find_last_of(L'\\') + 1);
		stem = stem.substr(0, stem.find_last_of(L'.'));
		stem = stem.substr(0, stem.find(L'~'));
		WideCharToMultiByte(CP_UTF8, 0, stem.c_str(), -1, g_name, MAX_PATH, nullptr, nullptr);
		g_info.name = g_name;
		g_info.mapFlags = strncmp(g_name, "Stuck", 5) == 0 ? PluginUnloadSetting(PluginReload::RESTART) : 0;
		Note("attach");
	}
	else if (reason == DLL_PROCESS_DETACH)
		Note("detach");
	return TRUE;
}

extern "C" __declspec(dllexport) PluginInfo* GetPluginInfo()
{
	// Nothing is called here: without DllMain the imports are not resolved.
	return &g_info;
}

// Resolves nothing. The stand-in hook report decides whether the scan passes.
extern "C" __declspec(dllexport) void OnPluginLoadHooks(IPluginSelf*, IPluginHookScanner*) {}

// A~hostcrash faults here every time. A copy named ~relapse returns false from
// PluginInit and faults here the second time it is started.
extern "C" __declspec(dllexport) void PluginSetHostInfo(const PluginHostInfo*)
{
	static int starts = 0;
	++starts;
	if (wcsstr(g_path, L"~hostcrash") || (wcsstr(g_path, L"~relapse") && starts > 1))
		*static_cast<volatile int*>(nullptr) = 0;
}

extern "C" __declspec(dllexport) bool PluginInit(IPluginSelf*)
{
	Note("init");
	return !wcsstr(g_path, L"~relapse");
}

// Says whether its DLL was still at the path it was loaded from.
extern "C" __declspec(dllexport) void PluginShutdown()
{
	Note(GetFileAttributesW(g_path) == INVALID_FILE_ATTRIBUTES ? "shutdown-file-gone" : "shutdown-file-there");
}
