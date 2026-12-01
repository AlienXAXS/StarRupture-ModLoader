#pragma once

#include "../../plugins/plugin_interface.h"
#include <string>
#include <vector>
#include <utility>

// ---------------------------------------------------------------------------
// Keybind Registry (v15, client builds only)
//
// Internal registry used by the input processor and hooks_interface.
// Stores plugin-registered callbacks keyed by (EModKey, EModKeyEvent).
// Provides bidirectional lookups between EModKey, VK code, and UE key name.
// ---------------------------------------------------------------------------

namespace Hooks::Input
{
	// Initialize internal tables (no-op after first call).
	void Initialize();

	// Shutdown: clear all registered callbacks.
	void Shutdown();

	// Drops every keybind whose callback lives in `module` (a plugin being unloaded).
	void ForgetModule(HMODULE module);

	// --- Callback registration (by enum) ---
	void RegisterKeybind(EModKey key, EModKeyEvent event, PluginKeybindCallback callback);
	void UnregisterKeybind(EModKey key, EModKeyEvent event, PluginKeybindCallback callback);

	// --- Callback registration (by name string, plain or combo) ---
	// Accepts "F5" or combo strings like "Ctrl+C", "Shift+F5", "Ctrl+Shift+Delete".
	// Routes to plain or combo storage automatically; callback signature is the same either way.
	void RegisterKeybindByName(const char* combo, EModKeyEvent event, PluginKeybindCallback callback);
	void UnregisterKeybindByName(const char* combo, EModKeyEvent event, PluginKeybindCallback callback);

	// One of a plugin's Keybind config entries: "section|key" and its value.
	struct KeybindSetting
	{
		std::string id;
		std::string value;
	};

	// Called by the config UI when a Keybind config entry changes value.
	// Finds the by-name registrations whose stored combo matches oldCombo AND
	// whose callback lives in pluginName's DLL, and re-registers them with
	// newCombo in-place. Other plugins on the same combo are left alone.
	//
	// A blank value is a cleared key. The registrations of a cleared entry stay,
	// waiting: they fire for nothing until the entry gets a key again. The same
	// goes for a name registered blank. `otherSettings` are the plugin's other
	// Keybind entries, which say whose a registration can be. Where that cannot
	// be told, nothing is moved and KeybindNeedsReload says so.
	void UpdateKeybindByName(const char* pluginName, const char* settingId,
	                         const char* oldCombo, const char* newCombo,
	                         const std::vector<KeybindSetting>& otherSettings);

	// True when something of this plugin's is waiting for a key or out of step,
	// so KeybindNeedsReload can be true for one of its entries. Cheap enough to
	// ask every frame. No file I/O.
	bool HasKeybindPending(const char* pluginName);

	// True while a new value of this Keybind entry (`blank`: its value is blank
	// now) applies only after the plugin is loaded again. No file I/O.
	bool KeybindNeedsReload(const char* pluginName, const char* settingId, bool blank,
	                        const std::vector<KeybindSetting>& otherSettings);

	// --- Advanced combo registration (v28) ---
	// Register by enum + modifier mask; callback receives the mods at fire time.
	void RegisterKeybindCombo(EModKey key, EModKeyModifiers mods, EModKeyEvent event, PluginKeybindComboCallback callback);
	void UnregisterKeybindCombo(EModKey key, EModKeyModifiers mods, EModKeyEvent event, PluginKeybindComboCallback callback);

	// --- Lookup helpers ---

	// Returns the Win32 VK code for a given EModKey, or 0 if unknown.
	int ModKeyToVK(EModKey key);

	// Returns the EModKey for a Win32 VK code, or EModKey::Unknown.
	EModKey VKToModKey(int vk);

	// Returns the UE key name string for a given EModKey, or nullptr if unknown.
	const char* ModKeyToName(EModKey key);

	// Returns the EModKey for a UE key name string (case-insensitive), or EModKey::Unknown.
	EModKey NameToModKey(const char* name);

	// Returns the current modifier bitmask by sampling GetAsyncKeyState.
	EModKeyModifiers SampleCurrentModifiers();

	// v72: true while `keyName` ("F5", "Shift+K", as RegisterKeybindByName takes
	// it) is held and the game window has focus. A name with modifiers needs
	// exactly those modifiers, as its callbacks do. Any thread.
	bool IsKeyHeld(const char* keyName);

