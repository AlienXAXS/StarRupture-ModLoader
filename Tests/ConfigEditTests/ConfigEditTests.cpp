// ConfigEdit tests. See Tests/README.md.
//
// A console program: no game, no plugin DLLs. The service under test, the
// config manager that feeds it and the callback registry are the loader's own
// source files; test_doubles.cpp replaces only what they call out to.
#include "test_doubles.h"

#include "config/config_admin.h"
#include "config/config_manager.h"
#include "config/config_edit.h"
#include "config/config_notify.h"
#include "UI/plugin_panel_registry.h"
#include "plugins/plugin_call_gate.h"

#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// ---------------------------------------------------------------------------
// Minimal harness
// ---------------------------------------------------------------------------

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failed;                                                          \
            printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                        \
    } while (0)

#define CHECK_STR(actual, expected)                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        const std::string a_ = (actual);                                         \
        const std::string e_ = (expected);                                       \
        if (a_ != e_) {                                                          \
            ++g_failed;                                                          \
            printf("    FAIL %s:%d: %s\n      got      \"%s\"\n      expected \"%s\"\n", \
                   __FILE__, __LINE__, #actual, a_.c_str(), e_.c_str());         \
        }                                                                        \
    } while (0)

static void RunTest(const char* name, void (*fn)())
{
    const int before = g_failed;
    printf("[ RUN  ] %s\n", name);
    fn();
    printf("[ %s ] %s\n", g_failed == before ? " OK " : "FAIL", name);
}

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------

static const ConfigEntry kEntries[] =
{
    { "Drone", "Speed", ConfigValueType::Float,   "10.0", "Top speed", 0.0f, 100.0f },
    { "Drone", "Name",  ConfigValueType::String,  "abc",  "A label",   0.0f, 0.0f   },
    { "Input", "Boost", ConfigValueType::Keybind, "F5",   "Boost key", 0.0f, 0.0f   },
};
static const ConfigSchema kSchema = { kEntries, 3 };

static IPluginSelf g_selfA = {};
static IPluginSelf g_selfB = {};

static const char* const kPluginA = "ConfigEditTestA";
static const char* const kPluginB = "ConfigEditTestB";

static std::vector<std::string> g_callsA; // "section.key=value" per OnConfigChanged
static std::vector<std::string> g_callsB;

static void OnChangedA(const char* section, const char* key, const char* value)
{
    g_callsA.push_back(std::string(section) + "." + key + "=" + value);
}

static void OnChangedB(const char* section, const char* key, const char* value)
{
    g_callsB.push_back(std::string(section) + "." + key + "=" + value);
}

// A handler that clamps by calling back into ConfigEdit, the case the mutex
// has to be released for.
static void OnChangedClamp(const char* section, const char* key, const char* value)
{
    g_callsA.push_back(std::string(section) + "." + key + "=" + value);
    if (strcmp(key, "Speed") == 0 && atof(value) > 50.0)
        ConfigEdit::SetLive(kPluginA, section, key, "50");
}

// The clamp a real plugin can write: it only has IPluginConfig, so it answers
// the notification with Write*, which updates the table through NoteWritten.
static void OnChangedClampViaWrite(const char* section, const char* key, const char* value)
{
    g_callsA.push_back(std::string(section) + "." + key + "=" + value);
    if (strcmp(key, "Speed") == 0 && atof(value) > 50.0)
        g_selfA.config->WriteString(&g_selfA, section, key, "50");
}

static std::wstring IniPath(const char* plugin)
{
    wchar_t path[MAX_PATH];
    ConfigEdit::GetIniPath(plugin, path, MAX_PATH);
    return path;
}

// What the file says right now, or "<absent>".
static std::string DiskValue(const char* plugin, const char* section, const char* key)
{
    wchar_t wsec[64], wkey[64], out[256];
    swprintf_s(wsec, L"%S", section);
    swprintf_s(wkey, L"%S", key);
    GetPrivateProfileStringW(wsec, wkey, L"<absent>", out, ARRAYSIZE(out), IniPath(plugin).c_str());
    char narrow[256];
    snprintf(narrow, sizeof(narrow), "%ls", out);
    return narrow;
}

static void WriteDisk(const char* plugin, const char* section, const char* key, const char* value)
{
    wchar_t wsec[64], wkey[64], wval[256];
    swprintf_s(wsec, L"%S", section);
    swprintf_s(wkey, L"%S", key);
    swprintf_s(wval, L"%S", value);
    WritePrivateProfileStringW(wsec, wkey, wval, IniPath(plugin).c_str());
}

static std::string Get(const char* plugin, const char* section, const char* key)
{
    char value[256];
    if (!ConfigEdit::Get(plugin, section, key, value, sizeof(value)))
        return "<none>";
    return value;
}

static FILETIME LastWrite(const char* plugin)
{
    WIN32_FILE_ATTRIBUTE_DATA info = {};
    GetFileAttributesExW(IniPath(plugin).c_str(), GetFileExInfoStandard, &info);
    return info.ftLastWriteTime;
}

// Puts the file's modified time well in the past, so a later write shows up as
// the time moving.
static void BackdateFile(const char* plugin)
{
    HANDLE h = CreateFileW(IniPath(plugin).c_str(), FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    FILETIME old = {};
    old.dwHighDateTime = 0x01D00000; // 2014
    SetFileTime(h, nullptr, nullptr, &old);
    CloseHandle(h);
}

static bool SameTime(const FILETIME& a, const FILETIME& b)
{
    return a.dwLowDateTime == b.dwLowDateTime && a.dwHighDateTime == b.dwHighDateTime;
}

// A fresh INI for plugin A from the schema (what PluginInit does), plus the
// Block flag the config page writes beside a keybind, then the table loaded.
static void FreshPluginA()
{
    DeleteFileW(IniPath(kPluginA).c_str());
    g_selfA.config->InitializeFromSchema(&g_selfA, &kSchema);
    WriteDisk(kPluginA, "Input", "BoostBlocking", "1");

    TestDoubles::ResetRecordedCalls();
    g_callsA.clear();
    g_callsB.clear();
    ConfigEdit::Load(kPluginA);
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

// SetLive changes the value and notifies, with no disk write. Commit writes it.
// A second Commit with nothing changed does not touch the file.
static void Test_LiveCommitAndNoopWrite()
{
    FreshPluginA();
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedA);

    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "10.000000");
    const unsigned before = ConfigEdit::ChangeCount(kPluginA);

    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "20");
    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "20");
    CHECK_STR(DiskValue(kPluginA, "Drone", "Speed"), "10.000000"); // live: not on disk yet
    CHECK(g_callsA.size() == 1);
    CHECK(!g_callsA.empty() && g_callsA[0] == "Drone.Speed=20");
    CHECK(ConfigEdit::ChangeCount(kPluginA) != before);

    ConfigEdit::Commit(kPluginA, "Drone", "Speed");
    CHECK_STR(DiskValue(kPluginA, "Drone", "Speed"), "20");
    CHECK(g_callsA.size() == 1); // Commit does not notify

    // Nothing changed since: the file must not be rewritten.
    BackdateFile(kPluginA);
    const FILETIME backdated = LastWrite(kPluginA);
    ConfigEdit::Commit(kPluginA, "Drone", "Speed");
    CHECK(SameTime(LastWrite(kPluginA), backdated));

    // A real change does write it.
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "25");
    ConfigEdit::Commit(kPluginA, "Drone", "Speed");
    CHECK(!SameTime(LastWrite(kPluginA), backdated));
    CHECK_STR(DiskValue(kPluginA, "Drone", "Speed"), "25");

    // A value dragged and put back where it started is also not a write.
    BackdateFile(kPluginA);
    const FILETIME backdated2 = LastWrite(kPluginA);
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "30");
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "25");
    ConfigEdit::Commit(kPluginA, "Drone", "Speed");
    CHECK(SameTime(LastWrite(kPluginA), backdated2));

    // A key the INI never had is added by SetLive and written by Commit.
    ConfigEdit::SetLive(kPluginA, "Drone", "Extra", "7");
    CHECK_STR(DiskValue(kPluginA, "Drone", "Extra"), "<absent>");
    ConfigEdit::Commit(kPluginA, "Drone", "Extra");
    CHECK_STR(DiskValue(kPluginA, "Drone", "Extra"), "7");

    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&g_selfA, OnChangedA);
}

// A handler that answers a change by setting the value again (a clamp) must not
// deadlock: the service does not hold its lock while it calls handlers.
static void Test_HandlerMayCallBack()
{
    FreshPluginA();
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedClamp);

    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "80");
    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "50");
    CHECK(g_callsA.size() == 2); // the 80, then the clamp's own 50

    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&g_selfA, OnChangedClamp);
}

// Committing a different Keybind value moves the registration and the blocking
// state from the old combo to the new one. Committing it unchanged does not.
static void Test_KeybindRebindOnCommit()
{
    FreshPluginA();
    const std::string owner = std::string(kPluginA) + "|Input|Boost";

    // Load applied the Block flag the INI had.
    CHECK(TestDoubles::blockingCalls.size() == 1);
    if (TestDoubles::blockingCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::blockingCalls[0].owner, owner);
        CHECK_STR(TestDoubles::blockingCalls[0].combo, "F5");
        CHECK(TestDoubles::blockingCalls[0].blocking);
    }
    CHECK(ConfigEdit::GetBlocking(kPluginA, "Input", "Boost"));

    TestDoubles::ResetRecordedCalls();
    ConfigEdit::SetLive(kPluginA, "Input", "Boost", "Ctrl+F6");
    CHECK(TestDoubles::rebindCalls.empty()); // not until Commit
    ConfigEdit::Commit(kPluginA, "Input", "Boost");

    CHECK_STR(DiskValue(kPluginA, "Input", "Boost"), "Ctrl+F6");
    CHECK(TestDoubles::rebindCalls.size() == 1);
    if (TestDoubles::rebindCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::rebindCalls[0].plugin, kPluginA);
        CHECK_STR(TestDoubles::rebindCalls[0].oldCombo, "F5");
        CHECK_STR(TestDoubles::rebindCalls[0].newCombo, "Ctrl+F6");
        CHECK_STR(TestDoubles::rebindCalls[0].settingId, "Input|Boost");
        CHECK_STR(TestDoubles::rebindCalls[0].others, "");       // the only keybind
    }
    CHECK(TestDoubles::blockingCalls.size() == 2);
    if (TestDoubles::blockingCalls.size() == 2)
    {
        CHECK_STR(TestDoubles::blockingCalls[0].combo, "F5");       // old combo released
        CHECK(!TestDoubles::blockingCalls[0].blocking);
        CHECK_STR(TestDoubles::blockingCalls[1].combo, "Ctrl+F6");  // new combo claimed
        CHECK(TestDoubles::blockingCalls[1].blocking);              // with the old Block state
        CHECK_STR(TestDoubles::blockingCalls[1].owner, owner);
    }

    // Same value again: no write, so no rebind.
    TestDoubles::ResetRecordedCalls();
    ConfigEdit::Commit(kPluginA, "Input", "Boost");
    CHECK(TestDoubles::rebindCalls.empty());
    CHECK(TestDoubles::blockingCalls.empty());

    // A non-keybind commit never touches the registry.
    ConfigEdit::SetLive(kPluginA, "Drone", "Name", "xyz");
    ConfigEdit::Commit(kPluginA, "Drone", "Name");
    CHECK(TestDoubles::rebindCalls.empty());
    CHECK(TestDoubles::blockingCalls.empty());

    // The Block toggle writes the INI at once and tells the registry.
    ConfigEdit::SetBlocking(kPluginA, "Input", "Boost", false);
    CHECK_STR(DiskValue(kPluginA, "Input", "BoostBlocking"), "0");
    CHECK(!ConfigEdit::GetBlocking(kPluginA, "Input", "Boost"));
    CHECK(TestDoubles::blockingCalls.size() == 1);
    if (TestDoubles::blockingCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::blockingCalls[0].combo, "Ctrl+F6");
        CHECK(!TestDoubles::blockingCalls[0].blocking);
    }
}

// A plugin's own IPluginConfig::Write* shows up through Get and Snapshot, bumps
// the change counter, and does not fire OnConfigChanged.
static void Test_PluginWriteVisibleThroughGet()
{
    FreshPluginA();
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedA);

    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "10.000000");
    unsigned count = ConfigEdit::ChangeCount(kPluginA);

    CHECK(g_selfA.config->WriteFloat(&g_selfA, "Drone", "Speed", 33.5f));
    CHECK_STR(DiskValue(kPluginA, "Drone", "Speed"), "33.500000");
    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "33.500000");
    CHECK(ConfigEdit::ChangeCount(kPluginA) != count);

    CHECK(g_selfA.config->WriteInt(&g_selfA, "Drone", "Name", 42));
    CHECK_STR(Get(kPluginA, "Drone", "Name"), "42");

    CHECK(g_selfA.config->WriteBool(&g_selfA, "Input", "BoostBlocking", false));
    CHECK(!ConfigEdit::GetBlocking(kPluginA, "Input", "Boost"));

    // Writing the value that is already there is not a change.
    count = ConfigEdit::ChangeCount(kPluginA);
    CHECK(g_selfA.config->WriteInt(&g_selfA, "Drone", "Name", 42));
    CHECK(ConfigEdit::ChangeCount(kPluginA) == count);

    // A key the INI did not have appears at the end of its section.
    CHECK(g_selfA.config->WriteString(&g_selfA, "Drone", "NewKey", "hello"));
    CHECK_STR(Get(kPluginA, "Drone", "NewKey"), "hello");
    std::vector<ConfigEdit::Entry> snap;
    ConfigEdit::Snapshot(kPluginA, snap);
    int newKeyAt = -1, lastDroneAt = -1, firstInputAt = -1;
    for (int i = 0; i < static_cast<int>(snap.size()); ++i)
    {
        if (strcmp(snap[i].key, "NewKey") == 0) newKeyAt = i;
        if (strcmp(snap[i].section, "Drone") == 0) lastDroneAt = i;
        if (strcmp(snap[i].section, "Input") == 0 && firstInputAt < 0) firstInputAt = i;
    }
    CHECK(newKeyAt >= 0 && newKeyAt == lastDroneAt && newKeyAt < firstInputAt);

    // The writer has applied its own change: nobody is notified.
    CHECK(g_callsA.empty());

    // A plugin nobody opened has no table to update, and loading it later reads
    // the file, which has the write.
    DeleteFileW(IniPath(kPluginB).c_str());
    CHECK(g_selfB.config->WriteString(&g_selfB, "Sec", "K", "v"));
    CHECK(ConfigEdit::ChangeCount(kPluginB) == 0);
    CHECK_STR(Get(kPluginB, "Sec", "K"), "v");
    DeleteFileW(IniPath(kPluginB).c_str());

    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&g_selfA, OnChangedA);
}

