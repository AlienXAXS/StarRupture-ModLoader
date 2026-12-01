// Setting tag, value check and settings interface tests. See Tests/README.md.
//
// A console program: no game, no plugin DLLs. It compiles the loader's own
// config sources; only the list of running plugins, the log and the thread
// check are stood in for. Every plugin, setting and value here is made up.

#include "config/config_admin.h"
#include "config/config_manager.h"
#include "config/config_notify.h"
#include "config/config_value_check.h"
#include "hooks/hook_broker.h"
#include "logging/logger.h"
#include "plugins/plugin_manager.h"
#include "utils/game_thread_dispatch.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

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

static void RunTest(const char* name, void (*fn)())
{
    const int before = g_failed;
    printf("[ RUN  ] %s\n", name);
    fn();
    printf("[ %s ] %s\n", g_failed == before ? " OK " : "FAIL", name);
}

using ConfigValueCheck::CheckSettingValue;
using ConfigValueCheck::IsSecretSetting;
using ConfigValueCheck::ParseSettingTags;

static ConfigEntry Entry(ConfigValueType type, const char* description = "A setting",
                         float rangeMin = 0.0f, float rangeMax = 0.0f, const char* key = "Value")
{
    return { "Sec", key, type, "", description, rangeMin, rangeMax };
}

// The text a value is stored as, or "<refused>".
static std::string Stored(const ConfigEntry& entry, const char* value)
{
    std::string canonical = "untouched";
    if (CheckSettingValue(entry, value, canonical))
        return canonical;
    return canonical == "untouched" ? "<refused>" : "<refused but changed>";
}

static void Test_Tags()
{
    auto plain = ParseSettingTags("Top speed");
    CHECK(!plain.secret && !plain.restart && plain.description == "Top speed");

    auto secret = ParseSettingTags("[secret] The phrase");
    CHECK(secret.secret && !secret.restart && secret.description == "The phrase");

    auto restart = ParseSettingTags("[restart] The port");
    CHECK(!restart.secret && restart.restart && restart.description == "The port");

    auto both = ParseSettingTags("[Restart][SECRET]  Both of them ");
    CHECK(both.secret && both.restart && both.description == "Both of them");

    auto choice = ParseSettingTags("[restart] Mode |Slow|Fast");
    CHECK(choice.restart && choice.description == "Mode");

    // Only leading tags are tags; other brackets are part of the text.
    auto other = ParseSettingTags("[m/s] Speed [restart]");
    CHECK(!other.secret && !other.restart && other.description == "[m/s] Speed [restart]");

    CHECK(ParseSettingTags(nullptr).description.empty());
}

static void Test_SecretNames()
{
    const auto named = [](const char* key, ConfigValueType type)
    {
        return IsSecretSetting(Entry(type, "A setting", 0.0f, 0.0f, key));
    };

    CHECK(named("AdminPassword", ConfigValueType::String));
    CHECK(named("APIKEY", ConfigValueType::Integer));
    CHECK(named("ClientSecretValue", ConfigValueType::String));
    CHECK(named("TokenFile", ConfigValueType::String));

    CHECK(named("SigningKey", ConfigValueType::String));
    CHECK(named("KEY", ConfigValueType::String));
    CHECK(!named("SigningKey", ConfigValueType::Integer));
    CHECK(!named("SigningKey", ConfigValueType::Choice));
    CHECK(!named("BoostKey", ConfigValueType::Keybind));
    CHECK(!named("KeyRepeat", ConfigValueType::String));
    CHECK(!named("Name", ConfigValueType::String));

    CHECK(IsSecretSetting(Entry(ConfigValueType::Integer, "[secret] A number")));
    CHECK(!IsSecretSetting(Entry(ConfigValueType::String, "[restart] A label")));
}

static void Test_ControlCharacters()
{
    const ConfigEntry types[] =
    {
        Entry(ConfigValueType::String),  Entry(ConfigValueType::Boolean),
        Entry(ConfigValueType::Integer), Entry(ConfigValueType::Float),
        Entry(ConfigValueType::Choice, "Mode|1"),
    };
    // Leading ones too, which the number parsers would otherwise skip.
    for (const ConfigEntry& entry : types)
        for (const char* value : { "\n1", "\r1", "\t1", "\v1", "\f1", "1\n", "\x01" "1", "1\x1f", "1\x7f" })
            CHECK(Stored(entry, value) == "<refused>");

    CHECK(Stored(types[0], "a b ~\x80\xc3\xa9\xff") == "a b ~\x80\xc3\xa9\xff");
}

static void Test_Boolean()
{
    const ConfigEntry entry = Entry(ConfigValueType::Boolean);
    for (const char* value : { "true", "TRUE", "yes", "Yes", "1" })
        CHECK(Stored(entry, value) == "1");
    for (const char* value : { "false", "False", "no", "NO", "0" })
        CHECK(Stored(entry, value) == "0");
    for (const char* value : { "", "2", "on", "off", "true ", "01" })
        CHECK(Stored(entry, value) == "<refused>");
}

static void Test_Integer()
{
    const ConfigEntry free = Entry(ConfigValueType::Integer);
    CHECK(Stored(free, "42") == "42");
    CHECK(Stored(free, "+007") == "7");
    CHECK(Stored(free, "-2147483648") == "-2147483648");
    CHECK(Stored(free, "2147483647") == "2147483647");
    for (const char* value : { "", "abc", "12a", "1.5", "12 ", "0x10", "2147483648",
                               "-2147483649", "99999999999999999999" })
        CHECK(Stored(free, value) == "<refused>");

    const ConfigEntry ranged = Entry(ConfigValueType::Integer, "A number", -5.0f, 10.0f);
    CHECK(Stored(ranged, "-5") == "-5");
    CHECK(Stored(ranged, "10") == "10");
    CHECK(Stored(ranged, "-6") == "<refused>");
    CHECK(Stored(ranged, "11") == "<refused>");

    // Unranged whenever rangeMax is not above rangeMin.
    CHECK(Stored(Entry(ConfigValueType::Integer, "A number", 5.0f, 5.0f), "900") == "900");
    CHECK(Stored(Entry(ConfigValueType::Integer, "A number", 10.0f, 0.0f), "900") == "900");
}

static void Test_Float()
{
    const ConfigEntry free = Entry(ConfigValueType::Float);
    for (const char* value : { "1.5", "-1", "2e3", "123456", "1e30" })
        CHECK(Stored(free, value) == value);
    for (const char* value : { "", "abc", "1.5x", "1,5", "1.5 ", "inf", "-inf", "nan", "1e39" })
        CHECK(Stored(free, value) == "<refused>");

    const ConfigEntry ranged = Entry(ConfigValueType::Float, "A number", 0.0f, 100.0f);
    CHECK(Stored(ranged, "0") == "0");
    CHECK(Stored(ranged, "100") == "100");
    CHECK(Stored(ranged, "-0.5") == "<refused>");
    CHECK(Stored(ranged, "100.5") == "<refused>");
    CHECK(Stored(Entry(ConfigValueType::Float, "A number", 0.0f, 0.0f), "-250") == "-250");
}

