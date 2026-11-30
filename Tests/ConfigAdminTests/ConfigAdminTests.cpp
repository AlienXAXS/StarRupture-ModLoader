// Setting tag and value check tests. See Tests/README.md.
//
// A console program: no game, no plugin DLLs. It compiles the loader's own
// config_value_check.cpp and config_edit.cpp. Every setting here is made up.

#include "config/config_value_check.h"

#include <cstdio>
#include <string>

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
    CHECK(Stored(free, "1.5") == "1.500000");
    CHECK(Stored(free, "-1") == "-1.000000");
    CHECK(Stored(free, "2e3") == "2000.000000");
    CHECK(Stored(free, "123456") == "123456.000000");
    for (const char* value : { "", "abc", "1.5x", "1,5", "1.5 ", "inf", "-inf", "nan", "1e39",
                               "1e30" })
        CHECK(Stored(free, value) == "<refused>");

    const ConfigEntry ranged = Entry(ConfigValueType::Float, "A number", 0.0f, 100.0f);
    CHECK(Stored(ranged, "0") == "0.000000");
    CHECK(Stored(ranged, "100") == "100.000000");
    CHECK(Stored(ranged, "-0.5") == "<refused>");
    CHECK(Stored(ranged, "100.5") == "<refused>");
    CHECK(Stored(Entry(ConfigValueType::Float, "A number", 0.0f, 0.0f), "-250") == "-250.000000");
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
    CHECK(Stored(text, std::string(1023, 'a').c_str()) == std::string(1023, 'a'));
    CHECK(Stored(text, std::string(1024, 'a').c_str()) == "<refused>");

    CHECK(Stored(text, nullptr) == "<refused>");
    CHECK(Stored(Entry(ConfigValueType::Keybind), "F5") == "<refused>");
    CHECK(Stored(Entry(ConfigValueType::Hidden), "x") == "<refused>");
}

int main()
{
    RunTest("Tags", Test_Tags);
    RunTest("SecretNames", Test_SecretNames);
    RunTest("ControlCharacters", Test_ControlCharacters);
    RunTest("Boolean", Test_Boolean);
    RunTest("Integer", Test_Integer);
    RunTest("Float", Test_Float);
    RunTest("ChoiceAndString", Test_ChoiceAndString);

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