	// Formats a combo string into outBuf (e.g. "Ctrl+F5"). Returns outBuf.
	// mods == EModKeyMod_None produces just the key name.
	const char* FormatComboString(EModKey key, EModKeyModifiers mods, char* outBuf, size_t outLen);

	// --- Blocking ---
	// Add or remove `owner`'s request that a combo (e.g. "Ctrl+C", "F5") be
	// blocked. A combo blocks while any owner still wants it: the InputKey
	// detour then returns false for it, preventing UE5 from processing the key.
	// `owner` identifies one keybind config entry (the config UI uses
	// "<plugin>|<section>|<key>"), so two plugins sharing a key cannot clear each
	// other's blocking. Persisted to the plugin INI by the config UI.
	void SetComboBlocking(const char* owner, const char* comboStr, bool blocking);

	// Drops every blocking request whose owner belongs to `pluginName` (owners
	// read "<plugin>|<section>|<key>"). For a plugin being unloaded; loading it
	// again applies its blocking from its INI.
	void ForgetPluginBlocking(const char* pluginName);

	// Returns true if the given (key, mods) combination is currently set to blocking.
	// Uses FormatComboString to produce the canonical key and looks it up in the map.
	// Returns false (non-blocking) by default when no entry exists.
	bool ShouldBlock(EModKey key, EModKeyModifiers mods);

	// --- Typing exemptions ---
	// By default a keybind does not fire while a game or ImGui text field has
	// focus, so typing "Port" into a box cannot trigger a plugin bound to "P".
	// Escape is always exempt; register additional keys here when a toggle key
	// must be able to dismiss the very window whose text box is focused (the
	// developer console's open key). Add on open, remove on close, so the key
	// still types normally everywhere else.
	void SetTypingExempt(EModKey key, bool exempt);
	bool IsTypingExempt(EModKey key);

	// --- Keybind capture ---
	// While the config UI's "press a key" modal is up, no keybind fires: the key
	// being pressed is the answer to the modal, not a command. Call
	// NoteKeybindCaptureFrame() every frame the modal is shown (capture lapses
	// by itself ~500 ms after the last call) and EndKeybindCapture() when it
	// commits or cancels; the latter keeps suppressing until the captured
	// keypress has been released.
	void NoteKeybindCaptureFrame();
	void EndKeybindCapture();

	// --- Dispatch ---
	// Fires simple callbacks. These carry no modifiers of their own and so fire
	// whatever is held, but `mods` is still needed: a bind registered for exactly
	// the modifiers currently down shadows them, so Ctrl+F7 does not also fire a
	// plugin that only asked for F7.
	void Dispatch(EModKey key, EModKeyModifiers mods, EModKeyEvent event);
	// Fires named-combo and advanced-combo callbacks for the given key + current mods.
	// Modifier-less named entries follow the same shadowing rule as Dispatch.
	void DispatchCombo(EModKey key, EModKeyModifiers mods, EModKeyEvent event);

	// --- Diagnostics ---
	// How many callbacks are registered, split by kind, plus how many combos are
	// currently set to swallow their key from the game. For the debug HUD: a
	// keybind count that keeps climbing across plugin reloads is a plugin
	// re-registering without unregistering, and a blocking entry that outlives
	// the plugin that set it is why a key stopped reaching the game.
	void GetRegistrationCounts(int* outSimple, int* outNamedCombos,
	                           int* outAdvancedCombos, int* outBlocking);

	// The combos currently set to blocking, comma-separated, into a caller buffer.
	//
	// The count alone is not actionable: a blocking entry swallows its key before
	// UE ever sees it, so "3 keys blocked" leaves the player guessing which three
	// stopped working. Naming them turns "my character will not walk" into "W is
	// blocked" in one glance, which is the difference between a readout and a
	// diagnosis.
	void GetBlockedCombos(char* out, int outSize);

	// Process a WM_KEY*/WM_MOUSE* window message: translate it to an EModKey,
	// fire all registered keybind callbacks (simple + combo), and return true if
	// the message should be swallowed (blocking mode is set for this combo).
	// Auto-repeat (WM_KEYDOWN with lParam bit 30 set) is silently ignored.
	// Used by the ImGui host DLL WndProc hook as a callback into the main DLL.
	bool ProcessWindowMessage(UINT msg, WPARAM wParam, LPARAM lParam);
}