static void Test_ChoiceAndString()
{
    const ConfigEntry choice = Entry(ConfigValueType::Choice, "[restart] Mode| Slow | Very Fast");
    CHECK(Stored(choice, "slow") == "Slow");
    CHECK(Stored(choice, "VERY FAST") == "Very Fast");
    CHECK(Stored(choice, "Mode") == "<refused>");
    CHECK(Stored(choice, "Fast") == "<refused>");
    CHECK(Stored(choice, "") == "<refused>");

    const ConfigEntry text = Entry(ConfigValueType::String);
    CHECK(Stored(text, "") == "");
    CHECK(Stored(text, "a|b\\c") == "a|b\\c");
    CHECK(Stored(text, std::string(767, 'a').c_str()) == std::string(767, 'a'));
    CHECK(Stored(text, std::string(768, 'a').c_str()) == "<refused>");

    CHECK(Stored(text, nullptr) == "<refused>");
    CHECK(Stored(Entry(ConfigValueType::Keybind), "F5") == "<refused>");
    CHECK(Stored(Entry(ConfigValueType::Hidden), "x") == "<refused>");
}

// ---------------------------------------------------------------------------
// The settings interface, over a made-up source and the real config reader,
// writer and change callbacks. The inis are the test's own, under
// build\tests\ModLoader\Plugins\config.
// ---------------------------------------------------------------------------

static bool g_onGameThread = true;
static std::vector<std::wstring> g_log;   // every line the loader logs: level, space, text

static void Record(wchar_t level, const wchar_t* format, va_list args)
{
    wchar_t text[2048];
    _vsnwprintf_s(text, _TRUNCATE, format, args);
    g_log.push_back(std::wstring(1, level) + L" " + text);
}

#define LOG_DOUBLE(name, level)                                                  \
    void name(const wchar_t* format, ...)                                        \
    {                                                                            \
        va_list args;                                                            \
        va_start(args, format);                                                  \
        Record(level, format, args);                                             \
        va_end(args);                                                            \
    }

namespace ModLoaderLogger
{
    LOG_DOUBLE(LogTrace, L'T')
    LOG_DOUBLE(LogDebug, L'D')
    LOG_DOUBLE(LogInfo, L'I')
    LOG_DOUBLE(LogWarn, L'W')
    LOG_DOUBLE(LogError, L'E')
}

namespace GameThreadDispatch { bool IsGameThread() { return g_onGameThread; } }
namespace Hooks::Broker { size_t RetireModule(HMODULE, size_t) { return 0; } }

static std::deque<IPluginSelf> g_selves;

// A plugin that is running, as its own calls and the change callbacks see it.
static const IPluginSelf* SelfFor(const char* literalName)
{
    IPluginSelf self = {};
    self.name = literalName;
    self.config = ModLoaderLogger::GetPluginConfig();
    g_selves.push_back(self);
    return &g_selves.back();
}

namespace PluginManager
{
    const IPluginSelf* GetSelfForPlugin(const char* pluginName)
    {
        for (const IPluginSelf& self : g_selves)
            if (pluginName && _stricmp(self.name, pluginName) == 0)
                return &self;
        return nullptr;
    }
}

struct FakeSource : ConfigAdmin::Source
{
    bool ready = true;
    std::vector<ConfigAdmin::Plugin> plugins;
    bool Ready() override { return ready; }
    std::vector<ConfigAdmin::Plugin> Running() override { return plugins; }
};

static FakeSource g_source;
static const IPluginSelf* g_caller;

static ConfigAdmin::Setting S(const char* section, const char* key, ConfigValueType type, const char* def = "",
                              const char* description = "A setting", float rangeMin = 0.0f, float rangeMax = 0.0f)
{
    return { section, key, type, def, description, rangeMin, rangeMax };
}

static std::wstring IniFile(const char* plugin)
{
    return std::wstring(ModLoaderLogger::GetConfigDirectory()) + L"\\" +
        std::wstring(plugin, plugin + strlen(plugin)) + L".ini";
}

// Each test uses its own plugin names, so no value cached for one reaches another.
static void NewIni(const char* plugin, const std::string& bytes)
{
    SetFileAttributesW(IniFile(plugin).c_str(), FILE_ATTRIBUTE_NORMAL);
    std::ofstream out(IniFile(plugin), std::ios::binary | std::ios::trunc);
    out << bytes;
}