// What the plugin reads right now, through its own IPluginConfig.
static std::string PluginRead(const char* section, const char* key)
{
    char value[256] = {};
    g_selfA.config->ReadString(&g_selfA, section, key, value, sizeof(value), "<default>");
    return value;
}

// The loader keeps what a plugin reads for up to half a second. A Commit must
// not leave the old value there.
static void Test_CommitSeenByNextRead()
{
    FreshPluginA();
    CHECK_STR(PluginRead("Drone", "Speed"), "10.000000");

    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "20");
    ConfigEdit::Commit(kPluginA, "Drone", "Speed");
    CHECK_STR(PluginRead("Drone", "Speed"), "20");
}

// The Block toggle is a save too.
static void Test_BlockingSeenByNextRead()
{
    FreshPluginA();
    CHECK_STR(PluginRead("Input", "BoostBlocking"), "1");
    ConfigEdit::SetBlocking(kPluginA, "Input", "Boost", false);
    CHECK_STR(PluginRead("Input", "BoostBlocking"), "0");
}

// The table is UTF-8, like the plugin's own reads and writes. The characters
// here are in every Western code page.
static void Test_CommitKeepsNonAscii()
{
    FreshPluginA();
    const char* written = "caf\xc3\xa9";
    CHECK(g_selfA.config->WriteString(&g_selfA, "Drone", "Name", written));

    ConfigEdit::Load(kPluginA); // from the file this time
    CHECK_STR(Get(kPluginA, "Drone", "Name"), written);

    BackdateFile(kPluginA);
    const FILETIME before = LastWrite(kPluginA);
    ConfigEdit::Commit(kPluginA, "Drone", "Name");
    CHECK(SameTime(LastWrite(kPluginA), before));

    const char* typed = "d\xc3\xa9j\xc3\xa0";
    ConfigEdit::SetLive(kPluginA, "Drone", "Name", typed);
    ConfigEdit::Commit(kPluginA, "Drone", "Name");
    CHECK_STR(PluginRead("Drone", "Name"), typed);
    ConfigEdit::Load(kPluginA);
    CHECK_STR(Get(kPluginA, "Drone", "Name"), typed);
}

// A read into a buffer that is too small ends on a whole character, and does
// not leave the short text for the reads that follow. Each size starts on a
// key nothing has read yet, then reads it again.
static void Test_ShortReadStaysWhole()
{
    FreshPluginA();
    const std::string full = "a\xc3\xa9\xe2\x82\xac"; // 1, 2 and 3 byte characters
    const char* expected[] = { "", "a", "a", "a\xc3\xa9", "a\xc3\xa9", "a\xc3\xa9", full.c_str() };

    for (int size = 1; size <= 7; ++size)
    {
        const std::string key = "Short" + std::to_string(size);
        CHECK(g_selfA.config->WriteString(&g_selfA, "Drone", key.c_str(), full.c_str()));

        for (int read = 0; read < 2; ++read)
        {
            char value[16];
            std::memset(value, 'X', sizeof(value));
            value[sizeof(value) - 1] = '\0';
            CHECK(g_selfA.config->ReadString(&g_selfA, "Drone", key.c_str(), value, size, "<default>"));
            CHECK(std::memchr(value, '\0', size) != nullptr);
            CHECK_STR(std::string(value), std::string(expected[size - 1]));
            CHECK(value[size] == 'X');
        }
        CHECK_STR(PluginRead("Drone", key.c_str()), full);
    }

    CHECK(g_selfA.config->WriteString(&g_selfA, "Drone", "NoRoom", full.c_str()));
    char untouched[4] = { 'X', 'X', 'X', '\0' };
    CHECK(!g_selfA.config->ReadString(&g_selfA, "Drone", "NoRoom", untouched, 0, "<default>"));
    CHECK_STR(std::string(untouched), std::string("XXX"));
    CHECK_STR(PluginRead("Drone", "NoRoom"), full);
}

// ---------------------------------------------------------------------------
// What an ini holds in the field, kept across the next launch
// ---------------------------------------------------------------------------

static const ConfigEntry kTextEntries[] =
{
    { "Text", "Plain", ConfigValueType::String, "x",   "", 0.0f, 0.0f },
    { "Text", "Utf8",  ConfigValueType::String, "x",   "", 0.0f, 0.0f },
    { "Text", "Ansi",  ConfigValueType::String, "x",   "", 0.0f, 0.0f },
    { "Text", "Blank", ConfigValueType::String, "def", "", 0.0f, 0.0f },
    { "Text", "Added", ConfigValueType::String, "new", "", 0.0f, 0.0f },
};
static const ConfigSchema kTextSchema = { kTextEntries, 5 };

// A plugin of its own for each file, so no case reads another's cache.
struct TextPlugin
{
    std::string name;
    IPluginSelf self = {};

    explicit TextPlugin(const char* pluginName) : name(pluginName)
    {
        self.name   = name.c_str();
        self.config = ModLoaderLogger::GetPluginConfig();
        DeleteFileW(IniPath(name.c_str()).c_str());
    }
    ~TextPlugin() { DeleteFileW(IniPath(name.c_str()).c_str()); }

    std::string Read(const char* key) const
    {
        char value[1024] = {};
        self.config->ReadString(&self, "Text", key, value, sizeof(value), "<default>");
        return value;
    }
    // What the next launch does.
    void Register() const
    {
        BackdateFile(name.c_str());
        self.config->InitializeFromSchema(&self, &kTextSchema);
    }
    std::string Bytes() const
    {
        std::ifstream in(IniPath(name.c_str()).c_str(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    void Put(const std::string& bytes) const
    {
        std::ofstream out(IniPath(name.c_str()).c_str(), std::ios::binary);
        out.write(bytes.data(), bytes.size());
    }
    void Save(const char* key, const char* typed) const
    {
        ConfigEdit::Load(name.c_str());
        ConfigEdit::SetLive(name.c_str(), "Text", key, typed);
        ConfigEdit::Commit(name.c_str(), "Text", key);
    }
};

static std::string Utf16File(const std::wstring& text)
{
    return std::string("\xFF\xFE", 2) +
        std::string(reinterpret_cast<const char*>(text.data()), text.size() * sizeof(wchar_t));
}

static bool Contains(const std::string& all, const std::string& part)
{
    return all.find(part) != std::string::npos;
}

// Code page cases name the one they were written for.
static bool Needs1252()
{
    if (GetACP() == 1252)
        return true;
    printf("    skipped: needs system code page 1252, this is %u\n", GetACP());
    return false;
}

static const char* const kKeys[] = { "Plain", "Utf8", "Ansi", "Blank" };

// Registering a schema over a file changes no value a plugin reads from it, and
// no byte of any value.
static void Test_ReformatKeepsValues()
{
    struct Kind { const char* name; std::string utf8, ansi; };
    // Made-up values. "Utf8" and "Ansi" hold what each kind of writer leaves.
    const Kind kinds[] =
    {
        { "ascii",   "hello world", "plain" },
        { "utf8",    "caf\xc3\xa9 \xe4\xb8\xad \xe2\x80\x94", "plain" },
        { "ansi",    "plain", "caf\xe9 \x80 \x81" },
        { "mixed",   "caf\xc3\xa9", "caf\xe9" },
    };

    for (const Kind& kind : kinds)
    {
        printf("    %s\n", kind.name);
        const TextPlugin plugin((std::string("ConfigEditText_") + kind.name).c_str());
        const std::string lines[] = { "Plain=abc 123\r\n", "Utf8=" + kind.utf8 + "\r\n",
                                      "Ansi=" + kind.ansi + "\r\n", "Blank=\r\n" };
        std::string file = "[Text]\r\n";
        for (const std::string& line : lines)
            file += line;
        plugin.Put(file);

        std::vector<std::string> before;
        for (const char* key : kKeys)
            before.push_back(plugin.Read(key));

        for (int launch = 0; launch < 2; ++launch)
        {
            plugin.Register();
            for (size_t i = 0; i < before.size(); ++i)
                CHECK_STR(plugin.Read(kKeys[i]), before[i]);
            for (const std::string& line : lines)
                CHECK(Contains(plugin.Bytes(), line));
        }
        CHECK_STR(plugin.Read("Added"), "new");
    }

    printf("    utf16\n");
    const TextPlugin plugin("ConfigEditText_utf16");
    const std::wstring lines[] = { L"Plain=abc 123\r\n", L"Utf8=caf\x00e9 \x4e2d\r\n",
                                   L"Ansi=\x20ac \x0416\r\n", L"Blank=\r\n" };
    std::wstring file = L"[Text]\r\n";
    for (const std::wstring& line : lines)
        file += line;
    plugin.Put(Utf16File(file));

    std::vector<std::string> before;
    for (const char* key : kKeys)
        before.push_back(plugin.Read(key));
    CHECK_STR(before[1], "caf\xc3\xa9 \xe4\xb8\xad");

    for (int launch = 0; launch < 2; ++launch)
    {
        plugin.Register();
        for (size_t i = 0; i < before.size(); ++i)
            CHECK_STR(plugin.Read(kKeys[i]), before[i]);
        CHECK(plugin.Bytes().compare(0, 2, "\xFF\xFE", 2) == 0);
        for (const std::wstring& line : lines)
            CHECK(Contains(plugin.Bytes(), Utf16File(line).substr(2)));
    }
    CHECK_STR(plugin.Read("Added"), "new");
}

static const ConfigEntry kBlankEntries[] =
{
    { "Text", "Words",  ConfigValueType::String,  "def",  "",         0.0f, 0.0f },
    { "Text", "Bind",   ConfigValueType::Keybind, "F5",   "",         0.0f, 0.0f },
    { "Text", "Count",  ConfigValueType::Integer, "7",    "",         0.0f, 0.0f },
    { "Text", "Scale",  ConfigValueType::Float,   "1.5",  "",         0.0f, 0.0f },
    { "Text", "On",     ConfigValueType::Boolean, "true", "",         0.0f, 0.0f },
    { "Text", "Pick",   ConfigValueType::Choice,  "B",    "Pick|A|B", 0.0f, 0.0f },
    { "Text", "Stored", ConfigValueType::Hidden,  "-1",   "",         0.0f, 0.0f },
};
static const ConfigSchema kBlankSchema = { kBlankEntries, 7 };

// An empty value stays empty for text and for a keybind (no key). Any other
// type gets its default back.
static void Test_ReformatBlankValues()
{
    for (const bool utf16 : { false, true })
    {
        printf("    %s\n", utf16 ? "utf16" : "bytes");
        const TextPlugin plugin(utf16 ? "ConfigEditText_blank16" : "ConfigEditText_blank");
        const std::string file = "[Text]\r\nWords=\r\nBind=\r\nCount=\r\nScale=\r\nOn=\r\nPick=\r\nStored=\r\n";
        plugin.Put(utf16 ? Utf16File(std::wstring(file.begin(), file.end())) : file);

        for (int launch = 0; launch < 2; ++launch)
        {
            BackdateFile(plugin.name.c_str());
            plugin.self.config->InitializeFromSchema(&plugin.self, &kBlankSchema);

            CHECK_STR(plugin.Read("Words"), "");
            CHECK_STR(plugin.Read("Bind"), "");
            CHECK_STR(plugin.Read("Count"), "7");
            CHECK_STR(plugin.Read("Scale"), "1.500000");
            CHECK_STR(plugin.Read("On"), "1");
            CHECK_STR(plugin.Read("Pick"), "B");
            CHECK_STR(plugin.Read("Stored"), "-1");

            // The typed readers, each given a default that is not the schema's.
            const IPluginConfig* config = plugin.self.config;
            CHECK_STR(std::to_string(config->ReadInt(&plugin.self, "Text", "Count", 99)), "7");
            CHECK_STR(std::to_string(config->ReadFloat(&plugin.self, "Text", "Scale", 9.0f)), "1.500000");
            CHECK_STR(std::to_string(config->ReadBool(&plugin.self, "Text", "On", false)), "1");
        }
    }
}

static const ConfigEntry kLanternEntries[] =
{
    { "Panel", "OpenKey",  ConfigValueType::Keybind, "F10", "", 0.0f, 0.0f },
    { "Lamp",  "FlashKey", ConfigValueType::Keybind, "F9",  "", 0.0f, 0.0f },
    { "Lamp",  "Label",    ConfigValueType::String,  "on",  "", 0.0f, 0.0f },
};
static const ConfigSchema kLanternSchema = { kLanternEntries, 3 };

// The registry is told which setting changed and what the plugin's other
// Keybind settings hold, on a clear, on the bind that follows and when the
// config page asks about the label.
static void Test_KeybindSettingsReachTheRegistry()
{
    const TextPlugin lantern("ConfigEditText_lantern");
    lantern.self.config->InitializeFromSchema(&lantern.self, &kLanternSchema);
    ConfigEdit::Load(lantern.name.c_str());
    const char* const name = lantern.name.c_str();
    TestDoubles::ResetRecordedCalls();

    ConfigEdit::SetLive(name, "Panel", "OpenKey", "");
    ConfigEdit::Commit(name, "Panel", "OpenKey");
    CHECK(TestDoubles::rebindCalls.size() == 1);
    if (TestDoubles::rebindCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::rebindCalls[0].settingId, "Panel|OpenKey");
        CHECK_STR(TestDoubles::rebindCalls[0].oldCombo, "F10");
        CHECK_STR(TestDoubles::rebindCalls[0].newCombo, "");
        CHECK_STR(TestDoubles::rebindCalls[0].others, "Lamp|FlashKey=F9;");
    }

    CHECK(!ConfigEdit::KeybindNeedsReload(name, "Panel", "OpenKey"));
    TestDoubles::needsReloadAnswer = true;
    CHECK(ConfigEdit::KeybindNeedsReload(name, "Lamp", "FlashKey"));
    CHECK(TestDoubles::reloadQueries.size() == 2);
    if (TestDoubles::reloadQueries.size() == 2)
    {
        CHECK_STR(TestDoubles::reloadQueries[0].plugin, name);
        CHECK_STR(TestDoubles::reloadQueries[0].settingId, "Panel|OpenKey");
        CHECK(TestDoubles::reloadQueries[0].blank);
        CHECK_STR(TestDoubles::reloadQueries[0].others, "Lamp|FlashKey=F9;");
        CHECK_STR(TestDoubles::reloadQueries[1].settingId, "Lamp|FlashKey");
        CHECK(!TestDoubles::reloadQueries[1].blank);
        CHECK_STR(TestDoubles::reloadQueries[1].others, "");   // not needed
    }

    TestDoubles::ResetRecordedCalls();
    ConfigEdit::SetLive(name, "Panel", "OpenKey", "F8");
    ConfigEdit::Commit(name, "Panel", "OpenKey");
    CHECK(TestDoubles::rebindCalls.size() == 1);
    if (TestDoubles::rebindCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::rebindCalls[0].oldCombo, "");
        CHECK_STR(TestDoubles::rebindCalls[0].newCombo, "F8");
        CHECK_STR(TestDoubles::rebindCalls[0].others, "Lamp|FlashKey=F9;");
    }
}

// The label is asked for every frame: with nothing waiting, no setting is read.
static void Test_KeybindLabelAsksOnlyWhenPending()
{
    const TextPlugin lantern("ConfigEditText_pending");
    lantern.self.config->InitializeFromSchema(&lantern.self, &kLanternSchema);
    ConfigEdit::Load(lantern.name.c_str());
    TestDoubles::ResetRecordedCalls();
    TestDoubles::hasPendingAnswer = false;
    TestDoubles::needsReloadAnswer = true;

    CHECK(!ConfigEdit::KeybindNeedsReload(lantern.name.c_str(), "Panel", "OpenKey"));
    CHECK(TestDoubles::reloadQueries.empty());
    TestDoubles::ResetRecordedCalls();
}

// A key the ini lacks is not a blank one: the plugin read its default.
static void Test_KeybindMissingFromIniReadsAsDefault()
{
    const TextPlugin lantern("ConfigEditText_missing");
    lantern.self.config->InitializeFromSchema(&lantern.self, &kLanternSchema);
    const char* const name = lantern.name.c_str();
    const std::wstring ini = IniPath(name);
    WritePrivateProfileStringW(L"Panel", L"OpenKey", nullptr, ini.c_str());
    WritePrivateProfileStringW(L"Lamp", L"FlashKey", nullptr, ini.c_str());
    ConfigEdit::Load(name);
    TestDoubles::ResetRecordedCalls();

    ConfigEdit::KeybindNeedsReload(name, "Panel", "OpenKey");
    CHECK(TestDoubles::reloadQueries.size() == 1);
    if (TestDoubles::reloadQueries.size() == 1)
        CHECK(!TestDoubles::reloadQueries[0].blank);

    // Cleared: the default is the key to stop, and the other setting that is
    // also missing still holds its default.
    ConfigEdit::SetLive(name, "Panel", "OpenKey", "");
    ConfigEdit::Commit(name, "Panel", "OpenKey");
    CHECK(TestDoubles::rebindCalls.size() == 1);
    if (TestDoubles::rebindCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::rebindCalls[0].oldCombo, "F10");
        CHECK_STR(TestDoubles::rebindCalls[0].newCombo, "");
        CHECK_STR(TestDoubles::rebindCalls[0].others, "Lamp|FlashKey=F9;");
    }
    TestDoubles::ResetRecordedCalls();
}

