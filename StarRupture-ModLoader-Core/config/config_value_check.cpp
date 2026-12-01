#include "pch.h"
#include "config_value_check.h"
#include "config_edit.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ConfigValueCheck
{
    namespace
    {
        std::string Lower(const char* text)
        {
            std::string out = text ? text : "";
            std::transform(out.begin(), out.end(), out.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        // Moves text past tag if it starts with it, ignoring case.
        bool TakeTag(const char*& text, const char* tag)
        {
            const size_t length = strlen(tag);
            if (_strnicmp(text, tag, length) != 0)
                return false;
            text += length;
            return true;
        }

        bool HasControlCharacter(const char* value)
        {
            for (const char* p = value; *p; ++p)
            {
                const unsigned char c = static_cast<unsigned char>(*p);
                if (c < 0x20 || c == 0x7F)
                    return true;
            }
            return false;
        }

        // Compared as double, which holds every int and float exactly.
        bool InRange(const ConfigEntry& entry, double number)
        {
            if (!(entry.rangeMax > entry.rangeMin))
                return true;
            return number >= entry.rangeMin && number <= entry.rangeMax;
        }
    }

    SettingTags ParseSettingTags(const char* description)
    {
        SettingTags tags;
        const char* text = description ? description : "";
        for (;;)
        {
            while (*text == ' ')
                ++text;
            if (TakeTag(text, "[secret]"))
                tags.secret = true;
            else if (TakeTag(text, "[restart]"))
                tags.restart = true;
            else
                break;
        }
        const char* end = strchr(text, '|');
        tags.description.assign(text, end ? static_cast<size_t>(end - text) : strlen(text));
        while (!tags.description.empty() && tags.description.back() == ' ')
            tags.description.pop_back();
        return tags;
    }

    bool IsSecretSetting(const ConfigEntry& entry)
    {
        if (ParseSettingTags(entry.description).secret)
            return true;

        const std::string key = Lower(entry.key);
        for (const char* part : { "password", "apikey", "secret", "token" })
            if (key.find(part) != std::string::npos)
                return true;

        return entry.type == ConfigValueType::String && key.ends_with("key");
    }

    bool CheckSettingValue(const ConfigEntry& entry, const char* value, std::string& outCanonical)
    {
        if (!value || HasControlCharacter(value))
            return false;

        switch (entry.type)
        {
        case ConfigValueType::Boolean:
            for (const char* yes : { "true", "yes", "1" })
                if (_stricmp(value, yes) == 0)
                {
                    outCanonical = "1";
                    return true;
                }
            for (const char* no : { "false", "no", "0" })
                if (_stricmp(value, no) == 0)
                {
                    outCanonical = "0";
                    return true;
                }
            return false;

        case ConfigValueType::Integer:
        {
            char* end = nullptr;
            errno = 0;
            const long long number = std::strtoll(value, &end, 10);
            if (end == value || *end != '\0' || errno == ERANGE ||
                number < INT_MIN || number > INT_MAX || !InRange(entry, static_cast<double>(number)))
                return false;
            outCanonical = std::to_string(number);
            return true;
        }

        case ConfigValueType::Float:
        {
            char* end = nullptr;
            const float number = std::strtof(value, &end);
            if (end == value || *end != '\0' || !std::isfinite(number) || !InRange(entry, number))
                return false;
            // ReadFloat and WriteFloat go through 32 bytes.
            char text[32];
            const int length = snprintf(text, sizeof(text), "%.6f", number);
            if (length < 0 || length >= static_cast<int>(sizeof(text)))
                return false;
            outCanonical = text;
            return true;
        }

        case ConfigValueType::Choice:
            for (const std::string& choice : ConfigEdit::GetChoices(&entry))
                if (_stricmp(choice.c_str(), value) == 0)
                {
                    outCanonical = choice;
                    return true;
                }
            return false;

        case ConfigValueType::String:
            if (strlen(value) >= ConfigEdit::kValueBytes)
                return false;
            outCanonical = value;
            return true;

        default:
            return false;
        }
    }
}