static std::string FileBytes(const char* plugin)
{
    std::ifstream in(IniFile(plugin), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static std::string List()
{
    IPluginConfigAdmin* admin = ConfigAdmin::Table();
    const int length = admin->ListSettings(nullptr, 0);
    if (length < 0)
        return "<code " + std::to_string(length) + ">";
    std::string text(length + 1, '#');
    CHECK(admin->ListSettings(text.data(), text.size()) == length);
    CHECK(text[length] == '\0');
    text.resize(length);
    return text;
}

static std::string Got(const char* plugin, const char* section, const char* key)
{
    char value[4096];
    const int result = ConfigAdmin::Table()->GetSetting(plugin, section, key, value, sizeof(value));
    return result < 0 ? "<code " + std::to_string(result) + ">" : std::string(value);
}

static int Set(const char* plugin, const char* section, const char* key, const char* value, unsigned flags = 0)
{
    return ConfigAdmin::Table()->SetSetting(g_caller, plugin, section, key, value, flags);
}

static std::string OwnRead(const IPluginSelf* self, const char* section, const char* key, const char* def)
{
    char value[4096] = "<unread>";
    self->config->ReadString(self, section, key, value, sizeof(value), def);
    return value;
}

static std::vector<std::string> g_heard;
static void Heard(const char* section, const char* key, const char* value)
{
    g_heard.push_back(std::string(section) + "." + key + "=" + value);
}

static size_t LinesStarting(const wchar_t* start)
{
    size_t count = 0;
    for (const std::wstring& line : g_log)
        if (line.rfind(start, 0) == 0)
            ++count;
    return count;
}

static bool Logged(const wchar_t* part)
{
    for (const std::wstring& line : g_log)
        if (line.find(part) != std::wstring::npos)
            return true;
    return false;
}

static void Test_NotReady()
{
    const auto answersNotReady = []
    {
        CHECK(ConfigAdmin::Table()->ListSettings(nullptr, 0) == PLUGIN_CONFIG_ADMIN_NOT_READY);
        CHECK(Got("Early", "Sec", "Value") == "<code -1>");
        CHECK(Set("Early", "Sec", "Value", "1") == PLUGIN_CONFIG_ADMIN_NOT_READY);
        CHECK(Set("Early", "Sec", "Value", "1", PLUGIN_CONFIG_SET_CHECK_ONLY) == PLUGIN_CONFIG_ADMIN_NOT_READY);
    };

    NewIni("Early", "");
    answersNotReady();   // no source yet
    g_source.ready = false;
    g_source.plugins = { { "Early", "1.0", { S("Sec", "Value", ConfigValueType::String) } } };
    ConfigAdmin::SetSource(&g_source);
    answersNotReady();   // plugins not started
    g_source.ready = true;
    CHECK(Got("Early", "Sec", "Value") == "");
}

static void Test_WrongThread()
{
    g_source.plugins = { { "ThreadA", "1.0", { S("Sec", "Value", ConfigValueType::String) } } };
    NewIni("ThreadA", "[Sec]\r\nValue=old\r\n");
    const IPluginSelf* other = SelfFor("OtherCaller");
    IPluginConfigAdmin* admin = ConfigAdmin::Table();
    g_log.clear();
    g_onGameThread = false;

    CHECK(admin->ListSettings(nullptr, 0) == PLUGIN_CONFIG_ADMIN_WRONG_THREAD);
    CHECK(admin->ListSettings(nullptr, 0) == PLUGIN_CONFIG_ADMIN_WRONG_THREAD);
    CHECK(LinesStarting(L"W ") == 1);

    CHECK(Got("ThreadA", "Sec", "Value") == "<code -7>");
    CHECK(Got("ThreadA", "Sec", "Other") == "<code -7>");
    CHECK(LinesStarting(L"W ") == 2);
    CHECK(Got("ThreadB", "Sec", "Value") == "<code -7>");
    CHECK(LinesStarting(L"W ") == 3);

    CHECK(Set("ThreadA", "Sec", "Value", "zzmark-thread") == PLUGIN_CONFIG_ADMIN_WRONG_THREAD);
    CHECK(Set("ThreadB", "Sec", "Value", "zzmark-thread", PLUGIN_CONFIG_SET_CHECK_ONLY) ==
          PLUGIN_CONFIG_ADMIN_WRONG_THREAD);
    CHECK(LinesStarting(L"W ") == 4);
    CHECK(admin->SetSetting(other, "ThreadA", "Sec", "Value", "new", 0) == PLUGIN_CONFIG_ADMIN_WRONG_THREAD);
    CHECK(LinesStarting(L"W ") == 5);


    // The names are the caller's: neither a long one nor many of them make what
    // is remembered, or logged, grow without limit.
    g_log.clear();
    const std::string longName(1000, 'n');
    CHECK(Got(longName.c_str(), "Sec", "Value") == "<code -7>");
    CHECK(g_log.size() == 1 && g_log[0].size() < 200);
    bool allRefused = true;
    for (int i = 0; i < 500; ++i)
        allRefused &= Got(("Flood" + std::to_string(i)).c_str(), "Sec", "Value") == "<code -7>";
    CHECK(allRefused);
    CHECK(LinesStarting(L"W ") <= 64);

    g_onGameThread = true;
    CHECK(!Logged(L"zzmark"));
    CHECK(FileBytes("ThreadA") == "[Sec]\r\nValue=old\r\n");
}

static void Test_List()
{
    // Given out of order: sorting by name without regard to case puts betaList first.
    g_source.plugins =
    {
        { "GammaList", "2\t0\\", {
            S("S\\ec", "K\tey", ConfigValueType::String, "de\r\nf\\", "Desc\twith\\slash\nline| x"),
            S("Main", "Pick", ConfigValueType::Choice, "a\\b", "Pick|a\\b|c\td") } },
        { "betaList", "1.2.0", {
            S("Main", "Zoom", ConfigValueType::Float, "1.5", "Zoom level", 0.5f, 4.0f),
            S("Main", "Count", ConfigValueType::Integer, "3", "[restart] How many"),
            S("Main", "Mode", ConfigValueType::Choice, "Slow", "[restart] Mode| Slow |Fast"),
            S("Main", "Unseen", ConfigValueType::Hidden, "x"),
            S("Keys", "Open", ConfigValueType::Keybind, "F5", "Opens it"),
            S("Auth", "AdminPassword", ConfigValueType::String, "madeup-default", "The phrase"),
            S("Auth", "Extra", ConfigValueType::String, "", "[secret] More"),
            S("Auth", "SignKey", ConfigValueType::String, "", "Signs"),
            S("Auth", "ApiToken", ConfigValueType::String, "madeup-token-default", "Emptied"),
            S("Auth", "BackupSecret", ConfigValueType::String, "madeup-backup-default", "Left alone"),
            S("Main", "Flag", ConfigValueType::Boolean, "0", "[restart] On|ignored", 0.0f, 1.0f) } },
    };
    NewIni("betaList", "[Main]\r\nZoom=2.000000\r\n[Auth]\r\nAdminPassword=madeup-phrase\r\nSignKey=madeup-sign\r\nApiToken=\r\n");
    NewIni("GammaList", "[S\\ec]\r\nK\tey=a\\b\tc\r\n");
    g_log.clear();

    const std::string listed = List();
    // A secret's default and value are both blank. hasvalue says that what the
    // declaring plugin reads is not empty: ApiToken is emptied in the ini, and
    // BackupSecret, which the ini lacks, reads as its default.
    const std::string expected =
        "format\t1\n"
        "kind\tconfig-settings\n"
        "plugin\tbetaList\t1.2.0\n"
        "setting\tbetaList\tMain\tZoom\tfloat\t-\t0.5\t4\t1.5\t2.000000\t-\tZoom level\n"
        "setting\tbetaList\tMain\tCount\tinteger\trestart\t-\t-\t3\t3\t-\tHow many\n"
        "setting\tbetaList\tMain\tMode\tchoice\trestart\t-\t-\tSlow\tSlow\tSlow|Fast\tMode\n"
        "setting\tbetaList\tKeys\tOpen\tkeybind\treadonly\t-\t-\tF5\tF5\t-\tOpens it\n"
        "setting\tbetaList\tAuth\tAdminPassword\tstring\tsecret,hasvalue\t-\t-\t\t\t-\tThe phrase\n"
        "setting\tbetaList\tAuth\tExtra\tstring\tsecret\t-\t-\t\t\t-\tMore\n"
        "setting\tbetaList\tAuth\tSignKey\tstring\tsecret,hasvalue\t-\t-\t\t\t-\tSigns\n"
        "setting\tbetaList\tAuth\tApiToken\tstring\tsecret\t-\t-\t\t\t-\tEmptied\n"
        "setting\tbetaList\tAuth\tBackupSecret\tstring\tsecret,hasvalue\t-\t-\t\t\t-\tLeft alone\n"
        "setting\tbetaList\tMain\tFlag\tboolean\trestart\t-\t-\t0\t0\t-\tOn\n"
        "plugin\tGammaList\t2\\t0\\\\\n"
        "setting\tGammaList\tS\\\\ec\tK\\tey\tstring\t-\t-\t-\tde\\r\\nf\\\\\ta\\\\b\\tc\t-\tDesc\\twith\\\\slash\\nline\n"
        "setting\tGammaList\tMain\tPick\tchoice\t-\t-\t-\ta\\\\b\ta\\\\b\ta\\\\b|c\\td\tPick\n";
    CHECK(listed == expected);
    if (listed != expected)
        printf("%s", listed.c_str());

    // The value itself comes back unescaped.
    CHECK(Got("GammaList", "S\\ec", "K\tey") == "a\\b\tc");

    // Cut to the buffer, still reporting the full length.
    char cut[10];
    memset(cut, '#', sizeof(cut));
    CHECK(ConfigAdmin::Table()->ListSettings(cut, sizeof(cut)) == static_cast<int>(expected.size()));
    CHECK(std::string(cut) == "format\t1\n");

    CHECK(listed.find("madeup") == std::string::npos);
    CHECK(!Logged(L"madeup"));
}

static void Test_ListCutOnCharacters()
{
    // Two, three and four byte characters in a description, a default and a value.
    // The value is one byte of the system code page: this assumes 1252.
    g_source.plugins = { { "CutList", "1.0", {
        S("Sec", "Name", ConfigValueType::String, "\xE2\x82\xAC\xF0\x9F\x98\x80z",
          "Gr\xC3\xB6\xC3\x9F" "e \xE2\x82\xAC \xF0\x9F\x98\x80") } } };
    NewIni("CutList", "[Sec]\r\nName=caf\xE9 \xE9\xE9\r\n");

    const std::string full = List();
    CHECK(full.find("caf\xC3\xA9 \xC3\xA9\xC3\xA9") != std::string::npos);
    CHECK(full.find("\xE2\x82\xAC\xF0\x9F\x98\x80z") != std::string::npos);

    IPluginConfigAdmin* admin = ConfigAdmin::Table();
    const int length = static_cast<int>(full.size());
    int wrong = 0;
    for (size_t size = 0; size <= full.size() + 1; ++size)
    {
        std::string buf(full.size() + 2, '#');
        const int result = admin->ListSettings(buf.data(), size);
        std::string expected(buf.size(), '#');
        if (size > 0)
        {
            size_t end = size - 1 < full.size() ? size - 1 : full.size();
            while (end > 0 && end < full.size() && (static_cast<unsigned char>(full[end]) & 0xC0) == 0x80)
                --end;
            expected.replace(0, end, full, 0, end);
            expected[end] = '\0';
        }
        if (result != length || buf != expected)
            ++wrong;
    }
    if (wrong)
        printf("    %d buffer sizes gave a wrong cut\n", wrong);
    CHECK(wrong == 0);

    // A size past what an int holds still copies the whole text.
    std::string buf(full.size() + 1, '#');
    CHECK(admin->ListSettings(buf.data(), SIZE_MAX) == length);
    CHECK(buf == full + '\0');
    CHECK(admin->ListSettings(nullptr, SIZE_MAX) == length);
}

static void Test_Get()
{
    g_source.plugins = { { "GetOne", "1.0", {
        S("Sec", "Plain", ConfigValueType::String, "d"),
        S("Sec", "Quoted", ConfigValueType::String, "d"),
        S("Sec", "Padded", ConfigValueType::String, "d"),
        S("Sec", "Accent", ConfigValueType::String, "d"),
        S("Sec", "Long", ConfigValueType::String, "d"),
        S("Sec", "Absent", ConfigValueType::String, "dflt"),
        S("Sec", "LoginToken", ConfigValueType::String, "d") } } };
    const std::string longValue(900, 'x');
    // Accent is one byte of the system code page: the cases assume 1252.
    NewIni("GetOne", "[Sec]\r\nPlain=hello\r\nQuoted=\"  spaced  \"\r\nPadded=   x y   \r\nAccent=caf\xE9\r\n"
                     "Long='" + longValue + "'\r\nUndeclared=1\r\nLoginToken=madeup-token\r\n");
    const IPluginSelf* owner = SelfFor("GetOne");

    const std::pair<const char*, std::string> values[] =
    {
        { "Plain", "hello" }, { "Quoted", "  spaced  " }, { "Padded", "x y" },
        { "Accent", "caf\xC3\xA9" }, { "Long", longValue }, { "Absent", "dflt" },
    };
    for (const auto& [key, value] : values)
    {
        CHECK(Got("GetOne", "Sec", key) == value);
        CHECK(OwnRead(owner, "Sec", key, key == std::string("Absent") ? "dflt" : "d") == value);
    }

    CHECK(Got("getone", "SEC", "plain") == "hello");
    CHECK(Got("Nobody", "Sec", "Plain") == "<code -2>");
    CHECK(Got(nullptr, "Sec", "Plain") == "<code -2>");
    CHECK(Got("GetOne", "Sec", "Undeclared") == "<code -3>");
    CHECK(Got("GetOne", "Other", "Plain") == "<code -3>");
    CHECK(Got("GetOne", nullptr, "Plain") == "<code -3>");
    CHECK(Got("GetOne", "Sec", nullptr) == "<code -3>");
    CHECK(Got("GetOne", "Sec", "LoginToken") == "<code -5>");

    IPluginConfigAdmin* admin = ConfigAdmin::Table();
    CHECK(admin->GetSetting("GetOne", "Sec", "Plain", nullptr, 0) == 5);
    char cut[3] = { '#', '#', '#' };
    CHECK(admin->GetSetting("GetOne", "Sec", "Plain", cut, sizeof(cut)) == 5);
    CHECK(std::string(cut) == "he");

    // The cut is where the declaring plugin's ReadString makes it, never inside
    // a UTF-8 character. Accent is five bytes, its last character two of them.
    for (int size = 1; size <= 6; ++size)
    {
        char given[8], own[8];
        memset(given, '#', sizeof(given));
        memset(own, '#', sizeof(own));
        CHECK(admin->GetSetting("GetOne", "Sec", "Accent", given, size) == 5);
        CHECK(owner->config->ReadString(owner, "Sec", "Accent", own, size, "d"));
        CHECK(std::string(given) == own);
        if (size == 5)
            CHECK(std::string(given) == "caf");
    }
    char untouched = '#';
    CHECK(admin->GetSetting("GetOne", "Sec", "Accent", &untouched, 0) == 5);
    CHECK(untouched == '#');
}

static void Test_ReadsLeaveTheCacheAlone()
{
    g_source.plugins = { { "NoCache", "1.0", {
        S("Sec", "A", ConfigValueType::Integer, "7"), S("Sec", "B", ConfigValueType::Integer, "7"),
        S("Sec", "C", ConfigValueType::Integer, "7"), S("Sec", "D", ConfigValueType::Integer, "7") } } };
    NewIni("NoCache", "[Sec]\r\n");
    const IPluginSelf* owner = SelfFor("NoCache");

    // The schema default is the answer, but not what the owner reads next.
    CHECK(Got("NoCache", "Sec", "A") == "7");
    CHECK(OwnRead(owner, "Sec", "A", "own") == "own");
    CHECK(List().find("\tB\tinteger\t-\t-\t-\t7\t7\t") != std::string::npos);
    CHECK(OwnRead(owner, "Sec", "B", "own") == "own");
    CHECK(Set("NoCache", "Sec", "C", "7") == 1);
    CHECK(Set("NoCache", "Sec", "C", "8", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(OwnRead(owner, "Sec", "C", "own") == "own");

    // And what the owner has read already is what it goes on getting.
    CHECK(OwnRead(owner, "Sec", "D", "mine") == "mine");
    CHECK(Got("NoCache", "Sec", "D") == "mine");
}

static void Test_Set()
{
    g_source.plugins = { { "SetOne", "1.0", {
        S("Sec", "Int", ConfigValueType::Integer, "0", "A number", 0.0f, 10.0f),
        S("Sec", "Float", ConfigValueType::Float, "0"),
        S("Sec", "Bool", ConfigValueType::Boolean, "0"),
        S("Sec", "Choice", ConfigValueType::Choice, "Slow", "Mode|Slow|Fast"),
        S("Sec", "Digits", ConfigValueType::Choice, "1.0", "N|1|1.0"),
        S("Sec", "Name", ConfigValueType::String, ""),
        S("Sec", "Phrase", ConfigValueType::String, "", "[secret] The phrase"),
        S("Sec", "Pin", ConfigValueType::Integer, "0", "[secret] A pin", 0.0f, 9999.0f) } } };
    const std::string ini = "[Sec]\r\nInt=5\r\nFloat=1.5\r\nBool=1\r\nChoice=fast\r\nDigits=1.0\r\n"
                            "Name=1.0\r\nPhrase=\r\nPin=1234\r\n";
    NewIni("SetOne", ini);
    const IPluginSelf* owner = SelfFor("SetOne");
    ConfigNotify::Register(owner, Heard);
    g_heard.clear();
    g_log.clear();

    // Numbers are the same by value, everything else only as the same text.
    for (const unsigned flags : { PLUGIN_CONFIG_SET_CHECK_ONLY, 0u })
    {
        CHECK(Set("SetOne", "Sec", "Int", "+005", flags) == 1);
        CHECK(Set("SetOne", "Sec", "Float", "1.5", flags) == 1);
        CHECK(Set("SetOne", "Sec", "Bool", "yes", flags) == 1);
        CHECK(Set("SetOne", "Sec", "Name", "1.0", flags) == 1);
        CHECK(Set("SetOne", "Sec", "Digits", "1.0", flags) == 1);
    }
    CHECK(Set("SetOne", "Sec", "Name", "1", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("SetOne", "Sec", "Digits", "1", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("SetOne", "Sec", "Choice", "FAST", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("SetOne", "Sec", "Int", "7", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);

    // None of that wrote, told or logged anything.
    CHECK(FileBytes("SetOne") == ini);
    CHECK(g_heard.empty());
    CHECK(LinesStarting(L"I [ConfigAdmin]") == 0);

    CHECK(OwnRead(owner, "Sec", "Int", "") == "5");
    CHECK(Set("setone", "SEC", "int", "7") == 0);
    CHECK(OwnRead(owner, "Sec", "Int", "") == "7");
    CHECK(FileBytes("SetOne").find("\r\nInt=7\r\n") != std::string::npos);
    CHECK(g_heard == std::vector<std::string>{ "Sec.Int=7" });
    CHECK(LinesStarting(L"I [ConfigAdmin]") == 1);
    CHECK(LinesStarting(L"I [ConfigAdmin] TestCaller changed SetOne Sec.Int") == 1);

    // The stored spelling is written and told.
    g_heard.clear();
    CHECK(Set("SetOne", "Sec", "Bool", "No") == 0);
    CHECK(Set("SetOne", "Sec", "Choice", "SLOW") == 0);
    CHECK(Set("SetOne", "Sec", "Float", "2") == 0);
    CHECK((g_heard == std::vector<std::string>{ "Sec.Bool=0", "Sec.Choice=Slow", "Sec.Float=2" }));
    CHECK(Got("SetOne", "Sec", "Bool") == "0");

    // A secret can be set but not read, and no value reaches the log.
    CHECK(Set("SetOne", "Sec", "Name", "zzmark-name") == 0);
    CHECK(Set("SetOne", "Sec", "Phrase", "zzmark-phrase", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("SetOne", "Sec", "Phrase", "zzmark-phrase") == 0);
    CHECK(OwnRead(owner, "Sec", "Phrase", "") == "zzmark-phrase");
    CHECK(Got("SetOne", "Sec", "Phrase") == "<code -5>");
    CHECK(LinesStarting(L"I [ConfigAdmin] TestCaller changed SetOne Sec.Phrase") == 1);

    // Nor does the answer say whether a secret holds a value already: the one it
    // has gets the answer any other would, and a real set is written, told and
    // logged like any change. A bad value is refused as ever.
    g_heard.clear();
    const std::string held = FileBytes("SetOne");
    CHECK(Set("SetOne", "Sec", "Phrase", "zzmark-phrase", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("SetOne", "Sec", "Pin", "1234", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("SetOne", "Sec", "Pin", "4321", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(g_heard.empty() && FileBytes("SetOne") == held);
    CHECK(Set("SetOne", "Sec", "Phrase", "zzmark-phrase") == 0);
    CHECK(Set("SetOne", "Sec", "Pin", "1234") == 0);
    CHECK((g_heard == std::vector<std::string>{ "Sec.Phrase=zzmark-phrase", "Sec.Pin=1234" }));
    CHECK(LinesStarting(L"I [ConfigAdmin] TestCaller changed SetOne Sec.Phrase") == 2);
    CHECK(LinesStarting(L"I [ConfigAdmin] TestCaller changed SetOne Sec.Pin") == 1);
    for (const unsigned flags : { PLUGIN_CONFIG_SET_CHECK_ONLY, 0u })
    {
        CHECK(Set("SetOne", "Sec", "Pin", "10000", flags) == PLUGIN_CONFIG_ADMIN_BAD_VALUE);
        CHECK(Set("SetOne", "Sec", "Phrase", "zzmark\n", flags) == PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    }
    CHECK(SetFileAttributesW(IniFile("SetOne").c_str(), FILE_ATTRIBUTE_READONLY));
    CHECK(Set("SetOne", "Sec", "Pin", "1234") == PLUGIN_CONFIG_ADMIN_WRITE_FAILED);
    SetFileAttributesW(IniFile("SetOne").c_str(), FILE_ATTRIBUTE_NORMAL);
    CHECK(!Logged(L"zzmark"));

    ConfigNotify::Forget(owner);
}

// A refused value gets the same answer with and without CHECK_ONLY, and leaves
// no trace.
static void CheckRefused(const char* plugin, const char* section, const char* key, const char* value, int code,
                         int line, unsigned extraFlags = 0)
{
    const std::string before = FileBytes(plugin);
    const size_t heard = g_heard.size();
    const size_t told = LinesStarting(L"I [ConfigAdmin]");
    const int checked = Set(plugin, section, key, value, PLUGIN_CONFIG_SET_CHECK_ONLY | extraFlags);
    const int real = Set(plugin, section, key, value, extraFlags);
    ++g_checks;
    if (checked != code || real != code || FileBytes(plugin) != before || g_heard.size() != heard ||
        LinesStarting(L"I [ConfigAdmin]") != told)
    {
        ++g_failed;
        printf("    FAIL %s:%d: refused with %d, checked %d, set %d\n", __FILE__, line, code, checked, real);
    }
}

#define REFUSED(...) CheckRefused(__VA_ARGS__, __LINE__)

// Two plugins can report one name. A setting that only the later one declares
// is still found.
static void Test_TwoPluginsOfOneName()
{
    g_source.plugins = {
        { "Twin", "1.0", { S("Sec", "Early", ConfigValueType::Integer, "0") } },
        { "Twin", "2.0", { S("Sec", "Late", ConfigValueType::Integer, "0") } } };
    NewIni("Twin", "[Sec]\r\nEarly=1\r\nLate=2\r\n");

    CHECK(Got("Twin", "Sec", "Early") == "1");
    CHECK(Got("Twin", "Sec", "Late") == "2");
    CHECK(Set("Twin", "Sec", "Late", "3") == 0);
    CHECK(Got("Twin", "Sec", "Late") == "3");
    CHECK(Set("twin", "sec", "late", "4", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("Twin", "Sec", "Neither", "5") == PLUGIN_CONFIG_ADMIN_NO_SETTING);
    CHECK(Set("Other", "Sec", "Late", "5") == PLUGIN_CONFIG_ADMIN_NO_PLUGIN);
}

static void Test_SetRefused()
{
    g_source.plugins = { { "Refuse", "1.0", {
        S("Sec", "Int", ConfigValueType::Integer, "0", "A number", 0.0f, 10.0f),
        S("Sec", "Name", ConfigValueType::String, ""),
        S("Sec", "Choice", ConfigValueType::Choice, "Slow", "Mode|Slow|Fast"),
        S("Sec", "Open", ConfigValueType::Keybind, "F5"),
        S("Sec", "Unseen", ConfigValueType::Hidden, "x") } } };
    NewIni("Refuse", "[Sec]\r\nInt=5\r\nName=old\r\nChoice=Slow\r\nUndeclared=1\r\n");
    const IPluginSelf* owner = SelfFor("Refuse");
    ConfigNotify::Register(owner, Heard);
    g_heard.clear();
    g_log.clear();

    REFUSED("Nobody", "Sec", "Name", "new", PLUGIN_CONFIG_ADMIN_NO_PLUGIN);
    REFUSED("Refuse", "Sec", "Undeclared", "2", PLUGIN_CONFIG_ADMIN_NO_SETTING);
    REFUSED("Refuse", "Sec", "Open", "F6", PLUGIN_CONFIG_ADMIN_REFUSED);
    REFUSED("Refuse", "Sec", "Unseen", "y", PLUGIN_CONFIG_ADMIN_REFUSED);
    CHECK(Set("Refuse", "Sec", "Name", "new", 0x2u) == PLUGIN_CONFIG_ADMIN_REFUSED);
    CHECK(Set("Refuse", "Sec", "Name", "new", 0x3u) == PLUGIN_CONFIG_ADMIN_REFUSED);
    CHECK(Set("Refuse", "Sec", "Name", "new", 0x80000000u) == PLUGIN_CONFIG_ADMIN_REFUSED);

    // Out of range or of the wrong type: refused, never clamped.
    for (const char* value : { "11", "-1", "abc", "" })
        REFUSED("Refuse", "Sec", "Int", value, PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Refuse", "Sec", "Choice", "Medium", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Refuse", "Sec", "Name", nullptr, PLUGIN_CONFIG_ADMIN_BAD_VALUE);

    // Control characters, anywhere.
    for (const char* value : { "a\nb", "a\rb", "a\tb", "a\x7f" "b", "\x01" "a", "a\x1f", "\t5" })
        REFUSED("Refuse", "Sec", "Name", value, PLUGIN_CONFIG_ADMIN_BAD_VALUE);

    // What a read would trim or unquote.
    for (const char* value : { " x", "x ", " ", "\"x\"", "'x'", "\"\"", "''" })
        REFUSED("Refuse", "Sec", "Name", value, PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Refuse", "Sec", "Int", " 6", PLUGIN_CONFIG_ADMIN_BAD_VALUE);

    // 768 bytes, and text the ini cannot hold: not UTF-8, or not in its code
    // page (the cases assume 1252).
    REFUSED("Refuse", "Sec", "Name", std::string(768, 'a').c_str(), PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Refuse", "Sec", "Name", "a\xFF" "b", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Refuse", "Sec", "Name", "\xE4\xB8\xAD", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    CHECK(!Logged(L"[ConfigAdmin]"));

    // What is accepted comes back exactly as given.
    const std::string longest(767, 'a');
    const std::string accepted[] =
        { longest, "\"", "'", "\"x'", "a \"b\" c", "x\"", "a;b # c = [d]", "caf\xC3\xA9", "" };
    for (const std::string& value : accepted)
    {
        CHECK(Set("Refuse", "Sec", "Name", value.c_str(), PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
        CHECK(Set("Refuse", "Sec", "Name", value.c_str()) == 0);
        CHECK(Got("Refuse", "Sec", "Name") == value);
        CHECK(OwnRead(owner, "Sec", "Name", "unset") == value);
    }

    ConfigNotify::Forget(owner);
}

// A number set here is stored so that the owner's own read gives the number
// the caller wrote, inside the declared range.
static void Test_SetNumbersReadBack()
{
    g_source.plugins = { { "Numbers", "1.0", {
        S("Sec", "Free", ConfigValueType::Float, "0"),
        S("Sec", "Small", ConfigValueType::Float, "1", "A number", 0.0000001f, 1.0f),
        S("Sec", "Int", ConfigValueType::Integer, "0"),
        S("Sec", "Bool", ConfigValueType::Boolean, "0") } } };
    NewIni("Numbers", "[Sec]\r\nFree=5\r\nSmall=1\r\nInt=5\r\nBool=0\r\n");
    const IPluginSelf* owner = SelfFor("Numbers");
    const auto readFloat = [owner](const char* key) { return owner->config->ReadFloat(owner, "Sec", key, -12345.0f); };

    // The last is 31 characters, the most ReadFloat has room for.
    for (const char* value : { "0.0000001", "0.1234567", "-2.5e-9", "1e30", "-3.4028235e38", "+.5", "16777217",
                               "0.00000000000000000000000000001" })
    {
        CHECK(Set("Numbers", "Sec", "Free", value, PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
        CHECK(Set("Numbers", "Sec", "Free", value) == 0);
        CHECK(Got("Numbers", "Sec", "Free") == value);
        CHECK(readFloat("Free") == static_cast<float>(atof(value)));
        CHECK(Set("Numbers", "Sec", "Free", value, PLUGIN_CONFIG_SET_CHECK_ONLY) == 1);
        CHECK(Set("Numbers", "Sec", "Free", value) == 1);
    }

    CHECK(Set("Numbers", "Sec", "Small", "0.0000001") == 0);
    CHECK(readFloat("Small") == 0.0000001f);

    // Two numbers that six decimals would make the same are not.
    CHECK(Set("Numbers", "Sec", "Free", "0.100000") == 0);
    CHECK(Set("Numbers", "Sec", "Free", "0.1000001", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("Numbers", "Sec", "Free", "0.1000001") == 0);
    CHECK(readFloat("Free") == 0.1000001f);

    REFUSED("Numbers", "Sec", "Small", "0.00000009", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Numbers", "Sec", "Small", "1.000001", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    // The last is 32 characters, one more than ReadFloat has room for.
    for (const char* value : { "nan", "NaN", "-nan", "nan(1)", "inf", "-inf", "infinity", "1e39", "-1e39",
                               "0.000000000000000000000000000001" })
        REFUSED("Numbers", "Sec", "Free", value, PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    for (const char* value : { "nan", "inf", "-inf", "1e3", "2147483648", "-2147483649" })
        REFUSED("Numbers", "Sec", "Int", value, PLUGIN_CONFIG_ADMIN_BAD_VALUE);

    for (const char* value : { "+007", "-0", "2147483647", "-2147483648", "-15" })
    {
        const int expected = static_cast<int>(strtoll(value, nullptr, 10));
        CHECK(Set("Numbers", "Sec", "Int", value) >= 0);
        CHECK(owner->config->ReadInt(owner, "Sec", "Int", -12345) == expected);
        CHECK(Set("Numbers", "Sec", "Int", value) == 1);
    }

    // Every accepted spelling of a yes or no reads back as the same one.
    for (const char* value : { "true", "TRUE", "yes", "Yes", "1", "false", "False", "no", "NO", "0" })
    {
        const bool yes = strchr("tTyY1", value[0]) != nullptr;
        CHECK(Set("Numbers", "Sec", "Bool", yes ? "0" : "1") >= 0);
        CHECK(Set("Numbers", "Sec", "Bool", value) == 0);
        CHECK(owner->config->ReadBool(owner, "Sec", "Bool", !yes) == yes);
        CHECK(Set("Numbers", "Sec", "Bool", value) == 1);
    }
}

// Text edited by hand can be one number as a whole and another to the owner's
// ReadInt or ReadFloat. The owner's read decides what "already" means.
static void Test_SetJudgedAsTheOwnerReads()
{
    // 34 characters: 320 as a whole, 32 through ReadFloat's 31.
    const std::string cut = "32." + std::string(29, '0') + "e1";
    // 32 characters: 5 as a whole, 0 through ReadFloat's 31.
    const std::string zeros = std::string(31, '0') + "5";

    g_source.plugins = { { "AsRead", "1.0", {
        S("Sec", "Exp", ConfigValueType::Integer, "0"),
        S("Sec", "ExpSame", ConfigValueType::Integer, "0"),
        S("Sec", "Hex", ConfigValueType::Integer, "0"),
        S("Sec", "Wide", ConfigValueType::Integer, "0"),
        S("Sec", "Padded", ConfigValueType::Integer, "0"),
        S("Sec", "Words", ConfigValueType::Integer, "0"),
        S("Sec", "Cut", ConfigValueType::Float, "0"),
        S("Sec", "CutSame", ConfigValueType::Float, "0"),
        S("Sec", "Zeros", ConfigValueType::Float, "0"),
        S("Sec", "Close", ConfigValueType::Float, "0"),
        S("Sec", "Text", ConfigValueType::Float, "0") } } };
    const std::string ini = "[Sec]\r\nExp=1e1\r\nExpSame=1e1\r\nHex=0x10\r\nWide=4294967297\r\nPadded=007\r\n"
                            "Words=none\r\nCut=" + cut + "\r\nCutSame=" + cut + "\r\nZeros=" + zeros +
                            "\r\nClose=0.1000000001\r\nText=none\r\n";
    NewIni("AsRead", ini);
    const IPluginSelf* owner = SelfFor("AsRead");
    const auto readInt = [owner](const char* key) { return owner->config->ReadInt(owner, "Sec", key, -12345); };
    const auto readFloat = [owner](const char* key) { return owner->config->ReadFloat(owner, "Sec", key, -12345.0f); };

    CHECK(readInt("Exp") == 1);
    CHECK(readFloat("Cut") == 32.0f);
    CHECK(readFloat("Zeros") == 0.0f);

    // What the owner already reads is left as it is.
    for (const unsigned flags : { PLUGIN_CONFIG_SET_CHECK_ONLY, 0u })
    {
        CHECK(Set("AsRead", "Sec", "ExpSame", "1", flags) == 1);
        CHECK(Set("AsRead", "Sec", "Padded", "7", flags) == 1);
        CHECK(Set("AsRead", "Sec", "CutSame", "32", flags) == 1);
        CHECK(Set("AsRead", "Sec", "Close", "0.1", flags) == 1);
    }
    CHECK(FileBytes("AsRead") == ini);

    // What it reads as something else is written.
    for (const auto& [key, value] : { std::pair<const char*, int>{ "Exp", 10 }, { "Words", 0 } })
    {
        const std::string text = std::to_string(value);
        CHECK(Set("AsRead", "Sec", key, text.c_str(), PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
        CHECK(Set("AsRead", "Sec", key, text.c_str()) == 0);
        CHECK(Got("AsRead", "Sec", key) == text);
        CHECK(readInt(key) == value);
        CHECK(Set("AsRead", "Sec", key, text.c_str()) == 1);
    }
    for (const auto& [key, value] : { std::pair<const char*, const char*>{ "Cut", "320" }, { "Zeros", "5" },
                                      { "Text", "0" } })
    {
        CHECK(Set("AsRead", "Sec", key, value, PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
        CHECK(Set("AsRead", "Sec", key, value) == 0);
        CHECK(Got("AsRead", "Sec", key) == value);
        CHECK(readFloat(key) == static_cast<float>(atof(value)));
        CHECK(Set("AsRead", "Sec", key, value) == 1);
    }

    // However Windows reads these as integers, the answer follows it.
    for (const auto& [key, value] : { std::pair<const char*, int>{ "Hex", 16 }, { "Wide", 1 } })
    {
        const std::string text = std::to_string(value);
        const int answer = readInt(key) == value ? 1 : 0;
        CHECK(Set("AsRead", "Sec", key, text.c_str(), PLUGIN_CONFIG_SET_CHECK_ONLY) == answer);
        CHECK(Set("AsRead", "Sec", key, text.c_str()) == answer);
        CHECK(readInt(key) == value);
    }
}

static void Test_SetUtf16Ini()
{
    g_source.plugins = { { "Wide", "1.0", { S("Sec", "Name", ConfigValueType::String, "") } } };
    const wchar_t text[] = L"\xFEFF[Sec]\r\nName=old\r\n";
    NewIni("Wide", std::string(reinterpret_cast<const char*>(text), (std::size(text) - 1) * sizeof(wchar_t)));
    g_heard.clear();

    // U+0A0D and U+FFFF anywhere, or U+0A00 at the end, can stop the file being
    // read as UTF-16.
    REFUSED("Wide", "Sec", "Name", "\xE0\xA8\x80", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Wide", "Sec", "Name", "a\xE0\xA8\x8D", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Wide", "Sec", "Name", "\xEF\xBF\xBF" "a", PLUGIN_CONFIG_ADMIN_BAD_VALUE);

    // U+0A00 ahead of other text is kept.
    const char* ahead = "\xE0\xA8\x80" "a";
    CHECK(Set("Wide", "Sec", "Name", ahead, PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("Wide", "Sec", "Name", ahead) == 0);
    CHECK(Got("Wide", "Sec", "Name") == ahead);

    CHECK(Set("Wide", "Sec", "Name", "\xE4\xB8\xAD", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("Wide", "Sec", "Name", "\xE4\xB8\xAD") == 0);
    CHECK(Got("Wide", "Sec", "Name") == "\xE4\xB8\xAD");

    // U+200D has 0x0D as its low byte: kept after "b", refused after U+0A00.
    const char* const joined = "ab\xE2\x80\x8D" "cd";
    const char* const broken = "\xE0\xA8\x80\xE2\x80\x8D";
    CHECK(Set("Wide", "Sec", "Name", joined, PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("Wide", "Sec", "Name", joined) == 0);
    CHECK(Got("Wide", "Sec", "Name") == joined);
    REFUSED("Wide", "Sec", "Name", broken, PLUGIN_CONFIG_ADMIN_BAD_VALUE);

    // Section and key names go by the same rule.
    g_source.plugins = { { "Wide", "1.0", { S(joined, "Name", ConfigValueType::String, ""),
        S("Sec", joined, ConfigValueType::String, ""), S(broken, "Name", ConfigValueType::String, ""),
        S("Sec", broken, ConfigValueType::String, "") } } };
    REFUSED("Wide", broken, "Name", "x", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    REFUSED("Wide", "Sec", broken, "x", PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    for (const auto& [section, key] : { std::pair<const char*, const char*>{ joined, "Name" }, { "Sec", joined } })
    {
        CHECK(Set("Wide", section, key, "x", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
        CHECK(Set("Wide", section, key, "x") == 0);
        CHECK(Got("Wide", section, key) == "x");
    }
}

static void Test_WriteFailed()
{
    g_source.plugins = { { "Locked", "1.0", { S("Sec", "Name", ConfigValueType::String, "") } } };
    NewIni("Locked", "[Sec]\r\nName=old\r\n");
    const IPluginSelf* owner = SelfFor("Locked");
    ConfigNotify::Register(owner, Heard);
    g_heard.clear();
    g_log.clear();
    CHECK(SetFileAttributesW(IniFile("Locked").c_str(), FILE_ATTRIBUTE_READONLY));

    CHECK(Set("Locked", "Sec", "Name", "new", PLUGIN_CONFIG_SET_CHECK_ONLY) == 0);
    CHECK(Set("Locked", "Sec", "Name", "new") == PLUGIN_CONFIG_ADMIN_WRITE_FAILED);
    CHECK(FileBytes("Locked") == "[Sec]\r\nName=old\r\n");
    CHECK(Got("Locked", "Sec", "Name") == "old");
    CHECK(g_heard.empty());
    CHECK(LinesStarting(L"I [ConfigAdmin]") == 0);

    SetFileAttributesW(IniFile("Locked").c_str(), FILE_ATTRIBUTE_NORMAL);

    // While another program holds the ini, what it could hold is not known. Text
    // outside the code page is then a failed write, not a bad value. A line
    // break is bad whatever the file is.
    const char* const wide = "\xE4\xB8\xAD";
    const HANDLE held = CreateFileW(IniFile("Locked").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    if (GetACP() == 1252)
    {
        CHECK(Set("Locked", "Sec", "Name", wide, PLUGIN_CONFIG_SET_CHECK_ONLY) == PLUGIN_CONFIG_ADMIN_WRITE_FAILED);
        CHECK(Set("Locked", "Sec", "Name", wide) == PLUGIN_CONFIG_ADMIN_WRITE_FAILED);
    }
    else
        printf("    skipped: needs system code page 1252, this is %u\n", GetACP());
    CHECK(Set("Locked", "Sec", "Name", "a\nb", PLUGIN_CONFIG_SET_CHECK_ONLY) == PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    CHECK(Set("Locked", "Sec", "Name", "a\nb") == PLUGIN_CONFIG_ADMIN_BAD_VALUE);
    CloseHandle(held);
    CHECK(FileBytes("Locked") == "[Sec]\r\nName=old\r\n");
    CHECK(g_heard.empty());
    CHECK(LinesStarting(L"I [ConfigAdmin]") == 0);

    ConfigNotify::Forget(owner);
}

static std::vector<int> g_nested;
static std::string g_readInside;

static void SetFromInside(const char*, const char*, const char*)
{
    g_nested.push_back(Set("Busy", "Sec", "Other", "2"));
    g_nested.push_back(Set("Busy", "Sec", "Other", "2", PLUGIN_CONFIG_SET_CHECK_ONLY));
    g_readInside = Got("Busy", "Sec", "Name");
}

static void Test_Busy()
{
    g_source.plugins = { { "Busy", "1.0",
        { S("Sec", "Name", ConfigValueType::String, ""), S("Sec", "Other", ConfigValueType::String, "1") } } };
    NewIni("Busy", "[Sec]\r\nName=old\r\nOther=1\r\n");
    const IPluginSelf* owner = SelfFor("Busy");
    ConfigNotify::Register(owner, SetFromInside);
    g_nested.clear();

    CHECK(Set("Busy", "Sec", "Name", "new") == 0);
    CHECK((g_nested == std::vector<int>{ PLUGIN_CONFIG_ADMIN_BUSY, PLUGIN_CONFIG_ADMIN_BUSY }));
    CHECK(g_readInside == "new");
    CHECK(Got("Busy", "Sec", "Other") == "1");

    // A notice that comes from elsewhere, as from the Config tab, counts too.
    g_nested.clear();
    ConfigNotify::Fire("Busy", "Sec", "Name", "new");
    CHECK((g_nested == std::vector<int>{ PLUGIN_CONFIG_ADMIN_BUSY, PLUGIN_CONFIG_ADMIN_BUSY }));

    ConfigNotify::Forget(owner);
    CHECK(Set("Busy", "Sec", "Other", "2") == 0);
}

int main()
{
    ModLoaderLogger::InitializeConfigManager();
    g_caller = SelfFor("TestCaller");

    RunTest("Tags", Test_Tags);
    RunTest("SecretNames", Test_SecretNames);
    RunTest("ControlCharacters", Test_ControlCharacters);
    RunTest("Boolean", Test_Boolean);
    RunTest("Integer", Test_Integer);
    RunTest("Float", Test_Float);
    RunTest("ChoiceAndString", Test_ChoiceAndString);
    RunTest("NotReady", Test_NotReady);   // first: it sets the source
    RunTest("WrongThread", Test_WrongThread);
    RunTest("List", Test_List);
    RunTest("ListCutOnCharacters", Test_ListCutOnCharacters);
    RunTest("Get", Test_Get);
    RunTest("ReadsLeaveTheCacheAlone", Test_ReadsLeaveTheCacheAlone);
    RunTest("Set", Test_Set);
    RunTest("TwoPluginsOfOneName", Test_TwoPluginsOfOneName);
    RunTest("SetRefused", Test_SetRefused);
    RunTest("SetNumbersReadBack", Test_SetNumbersReadBack);
    RunTest("SetJudgedAsTheOwnerReads", Test_SetJudgedAsTheOwnerReads);
    RunTest("SetUtf16Ini", Test_SetUtf16Ini);
    RunTest("WriteFailed", Test_WriteFailed);
    RunTest("Busy", Test_Busy);

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