// A plugin write is stored so that the file can hold it, or WriteString returns
// false and leaves the file alone.
static void Test_WriteReportsWhatItCannotStore()
{
    const TextPlugin plugin("ConfigEditText_refuse");
    plugin.Put("[Text]\r\nPlain=old\r\n");
    plugin.Register();
    CHECK_STR(plugin.Read("Plain"), "old");
    const std::string file = plugin.Bytes();

    const std::string tooLong(1100, 'a');
    // Not UTF-8, a line break, too long: on any code page.
    for (const char* value : { "caf\xe9", "a\r\nAnsi=injected", "a\nb", tooLong.c_str() })
    {
        CHECK(ModLoaderLogger::WriteStringForPlugin(plugin.name.c_str(), "Text", "Plain", value) ==
              ModLoaderLogger::IniWrite::CannotHold);
        CHECK(!plugin.self.config->WriteString(&plugin.self, "Text", "Plain", value));
        CHECK(plugin.Bytes() == file);
        CHECK_STR(plugin.Read("Plain"), "old");
    }

    if (Needs1252())
    {
        // No such character, and one the code page would swap for a look-alike.
        for (const char* value : { "ok \xe4\xb8\xad", "\xc4\x81" })
        {
            CHECK(ModLoaderLogger::WriteStringForPlugin(plugin.name.c_str(), "Text", "Plain", value) ==
                  ModLoaderLogger::IniWrite::CannotHold);
            CHECK(!plugin.self.config->WriteString(&plugin.self, "Text", "Plain", value));
            CHECK(plugin.Bytes() == file);
            CHECK_STR(plugin.Read("Plain"), "old");
        }

        const char* fits = "caf\xc3\xa9 \xe2\x82\xac";
        CHECK(ModLoaderLogger::WriteStringForPlugin(plugin.name.c_str(), "Text", "Plain", fits) == ModLoaderLogger::IniWrite::Written);
        CHECK(plugin.self.config->WriteString(&plugin.self, "Text", "Plain", fits));
        CHECK_STR(plugin.Read("Plain"), fits);
        plugin.Register();
        CHECK_STR(plugin.Read("Plain"), fits);
        CHECK(Contains(plugin.Bytes(), "Plain=caf\xe9 \x80\r\n"));
    }

    // A UTF-16 ini holds characters no code page has.
    const TextPlugin wide("ConfigEditText_wide");
    wide.Put(Utf16File(L"[Text]\r\nPlain=old\r\n"));
    CHECK_STR(wide.Read("Plain"), "old");
    const char* any = "ok \xe4\xb8\xad \xc4\x81";
    CHECK(ModLoaderLogger::WriteStringForPlugin(wide.name.c_str(), "Text", "Plain", any) == ModLoaderLogger::IniWrite::Written);
    CHECK(wide.self.config->WriteString(&wide.self, "Text", "Plain", any));
    CHECK_STR(wide.Read("Plain"), any);
    wide.Register();
    CHECK_STR(wide.Read("Plain"), any);
    wide.Save("Plain", "\xd0\x96");
    CHECK_STR(wide.Read("Plain"), "\xd0\x96");
    wide.Register();
    CHECK_STR(wide.Read("Plain"), "\xd0\x96");
}

static std::string Shown(const TextPlugin& plugin, const char* key)
{
    ConfigEdit::Load(plugin.name.c_str());
    char value[sizeof(ConfigEdit::Entry::value)] = {};
    ConfigEdit::Get(plugin.name.c_str(), "Text", key, value, sizeof(value));
    return value;
}

// A UTF-16 ini is only read as one while IsTextUnicode accepts the whole file,
// so values and names that would end that are refused.
static void Test_Utf16IniStaysReadable()
{
    const std::wstring file = L"[S]\r\nA=first\r\nV=old\r\nZ=last\r\n";
    const std::wstring noV = L"[S]\r\nA=first\r\nZ=last\r\n";
    const TextPlugin plugin("ConfigEditText_unread");
    const std::wstring path = IniPath(plugin.name.c_str());
    auto utf8 = [](const std::wstring& text)
    {
        char out[128] = {};
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out, sizeof(out), nullptr, nullptr);
        return std::string(out);
    };
    struct Entry { std::wstring section, key, value; };
    auto value = [](const std::wstring& text) { return Entry{ L"S", L"V", text }; };
    auto put = [&](const Entry& entry)
    {
        plugin.Put(Utf16File(entry.section == L"S" && entry.key == L"V" ? file : noV));
    };
    auto write = [&](const Entry& entry)
    {
        return plugin.self.config->WriteString(&plugin.self, utf8(entry.section).c_str(),
            utf8(entry.key).c_str(), utf8(entry.value).c_str());
    };
    auto refused = [&](const Entry& entry)
    {
        put(entry);
        const std::string bytes = plugin.Bytes();
        return !write(entry) && plugin.Bytes() == bytes;
    };
    // The other keys read as they were and the file is still taken as UTF-16.
    auto intact = [&]()
    {
        wchar_t first[16] = {}, last[16] = {};
        GetPrivateProfileStringW(L"S", L"A", L"", first, ARRAYSIZE(first), path.c_str());
        GetPrivateProfileStringW(L"S", L"Z", L"", last, ARRAYSIZE(last), path.c_str());
        const std::string bytes = plugin.Bytes();
        return wcscmp(first, L"first") == 0 && wcscmp(last, L"last") == 0 &&
            IsTextUnicode(bytes.data(), static_cast<int>(bytes.size()), nullptr);
    };
    // What the profile API does to the file when nothing stops it.
    auto damages = [&](const Entry& entry)
    {
        put(entry);
        WritePrivateProfileStringW(entry.section.c_str(), entry.key.c_str(), entry.value.c_str(), path.c_str());
        return !intact();
    };
    // Written, and read back without the spaces and tabs the profile API drops
    // from the end.
    auto allowed = [&](const Entry& entry)
    {
        put(entry);
        if (!write(entry) || !intact())
            return false;
        std::wstring expected = entry.value;
        while (!expected.empty() && (expected.back() == L' ' || expected.back() == L'\t'))
            expected.pop_back();
        wchar_t read[128] = {};
        GetPrivateProfileStringW(entry.section.c_str(), entry.key.c_str(), L"<none>", read,
            ARRAYSIZE(read), path.c_str());
        return expected == read;
    };
    auto fourPlaces = [](wchar_t c)
    {
        const std::wstring one(1, c);
        return std::vector<std::wstring>{ one, one + L"abcd", L"ab" + one + L"cd", L"abcd" + one };
    };

    std::vector<Entry> cases;
    // U+0A0D, U+FFFE and U+FFFF anywhere in a value, a key or a section name.
    for (const wchar_t c : { L'\x0A0D', L'\xFFFE', L'\xFFFF' })
        for (const std::wstring& text : fourPlaces(c))
        {
            cases.push_back(value(text));
            cases.push_back({ L"S", text, L"val" });
            cases.push_back({ text, L"V", L"val" });
        }
    // The rest of U+0A00 to U+0AFF: last in a value (alone too), and directly
    // before U+200D, U+4E0D or U+0D0D in a value, a key or a section name.
    for (int c = 0x0A00; c <= 0x0AFF; ++c)
    {
        if (c == 0x0A0D)
            continue;
        const std::wstring one(1, static_cast<wchar_t>(c));
        cases.push_back(value(one));
        cases.push_back(value(L"abcd" + one));
        for (const wchar_t partner : { L'\x200D', L'\x4E0D', L'\x0D0D' })
        {
            const std::wstring pair = one + partner;
            cases.push_back(value(L"ab " + pair + L" cd"));
            cases.push_back({ L"S", L"k" + pair + L"q", L"val" });
            cases.push_back({ L"k" + pair + L"q", L"V", L"val" });
        }
    }
    // A Gujarati and a Gurmukhi virama before U+200D, and a Gurmukhi letter
    // before U+4E0D.
    cases.push_back(value(L"\x0AB0\x0ACD\x200D\x0AAF \x0AB8\x0ABE ok"));
    cases.push_back(value(L"\x0A15\x0A4D\x200D\x0A30 ok"));
    cases.push_back(value(L"\x0A15\x4E0D ok"));
    // A surrogate with low byte 0x0D counts too (U+13400 is D80D DC00).
    cases.push_back(value(L"ab \x0A15\xD80D\xDC00 cd"));

    int damaging = 0, stored = 0;
    for (const Entry& entry : cases)
    {
        damaging += damages(entry) ? 1 : 0;
        stored += refused(entry) ? 0 : 1;
    }
    const int total = static_cast<int>(cases.size());
    printf("    refused cases: %d, damaging %d, stored %d\n", total, damaging, stored);
    CHECK(total == 12 * 3 + 255 * 11 + 4);
    CHECK(damaging == total);
    CHECK(stored == 0);

    cases.clear();
    // Spaces and tabs after a unit in U+0A00 to U+0AFF.
    for (int c = 0x0A00; c <= 0x0AFF; ++c)
        if (c != 0x0A0D)
            for (const wchar_t* blanks : { L" ", L"\t", L" \t " })
                cases.push_back(value(L"abcd" + std::wstring(1, static_cast<wchar_t>(c)) + blanks));
    // Such a unit ahead of an ordinary character, an emoji mid-value and last,
    // nothing at all, and blanks after ordinary text.
    for (const wchar_t* text : { L"ab\x0A15" L"cd", L"ab \xD83D\xDE00 cd", L"abcd \xD83D\xDE00", L"",
                                 L"abcd  ", L"abcd\t" })
        cases.push_back(value(text));
    // Ordinary names, and a name ending in such a unit.
    cases.push_back({ L"S", L"NewKey", L"val" });
    cases.push_back({ L"New Section", L"V", L"val" });
    cases.push_back({ L"S", L"k\x0A15", L"val" });
    cases.push_back({ L"k\x0A15", L"V", L"val" });
    // A unit with low byte 0x0D not after U+0A00 to U+0AFF: U+200D, U+0D0D and
    // two emoji joined by U+200D.
    for (const wchar_t* text : { L"ab\x200D" L"cd", L"ab\x0D0D" L"cd",
                                 L"ab \xD83D\xDC69\x200D\xD83D\xDCBB cd" })
    {
        cases.push_back(value(text));
        cases.push_back({ L"S", text, L"val" });
        cases.push_back({ text, L"V", L"val" });
    }
    int kept = 0;
    for (const Entry& entry : cases)
        kept += allowed(entry) ? 1 : 0;
    printf("    allowed cases: %zu, kept %d\n", cases.size(), kept);
    CHECK(kept == static_cast<int>(cases.size()));

    // A Config tab save is refused the same way.
    plugin.Put(Utf16File(file));
    const std::string bytes = plugin.Bytes();
    ConfigEdit::Load(plugin.name.c_str());
    ConfigEdit::SetLive(plugin.name.c_str(), "S", "V", "\xe0\xa8\x81");
    ConfigEdit::Commit(plugin.name.c_str(), "S", "V");
    CHECK(plugin.Bytes() == bytes);
    char shown[16] = {};
    CHECK(ConfigEdit::Get(plugin.name.c_str(), "S", "V", shown, sizeof(shown)));
    CHECK_STR(shown, "old");

    // U+4E0A, U+0A00 inside or ahead of other text, U+0D00, U+2000.
    int number = 0;
    for (const char* value : { "\xe4\xb8\x8a", "ab\xe0\xa8\x80" "cd", "\xe0\xa8\x80" "ab",
                               "\xe0\xb4\x80", "\xe2\x80\x80" })
    {
        const TextPlugin kept(("ConfigEditText_readable" + std::to_string(number++)).c_str());
        kept.Put(Utf16File(L"[Text]\r\nPlain=old\r\nUtf8=keep\r\n"));
        CHECK(kept.self.config->WriteString(&kept.self, "Text", "Plain", value));
        kept.Register();
        CHECK_STR(kept.Read("Plain"), value);
        CHECK_STR(kept.Read("Utf8"), "keep");
    }
}

