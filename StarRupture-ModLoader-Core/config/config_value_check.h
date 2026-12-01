#pragma once

#include "plugins/plugin_interface.h"
#include <string>

// What a setting's schema entry says about it, and whether a text value fits
// it. Built for the client and the server.
namespace ConfigValueCheck
{
    // The tags a description may start with, in any order and any case:
    //   [secret]  the value is not shown
    //   [restart] a change takes effect after a restart
    struct SettingTags
    {
        bool secret = false;
        bool restart = false;
        std::string description;   // up to the first '|', without the tags
    };
    SettingTags ParseSettingTags(const char* description);

    // True if the entry is tagged [secret], or its key contains "password",
    // "apikey", "secret" or "token", or it is a String whose key ends in
    // "key". All without regard to case.
    bool IsSecretSetting(const ConfigEntry& entry);

    // True if value fits the entry. outCanonical is then the text to store,
    // which reads back as the same value. A value that does not fit is refused
    // as it is, never adjusted, and outCanonical is left alone.
    //   any type  no control character (byte below 0x20, or 0x7F)
    //   Boolean   true/yes/1 or false/no/0, stored 1 or 0
    //   Integer   a whole number in the range of int
    //   Float     a number that is finite as a float, under 32 characters so
    //             ReadFloat reads all of it, stored as written
    //   Choice    one of the entry's choices, stored with its spelling
    //   String    shorter than ConfigEdit::kValueBytes
    // Integer and Float are held to rangeMin..rangeMax only when
    // rangeMax > rangeMin. Keybind and Hidden entries take no value here.
    bool CheckSettingValue(const ConfigEntry& entry, const char* value, std::string& outCanonical);
}