// In a UTF-16 ini the Config tab shows the text and a save keeps all of it.
static void Test_ConfigTabKeepsUtf16Text()
{
    const TextPlugin plugin("ConfigEditText_tab16");
    plugin.Put(Utf16File(L"[Text]\r\nPlain=caf\x00e9 \x0436 \x0416 \x4e2d\r\n"));
    plugin.Register();

    const std::string text = "caf\xc3\xa9 \xd0\xb6 \xd0\x96 \xe4\xb8\xad";
    CHECK_STR(Shown(plugin, "Plain"), text);

    // The user adds to what the tab shows.
    plugin.Save("Plain", (Shown(plugin, "Plain") + "!").c_str());
    CHECK_STR(plugin.Read("Added"), "new");
    CHECK(Contains(plugin.Bytes(), Utf16File(L"Plain=caf\x00e9 \x0436 \x0416 \x4e2d!\r\n").substr(2)));
    plugin.Register();
    CHECK_STR(plugin.Read("Plain"), text + "!");
}

// In any other ini a Config tab save stores the text in the code page: a value
// shown and added to keeps its bytes, here and after the next launch.
static void Test_ConfigTabSaveKeepsBytes()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_tab");
    plugin.Put("[Text]\r\nPlain=old\r\nUtf8=caf\xc3\xa9\r\nAnsi=caf\xe9\r\n");
    plugin.Register();

    plugin.Save("Plain", "d\xc3\xa9j\xc3\xa0");
    plugin.Save("Utf8", (Shown(plugin, "Utf8") + "!").c_str());
    plugin.Save("Ansi", (Shown(plugin, "Ansi") + "!").c_str());
    const char* const lines[] = { "Plain=d\xe9j\xe0\r\n", "Utf8=caf\xc3\xa9!\r\n",
                                  "Ansi=caf\xe9!\r\n" };
    for (const char* line : lines)
        CHECK(Contains(plugin.Bytes(), line));
    plugin.Register();
    for (const char* line : lines)
        CHECK(Contains(plugin.Bytes(), line));
}

// An ini that is not UTF-16 can hold text as UTF-8 bytes, which a plugin reads
// as code page text. The tab shows what the plugin reads, an unchanged save
// leaves the bytes alone, and typing the text again stores it properly.
static void Test_TextStoredAsUtf8Bytes()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_oldtab");
    plugin.Put("[Text]\r\nPlain=caf\xc3\xa9\r\n");
    plugin.Register();

    const char* const garbled = "caf\xc3\x83\xc2\xa9";
    CHECK_STR(plugin.Read("Plain"), garbled);
    CHECK_STR(Shown(plugin, "Plain"), garbled);

    const std::string bytes = plugin.Bytes();
    plugin.Save("Plain", Shown(plugin, "Plain").c_str());
    CHECK(plugin.Bytes() == bytes);

    plugin.Save("Plain", "caf\xc3\xa9");
    CHECK(Contains(plugin.Bytes(), "Plain=caf\xe9\r\n"));
    CHECK_STR(plugin.Read("Plain"), "caf\xc3\xa9");
    CHECK_STR(Shown(plugin, "Plain"), "caf\xc3\xa9");
}

// A Config tab save keeps what was typed, here and after the next launch.
static void Test_ConfigTabSaveKeepsText()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_tab");
    plugin.Put("[Text]\r\nPlain=old\r\nAnsi=caf\xe9\r\n");
    plugin.Register();
    CHECK_STR(plugin.Read("Plain"), "old");

    const char* fits = "d\xc3\xa9j\xc3\xa0";
    plugin.Save("Plain", fits);
    CHECK_STR(plugin.Read("Plain"), fits);
    plugin.Register();
    CHECK_STR(plugin.Read("Plain"), fits);

    // Characters the code page lacks cannot be saved: the file and the plugin
    // keep the stored value, here and after the next launch.
    const std::string stored = plugin.Bytes();
    plugin.Save("Plain", "ok \xe4\xb8\xad \xe2\x80\x94 \xc4\x81");
    CHECK(plugin.Bytes() == stored);
    CHECK_STR(plugin.Read("Plain"), fits);
    plugin.Register();
    CHECK_STR(plugin.Read("Plain"), fits);
    CHECK(Contains(plugin.Bytes(), "Ansi=caf\xe9\r\n"));

    // A long value takes more room as UTF-8 than in the file. Editing it
    // keeps all of it.
    std::string longBytes, longText;
    std::wstring longWide;
    for (int i = 0; i < 200; ++i)
    {
        longBytes += "\xe9";
        longText += "\xc3\xa9";
        longWide += L'\x00e9';
    }
    plugin.Put("[Text]\r\nPlain=" + longBytes + "\r\n");
    ConfigEdit::Load(plugin.name.c_str());
    char shown[sizeof(ConfigEdit::Entry::value)] = {};
    CHECK(ConfigEdit::Get(plugin.name.c_str(), "Text", "Plain", shown, sizeof(shown)));
    CHECK_STR(shown, longText);
    plugin.Save("Plain", (std::string(shown) + "!").c_str());
    CHECK(Contains(plugin.Bytes(), "Plain=" + longBytes + "!\r\n"));

    // 255 characters of a UTF-16 ini can take more bytes than that as UTF-8.
    plugin.Put(Utf16File(L"[Text]\r\nPlain=" + longWide + L"\r\n"));
    CHECK_STR(Shown(plugin, "Plain"), longText);
    plugin.Save("Plain", (Shown(plugin, "Plain") + "!").c_str());
    CHECK(Contains(plugin.Bytes(), Utf16File(L"Plain=" + longWide + L"!\r\n").substr(2)));
}

static const ConfigEntry kRefusedEntries[] =
{
    { "Text", "Plain", ConfigValueType::String,  "x",  "", 0.0f, 0.0f },
    { "Text", "Key",   ConfigValueType::Keybind, "F5", "", 0.0f, 0.0f },
};
static const ConfigSchema kRefusedSchema = { kRefusedEntries, 2 };

static std::string TableValue(const TextPlugin& plugin, const char* key)
{
    char value[sizeof(ConfigEdit::Entry::value)] = {};
    ConfigEdit::Get(plugin.name.c_str(), "Text", key, value, sizeof(value));
    return value;
}

// After a refused save the file, the table and the last notice to the plugin
// all give the stored value, and no key binding moves.
static void Test_ConfigTabRefusedSave()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_refused");
    const char* const name = plugin.name.c_str();
    plugin.Put("[Text]\r\nPlain=caf\xe9\r\nKey=F5\r\nKeyBlocking=1\r\n");
    BackdateFile(name);
    plugin.self.config->InitializeFromSchema(&plugin.self, &kRefusedSchema);
    ConfigEdit::Load(name);
    CHECK_STR(plugin.Read("Plain"), "caf\xc3\xa9");
    const std::string bytes = plugin.Bytes();
    TestDoubles::SetPluginSelves(&plugin.self);
    plugin.self.config->RegisterOnChanged(&plugin.self, OnChangedA);
    g_callsA.clear();
    const char* const typed = "\xe4\xb8\xad";

    // The live notice carries the typed text before the save.
    ConfigEdit::SetLive(name, "Text", "Plain", typed);
    CHECK_STR(TableValue(plugin, "Plain"), typed);
    const unsigned changes = ConfigEdit::ChangeCount(name);
    ConfigEdit::Commit(name, "Text", "Plain");
    CHECK(plugin.Bytes() == bytes);
    CHECK_STR(TableValue(plugin, "Plain"), "caf\xc3\xa9");
    CHECK(ConfigEdit::ChangeCount(name) != changes); // the tab reads the table again
    CHECK_STR(plugin.Read("Plain"), "caf\xc3\xa9");
    CHECK(g_callsA.size() == 2);
    CHECK_STR(g_callsA.empty() ? std::string() : g_callsA.back(), "Text.Plain=caf\xc3\xa9");

    TestDoubles::ResetRecordedCalls();
    g_callsA.clear();
    ConfigEdit::SetLive(name, "Text", "Key", typed);
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK(plugin.Bytes() == bytes);
    CHECK_STR(TableValue(plugin, "Key"), "F5");
    CHECK_STR(g_callsA.empty() ? std::string() : g_callsA.back(), "Text.Key=F5");
    CHECK(TestDoubles::rebindCalls.empty());
    CHECK(TestDoubles::blockingCalls.empty());

    // A key the file has lost reads as its default, and stays out of the file.
    const std::string without = "[Text]\r\nKey=F5\r\n";
    plugin.Put(without);
    BackdateFile(name);
    g_callsA.clear();
    ConfigEdit::SetLive(name, "Text", "Plain", typed);
    ConfigEdit::Commit(name, "Text", "Plain");
    CHECK(plugin.Bytes() == without);
    CHECK_STR(TableValue(plugin, "Plain"), "x");
    CHECK_STR(g_callsA.empty() ? std::string() : g_callsA.back(), "Text.Plain=x");

    ConfigNotify::Forget(&plugin.self);
    TestDoubles::SetPluginSelves(&g_selfA, &g_selfB);
}

// The restore after a refused save gives what the file says now, not a value a
// read kept from before the file changed.
static void Test_RefusedSaveRestoresTheFileNow()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_stale");
    const char* const name = plugin.name.c_str();
    plugin.Put("[Text]\r\nPlain=before\r\n");
    ConfigEdit::Load(name);
    TestDoubles::SetPluginSelves(&plugin.self);
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&plugin.self, OnChangedA);
    g_callsA.clear();

    CHECK_STR(plugin.Read("Plain"), "before"); // kept from here on
    plugin.Put("[Text]\r\nPlain=after\r\n");
    ConfigEdit::SetLive(name, "Text", "Plain", "\xe4\xb8\xad");
    ConfigEdit::Commit(name, "Text", "Plain");

    CHECK_STR(g_callsA.empty() ? std::string() : g_callsA.back(), "Text.Plain=after");
    CHECK_STR(TableValue(plugin, "Plain"), "after");
    CHECK_STR(plugin.Read("Plain"), "after");

    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&plugin.self, OnChangedA);
    TestDoubles::SetPluginSelves(&g_selfA, &g_selfB);
}

// A plugin with a text setting and a key binding in a plain ini, its table
// loaded and its notices collected in g_callsA.
static const char* const kBoundIni = "[Text]\r\nPlain=old\r\nKey=F5\r\nKeyBlocking=1\r\n";

static void SetUpBound(const TextPlugin& plugin)
{
    plugin.Put(kBoundIni);
    BackdateFile(plugin.name.c_str());
    plugin.self.config->InitializeFromSchema(&plugin.self, &kRefusedSchema);
    ConfigEdit::Load(plugin.name.c_str());
    TestDoubles::SetPluginSelves(&plugin.self);
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&plugin.self, OnChangedA);
    TestDoubles::ResetRecordedCalls();
    g_callsA.clear();
}

static void TearDownBound(const TextPlugin& plugin)
{
    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&plugin.self, OnChangedA);
    TestDoubles::SetPluginSelves(&g_selfA, &g_selfB);
}

static std::string LastNotice()
{
    return g_callsA.empty() ? std::string() : g_callsA.back();
}

// A write that fails (here a read-only ini, which still reads) leaves the file,
// the table and the last notice on the stored value, and moves no key binding.
static void Test_FailedWriteKeepsStored()
{
    const TextPlugin plugin("ConfigEditText_readonly");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    const std::string bytes = plugin.Bytes();
    const std::wstring path = IniPath(name);
    CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));

    ConfigEdit::SetLive(name, "Text", "Plain", "typed");
    const unsigned changes = ConfigEdit::ChangeCount(name);
    ConfigEdit::Commit(name, "Text", "Plain");
    CHECK(plugin.Bytes() == bytes);
    CHECK_STR(TableValue(plugin, "Plain"), "old");
    CHECK(ConfigEdit::ChangeCount(name) != changes);
    CHECK_STR(LastNotice(), "Text.Plain=old");
    CHECK_STR(plugin.Read("Plain"), "old");

    ConfigEdit::SetLive(name, "Text", "Key", "F6");
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK(plugin.Bytes() == bytes);
    CHECK_STR(TableValue(plugin, "Key"), "F5");
    CHECK_STR(LastNotice(), "Text.Key=F5");
    CHECK_STR(plugin.Read("Key"), "F5");
    CHECK(TestDoubles::rebindCalls.empty());
    CHECK(TestDoubles::blockingCalls.empty());

    // The Block toggle stays as it was.
    ConfigEdit::SetBlocking(name, "Text", "Key", false);
    CHECK(plugin.Bytes() == bytes);
    CHECK(ConfigEdit::GetBlocking(name, "Text", "Key"));
    CHECK(TestDoubles::blockingCalls.empty());

    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    TearDownBound(plugin);
}

// A key binding save a UTF-16 ini cannot take writes nothing and moves no key
// binding.
static void Test_Utf16RefusedKeySave()
{
    const TextPlugin plugin("ConfigEditText_refusedkey16");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    const std::string ascii = kBoundIni;
    plugin.Put(Utf16File(std::wstring(ascii.begin(), ascii.end())));
    BackdateFile(name);
    const std::string bytes = plugin.Bytes();

    ConfigEdit::SetLive(name, "Text", "Key", "F6\xef\xbf\xbf");  // U+FFFF
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK(plugin.Bytes() == bytes);
    CHECK_STR(TableValue(plugin, "Key"), "F5");
    CHECK_STR(LastNotice(), "Text.Key=F5");
    CHECK(TestDoubles::rebindCalls.empty());
    CHECK(TestDoubles::blockingCalls.empty());

    TearDownBound(plugin);
}

// While another program holds the ini it can be neither written nor read. The
// schema default is not passed on as if the file held it.
static void Test_LockedIniLeavesThingsAsTheyAre()
{
    const TextPlugin plugin("ConfigEditText_locked");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    const std::string bytes = plugin.Bytes();
    const HANDLE held = CreateFileW(IniPath(name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);

    ConfigEdit::SetLive(name, "Text", "Key", "F6");
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK_STR(TableValue(plugin, "Key"), "F6");
    CHECK(g_callsA.size() == 1); // the live one only
    CHECK_STR(LastNotice(), "Text.Key=F6");

    // Last, so a default kept by this save would still be there afterwards.
    ConfigEdit::SetLive(name, "Text", "Plain", "typed");
    ConfigEdit::Commit(name, "Text", "Plain");
    CHECK_STR(TableValue(plugin, "Plain"), "typed");
    CHECK(g_callsA.size() == 2);
    CHECK_STR(LastNotice(), "Text.Plain=typed");
    CHECK(TestDoubles::rebindCalls.empty());
    CHECK(TestDoubles::blockingCalls.empty());

    CloseHandle(held);
    CHECK(plugin.Bytes() == bytes);
    CHECK_STR(plugin.Read("Plain"), "old"); // nothing was cached while held
    CHECK_STR(plugin.Read("Key"), "F5");
    TearDownBound(plugin);
}

static const char* const kCannotHold  = "Not saved: this text can't be stored in the settings file.";
static const char* const kWriteFailed = "Not saved: the settings file couldn't be written.";

static std::string SaveError(const TextPlugin& plugin, const char* key)
{
    const char* text = ConfigEdit::SaveErrorText(plugin.name.c_str(), "Text", key);
    return text ? text : "";
}

// What the Config tab does on Enter in a text field: the change and the save,
// then both again as the field is left. The second pass sends the same text.
static void PressEnter(const TextPlugin& plugin, const char* key, const char* typed)
{
    for (int pass = 0; pass < 2; ++pass)
    {
        ConfigEdit::SetLive(plugin.name.c_str(), "Text", key, typed);
        ConfigEdit::Commit(plugin.name.c_str(), "Text", key);
    }
}

// Text the ini cannot hold gets its own line, which outlasts the second save
// on Enter, a save of the restored value and the page being opened again.
static void Test_SaveErrorForRefusedText()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_errrefused");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    CHECK_STR(SaveError(plugin, "Plain"), "");

    PressEnter(plugin, "Plain", "\xe4\xb8\xad");
    CHECK_STR(SaveError(plugin, "Plain"), kCannotHold);
    CHECK_STR(SaveError(plugin, "Key"), "");
    ConfigEdit::Commit(name, "Text", "Plain"); // unchanged: "old" again
    ConfigEdit::Load(name);
    CHECK_STR(SaveError(plugin, "Plain"), kCannotHold);
    CHECK(ConfigEdit::SaveErrorText(name, "text", "PLAIN") != nullptr);

    // A plugin write of the value the file already holds ends the line.
    plugin.self.config->WriteString(&plugin.self, "Text", "Plain", "old");
    CHECK_STR(SaveError(plugin, "Plain"), "");

    // Changed by the player, before any save.
    ConfigEdit::SetLive(name, "Text", "Plain", "next");
    CHECK_STR(SaveError(plugin, "Plain"), "");
    ConfigEdit::Commit(name, "Text", "Plain");
    CHECK_STR(SaveError(plugin, "Plain"), "");

    // Changed by the plugin.
    PressEnter(plugin, "Plain", "\xe4\xb8\xad");
    plugin.self.config->WriteString(&plugin.self, "Text", "Plain", "its own");
    CHECK_STR(SaveError(plugin, "Plain"), "");

    TearDownBound(plugin);
}

// No line for a save that happens, for one with nothing to write, or for a
// value stored trimmed.
static void Test_NoSaveErrorWithoutAFailure()
{
    const TextPlugin plugin("ConfigEditText_errnone");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);

    PressEnter(plugin, "Plain", "typed");
    CHECK_STR(SaveError(plugin, "Plain"), "");
    PressEnter(plugin, "Plain", "  padded  ");
    CHECK_STR(TableValue(plugin, "Plain"), "padded");
    CHECK_STR(SaveError(plugin, "Plain"), "");
    ConfigEdit::SetBlocking(name, "Text", "Key", false);
    CHECK_STR(SaveError(plugin, "Key"), "");

    // Unchanged values are not written, so a read-only ini is no failure.
    CHECK(SetFileAttributesW(IniPath(name).c_str(), FILE_ATTRIBUTE_READONLY));
    PressEnter(plugin, "Plain", "padded");
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK_STR(SaveError(plugin, "Plain"), "");
    CHECK_STR(SaveError(plugin, "Key"), "");

    SetFileAttributesW(IniPath(name).c_str(), FILE_ATTRIBUTE_NORMAL);
    TearDownBound(plugin);
}

// A read-only ini: text, key and Block toggle each say it could not be written.
static void Test_SaveErrorForReadOnlyIni()
{
    const TextPlugin plugin("ConfigEditText_errreadonly");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    const std::wstring path = IniPath(name);
    CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));

    PressEnter(plugin, "Plain", "typed");
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);
    ConfigEdit::SetBlocking(name, "Text", "Key", false);
    CHECK_STR(SaveError(plugin, "Key"), kWriteFailed);

    // A toggle that saves takes its own line with it.
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    ConfigEdit::SetBlocking(name, "Text", "Key", false);
    CHECK_STR(SaveError(plugin, "Key"), "");

    // A key that saves also takes the toggle's: the toggle shows what is saved.
    CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));
    ConfigEdit::SetBlocking(name, "Text", "Key", true);
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    ConfigEdit::SetLive(name, "Text", "Key", "F6");
    CHECK_STR(SaveError(plugin, "Key"), "");
    CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK_STR(SaveError(plugin, "Key"), kWriteFailed);
    CHECK_STR(TableValue(plugin, "Key"), "F5");

    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    TearDownBound(plugin);
}

// A held ini, where the field keeps the typed text: it was not written, also
// when it is text the ini could not hold, since what it holds is not known.
static void Test_SaveErrorForLockedIni()
{
    const TextPlugin plugin("ConfigEditText_errlocked");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    HANDLE held = CreateFileW(IniPath(name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);

    PressEnter(plugin, "Plain", "typed");
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);
    CHECK_STR(TableValue(plugin, "Plain"), "typed");
    PressEnter(plugin, "Plain", "\xe4\xb8\xad");
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);

    // The same text saved once the ini is free: a save with nothing changed in
    // the tab still ends the line.
    PressEnter(plugin, "Plain", "typed");
    PressEnter(plugin, "Key", "F6");
    CloseHandle(held);
    ConfigEdit::SetLive(name, "Text", "Plain", "typed");
    ConfigEdit::Commit(name, "Text", "Plain");
    CHECK_STR(SaveError(plugin, "Plain"), "");

    // The toggle saving says nothing about the key beside it.
    CHECK_STR(SaveError(plugin, "Key"), kWriteFailed);
    ConfigEdit::SetBlocking(name, "Text", "Key", false);
    CHECK_STR(SaveError(plugin, "Key"), kWriteFailed);

    TearDownBound(plugin);
}

// Unloading a plugin, which a reload does too, drops its lines and no other's.
static void Test_SaveErrorGoesWithThePlugin()
{
    const TextPlugin plugin("ConfigEditText_errunload");
    const TextPlugin other("ConfigEditText_errstays");
    SetUpBound(other);
    SetUpBound(plugin);
    CHECK(SetFileAttributesW(IniPath(plugin.name.c_str()).c_str(), FILE_ATTRIBUTE_READONLY));
    CHECK(SetFileAttributesW(IniPath(other.name.c_str()).c_str(), FILE_ATTRIBUTE_READONLY));

    PressEnter(plugin, "Plain", "typed");
    ConfigEdit::SetBlocking(plugin.name.c_str(), "Text", "Key", false);
    PressEnter(other, "Plain", "typed");
    ModLoaderLogger::ForgetPluginSchema(&plugin.self, nullptr);
    CHECK_STR(SaveError(plugin, "Plain"), "");
    CHECK_STR(SaveError(plugin, "Key"), "");
    CHECK_STR(SaveError(other, "Plain"), kWriteFailed);

    // Also for a plugin with no schema left to forget.
    PressEnter(plugin, "Plain", "typed");
    ModLoaderLogger::ForgetPluginSchema(&plugin.self, nullptr);
    CHECK_STR(SaveError(plugin, "Plain"), "");

    SetFileAttributesW(IniPath(plugin.name.c_str()).c_str(), FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW(IniPath(other.name.c_str()).c_str(), FILE_ATTRIBUTE_NORMAL);
    ModLoaderLogger::ForgetPluginSchema(&other.self, nullptr);
    TearDownBound(plugin);
}

// A player who then picks the value the file already holds has nothing unsaved.
// A save with no change before it, as when a slider is let go, keeps the line.
static void Test_SaveErrorEndsOnTheStoredValue()
{
    const TextPlugin plugin("ConfigEditText_errback");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    const std::wstring path = IniPath(name);
    CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));

    PressEnter(plugin, "Plain", "typed");
    PressEnter(plugin, "Key", "F6");
    CHECK_STR(TableValue(plugin, "Key"), "F5");
    ConfigEdit::Commit(name, "Text", "Plain");
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);
    CHECK_STR(SaveError(plugin, "Key"), kWriteFailed);

    ConfigEdit::SetLive(name, "Text", "Key", "F5");
    CHECK_STR(SaveError(plugin, "Key"), "");
    ConfigEdit::Commit(name, "Text", "Key");
    CHECK_STR(SaveError(plugin, "Key"), "");
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);
    PressEnter(plugin, "Plain", "old");
    CHECK_STR(SaveError(plugin, "Plain"), "");

    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    TearDownBound(plugin);
}

static const IPluginSelf* g_echoSelf = nullptr;

static void OnChangedWriteBack(const char* section, const char* key, const char* value)
{
    g_echoSelf->config->WriteString(g_echoSelf, section, key, value);
}

// A handler that writes back whatever it is passed, the restored value too, does
// not end the line for the save that failed.
static void Test_SaveErrorOutlastsAHandlerWritingBack()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_errecho");
    SetUpBound(plugin);
    g_echoSelf = &plugin.self;
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&plugin.self, OnChangedWriteBack);

    PressEnter(plugin, "Plain", "\xe4\xb8\xad");
    CHECK_STR(TableValue(plugin, "Plain"), "old");
    CHECK_STR(SaveError(plugin, "Plain"), kCannotHold);

    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&plugin.self, OnChangedWriteBack);
    TearDownBound(plugin);
}

// A plugin write ends the line of the key it wrote, also when the table already
// held that text, and of no other key.
static void Test_PluginWriteEndsItsOwnSaveError()
{
    const TextPlugin plugin("ConfigEditText_errplugin");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    HANDLE held = CreateFileW(IniPath(name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    PressEnter(plugin, "Plain", "typed");
    CloseHandle(held);
    CHECK_STR(TableValue(plugin, "Plain"), "typed");

    CHECK(plugin.self.config->WriteString(&plugin.self, "Text", "Other", "its own"));
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);

    CHECK(plugin.self.config->WriteString(&plugin.self, "Text", "Plain", "typed"));
    CHECK_STR(SaveError(plugin, "Plain"), "");

    TearDownBound(plugin);
}

// Refused text is refused as such when there is no ini file yet.
static void Test_SaveErrorForRefusedTextWithoutIni()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_errnofile");
    SetUpBound(plugin);
    const std::wstring path = IniPath(plugin.name.c_str());
    CHECK(DeleteFileW(path.c_str()));

    PressEnter(plugin, "Plain", "\xe4\xb8\xad");
    CHECK_STR(SaveError(plugin, "Plain"), kCannotHold);
    CHECK(GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES);

    TearDownBound(plugin);
}

// A save that finds no entry to write, here for a key too long for the table,
// says nothing was written.
static void Test_SaveErrorWithNothingToSaveFrom()
{
    const TextPlugin plugin("ConfigEditText_errnoentry");
    const char* const name = plugin.name.c_str();
    SetUpBound(plugin);
    const std::string bytes = plugin.Bytes();
    const std::string longKey(70, 'k');

    ConfigEdit::SetLive(name, "Text", longKey.c_str(), "typed");
    ConfigEdit::Commit(name, "Text", longKey.c_str());
    CHECK_STR(SaveError(plugin, longKey.c_str()), kWriteFailed);
    CHECK(plugin.Bytes() == bytes);

    TearDownBound(plugin);
}

// The profile API reads some text back differently than it was written. After
// such a save the table, the last notice and a key binding take what the plugin
// reads.
static void Test_SaveTakesWhatThePluginReads()
{
    const struct { const char* typed; const char* read; } cases[] = {
        { "  spaced out  ", "spaced out" },
        { "\"quoted\"",     "quoted" },
        { "'single'",       "single" },
        { "tail\t",         "tail" },
    };
    for (const auto& value : cases)
    {
        const TextPlugin plugin("ConfigEditText_trimmed");
        SetUpBound(plugin);
        ConfigEdit::SetLive(plugin.name.c_str(), "Text", "Plain", value.typed);
        ConfigEdit::Commit(plugin.name.c_str(), "Text", "Plain");
        CHECK_STR(plugin.Read("Plain"), value.read);
        CHECK_STR(TableValue(plugin, "Plain"), value.read);
        CHECK_STR(LastNotice(), std::string("Text.Plain=") + value.read);
        TearDownBound(plugin);
    }

    const struct { const char* typed; const char* read; } keys[] = {
        { "  F6  ",  "F6" },
        { "\"F7\"",  "F7" },
    };
    for (const auto& value : keys)
    {
        const TextPlugin plugin("ConfigEditText_trimmedkey");
        SetUpBound(plugin);
        ConfigEdit::SetLive(plugin.name.c_str(), "Text", "Key", value.typed);
        ConfigEdit::Commit(plugin.name.c_str(), "Text", "Key");
        CHECK_STR(plugin.Read("Key"), value.read);
        CHECK_STR(TableValue(plugin, "Key"), value.read);
        CHECK_STR(LastNotice(), std::string("Text.Key=") + value.read);
        CHECK(TestDoubles::rebindCalls.size() == 1);
        if (TestDoubles::rebindCalls.size() == 1)
        {
            CHECK_STR(TestDoubles::rebindCalls[0].oldCombo, "F5");
            CHECK_STR(TestDoubles::rebindCalls[0].newCombo, value.read);
        }
        CHECK(TestDoubles::blockingCalls.size() == 2);
        if (TestDoubles::blockingCalls.size() == 2)
        {
            CHECK_STR(TestDoubles::blockingCalls[1].combo, value.read);
            CHECK(TestDoubles::blockingCalls[1].blocking);
        }
        TearDownBound(plugin);
    }
}

// A value too long for the table is shown cut after a whole character, and
// saving it unchanged leaves the file alone.
static void Test_ConfigTabCutsAtWholeCharacters()
{
    const TextPlugin plugin("ConfigEditText_cut16");
    plugin.Put(Utf16File(L"[Text]\r\nPlain=" + std::wstring(300, L'\x4e2d') + L"\r\n"));
    std::string whole;
    for (int i = 0; i < 255; ++i)
        whole += "\xe4\xb8\xad";
    CHECK_STR(Shown(plugin, "Plain"), whole);

    const std::string bytes = plugin.Bytes();
    plugin.Save("Plain", Shown(plugin, "Plain").c_str());
    CHECK(plugin.Bytes() == bytes);

    // Text passed on from the tab is cut the same way.
    const std::string typed = whole + "\xe4\xb8\xad\xe4\xb8\xad";
    ConfigEdit::SetLive(plugin.name.c_str(), "Text", "Plain", "");
    ConfigEdit::SetLive(plugin.name.c_str(), "Text", "Plain", typed.c_str());
    CHECK_STR(TableValue(plugin, "Plain"), whole);
}

// The Config tab and the plugin see the same text, whichever of them wrote it,
// in both kinds of ini.
static void Test_TabAndPluginAgree()
{
    const std::string untouched = "caf\xc3\xa9 \xe2\x82\xac";
    for (const bool utf16 : { false, true })
    {
        if (!utf16 && !Needs1252())
            continue;
        printf("    %s\n", utf16 ? "utf16" : "code page");
        const TextPlugin plugin(utf16 ? "ConfigEditText_agree16" : "ConfigEditText_agree");
        const std::string line = utf16 ? Utf16File(L"Ansi=caf\x00e9 \x20ac\r\n").substr(2)
                                       : std::string("Ansi=caf\xe9 \x80\r\n");
        plugin.Put(utf16 ? Utf16File(L"[Text]\r\nPlain=old\r\nAnsi=caf\x00e9 \x20ac\r\n")
                         : "[Text]\r\nPlain=old\r\n" + line);
        plugin.Register();

        // Typed in the tab.
        const char* typed = "d\xc3\xa9j\xc3\xa0 \xc3\xbc";
        plugin.Save("Plain", typed);
        CHECK_STR(plugin.Read("Plain"), typed);
        plugin.Register();
        CHECK_STR(plugin.Read("Plain"), typed);
        CHECK_STR(Shown(plugin, "Plain"), typed);

        // Written by the plugin, and through the helper the settings interface
        // sets with.
        for (const bool byPlugin : { true, false })
        {
            const char* written = byPlugin ? "ma\xc3\xaetre \xc3\x9f" : "gar\xc3\xa7on \xc2\xa3";
            CHECK(byPlugin
                ? plugin.self.config->WriteString(&plugin.self, "Text", "Plain", written)
                : ModLoaderLogger::WriteStringForPlugin(plugin.name.c_str(), "Text", "Plain", written) ==
                      ModLoaderLogger::IniWrite::Written);
            char value[sizeof(ConfigEdit::Entry::value)] = {};
            CHECK(ConfigEdit::Get(plugin.name.c_str(), "Text", "Plain", value, sizeof(value)));
            CHECK_STR(value, written); // the open table
            CHECK_STR(Shown(plugin, "Plain"), written); // read from the file

            // Saved without a change.
            const std::string bytes = plugin.Bytes();
            BackdateFile(plugin.name.c_str());
            const FILETIME before = LastWrite(plugin.name.c_str());
            ConfigEdit::Commit(plugin.name.c_str(), "Text", "Plain");
            CHECK(SameTime(LastWrite(plugin.name.c_str()), before));
            CHECK(plugin.Bytes() == bytes);
            CHECK_STR(plugin.Read("Plain"), written);
        }

        // A value nobody edited keeps its bytes through a restart.
        plugin.Register();
        CHECK(Contains(plugin.Bytes(), line));
        CHECK_STR(plugin.Read("Ansi"), untouched);
        CHECK_STR(Shown(plugin, "Ansi"), untouched);
    }
}

// A handler that clamps the value it was just told about, through the
// IPluginConfig a plugin really has. Commit persists the table, so it is the
// clamped value that reaches the file, not the one the page tried to set.
static void Test_ClampedValueIsPersisted()
{
    FreshPluginA();
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedClampViaWrite);

    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "80");
    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "50");
    CHECK_STR(DiskValue(kPluginA, "Drone", "Speed"), "50"); // the plugin's own write

    ConfigEdit::Commit(kPluginA, "Drone", "Speed");
    CHECK_STR(DiskValue(kPluginA, "Drone", "Speed"), "50");
    CHECK(g_callsA.size() == 1); // the plugin's write does not notify again

    UI::PluginPanelRegistry::UnregisterOnConfigChanged(&g_selfA, OnChangedClampViaWrite);
}

// A hand-edited INI that spells a section or key in another case still applies
// its Block state when the plugin is loaded: INI names are case-insensitive.
static void Test_BlockStateIgnoresCase()
{
    DeleteFileW(IniPath(kPluginA).c_str());
    WriteDisk(kPluginA, "input", "boost", "F5");
    WriteDisk(kPluginA, "input", "BOOSTBLOCKING", "1");
    TestDoubles::ResetRecordedCalls();
    ConfigEdit::Load(kPluginA);

    CHECK(TestDoubles::blockingCalls.size() == 1);
    if (TestDoubles::blockingCalls.size() == 1)
    {
        CHECK_STR(TestDoubles::blockingCalls[0].owner, std::string(kPluginA) + "|Input|Boost");
        CHECK_STR(TestDoubles::blockingCalls[0].combo, "F5");
        CHECK(TestDoubles::blockingCalls[0].blocking);
    }
    CHECK(ConfigEdit::GetBlocking(kPluginA, "Input", "Boost"));

    // Same file, no Block flag: applied as not blocking.
    DeleteFileW(IniPath(kPluginA).c_str());
    WriteDisk(kPluginA, "input", "boost", "F5");
    TestDoubles::ResetRecordedCalls();
    ConfigEdit::Load(kPluginA);
    CHECK(TestDoubles::blockingCalls.size() == 1);
    if (TestDoubles::blockingCalls.size() == 1)
        CHECK(!TestDoubles::blockingCalls[0].blocking);
}

// IPluginConfig's own pair registers on the same list as IPluginUIEvents, so a
// callback given to both is called once, and either can take it off.
static void Test_ConfigInterfaceNotice()
{
    FreshPluginA();
    g_callsA.clear();
    IPluginConfig* config = ModLoaderLogger::GetPluginConfig();

    config->RegisterOnChanged(&g_selfA, OnChangedA);
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "20");
    CHECK(g_callsA.size() == 1);

    g_callsA.clear();
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedA);
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "21");
    CHECK(g_callsA.size() == 1);
    CHECK(!g_callsA.empty() && g_callsA[0] == "Drone.Speed=21");

    config->UnregisterOnChanged(&g_selfA, OnChangedA);
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "22");
    CHECK(g_callsA.size() == 1);
}

// When a plugin is unloaded the loader forgets the callbacks it still had
// registered; the plugin next to it keeps its own.
static void Test_CallbackPurgedOnUnload()
{
    FreshPluginA();
    DeleteFileW(IniPath(kPluginB).c_str());
    WriteDisk(kPluginB, "Sec", "K", "1");
    ConfigEdit::Load(kPluginB);

    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedA);
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfB, OnChangedB);

    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "11");
    ConfigEdit::SetLive(kPluginB, "Sec", "K", "2");
    CHECK(g_callsA.size() == 1);
    CHECK(g_callsB.size() == 1);

    // The plugin is unloaded without having unregistered.
    ConfigNotify::Forget(&g_selfA);

    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "12");
    ConfigEdit::SetLive(kPluginB, "Sec", "K", "3");
    CHECK(g_callsA.size() == 1); // not called into the unloaded plugin
    CHECK(g_callsB.size() == 2);
    CHECK_STR(Get(kPluginA, "Drone", "Speed"), "12"); // the value still changed

    // The slot is kept across an unload, so a reloaded plugin registers afresh.
    UI::PluginPanelRegistry::RegisterOnConfigChanged(&g_selfA, OnChangedA);
    ConfigEdit::SetLive(kPluginA, "Drone", "Speed", "13");
    CHECK(g_callsA.size() == 2);

    ConfigNotify::Forget(&g_selfA);
    ConfigNotify::Forget(&g_selfB);
    DeleteFileW(IniPath(kPluginB).c_str());
}

// The test above proves the purge works; this one proves the loader calls it.
// plugin_manager.cpp cannot be linked into a console program (it is the plugin
// loader), so its paths that unmap a plugin -- unload all, unload one,
// reload -- are read as source. Each must call ForgetRegistrations before
// FreeLibrary, since afterwards the callback's address is freed memory, and
// ForgetRegistrations must call ConfigNotify::Forget. Delete any one call and
// this fails.
static std::string StripLineComments(const std::string& src)
{
    std::string out;
    for (size_t pos = 0; pos < src.size();)
    {
        size_t eol = src.find('\n', pos);
        if (eol == std::string::npos) eol = src.size();
        std::string line = src.substr(pos, eol - pos);
        const size_t c = line.find("//");
        if (c != std::string::npos) line.erase(c);
        out += line;
        out += '\n';
        pos = eol + 1;
    }
    return out;
}

// Text of the function whose definition starts with signature, up to its
// closing brace (a tab-indented "}" line; the functions sit in a namespace).
// A forward declaration (the signature then ';') is not the definition.
static std::string FunctionBody(const std::string& src, const char* signature)
{
    size_t start = src.find(signature);
    while (start != std::string::npos && src.compare(start + strlen(signature), 1, ";") == 0)
        start = src.find(signature, start + 1);
    if (start == std::string::npos) return "";
    const size_t end = src.find("\n\t}", start);
    return end == std::string::npos ? "" : src.substr(start, end - start);
}

static void Test_UnloadPathsPurgeCallbacks()
{
    // <solution>\build\tests\config_edit_tests.exe: the exe's name, then tests, then build.
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring path = exe;
    for (int up = 0; up < 3; ++up)
        path.erase(path.find_last_of(L"\\/"));
    path += L"\\StarRupture-ModLoader-Core\\plugins\\plugin_manager.cpp";

    std::ifstream in(path.c_str(), std::ios::binary);
    CHECK(in.good());
    const std::string src = StripLineComments(
        std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));

    // Every unload frees through FreeShutDownPlugin, which drops what the
    // plugin registered before it waits at the call gate, and again with no
    // call running, in case a running call registered more.
    const std::string freeShutDown = FunctionBody(src, "static bool FreeShutDownPlugin(LoadedPlugin& p, DWORD waitMs)");
    const size_t forgetFirst = freeShutDown.find("ForgetRegistrations(p, p.hadHooks);");
    const size_t gated       = freeShutDown.find("FreePluginDll(p.hModule, &p.self,");
    CHECK(forgetFirst != std::string::npos);
    CHECK(gated != std::string::npos);
    CHECK(forgetFirst < gated);
    CHECK(freeShutDown.find("ForgetRegistrations(p, p.hadHooks);", gated) != std::string::npos);
    // ...and a free that did not happen keeps the module in the record.
    const size_t kept    = freeShutDown.find("if (!freed)", gated);
    const size_t cleared = freeShutDown.find("p.hModule = nullptr", gated);
    CHECK(kept != std::string::npos);
    CHECK(cleared != std::string::npos);
    CHECK(kept < cleared);

    for (const char* signature : { "void UnloadAllPlugins()", "bool UnloadPlugin(int index, std::string* refusal)",
             "bool ReloadPlugin(int index, std::string* refusal)", "static bool ShutDownAndFree(LoadedPlugin& p)" })
    {
        printf("    %s\n", signature);
        const std::string body = FunctionBody(src, signature);
        CHECK(!body.empty());
        CHECK(body.find("FreeShutDownPlugin(") != std::string::npos);
    }
    // The plugin manager unmaps nothing itself.
    CHECK(src.find("FreeLibrary(") == std::string::npos);

    // ForgetRegistrations drops the plugin's OnConfigChanged callbacks.
    const std::string forget = FunctionBody(src, "static void ForgetRegistrations(LoadedPlugin& p, bool hadHooks)");
    const size_t dropped = forget.find("ConfigNotify::Forget(&p.self);");
    CHECK(dropped != std::string::npos);
    CHECK(dropped < forget.find("#ifdef MODLOADER_CLIENT_BUILD"));   // on every build
    // ...and the schema, by the plugin and its DLL.
    const size_t schema = forget.find("ModLoaderLogger::ForgetPluginSchema(&p.self, p.hModule);");
    CHECK(schema != std::string::npos);
    CHECK(schema < forget.find("#ifdef MODLOADER_CLIENT_BUILD"));

    // A plugin refused at the hook scan had the config interface: what it can
    // have registered is dropped while the record still has the module, before
    // the DLL is freed. The hooks are noted only past the scan, so on a first
    // start nothing goes by name alone.
    const std::string init = FunctionBody(src, "static bool InitPluginRecord(LoadedPlugin& plugin)");
    const size_t refusedAt = init.find("if (!resolved)");
    CHECK(refusedAt != std::string::npos);
    const std::string refused = refusedAt == std::string::npos
        ? "" : init.substr(refusedAt, init.find("return false;", refusedAt) - refusedAt);
    const size_t refusedDrop   = refused.find("ForgetRegistrations(plugin, plugin.hadHooks);");
    const size_t refusedEntry  = refused.find("ForgetEntryPoints(plugin);");
    const size_t refusedFree   = refused.find("FreeRefusedRecord(");
    CHECK(refusedDrop != std::string::npos);
    CHECK(refusedFree != std::string::npos);
    CHECK(refusedDrop < refusedEntry);
    CHECK(refusedEntry < refusedFree);
    // The helper holds the mark across the free.
    const std::string freeRecord = FunctionBody(src, "static void FreeRefusedRecord(");
    const size_t marked   = freeRecord.find("rec.isUnloading = true;");
    const size_t freeing  = freeRecord.find("FreeRefused(module, listed, path, true);");
    const size_t unmarked = freeRecord.find("rec.isUnloading = false;");
    CHECK(marked != std::string::npos);
    CHECK(freeing != std::string::npos);
    CHECK(unmarked != std::string::npos);
    CHECK(marked < freeing);
    CHECK(freeing < unmarked);

    // The DLL is listed before it is first handed self: by the load-hooks
    // phase, or by PluginInit.
    const size_t listed    = init.find("ModLoaderLogger::PluginDllLoaded(&plugin.self, plugin.hModule);");
    const size_t loadHooks = init.find("RunLoadHooksPhase(plugin)");
    const size_t started   = init.find("CallInitSEH(plugin.init, &plugin.self)");
    CHECK(listed != std::string::npos);
    CHECK(loadHooks != std::string::npos);
    CHECK(started != std::string::npos);
    CHECK(listed < loadHooks);
    CHECK(listed < started);
    const size_t hooksNoted = init.find("plugin.hadHooks       = true;");
    CHECK(hooksNoted != std::string::npos);
    CHECK(refusedAt < hooksNoted);
    CHECK(init.find("ForgetPluginSchema(") == std::string::npos);   // one drop, in ForgetRegistrations

    // Every free goes through FreePluginDll, which takes the DLL off the
    // config manager's list only once the free goes ahead, after whileIdle.
    const std::string freeDll = FunctionBody(src, "static bool FreePluginDll(");
    const size_t gate     = freeDll.find("PluginCallGate::FreeWhenIdle(");
    const size_t idleStep = freeDll.find("whileIdle();", gate);
    CHECK(gate != std::string::npos && idleStep != std::string::npos);
    CHECK(freeDll.find("PluginDllGone(listed)", idleStep) != std::string::npos);
    const auto uses = [&src](const std::string& call)
    {
        size_t count = 0;
        for (size_t at = src.find(call); at != std::string::npos; at = src.find(call, at + 1))
            ++count;
        return count;
    };
    CHECK(uses("PluginCallGate::FreeWhenIdle(") == 1);
    CHECK(uses("PluginDllGone(") == 1);
    CHECK(uses("FreeLibrary(") == 0);

    // The schema lookups made for one plugin ask by the plugin and its DLL.
    CHECK(init.find("UI::ModLoaderWindow::LoadBlockingStateForPlugin(&plugin.self, plugin.hModule);")
        != std::string::npos);
    CHECK(src.find("ModLoaderLogger::GetPluginSchema(&p->self, p->hModule)") != std::string::npos);
}

// A schema is the plugin's own memory, here one page of it. Freeing the
// "module" takes all access to the page away, so a later read of it faults.
static const char* const kGatePlugin = "ConfigEditTestGate";
static const SIZE_T kGatePageSize = 4096;

static const char* const kGateText[3][3] = // section, key, default
{
    { "Gate", "Number", "1.5" },
    { "Gate", "Count",  "7"   },
    { "Gate", "Label",  "abc" },
};

struct GatePage
{
    ConfigSchema schema;
    ConfigEntry  entries[3];
    char         text[3][3][16];
};

struct GateRead
{
    const ConfigSchema* schema = nullptr;
    int  matched = 0;
    bool faulted = false;
};

static void*             s_gatePage = nullptr;
static std::atomic<bool> s_gateReadDone{ false };
static bool              s_gateReadDoneAtFree = false;
static int               s_gateFrees = 0;

static void FreeGatePage(HMODULE)
{
    s_gateReadDoneAtFree = s_gateReadDone.load();
    DWORD old = 0;
    if (VirtualProtect(s_gatePage, kGatePageSize, PAGE_NOACCESS, &old))
        ++s_gateFrees;
}

static DWORD PageProtection(const void* page)
{
    MEMORY_BASIC_INFORMATION info = {};
    VirtualQuery(page, &info, sizeof(info));
    return info.Protect;
}

static const ConfigSchema* BuildGatePage(void* memory)
{
    GatePage* page = static_cast<GatePage*>(memory);
    const ConfigValueType types[3] = { ConfigValueType::Float, ConfigValueType::Integer, ConfigValueType::String };
    for (int i = 0; i < 3; ++i)
    {
        for (int j = 0; j < 3; ++j)
            strcpy_s(page->text[i][j], kGateText[i][j]);
        page->entries[i] = { page->text[i][0], page->text[i][1], types[i], page->text[i][2],
                             page->text[i][2], 0.0f, 0.0f };
    }
    page->schema = { page->entries, 3 };
    return &page->schema;
}

// Handles only an access violation at an address inside the page.
static int FaultInPage(const EXCEPTION_POINTERS* info, const void* page)
{
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record->NumberParameters < 2)
        return EXCEPTION_CONTINUE_SEARCH;
    const ULONG_PTR at = record->ExceptionInformation[1];
    const ULONG_PTR base = reinterpret_cast<ULONG_PTR>(page);
    return at >= base && at < base + kGatePageSize ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

static void ReadGateSchema(const void* page, GateRead* read)
{
    if (!read->schema) return;
    __try
    {
        for (int i = 0; i < read->schema->entryCount; ++i)
        {
            const ConfigEntry& entry = read->schema->entries[i];
            if (strcmp(entry.section, kGateText[i][0]) == 0) ++read->matched;
            if (strcmp(entry.key, kGateText[i][1]) == 0) ++read->matched;
            if (strcmp(entry.defaultValue, kGateText[i][2]) == 0) ++read->matched;
        }
    }
    __except (FaultInPage(GetExceptionInformation(), page))
    {
        read->faulted = true;
    }
}

// Looks the schema up, stops while the plugin goes away, then reads it. With
// gated, it holds a call gate scope from before the lookup to after the read.
static void ReadAcrossUnload(bool gated, const void* page, HANDLE lookedUp, HANDLE carryOn, GateRead* read)
{
    std::optional<PluginCallGate::Scope> scope;
    if (gated) scope.emplace();
    read->schema = ModLoaderLogger::GetPluginSchema(kGatePlugin);
    SetEvent(lookedUp);
    if (WaitForSingleObject(carryOn, 10000) != WAIT_OBJECT_0)
        return;
    ReadGateSchema(page, read);
    s_gateReadDone = true;
}

static void RunSchemaReadAcrossUnload(bool gated)
{
    void* page = VirtualAlloc(nullptr, kGatePageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    HANDLE lookedUp = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE carryOn = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CHECK(page && lookedUp && carryOn);
    if (!page || !lookedUp || !carryOn) return;

    IPluginSelf self = {};
    self.name = kGatePlugin;
    self.config = ModLoaderLogger::GetPluginConfig();
    const ConfigSchema* schema = BuildGatePage(page);
    CHECK(self.config->InitializeFromSchema(&self, schema));

    s_gatePage = page;
    s_gateReadDone = false;
    s_gateReadDoneAtFree = false;
    s_gateFrees = 0;
    PluginCallGate::SetFreeStep(FreeGatePage);
    static char fakeModuleByte;
    const HMODULE fakeModule = reinterpret_cast<HMODULE>(&fakeModuleByte);

    GateRead read;
    std::thread reader(ReadAcrossUnload, gated, page, lookedUp, carryOn, &read);
    CHECK(WaitForSingleObject(lookedUp, 10000) == WAIT_OBJECT_0);

    // The order the loader unloads in: forget the schema, then free the module.
    ModLoaderLogger::ForgetPluginSchema(&self, nullptr);
    CHECK(ModLoaderLogger::GetPluginSchema(kGatePlugin) == nullptr);
    if (gated)
    {
        CHECK(!PluginCallGate::FreeWhenIdle(fakeModule, kGatePlugin, 50));
        CHECK(s_gateFrees == 0);
        CHECK(PageProtection(page) == PAGE_READWRITE);
        SetEvent(carryOn);
        CHECK(PluginCallGate::FreeWhenIdle(fakeModule, kGatePlugin, 5000));
    }
    else
    {
        CHECK(PluginCallGate::FreeWhenIdle(fakeModule, kGatePlugin, 5000));
        CHECK(s_gateFrees == 1);
        SetEvent(carryOn);
    }
    reader.join();
    PluginCallGate::SetFreeStep(nullptr);

    CHECK(read.schema == schema);
    CHECK(s_gateFrees == 1);
    CHECK(PageProtection(page) == PAGE_NOACCESS);
    CHECK(s_gateReadDoneAtFree == gated);
    CHECK(read.faulted == !gated);
    CHECK(read.matched == (gated ? 9 : 0));

    DeleteFileW(IniPath(kGatePlugin).c_str());
    CloseHandle(lookedUp);
    CloseHandle(carryOn);
    VirtualFree(page, 0, MEM_RELEASE);
}

// A reader holding the call gate keeps the schema's module from being freed
// until its last read.
static void Test_GateCoversASchemaRead()
{
    RunSchemaReadAcrossUnload(true);
}

// The control: without the gate the free goes through between the lookup and
// the read, and the guarded page catches the read.
static void Test_UngatedSchemaReadFaults()
{
    RunSchemaReadAcrossUnload(false);
}

// Choice entries carry their choices in description after the first '|'.
static void Test_ChoicesFromDescription()
{
    const ConfigEntry plain  = { "S", "K", ConfigValueType::Choice, "A", "Pick one|A| B |c||D|" };
    const ConfigEntry none   = { "S", "K", ConfigValueType::Choice, "A", "No choices here" };
    const ConfigEntry string = { "S", "K", ConfigValueType::String, "A", "Text|A|B" };

    const std::vector<std::string> choices = ConfigEdit::GetChoices(&plain);
    CHECK(choices.size() == 4);
    if (choices.size() == 4)
    {
        CHECK_STR(choices[0], "A");
        CHECK_STR(choices[1], "B"); // trimmed, as GetPrivateProfileString reads it back
        CHECK_STR(choices[2], "c"); // case kept as written
        CHECK_STR(choices[3], "D"); // empty parts skipped
    }
    CHECK(ConfigEdit::GetChoices(&none).empty());
    CHECK(ConfigEdit::GetChoices(&string).empty());
    CHECK(ConfigEdit::GetChoices(nullptr).empty());
}

// Clear compares a Hidden value against its default with SameValue.
static void Test_SameValueComparesNumbers()
{
    CHECK(ConfigEdit::SameValue("-1.000000", "-1"));
    CHECK(ConfigEdit::SameValue("0.500000", "0.5"));
    CHECK(ConfigEdit::SameValue("", ""));
    CHECK(ConfigEdit::SameValue("", nullptr));
    CHECK(ConfigEdit::SameValue("abc", "abc"));
    CHECK(!ConfigEdit::SameValue("0.4000", "-1"));
    CHECK(!ConfigEdit::SameValue("", "-1"));
    CHECK(!ConfigEdit::SameValue("1x", "1"));
    CHECK(!ConfigEdit::SameValue("0.1,0.2", "0.1"));
    CHECK(!ConfigEdit::SameValue("ABC", "abc"));
}

// One running plugin with the settings of kRefusedSchema, as the settings
// interface sees it.
struct BoundSource : ConfigAdmin::Source
{
    std::string name;
    bool Ready() override { return true; }
    std::vector<ConfigAdmin::Plugin> Running() override
    {
        std::vector<ConfigAdmin::Setting> settings;
        for (const ConfigEntry& entry : kRefusedEntries)
            settings.push_back({ entry.section, entry.key, entry.type, entry.defaultValue, entry.description,
                                 entry.rangeMin, entry.rangeMax });
        return { { name, "1.0", settings } };
    }
};

static BoundSource g_boundSource;

static int InterfaceSet(const TextPlugin& plugin, const char* key, const char* value)
{
    g_boundSource.name = plugin.name;
    ConfigAdmin::SetSource(&g_boundSource);
    return ConfigAdmin::Table()->SetSetting(&plugin.self, plugin.name.c_str(), "Text", key, value, 0);
}

static HANDLE HoldIni(const TextPlugin& plugin)
{
    return CreateFileW(IniPath(plugin.name.c_str()).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

// A write through the settings interface ends that setting's "Not saved" line.
static void Test_InterfaceWriteEndsSaveError()
{
    const TextPlugin plugin("ConfigEditText_ifwrite");
    SetUpBound(plugin);

    const HANDLE held = HoldIni(plugin);
    CHECK(held != INVALID_HANDLE_VALUE);
    PressEnter(plugin, "Plain", "typed");
    CHECK_STR(SaveError(plugin, "Plain"), kWriteFailed);
    CloseHandle(held);
    g_callsA.clear();

    CHECK(InterfaceSet(plugin, "Plain", "new") == 0);
    CHECK_STR(SaveError(plugin, "Plain"), "");
    CHECK_STR(TableValue(plugin, "Plain"), "new");
    CHECK(g_callsA.size() == 1);
    CHECK_STR(LastNotice(), "Text.Plain=new");

    TearDownBound(plugin);
}

// One the interface refuses or fails to write is answered by its return code
// alone: no line, and the tab stays on what the file holds. A line already
// there stays.
static void Test_InterfaceFailureLeavesTheTab()
{
    if (!Needs1252())
        return;

    const TextPlugin plugin("ConfigEditText_iffail");
    SetUpBound(plugin);
    const std::string bytes = plugin.Bytes();
    const std::wstring path = IniPath(plugin.name.c_str());

    const auto failBoth = [&](const char* line)
    {
        g_callsA.clear();
        CHECK(InterfaceSet(plugin, "Plain", "\xe4\xb8\xad") == PLUGIN_CONFIG_ADMIN_BAD_VALUE);
        CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));
        CHECK(InterfaceSet(plugin, "Plain", "new") == PLUGIN_CONFIG_ADMIN_WRITE_FAILED);
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        CHECK_STR(SaveError(plugin, "Plain"), line);
        CHECK_STR(TableValue(plugin, "Plain"), "old");
        CHECK(plugin.Bytes() == bytes);
        CHECK(g_callsA.empty());
    };

    failBoth("");

    CHECK(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));
    PressEnter(plugin, "Plain", "typed");
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    failBoth(kWriteFailed);

    TearDownBound(plugin);
}

// ---------------------------------------------------------------------------

// Two loaded plugins can report one name. Each is given its own schema, and
// dropping one leaves the other's.
static void Test_SameNamePluginsKeepTheirOwnSchemas()
{
    // Every static schema here is in this exe. The listed DLLs only have to be
    // real ones that hold no schema.
    const HMODULE own = GetModuleHandleW(nullptr);
    const HMODULE another = GetModuleHandleW(L"kernel32.dll");
    const HMODULE firstDll = GetModuleHandleW(L"ntdll.dll");
    const HMODULE secondDll = GetModuleHandleW(L"kernelbase.dll");
    CHECK(another && firstDll && secondDll);
    const char* const name = "ConfigEditText_twin";
    const TextPlugin first(name);
    const TextPlugin second(name);
    const TextPlugin silent(name);
    ModLoaderLogger::PluginDllLoaded(&first.self, firstDll);
    ModLoaderLogger::PluginDllLoaded(&second.self, secondDll);
    ModLoaderLogger::PluginDllLoaded(&silent.self, another);
    CHECK(first.self.config->InitializeFromSchema(&first.self, &kTextSchema));
    CHECK(second.self.config->InitializeFromSchema(&second.self, &kLanternSchema));

    CHECK(ModLoaderLogger::GetPluginSchema(&first.self, own) == &kTextSchema);
    CHECK(ModLoaderLogger::GetPluginSchema(&second.self, own) == &kLanternSchema);
    CHECK(ModLoaderLogger::GetPluginSchema(&silent.self, another) == nullptr);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == &kLanternSchema);
    // A copy of the loader's self is still that plugin.
    const IPluginSelf copy = first.self;
    CHECK(ModLoaderLogger::GetPluginSchema(&copy, another) == &kTextSchema);

    ModLoaderLogger::ForgetPluginSchema(&second.self, nullptr);
    CHECK(ModLoaderLogger::GetPluginSchema(&second.self, another) == nullptr);
    CHECK(ModLoaderLogger::GetPluginSchema(&first.self, own) == &kTextSchema);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == &kTextSchema);
    ModLoaderLogger::ForgetPluginSchema(&first.self, nullptr);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == nullptr);

    // A schema the second built in memory is in no DLL. It is still the
    // second's when the first goes.
    const std::unique_ptr<ConfigSchema> built = std::make_unique<ConfigSchema>(kTextSchema);
    CHECK(second.self.config->InitializeFromSchema(&second.self, built.get()));
    ModLoaderLogger::ForgetPluginSchema(&first.self, firstDll);
    CHECK(ModLoaderLogger::GetPluginSchema(&second.self, secondDll) == built.get());
    CHECK(ModLoaderLogger::GetPluginSchema(&first.self, firstDll) == nullptr);
    ModLoaderLogger::ForgetPluginSchema(&second.self, secondDll);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == nullptr);

    // With the name shared, an entry that nothing ties to either plugin is
    // neither one's to read, and goes with whichever goes first.
    std::string strayName = name;
    IPluginSelf stray = second.self;
    stray.name = strayName.c_str();
    CHECK(stray.config->InitializeFromSchema(&stray, built.get()));
    CHECK(ModLoaderLogger::GetPluginSchema(&first.self, firstDll) == nullptr);
    CHECK(ModLoaderLogger::GetPluginSchema(&second.self, secondDll) == nullptr);
    ModLoaderLogger::ForgetPluginSchema(&first.self, firstDll);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == nullptr);

    // One tied to a plugin by its DLL alone is that plugin's.
    ModLoaderLogger::PluginDllLoaded(&second.self, own);
    CHECK(stray.config->InitializeFromSchema(&stray, &kLanternSchema));
    CHECK(ModLoaderLogger::GetPluginSchema(&second.self, own) == &kLanternSchema);
    CHECK(ModLoaderLogger::GetPluginSchema(&first.self, firstDll) == nullptr);
    ModLoaderLogger::ForgetPluginSchema(&first.self, firstDll);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == &kLanternSchema);
    ModLoaderLogger::ForgetPluginSchema(&second.self, own);
    CHECK(ModLoaderLogger::GetPluginSchema(name) == nullptr);
    ModLoaderLogger::PluginDllGone(&first.self);
    ModLoaderLogger::PluginDllGone(&second.self);
    ModLoaderLogger::PluginDllGone(&silent.self);

    // A plugin whose name nobody shares registers with its own copy of the name
    // and a schema built in memory.
    const TextPlugin copier("ConfigEditText_copier");
    ModLoaderLogger::PluginDllLoaded(&copier.self, another);
    const std::string copiedName = copier.name;
    IPluginSelf copied = copier.self;
    copied.name = copiedName.c_str();
    CHECK(copied.config->InitializeFromSchema(&copied, built.get()));
    CHECK(ModLoaderLogger::GetPluginSchema(&copier.self, another) == built.get());
    ModLoaderLogger::ForgetPluginSchema(&copier.self, another);
    CHECK(ModLoaderLogger::GetPluginSchema(copier.name.c_str()) == nullptr);
    ModLoaderLogger::PluginDllGone(&copier.self);

    // Registered under a name of the plugin's own making: found by its DLL, and
    // gone when that DLL goes, whatever the name says.
    const TextPlugin plugin("ConfigEditText_maker");
    const TextPlugin made("ConfigEditText_madeup");
    CHECK(made.self.config->InitializeFromSchema(&made.self, &kTextSchema));
    const TextPlugin namesake("ConfigEditText_madeup");
    CHECK(ModLoaderLogger::GetPluginSchema(&namesake.self, own) == &kTextSchema);
    // No other plugin with a DLL loaded has that name, so the name finds it.
    CHECK(ModLoaderLogger::GetPluginSchema(&namesake.self, another) == &kTextSchema);
    ModLoaderLogger::ForgetPluginSchema(&plugin.self, own);
    CHECK(ModLoaderLogger::GetPluginSchema("ConfigEditText_madeup") == nullptr);
}

int main()
{
    ModLoaderLogger::InitializeConfigManager();

    g_selfA.name   = kPluginA;
    g_selfA.config = ModLoaderLogger::GetPluginConfig();
    g_selfB.name   = kPluginB;
    g_selfB.config = ModLoaderLogger::GetPluginConfig();
    TestDoubles::SetPluginSelves(&g_selfA, &g_selfB);

    RunTest("LiveCommitAndNoopWrite",       Test_LiveCommitAndNoopWrite);
    RunTest("HandlerMayCallBack",           Test_HandlerMayCallBack);
    RunTest("KeybindRebindOnCommit",        Test_KeybindRebindOnCommit);
    RunTest("KeybindSettingsReachRegistry", Test_KeybindSettingsReachTheRegistry);
    RunTest("KeybindLabelOnlyWhenPending",  Test_KeybindLabelAsksOnlyWhenPending);
    RunTest("KeybindMissingFromIni",        Test_KeybindMissingFromIniReadsAsDefault);
    RunTest("PluginWriteVisibleThroughGet", Test_PluginWriteVisibleThroughGet);
    RunTest("CommitSeenByNextRead",         Test_CommitSeenByNextRead);
    RunTest("BlockingSeenByNextRead",       Test_BlockingSeenByNextRead);
    RunTest("CommitKeepsNonAscii",          Test_CommitKeepsNonAscii);
    RunTest("ShortReadStaysWhole",          Test_ShortReadStaysWhole);
    RunTest("ReformatKeepsValues",          Test_ReformatKeepsValues);
    RunTest("ReformatBlankValues",          Test_ReformatBlankValues);
    RunTest("WriteReportsWhatItCannotStore", Test_WriteReportsWhatItCannotStore);
    RunTest("Utf16IniStaysReadable", Test_Utf16IniStaysReadable);
    RunTest("Utf16RefusedKeySave",         Test_Utf16RefusedKeySave);
    RunTest("ConfigTabKeepsUtf16Text",      Test_ConfigTabKeepsUtf16Text);
    RunTest("ConfigTabSaveKeepsBytes",      Test_ConfigTabSaveKeepsBytes);
    RunTest("TextStoredAsUtf8Bytes",        Test_TextStoredAsUtf8Bytes);
    RunTest("ConfigTabSaveKeepsText",       Test_ConfigTabSaveKeepsText);
    RunTest("ConfigTabRefusedSave",         Test_ConfigTabRefusedSave);
    RunTest("RefusedSaveRestoresFileNow",   Test_RefusedSaveRestoresTheFileNow);
    RunTest("FailedWriteKeepsStored",       Test_FailedWriteKeepsStored);
    RunTest("LockedIniLeavesThingsAsTheyAre", Test_LockedIniLeavesThingsAsTheyAre);
    RunTest("SaveErrorForRefusedText",      Test_SaveErrorForRefusedText);
    RunTest("NoSaveErrorWithoutAFailure",   Test_NoSaveErrorWithoutAFailure);
    RunTest("SaveErrorForReadOnlyIni",      Test_SaveErrorForReadOnlyIni);
    RunTest("SaveErrorForLockedIni",        Test_SaveErrorForLockedIni);
    RunTest("SaveErrorGoesWithThePlugin",   Test_SaveErrorGoesWithThePlugin);
    RunTest("SaveErrorEndsOnTheStoredValue", Test_SaveErrorEndsOnTheStoredValue);
    RunTest("SaveErrorOutlastsAHandlerWritingBack", Test_SaveErrorOutlastsAHandlerWritingBack);
    RunTest("PluginWriteEndsItsOwnSaveError", Test_PluginWriteEndsItsOwnSaveError);
    RunTest("SaveErrorForRefusedTextWithoutIni", Test_SaveErrorForRefusedTextWithoutIni);
    RunTest("SaveErrorWithNothingToSaveFrom", Test_SaveErrorWithNothingToSaveFrom);
    RunTest("SaveTakesWhatThePluginReads",  Test_SaveTakesWhatThePluginReads);
    RunTest("ConfigTabCutsAtWholeCharacters", Test_ConfigTabCutsAtWholeCharacters);
    RunTest("TabAndPluginAgree",            Test_TabAndPluginAgree);
    RunTest("ClampedValueIsPersisted",      Test_ClampedValueIsPersisted);
    RunTest("BlockStateIgnoresCase",        Test_BlockStateIgnoresCase);
    RunTest("ConfigInterfaceNotice", Test_ConfigInterfaceNotice);
    RunTest("CallbackPurgedOnUnload",       Test_CallbackPurgedOnUnload);
    RunTest("UnloadPathsPurgeCallbacks",    Test_UnloadPathsPurgeCallbacks);
    RunTest("GateCoversASchemaRead",        Test_GateCoversASchemaRead);
    RunTest("UngatedSchemaReadFaults",      Test_UngatedSchemaReadFaults);
    RunTest("ChoicesFromDescription",       Test_ChoicesFromDescription);
    RunTest("SameValueComparesNumbers",     Test_SameValueComparesNumbers);
    RunTest("InterfaceWriteEndsSaveError",  Test_InterfaceWriteEndsSaveError);
    RunTest("InterfaceFailureLeavesTheTab", Test_InterfaceFailureLeavesTheTab);
    RunTest("SameNamePluginsKeepTheirOwnSchemas", Test_SameNamePluginsKeepTheirOwnSchemas);

    DeleteFileW(IniPath(kPluginA).c_str());
    ModLoaderLogger::ShutdownConfigManager();

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
