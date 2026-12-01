// IsKeyHeld and IsGameThread test: the two v72 queries a plugin's tick polls.
// Also covers the input-ownership decisions in core/input_arbitration.h.
//
// A console program: no game, no overlay. keybind_registry.cpp and
// game_thread_dispatch.cpp are the loader's own source files; the keyboard,
// the foreground window and the text fields are test doubles (pch.h,
// test_doubles.cpp), so the tests hold keys, move focus and type without
// touching the real desktop. Key messages go straight to the registry's
// ProcessWindowMessage, as the overlay's window procedure hands them over.
#include "hooks/input/keybind_registry.h"
#include "plugins/plugin_guard.h"
#include "utils/game_thread_dispatch.h"
#include "test_doubles.h"
#include "core/ui_state.h"
#include "core/input_arbitration.h"
#include "logging/ue_log.h"

#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <thread>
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

// Every allocation in the process, so a test can see that IsKeyHeld makes none.
static std::atomic<long> g_allocations{ 0 };

void* operator new(size_t size)
{
    ++g_allocations;
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

using Hooks::Input::IsKeyHeld;
using Hooks::Input::ProcessWindowMessage;
using TestDoubles::SetKeyDown;

// Two windows that are never created; only their identity is compared.
static const HWND kGame  = reinterpret_cast<HWND>(static_cast<uintptr_t>(0x1000));
static const HWND kOther = reinterpret_cast<HWND>(static_cast<uintptr_t>(0x2000));

// The game window exists and has focus, and nothing is held.
static void Reset()
{
    TestDoubles::ReleaseAllKeys();
    TestDoubles::gameWindow = kGame;
    TestDoubles::foreground = kGame;
    TestDoubles::buttonsSwapped = false;
    TestDoubles::gameTextFocused = false;
    TestDoubles::imguiTextActive = false;
}

// A key going down or up in the game window: the keyboard state, then the
// message (a first press, not an auto-repeat).
static void Press(int vk)
{
    SetKeyDown(vk, true);
    ProcessWindowMessage(WM_KEYDOWN, vk, 0);
}

static void Release(int vk)
{
    SetKeyDown(vk, false);
    ProcessWindowMessage(WM_KEYUP, vk, 0xC0000000);
}

// ---------------------------------------------------------------------------
// IsKeyHeld
// ---------------------------------------------------------------------------

static void SingleKey()
{
    Reset();
    CHECK(!IsKeyHeld("F5"));
    SetKeyDown(VK_F5, true);
    CHECK(IsKeyHeld("F5"));
    CHECK(IsKeyHeld("f5"));                // names are case-insensitive, as the registry's are
    CHECK(!IsKeyHeld("F6"));
    SetKeyDown('K', true);
    CHECK(IsKeyHeld("K"));
    SetKeyDown(VK_F5, false);
    CHECK(!IsKeyHeld("F5"));
    CHECK(IsKeyHeld("K"));
}

static void ModifierChords()
{
    Reset();
    SetKeyDown('K', true);
    CHECK(!IsKeyHeld("Shift+K"));          // K alone is not Shift+K
    SetKeyDown(VK_LSHIFT, true);
    CHECK(IsKeyHeld("Shift+K"));
    CHECK(IsKeyHeld("shift + k"));         // the registry's parser trims and ignores case
    SetKeyDown(VK_LSHIFT, false);
    SetKeyDown(VK_RSHIFT, true);
    CHECK(IsKeyHeld("Shift+K"));           // either side counts, as SampleCurrentModifiers says

    Reset();
    SetKeyDown(VK_F5, true);
    SetKeyDown(VK_LCONTROL, true);
    CHECK(!IsKeyHeld("Ctrl+Shift+F5"));    // every modifier named must be held
    SetKeyDown(VK_RSHIFT, true);
    CHECK(IsKeyHeld("Ctrl+Shift+F5"));
    CHECK(IsKeyHeld("Shift+Control+F5"));  // token order and "Control", as the registry reads them
    SetKeyDown(VK_F5, false);
    CHECK(!IsKeyHeld("Ctrl+Shift+F5"));    // modifiers alone are not the chord

    Reset();
    SetKeyDown(VK_F7, true);
    SetKeyDown(VK_LMENU, true);
    CHECK(IsKeyHeld("Alt+F7"));
}

// DispatchCombo's rule for a named entry: modifiers must match exactly, and a
// name without modifiers ignores them.
static void ExtraModifierHeld()
{
    Reset();
    SetKeyDown('K', true);
    SetKeyDown(VK_LSHIFT, true);
    SetKeyDown(VK_LCONTROL, true);
    CHECK(!IsKeyHeld("Shift+K"));          // Ctrl is held as well: not exactly Shift
    CHECK(IsKeyHeld("Ctrl+Shift+K"));
    CHECK(IsKeyHeld("K"));                 // no modifiers named: held whatever else is
    SetKeyDown(VK_LCONTROL, false);
    CHECK(IsKeyHeld("Shift+K"));
}

static void ModifierAsKey()
{
    Reset();
    CHECK(!IsKeyHeld("LeftShift"));
    SetKeyDown(VK_LSHIFT, true);
    CHECK(IsKeyHeld("LeftShift"));
    CHECK(!IsKeyHeld("RightShift"));
    CHECK(!IsKeyHeld("Shift"));            // a modifier token alone names no key
}

static void MouseButtons()
{
    Reset();
    CHECK(!IsKeyHeld("LeftMouseButton"));
    SetKeyDown(VK_LBUTTON, true);
    CHECK(IsKeyHeld("LeftMouseButton"));
    CHECK(!IsKeyHeld("RightMouseButton"));
    SetKeyDown(VK_XBUTTON2, true);
    CHECK(IsKeyHeld("ThumbMouseButton2"));
    CHECK(!IsKeyHeld("ThumbMouseButton"));
    SetKeyDown(VK_LCONTROL, true);
    CHECK(IsKeyHeld("Ctrl+LeftMouseButton"));
}

// GetAsyncKeyState reports the physical buttons; the callbacks and the game
// see the logical ones. With the buttons swapped, the physical left button is
// the logical right one.
static void SwappedMouseButtons()
{
    Reset();
    TestDoubles::buttonsSwapped = true;
    SetKeyDown(VK_LBUTTON, true);          // physical left
    CHECK(IsKeyHeld("RightMouseButton"));
    CHECK(!IsKeyHeld("LeftMouseButton"));
    SetKeyDown(VK_LBUTTON, false);
    SetKeyDown(VK_RBUTTON, true);          // physical right
    CHECK(IsKeyHeld("LeftMouseButton"));
    CHECK(!IsKeyHeld("RightMouseButton"));
    SetKeyDown(VK_MBUTTON, true);          // only left and right swap
    CHECK(IsKeyHeld("MiddleMouseButton"));
}

// The key below Escape, whose VK depends on the keyboard layout.
static void TildeFollowsLayout()
{
    Reset();
    const int vk = Hooks::Input::ModKeyToVK(EModKey::Tilde);
    CHECK(vk != 0);
    SetKeyDown(vk, true);
    CHECK(IsKeyHeld("Tilde"));
}

static void UnknownNames()
{
    Reset();
    for (int vk = 1; vk < 256; ++vk)
        SetKeyDown(vk, true);              // everything is down: only the name can say no
    CHECK(!IsKeyHeld(nullptr));
    CHECK(!IsKeyHeld(""));
    CHECK(!IsKeyHeld("NotAKey"));
    CHECK(!IsKeyHeld("Ctrl+NotAKey"));
    CHECK(!IsKeyHeld("+"));
    CHECK(!IsKeyHeld("Ctrl+Shift"));

    // RegisterKeybindByName's parser, kept as it is: a token it does not know
    // is skipped, and a later key replaces an earlier one.
    Reset();
    SetKeyDown('K', true);
    CHECK(IsKeyHeld("Ctlr+K"));            // a misspelt modifier reads as K
    CHECK(IsKeyHeld("W+K"));               // K replaces W; W is not held
    CHECK(!IsKeyHeld("K+W"));              // W replaces K
}

static void NoFocus()
{
    Reset();
    SetKeyDown(VK_F5, true);
    SetKeyDown('K', true);
    SetKeyDown(VK_LSHIFT, true);
    TestDoubles::foreground = kOther;      // the player alt-tabbed out
    CHECK(!IsKeyHeld("F5"));
    CHECK(!IsKeyHeld("Shift+K"));
    TestDoubles::foreground = nullptr;     // nothing has focus (a desktop switch)
    CHECK(!IsKeyHeld("F5"));
    TestDoubles::foreground = kGame;
    CHECK(IsKeyHeld("F5"));
}

static void NullWindow()
{
    Reset();
    SetKeyDown(VK_F5, true);
    TestDoubles::gameWindow = nullptr;     // before the overlay's first Present
    CHECK(!IsKeyHeld("F5"));
    TestDoubles::foreground = nullptr;     // null must not match a null foreground
    CHECK(!IsKeyHeld("F5"));
}

static void AllocatesNothing()
{
    Reset();
    SetKeyDown('K', true);
    SetKeyDown(VK_LSHIFT, true);
    const long before = g_allocations.load();
    bool any = false;
    for (int i = 0; i < 1000; ++i)
        any |= IsKeyHeld("Shift+K") | IsKeyHeld("Ctrl+Alt+F12") | IsKeyHeld("NotAKey");
    CHECK(any);
    CHECK(g_allocations.load() == before);
}

// The keybind callbacks' typing rule: a key pressed while a text field has
// focus is the player typing, so it does not read as held until released.
static void PressedWhileTyping()
{
    Reset();
    CHECK(!IsKeyHeld("P"));                // the first call: the loader watches P from here
    TestDoubles::gameTextFocused = true;   // chat is open
    Press('P');
    CHECK(!IsKeyHeld("P"));
    TestDoubles::gameTextFocused = false;  // chat closes with P still down
    CHECK(!IsKeyHeld("P"));                // still the press that went into chat
    Release('P');
    CHECK(!IsKeyHeld("P"));
    Press('P');
    CHECK(IsKeyHeld("P"));                 // pressed again outside a text field
    Release('P');

    Reset();
    TestDoubles::imguiTextActive = true;   // an input box in an overlay panel
    Press('P');
    CHECK(!IsKeyHeld("P"));
    Release('P');

    Reset();
    CHECK(!IsKeyHeld("Shift+L"));
    SetKeyDown(VK_LSHIFT, true);
    TestDoubles::gameTextFocused = true;
    Press('L');                            // a capital L typed into chat
    CHECK(!IsKeyHeld("Shift+L"));
    CHECK(!IsKeyHeld("L"));
    Release('L');
}

static void HeldBeforeTyping()
{
    Reset();
    CHECK(!IsKeyHeld("W"));
    Press('W');
    TestDoubles::gameTextFocused = true;   // the player clicks into chat, W still down
    CHECK(IsKeyHeld("W"));                 // its press reached the keybinds: still held
    ProcessWindowMessage(WM_KEYDOWN, 'W', 0x40000001);   // Windows repeats a held key
    CHECK(IsKeyHeld("W"));                 // a repeat is not a new press
    Release('W');
    CHECK(!IsKeyHeld("W"));

    Reset();
    CHECK(!IsKeyHeld("P"));
    TestDoubles::gameTextFocused = true;
    Press('P');
    TestDoubles::gameTextFocused = false;
    ProcessWindowMessage(WM_KEYDOWN, 'P', 0x40000001);
    CHECK(!IsKeyHeld("P"));                // still the press that went into chat
    Release('P');
}

// The rebind modal swallows key messages; a key-up it swallows still ends
// the press the typing gate held back.
static void ReleasedDuringCapture()
{
    Reset();
    CHECK(!IsKeyHeld("K"));
    TestDoubles::gameTextFocused = true;
    Press('K');
    CHECK(!IsKeyHeld("K"));
    TestDoubles::gameTextFocused = false;
    Hooks::Input::NoteKeybindCaptureFrame();
    Release('K');
    Press('K');                            // the press the modal reads, no gate
    CHECK(IsKeyHeld("K"));
    Release('K');
    Hooks::Input::EndKeybindCapture();
}

static void TypingExemptions()
{
    Reset();
    TestDoubles::gameTextFocused = true;
    CHECK(!IsKeyHeld("Escape"));
    Press(VK_ESCAPE);
    CHECK(IsKeyHeld("Escape"));            // Escape still closes a window from a text field
    Release(VK_ESCAPE);

    Hooks::Input::SetTypingExempt(EModKey::F8, true);
    CHECK(!IsKeyHeld("F8"));
    Press(VK_F8);
    CHECK(IsKeyHeld("F8"));
    Release(VK_F8);
    Hooks::Input::SetTypingExempt(EModKey::F8, false);
    Press(VK_F8);
    CHECK(!IsKeyHeld("F8"));
    Release(VK_F8);

    CHECK(!IsKeyHeld("MiddleMouseButton"));
    SetKeyDown(VK_MBUTTON, true);
    ProcessWindowMessage(WM_MBUTTONDOWN, MK_MBUTTON, 0);
    CHECK(IsKeyHeld("MiddleMouseButton")); // mouse buttons are never typing
    SetKeyDown(VK_MBUTTON, false);
    ProcessWindowMessage(WM_MBUTTONUP, 0, 0);
}

static std::atomic<int> g_jPressed{ 0 };
static void OnJ(EModKey, EModKeyEvent) { ++g_jPressed; }

// A key with a keybind: the poll gives the callback's answer, its first call
// included, and the callback still skips the press as before.
static void KeybindAndPollAgree()
{
    Reset();
    Hooks::Input::RegisterKeybind(EModKey::J, EModKeyEvent::Pressed, OnJ);
    TestDoubles::gameTextFocused = true;
    Press('J');
    CHECK(g_jPressed.load() == 0);
    CHECK(!IsKeyHeld("J"));
    Release('J');
    TestDoubles::gameTextFocused = false;
    Press('J');
    CHECK(g_jPressed.load() == 1);
    CHECK(IsKeyHeld("J"));
    Release('J');
    Hooks::Input::UnregisterKeybind(EModKey::J, EModKeyEvent::Pressed, OnJ);
}

// No keybind and no poll on a key: its press skips the game's text-focus
// scan, as it always has, so the loader has nothing on it for the first poll.
static void UnwatchedKeySkipsTheScan()
{
    Reset();
    TestDoubles::gameTextFocused = true;
    const long before = TestDoubles::gameTextChecks.load();
    Press('Q');
    CHECK(TestDoubles::gameTextChecks.load() == before);
    CHECK(IsKeyHeld("Q"));                 // pressed before the loader watched Q
    Release('Q');
    Press('Q');
    CHECK(TestDoubles::gameTextChecks.load() == before + 1);
    CHECK(!IsKeyHeld("Q"));
    Release('Q');
}

// Called from several threads at once while another moves the focus: every
// answer is one a single-threaded call could give, and nothing faults.
static void AnyThread()
{
    Reset();
    SetKeyDown('K', true);
    SetKeyDown(VK_LSHIFT, true);
    std::atomic<bool> stop{ false };
    std::atomic<long> held{ 0 }, notHeld{ 0 }, wrong{ 0 };
    std::thread focus([&] {
        for (int i = 0; i < 20000; ++i)
            TestDoubles::foreground = (i & 1) ? kOther : kGame;
        TestDoubles::foreground = kGame;
        stop = true;
    });
    std::thread readers[4];
    for (auto& t : readers)
        t = std::thread([&] {
            // At least one pass, so a reader scheduled after the focus thread
            // has finished still answers once.
            do
            {
                if (IsKeyHeld("Shift+K")) ++held; else ++notHeld;
                if (IsKeyHeld("Ctrl+K")) ++wrong;      // Ctrl is never held
            } while (!stop.load());
        });
    focus.join();
    for (auto& t : readers)
        t.join();
    CHECK(wrong.load() == 0);
    CHECK(held.load() + notHeld.load() > 0);
    CHECK(IsKeyHeld("Shift+K"));                       // settled back on the game window
}

// ---------------------------------------------------------------------------
// IsGameThread (GameThreadDispatch: the thread that calls Drain each tick)
// ---------------------------------------------------------------------------

// Must run first: it checks the state before any tick.
static void GameThreadBeforeFirstTick()
{
    CHECK(!GameThreadDispatch::HasTicked());
    CHECK(!GameThreadDispatch::IsGameThread());       // the thread that will tick included
    bool other = true;
    std::thread([&] { other = GameThreadDispatch::IsGameThread(); }).join();
    CHECK(!other);
}

static void GameThreadAfterTick()
{
    // A thread that stands in for the game thread: it ticks (Drain) and stays
    // alive, so its id cannot be reused by another thread mid-test.
    std::atomic<int> phase{ 0 };
    bool onTickThread = false, inTask = false;
    std::thread game([&] {
        GameThreadDispatch::PostVoid([&] { inTask = GameThreadDispatch::IsGameThread(); });
        GameThreadDispatch::Drain();
        onTickThread = GameThreadDispatch::IsGameThread();
        phase = 1;
        while (phase.load() != 2)
            Sleep(1);
    });
    while (phase.load() != 1)
        Sleep(1);

    CHECK(GameThreadDispatch::HasTicked());
    CHECK(onTickThread);
    CHECK(inTask);                                     // a posted task runs on the game thread
    CHECK(!GameThreadDispatch::IsGameThread());       // this thread did not tick
    bool worker = true;
    std::thread([&] { worker = GameThreadDispatch::IsGameThread(); }).join();
    CHECK(!worker);

    phase = 2;
    game.join();

    // Whichever thread ticks last is the game thread.
    GameThreadDispatch::Drain();
    CHECK(GameThreadDispatch::IsGameThread());
}

// A plugin being unloaded: ForgetModule drops every keybind whose callback is
// in its module, from all three lists, and leaves the rest.
static std::atomic<int> g_kPressed{ 0 };
static void OnK(EModKey, EModKeyEvent) { ++g_kPressed; }
static void OnKCombo(EModKey, EModKeyModifiers, EModKeyEvent) { ++g_kPressed; }

static void ForgetModuleDropsItsKeybinds()
{
    Reset();
    Hooks::Input::RegisterKeybind(EModKey::K, EModKeyEvent::Pressed, OnK);
    Hooks::Input::RegisterKeybindByName("Ctrl+K", EModKeyEvent::Pressed, OnK);
    Hooks::Input::RegisterKeybindCombo(EModKey::K, EModKeyMod_None, EModKeyEvent::Pressed, OnKCombo);
    Press('K');
    Release('K');
    CHECK(g_kPressed.load() >= 1);

    // Another module's ForgetModule leaves them.
    Hooks::Input::ForgetModule(GetModuleHandleW(L"kernel32.dll"));
    const int before = g_kPressed.load();
    Press('K');
    Release('K');
    CHECK(g_kPressed.load() > before);

    Hooks::Input::ForgetModule(GetModuleHandleW(nullptr));
    const int after = g_kPressed.load();
    Press('K');
    Release('K');
    CHECK(g_kPressed.load() == after);
    SetKeyDown(VK_CONTROL, true);
    Press('K');
    Release('K');
    SetKeyDown(VK_CONTROL, false);
    CHECK(g_kPressed.load() == after);
}

// ForgetModule on the real queue: an unloading plugin's posted tasks never
// run, whether still queued or later in the batch Drain is running (RELOAD and
// UNLOAD run as a task, so the plugin's own tasks can sit right behind them).
// This executable is plugin A, kernel32 plugin B.
static void ForgetModuleDropsItsGameThreadTasks()
{
    const HMODULE a = GetModuleHandleW(nullptr);
    const HMODULE b = GetModuleHandleW(L"kernel32.dll");
    int ranA = 0, ranB = 0, ranLoader = 0;

    // Still queued.
    GameThreadDispatch::PostVoid([&] { ++ranA; }, a);
    GameThreadDispatch::PostVoid([&] { ++ranB; }, b);
    GameThreadDispatch::PostVoid([&] { ++ranLoader; });
    GameThreadDispatch::ForgetModule(a);
    GameThreadDispatch::ForgetModule(nullptr);   // the loader's own tasks are never dropped
    GameThreadDispatch::Drain();
    CHECK(ranA == 0);
    CHECK(ranB == 1);
    CHECK(ranLoader == 1);

    // Behind the unload, in the same batch.
    ranA = ranB = ranLoader = 0;
    GameThreadDispatch::PostVoid([&] { ++ranA; }, a);
    GameThreadDispatch::PostVoid([&] { GameThreadDispatch::ForgetModule(a); ++ranLoader; });
    GameThreadDispatch::PostVoid([&] { ++ranA; }, a);
    GameThreadDispatch::PostVoid([&] { ++ranB; }, b);
    GameThreadDispatch::PostVoid([&] { ++ranA; }, a);
    GameThreadDispatch::Drain();
    CHECK(ranA == 1);          // only the one ahead of the unload
    CHECK(ranB == 1);
    CHECK(ranLoader == 1);

    // Nothing is left over for the next tick, and A posts again once reloaded.
    GameThreadDispatch::Drain();
    CHECK(ranA == 1 && ranB == 1);
    GameThreadDispatch::PostVoid([&] { ++ranA; }, a);
    GameThreadDispatch::Drain();
    CHECK(ranA == 2);
}

// ---------------------------------------------------------------------------
// UI state (v74): the registry behind GetUIState and RegisterOnUIStateChanged.
// ui_state.cpp is the loader's own file; Publish stands in for the tick.
// ---------------------------------------------------------------------------

struct UICall { uint64_t oldState, newState; int tag; };
static std::vector<UICall> g_uiCalls;

static void OnUI(uint64_t oldState, uint64_t newState, void* userData)
{
    g_uiCalls.push_back({ oldState, newState, static_cast<int>(reinterpret_cast<intptr_t>(userData)) });
}

static void* Tag(int n) { return reinterpret_cast<void*>(static_cast<intptr_t>(n)); }

// Unregisters the tags the UI tests use and clears the state.
static void ResetUI()
{
    for (int n = 0; n < 4; ++n)
        UIState::Unregister(&OnUI, Tag(n));
    UIState::Publish(0);
    g_uiCalls.clear();
}

static void UIStateMaskAndOncePerChange()
{
    ResetUI();
    UIState::Register(PLUGIN_UI_MAP, &OnUI, Tag(1));

    // A bit outside the mask changes: not called.
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY | PLUGIN_UI_CURSOR_UP);
    CHECK(g_uiCalls.empty());

    // The map opens: called once, with the whole state either side.
    const uint64_t mapOpen = PLUGIN_UI_IN_GAMEPLAY | PLUGIN_UI_CURSOR_UP | PLUGIN_UI_ANY_MENU | PLUGIN_UI_MAP;
    UIState::Publish(mapOpen);
    UIState::Publish(mapOpen);
    UIState::Publish(mapOpen);
    CHECK(g_uiCalls.size() == 1);
    CHECK(g_uiCalls[0].oldState == (PLUGIN_UI_IN_GAMEPLAY | PLUGIN_UI_CURSOR_UP));
    CHECK(g_uiCalls[0].newState == mapOpen);
    // A query reports only the bits kept all the time.
    CHECK(UIState::Get() == (PLUGIN_UI_IN_GAMEPLAY | PLUGIN_UI_CURSOR_UP));

    // It closes: called once more.
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);
    CHECK(g_uiCalls.size() == 2);
    CHECK(g_uiCalls[1].oldState == mapOpen);
    ResetUI();
}

static void UIStateFirstComparisonIsAgainstZero()
{
    ResetUI();
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);

    // Registered while already in gameplay: the next tick reports it.
    UIState::Register(PLUGIN_UI_IN_GAMEPLAY, &OnUI, Tag(1));
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);
    CHECK(g_uiCalls.size() == 1);
    CHECK(g_uiCalls[0].oldState == 0);
    CHECK(g_uiCalls[0].newState == PLUGIN_UI_IN_GAMEPLAY);

    // A bit the mask leaves out is never reported, even the first time.
    UIState::Register(PLUGIN_UI_PAUSE_MENU, &OnUI, Tag(2));
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);
    CHECK(g_uiCalls.size() == 1);
    ResetUI();
}

static void UIStateDuplicateIgnored()
{
    ResetUI();
    UIState::Register(~0ull, &OnUI, Tag(1));
    UIState::Register(~0ull, &OnUI, Tag(1));
    UIState::Publish(PLUGIN_UI_PAUSE_MENU);
    CHECK(g_uiCalls.size() == 1);

    // The same callback with other userData is its own registration.
    UIState::Register(~0ull, &OnUI, Tag(2));
    UIState::Publish(PLUGIN_UI_CURSOR_UP);
    CHECK(g_uiCalls.size() == 3);
    ResetUI();
}

static void OnUIUnregistersBoth(uint64_t oldState, uint64_t newState, void* userData)
{
    OnUI(oldState, newState, userData);
    UIState::Unregister(&OnUIUnregistersBoth, Tag(1));
    UIState::Unregister(&OnUI, Tag(2));
}

static void UIStateUnregisterInsideCallback()
{
    ResetUI();
    UIState::Register(~0ull, &OnUIUnregistersBoth, Tag(1));
    UIState::Register(~0ull, &OnUI, Tag(2));

    // The first callback removes itself and the second: the second is not
    // called this tick, and neither is called again.
    UIState::Publish(PLUGIN_UI_CURSOR_UP);
    CHECK(g_uiCalls.size() == 1);
    CHECK(g_uiCalls[0].tag == 1);
    UIState::Publish(0);
    CHECK(g_uiCalls.size() == 1);
    ResetUI();
}

static void UIStateForgetModule()
{
    ResetUI();
    UIState::Register(~0ull, &OnUI, Tag(1));

    // Another module's unload leaves it.
    UIState::ForgetModule(GetModuleHandleW(L"kernel32.dll"));
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);
    CHECK(g_uiCalls.size() == 1);

    // Its own module's unload drops it.
    UIState::ForgetModule(GetModuleHandleW(nullptr));
    UIState::Publish(0);
    CHECK(g_uiCalls.size() == 1);
    ResetUI();
}

// The layout check found a class the menu-layer read uses changed.
static void UIStateMenuReadDisabled()
{
    ResetUI();
    UIState::Register(PLUGIN_UI_MAP, &OnUI, Tag(1));
    CHECK(UIState::MenuReadWanted());
    UIState::DisableMenuRead();
    CHECK(!UIState::MenuReadWanted());
    UIState::Register(PLUGIN_UI_INVENTORY, &OnUI, Tag(2));
    CHECK(!UIState::MenuReadWanted());
    ResetUI();
}

static void UIStateMenuReadDemand()
{
    ResetUI();
    CHECK(!UIState::MenuReadWanted());

    // A query does not start it, and never sees a menu bit.
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY | PLUGIN_UI_ANY_MENU | PLUGIN_UI_MAP);
    CHECK(UIState::Get() == PLUGIN_UI_IN_GAMEPLAY);
    CHECK(!UIState::MenuReadWanted());

    // A registration keeps it running for as long as it lasts.
    UIState::Register(PLUGIN_UI_MAP, &OnUI, Tag(1));
    CHECK(UIState::MenuReadWanted());
    UIState::Unregister(&OnUI, Tag(1));
    CHECK(!UIState::MenuReadWanted());

    // One for the cheap bits only does not start it.
    UIState::Register(PLUGIN_UI_CURSOR_UP | PLUGIN_UI_PAUSE_MENU, &OnUI, Tag(2));
    CHECK(!UIState::MenuReadWanted());
    ResetUI();
}

static void UIStateBuildMenuOpen()
{
    // Open: active widget, the game's cursor flag up.
    CHECK(UIState::BuildMenuOpen(true, true));
    // Placing a building: the widget stays active, the flag is off.
    CHECK(!UIState::BuildMenuOpen(true, false));
    // Closing: no longer active.
    CHECK(!UIState::BuildMenuOpen(false, true));
    CHECK(!UIState::BuildMenuOpen(false, false));
}

static void UIStateMenuBits()
{
    using UIState::MenuBits;
    using UIState::MenuKind;
    const uint64_t any = PLUGIN_UI_ANY_MENU;

    // Nothing on the layer: no bit.
    CHECK(MenuBits(0, nullptr, 0) == 0);

    // A screen on the layer sets ANY_MENU and its own bit. The widget list
    // keeps a closing screen until its transition has ended, so the same
    // list gives the same bits for the whole close animation.
    const MenuKind map[] = { MenuKind::Map };
    CHECK(MenuBits(1, map, 1) == (any | PLUGIN_UI_MAP));
    const MenuKind inventory[] = { MenuKind::Inventory };
    CHECK(MenuBits(1, inventory, 1) == (any | PLUGIN_UI_INVENTORY));
    const MenuKind build[] = { MenuKind::BuildMenu };
    CHECK(MenuBits(1, build, 1) == (any | PLUGIN_UI_BUILD_MENU));
    const MenuKind station[] = { MenuKind::StationMenu };
    CHECK(MenuBits(1, station, 1) == (any | PLUGIN_UI_STATION_MENU));

    // A screen without a bit of its own is ANY_MENU alone.
    const MenuKind other[] = { MenuKind::Other };
    CHECK(MenuBits(1, other, 1) == any);

    // A map closing under a pause menu: both stay on the layer, so the map
    // bit stays set until the map is gone.
    const MenuKind both[] = { MenuKind::Map, MenuKind::Other };
    CHECK(MenuBits(2, both, 2) == (any | PLUGIN_UI_MAP));
    const MenuKind gone[] = { MenuKind::Other };
    CHECK(MenuBits(1, gone, 1) == any);

    // A list longer than the kinds given is still not empty.
    CHECK(MenuBits(20, other, 1) == any);

    // Every bit it can set is one the menu read is gated on.
    CHECK((MenuBits(2, both, 2) & ~UIState::kMenuBits) == 0);

    // The state a callback sees: the map opens, closes under a pause menu,
    // and is gone. Only the changes of a bit in the mask are reported.
    ResetUI();
    UIState::Register(PLUGIN_UI_MAP, &OnUI, Tag(1));
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);
    CHECK(g_uiCalls.empty());
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY | MenuBits(1, map, 1));
    CHECK(g_uiCalls.size() == 1);
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY | MenuBits(2, both, 2));
    CHECK(g_uiCalls.size() == 1);
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY | MenuBits(1, gone, 1));
    CHECK(g_uiCalls.size() == 2);
    ResetUI();
}

static void OnUIThrows(uint64_t, uint64_t, void*)
{
    throw 1;
}

static void UIStateThrowingCallback()
{
    ResetUI();
    UIState::Register(~0ull, &OnUIThrows, Tag(1));
    UIState::Register(~0ull, &OnUI, Tag(2));

    // The next one is still called, this tick and the next.
    UIState::Publish(PLUGIN_UI_IN_GAMEPLAY);
    CHECK(g_uiCalls.size() == 1);
    UIState::Publish(0);
    CHECK(g_uiCalls.size() == 2);
    UIState::Unregister(&OnUIThrows, Tag(1));
    ResetUI();
}

// Who owns the input: a plugin's panel or capture token is exclusive only
// outside the cursor screens; the loader's own windows always are.
static void ExclusiveCapture()
{
    using InputArbitration::IsExclusive;
    // IsExclusive(loaderWindowOpen, pluginCaptures, cursorScreenUp)
    CHECK(!IsExclusive(false, false, false));
    CHECK(!IsExclusive(false, false, true));

    // Gameplay, no cursor: a panel or token captures as before.
    CHECK(IsExclusive(false, true, false));

    // The Escape menu or another cursor screen: the game's menu stays usable.
    CHECK(!IsExclusive(false, true, true));

    // F2 window, console and the rest stay exclusive on every screen.
    CHECK(IsExclusive(true, false, false));
    CHECK(IsExclusive(true, false, true));
    CHECK(IsExclusive(true, true, true));
}

// Which widgets are click-through while a cursor screen shares the mouse: a
// widget that takes the mouse only where uncovered follows the menu's hover.
static void WidgetClickThrough()
{
    using InputArbitration::WidgetIsClickThrough;
    // WidgetIsClickThrough(mouseShared, takesMouseAlways, takesMouseWhereUncovered, menuWidgetUnderCursor)

    // A plain widget is click-through over a cursor screen, hover or not.
    CHECK(WidgetIsClickThrough(true, false, false, false));
    CHECK(WidgetIsClickThrough(true, false, false, true));

    // The always-on opt-in takes the mouse everywhere.
    CHECK(!WidgetIsClickThrough(true, true, false, false));
    CHECK(!WidgetIsClickThrough(true, true, false, true));

    // The where-uncovered opt-in takes it only where no menu widget is hovered.
    CHECK(!WidgetIsClickThrough(true, false, true, false));
    CHECK(WidgetIsClickThrough(true, false, true, true));

    // With both opt-ins the always-on one wins.
    CHECK(!WidgetIsClickThrough(true, true, true, false));
    CHECK(!WidgetIsClickThrough(true, true, true, true));

    // Mouse not shared (exclusive capture, or no cursor screen): never
    // click-through here, whatever the flags and the hover.
    for (int bits = 0; bits < 8; ++bits)
    {
        const bool always = (bits & 1) != 0, uncovered = (bits & 2) != 0, hovered = (bits & 4) != 0;
        CHECK(!WidgetIsClickThrough(false, always, uncovered, hovered));
    }
}

// Keyboard in the shared modes: a text field owns the keys, and otherwise only a
// passthrough token's navigation claim does.
static void SharedKeyboard()
{
    using InputArbitration::SharedKeyboardGoesToImGui;
    // SharedKeyboardGoesToImGui(cooperative, wantCaptureKeyboard, wantTextInput)

    // Typing in a plugin's search box never reaches the game.
    CHECK(SharedKeyboardGoesToImGui(false, false, true));
    CHECK(SharedKeyboardGoesToImGui(false, true, true));
    CHECK(SharedKeyboardGoesToImGui(true, false, true));

    // No text field: the game keeps Escape, E and the rest.
    CHECK(!SharedKeyboardGoesToImGui(false, false, false));
    CHECK(!SharedKeyboardGoesToImGui(false, true, false));

    // Cooperative mode also keeps the keys ImGui claims for navigation.
    CHECK(SharedKeyboardGoesToImGui(true, true, false));
    CHECK(!SharedKeyboardGoesToImGui(true, false, false));
}

// A release for a press the game saw reaches it even if capture started in
// between; a release for a press it never saw stays kept.
static void ReleasePassthrough()
{
    using InputArbitration::PressesSeenByGame;
    using InputArbitration::ShouldKeepFromGame;
    // ShouldKeepFromGame(arbitrationKeeps, releaseOfSeenPress)
    CHECK(!ShouldKeepFromGame(false, false));
    CHECK(!ShouldKeepFromGame(false, true));
    CHECK(ShouldKeepFromGame(true, false));
    CHECK(!ShouldKeepFromGame(true, true));

    constexpr uint32_t kEscape = 0x1B;
    constexpr uint32_t kTab    = 0x09;
    PressesSeenByGame seen;

    // Shared mode: Escape goes down and reaches the game. The tick then flips to
    // exclusive, and the key-up is still handed over.
    seen.Pressed(kEscape);
    CHECK(!ShouldKeepFromGame(true, seen.TakeRelease(kEscape)));

    // Exclusive from the start: the press never reached the game, so its
    // key-up stays kept.
    CHECK(ShouldKeepFromGame(true, seen.TakeRelease(kTab)));

    // A release is handed over once; a second one is kept again.
    CHECK(ShouldKeepFromGame(true, seen.TakeRelease(kEscape)));

    // Auto-repeat records the press once.
    seen.Pressed(kEscape);
    seen.Pressed(kEscape);
    CHECK(seen.TakeRelease(kEscape));
    CHECK(!seen.TakeRelease(kEscape));

    // Keys are tracked independently.
    seen.Pressed(kEscape);
    seen.Pressed(kTab);
    CHECK(seen.TakeRelease(kTab));
    CHECK(seen.TakeRelease(kEscape));
}

// A focused text field keeps the keys it owns from the game, as before: only
// a release of a press the game saw is exempt, and typing never reaches it.
static void ReleasePassthroughTextField()
{
    using InputArbitration::PressesSeenByGame;
    using InputArbitration::SharedKeyboardGoesToImGui;
    using InputArbitration::ShouldKeepFromGame;
    PressesSeenByGame seen;

    // Typing: the text field has focus, the press is kept, so is the release.
    const bool typing = SharedKeyboardGoesToImGui(false, true, true);
    CHECK(ShouldKeepFromGame(typing, seen.TakeRelease('A')));

    // A key held down before the field took focus gets its release, so the
    // game does not keep it held.
    seen.Pressed('W');
    CHECK(!ShouldKeepFromGame(typing, seen.TakeRelease('W')));
}

// ---------------------------------------------------------------------------
// The InputKey hook's key lookup: the event's own FName text, never the keys held
// ---------------------------------------------------------------------------

using Hooks::Input::NameToModKey;
using Hooks::Input::SampleCurrentModifiers;
using Hooks::Input::SetComboBlocking;
using Hooks::Input::ShouldBlock;

// What the hook decides for a Pressed event whose FName reads `name`: the key
// the name stands for, then the blocking map under the modifiers held now.
static bool InputKeyBlocked(const char* name)
{
    return ShouldBlock(NameToModKey(name), SampleCurrentModifiers());
}

static void BlockedKeysForTest(bool on)
{
    SetComboBlocking("Test|Controls|Slow", "LeftControl", on);
    SetComboBlocking("Test|Controls|Toggle", "F10", on);
}

// A key's UE name finds that key whatever else is down, and every key the
// registry names finds itself.
static void KeyNameResolvesToItself()
{
    Reset();
    SetKeyDown(VK_LCONTROL, true);
    SetKeyDown(VK_F10, true);
    CHECK(NameToModKey("F5") == EModKey::F5);
    CHECK(NameToModKey("LeftControl") == EModKey::LeftControl);
    CHECK(NameToModKey("LeftMouseButton") == EModKey::LeftMouseButton);
    CHECK(NameToModKey("Tilde") == EModKey::Tilde);
    CHECK(NameToModKey("SpaceBar") == EModKey::SpaceBar);

    int named = 0;
    for (uint32_t i = 0; i < static_cast<uint32_t>(EModKey::Unknown); ++i)
    {
        const EModKey key = static_cast<EModKey>(i);
        const char* name = Hooks::Input::ModKeyToName(key);
        if (!name) continue;
        ++named;
        CHECK(NameToModKey(name) == key);
    }
    CHECK(named > 90);
}

// A wheel notch, a gamepad button or axis has no mod key, with a registered key
// held or not, and a blocked key's entry never reaches it.
static void NamesWithoutAModKey()
{
    Reset();
    BlockedKeysForTest(true);
    const char* names[] = { "MouseScrollUp", "MouseScrollDown", "MouseWheelAxis", "MouseX", "MouseY",
                            "Gamepad_FaceButton_Bottom", "Gamepad_LeftTriggerAxis", "None", "" };
    for (int held = 0; held < 2; ++held)
    {
        SetKeyDown(VK_LCONTROL, held != 0);
        for (const char* name : names)
        {
            CHECK(NameToModKey(name) == EModKey::Unknown);
            CHECK(!InputKeyBlocked(name));
        }
    }
    BlockedKeysForTest(false);
}

// The wheel went dead when its first notch was read as LeftControl: with Ctrl
// let go, a plain notch matched the plain "LeftControl" blocking entry.
static void WheelWithBlockedControl()
{
    Reset();
    BlockedKeysForTest(true);
    SetKeyDown(VK_LCONTROL, true);
    CHECK(!InputKeyBlocked("MouseScrollUp"));
    SetKeyDown(VK_LCONTROL, false);
    CHECK(!InputKeyBlocked("MouseScrollUp"));
    CHECK(!InputKeyBlocked("MouseScrollDown"));
    CHECK(InputKeyBlocked("F10"));         // a blocking key still blocks
    BlockedKeysForTest(false);
    CHECK(!InputKeyBlocked("F10"));
}

// Holding one blocked key and pressing another blocks only the blocked one,
// each way round.
static void BlockedKeyHeldOtherPressed()
{
    Reset();
    BlockedKeysForTest(true);
    SetKeyDown(VK_F10, true);
    CHECK(!InputKeyBlocked("K"));
    CHECK(!InputKeyBlocked("LeftMouseButton"));
    CHECK(!InputKeyBlocked("F5"));
    CHECK(InputKeyBlocked("F10"));
    SetKeyDown(VK_F10, false);

    SetKeyDown('K', true);
    CHECK(InputKeyBlocked("F10"));         // blocked whatever else is held
    SetKeyDown('K', false);
    BlockedKeysForTest(false);
}

// A combo blocks only under its own modifiers; non-blocking keys are untouched.
static void BlockingComboModifiers()
{
    Reset();
    SetComboBlocking("Test|Controls|Save", "Ctrl+S", true);
    CHECK(!InputKeyBlocked("S"));
    SetKeyDown(VK_LCONTROL, true);
    CHECK(InputKeyBlocked("S"));
    CHECK(!InputKeyBlocked("D"));
    SetKeyDown(VK_LSHIFT, true);
    CHECK(!InputKeyBlocked("S"));          // Ctrl+Shift+S is another combo
    SetComboBlocking("Test|Controls|Save", "Ctrl+S", false);
    SetKeyDown(VK_LSHIFT, false);
    CHECK(!InputKeyBlocked("S"));
}

// A plugin's blocking goes when it unloads, and only its own: a combo another
// plugin also blocks stays blocked, and a plugin whose name starts with the
// same letters is not touched.
static void ForgetPluginBlockingDropsItsOwners()
{
    Reset();
    char blocked[256];
    SetComboBlocking("Drone|Controls|Slow Key", "LeftControl", true);
    SetComboBlocking("Drone|Controls|Toggle", "F10", true);
    SetComboBlocking("Cheats|Controls|Toggle", "F10", true);
    SetComboBlocking("DroneExtras|Controls|Boost", "F9", true);
    CHECK(ShouldBlock(EModKey::LeftControl, EModKeyMod_None));

    Hooks::Input::ForgetPluginBlocking("Drone");
    CHECK(!ShouldBlock(EModKey::LeftControl, EModKeyMod_None));    // only Drone asked for it
    CHECK(ShouldBlock(EModKey::F10, EModKeyMod_None));             // Cheats still does
    CHECK(ShouldBlock(EModKey::F9, EModKeyMod_None));              // DroneExtras is another plugin

    Hooks::Input::ForgetPluginBlocking("Drone");                   // nothing left: harmless
    Hooks::Input::ForgetPluginBlocking("");
    Hooks::Input::ForgetPluginBlocking(nullptr);
    CHECK(ShouldBlock(EModKey::F10, EModKeyMod_None));

    Hooks::Input::ForgetPluginBlocking("Cheats");
    Hooks::Input::ForgetPluginBlocking("DroneExtras");
    int blockingCount = -1;
    Hooks::Input::GetRegistrationCounts(nullptr, nullptr, nullptr, &blockingCount);
    CHECK(blockingCount == 0);                                     // emptied combos are erased
    Hooks::Input::GetBlockedCombos(blocked, sizeof(blocked));
    CHECK(blocked[0] == '\0');
}

// ---------------------------------------------------------------------------
// A plugin the joined server denies as a whole
// ---------------------------------------------------------------------------
static std::atomic<int> g_gatePressed{ 0 };
static std::atomic<int> g_gateReleased{ 0 };
static void OnGate(EModKey, EModKeyEvent event)
{
    ++(event == EModKeyEvent::Pressed ? g_gatePressed : g_gateReleased);
}
static void OnGateCombo(EModKey key, EModKeyModifiers, EModKeyEvent event) { OnGate(key, event); }

static void ResetGate()
{
    Reset();
    g_gatePressed = 0;
    g_gateReleased = 0;
}

static void DeniedPluginHearsReleasesOnly()
{
    ResetGate();
    const HMODULE self = GetModuleHandleW(nullptr);
    PluginGuard::Track(self, "A");
    for (const EModKeyEvent event : { EModKeyEvent::Pressed, EModKeyEvent::Released })
    {
        Hooks::Input::RegisterKeybind(EModKey::K, event, OnGate);
        Hooks::Input::RegisterKeybindByName("K", event, OnGate);
        Hooks::Input::RegisterKeybindCombo(EModKey::K, EModKeyMod_None, event, OnGateCombo);
    }

    Press('K');
    Release('K');
    const int each = g_gatePressed.load();
    CHECK(each == 3);
    CHECK(g_gateReleased.load() == each);

    // The deny arrives while the key is held: the release still comes.
    ResetGate();
    Press('K');
    const std::vector<HMODULE> newly = PluginGuard::SetDenied({ "a" });    // case is ignored
    CHECK(newly.size() == 1 && newly[0] == self);
    CHECK(PluginGuard::SetDenied({ "A" }).empty());                        // already denied
    Release('K');
    CHECK(g_gatePressed.load() == each);
    CHECK(g_gateReleased.load() == each);

    ResetGate();
    Press('K');
    Release('K');
    CHECK(g_gatePressed.load() == 0);
    CHECK(g_gateReleased.load() == each);

    ResetGate();
    CHECK(PluginGuard::SetDenied({}).empty());
    Press('K');
    Release('K');
    CHECK(g_gatePressed.load() == each);
    CHECK(g_gateReleased.load() == each);

    Hooks::Input::ForgetModule(self);
    PluginGuard::Untrack(self);
}

// A denied plugin's exact bind no longer shadows another plugin's plain bind.
static void DeniedExactBindShadowsNothing()
{
    ResetGate();
    const HMODULE self = GetModuleHandleW(nullptr);
    const HMODULE b = GetModuleHandleW(L"kernel32.dll");
    PluginGuard::Track(b, "B");
    // A callback that lives in B and ignores its arguments.
    const auto inB = reinterpret_cast<PluginKeybindComboCallback>(GetProcAddress(b, "GetCurrentProcessId"));
    Hooks::Input::RegisterKeybindByName("K", EModKeyEvent::Pressed, OnGate);
    Hooks::Input::RegisterKeybindCombo(EModKey::K, EModKeyMod_Ctrl, EModKeyEvent::Pressed, inB);

    SetKeyDown(VK_LCONTROL, true);
    Press('K');
    Release('K');
    CHECK(g_gatePressed.load() == 0);      // B's Ctrl+K claims the press

    PluginGuard::SetDenied({ "B" });
    Press('K');
    Release('K');
    CHECK(g_gatePressed.load() == 1);

    PluginGuard::SetDenied({});
    SetKeyDown(VK_LCONTROL, false);
    Hooks::Input::ForgetModule(b);
    Hooks::Input::ForgetModule(self);
    PluginGuard::Untrack(b);
}

// A denied plugin takes no key from the game; another owner of the combo still does.
static void DeniedPluginBlocksNoKey()
{
    Reset();
    const HMODULE self = GetModuleHandleW(nullptr);
    PluginGuard::Track(self, "Drone");
    SetComboBlocking("Drone|Controls|Toggle", "F10", true);
    SetComboBlocking("Drone|Controls|Boost", "F9", true);
    SetComboBlocking("Cheats|Controls|Toggle", "F10", true);
    CHECK(ShouldBlock(EModKey::F9, EModKeyMod_None));

    PluginGuard::SetDenied({ "Drone" });
    CHECK(!ShouldBlock(EModKey::F9, EModKeyMod_None));
    CHECK(ShouldBlock(EModKey::F10, EModKeyMod_None));

    PluginGuard::SetDenied({});
    CHECK(ShouldBlock(EModKey::F9, EModKeyMod_None));

    Hooks::Input::ForgetPluginBlocking("Drone");
    Hooks::Input::ForgetPluginBlocking("Cheats");
    PluginGuard::Untrack(self);
}

// Inside a loader call into a denied plugin no key reads as held, and the caller
// is known to be denied, which is what the debug draws check. A call into a
// plugin that is not denied, and a call outside any, read the keyboard.
static void DeniedPluginPollsNoHeldKey()
{
    Reset();
    const HMODULE self = GetModuleHandleW(nullptr);
    const HMODULE b = GetModuleHandleW(L"kernel32.dll");
    PluginGuard::Track(self, "A");
    PluginGuard::Track(b, "B");
    const void* inA = reinterpret_cast<const void*>(&OnGate);
    const void* inB = reinterpret_cast<const void*>(GetProcAddress(b, "GetCurrentProcessId"));
    SetKeyDown('K', true);

    PluginGuard::SetDenied({ "A" });
    CHECK(IsKeyHeld("K"));
    CHECK(!PluginGuard::IsCallerDenied());
    {
        PluginGuard::RunningScope a(inA);
        CHECK(!IsKeyHeld("K"));
        CHECK(PluginGuard::IsCallerDenied());
        {
            // The innermost call counts.
            PluginGuard::RunningScope other(inB);
            CHECK(IsKeyHeld("K"));
            CHECK(!PluginGuard::IsCallerDenied());
        }
        CHECK(!IsKeyHeld("K"));

        // Another thread is not inside the call this one is in.
        bool held = false;
        std::thread([&] { held = IsKeyHeld("K"); }).join();
        CHECK(held);
    }
    CHECK(PluginGuard::RunningCallback() == nullptr);

    PluginGuard::SetDenied({});
    {
        PluginGuard::RunningScope a(inA);
        CHECK(IsKeyHeld("K"));
        CHECK(!PluginGuard::IsCallerDenied());
    }

    PluginGuard::Untrack(b);
    PluginGuard::Untrack(self);
}

// A name longer than the crash report keeps is still matched whole, by callback
// and by name. A plugin tracked after the deny starts denied.
static void DeniedLongName()
{
    const HMODULE self = GetModuleHandleW(nullptr);
    const std::string name = std::string(100, 'n') + "Mod";
    const void* callback = reinterpret_cast<const void*>(&OnGate);
    PluginGuard::SetDenied({ name });
    PluginGuard::Track(self, name.c_str());
    const std::vector<std::string> tracked = PluginGuard::TrackedNames();
    CHECK(tracked.size() == 1 && tracked[0] == name);
    CHECK(PluginGuard::IsDenied(callback));
    CHECK(PluginGuard::IsDeniedName(name.c_str()));
    CHECK(!PluginGuard::IsDeniedName(name.substr(0, 63).c_str()));

    PluginGuard::SetDenied({});
    CHECK(!PluginGuard::IsDenied(callback));
    CHECK(!PluginGuard::IsDeniedName(name.c_str()));
    PluginGuard::Untrack(self);
}

// ---------------------------------------------------------------------------
// UELog::Write: the text handed to the engine's BasicLogV is a format string,
// so every '%' in a message must arrive doubled.
// ---------------------------------------------------------------------------
static std::wstring g_lastFormat;
static int g_logCalls = 0;

static void __fastcall FakeBasicLogV(const UELog::FLogCategoryBase*,
                                     const UELog::FStaticBasicLogRecord* record, char*)
{
    g_lastFormat = record->Format;
    ++g_logCalls;
}

static std::wstring LoggedFormat(const std::string& message)
{
    g_lastFormat.clear();
    UELog::Write(UELog::ELogVerbosity::Log, message.c_str());
    return g_lastFormat;
}

static void UELogEscapesPercent()
{
    UELog::g_basicLogV = &FakeBasicLogV;
    UELog::g_initialized.store(true);

    CHECK(LoggedFormat("plain") == L"plain");
    CHECK(LoggedFormat("100%") == L"100%%");
    CHECK(LoggedFormat("%d%s") == L"%%d%%s");
    CHECK(LoggedFormat("%%") == L"%%%%");
    CHECK(LoggedFormat("a%25b") == L"a%%25b");
    CHECK(LoggedFormat("") == L"");

    // A message that doubles to more than the buffer holds is cut, still
    // terminated, and ends on a whole "%%" pair.
    g_logCalls = 0;
    const std::wstring cut = LoggedFormat(std::string(1500, '%'));
    CHECK(g_logCalls == 1);
    CHECK(cut.size() == 2046);
    CHECK(cut.find_first_not_of(L'%') == std::wstring::npos);

    // A cut that falls after a "%%" pair keeps the text that fits.
    const std::wstring cutText = LoggedFormat(std::string(1000, '%') + std::string(1000, 'x'));
    CHECK(cutText.size() == 2047);
    CHECK(cutText.compare(0, 2000, std::wstring(2000, L'%')) == 0);
    CHECK(cutText.find_first_not_of(L'x', 2000) == std::wstring::npos);

    // A surrogate pair (U+1F600) is kept whole when it fits and dropped whole
    // when it does not.
    const std::string smile = { char(0xF0), char(0x9F), char(0x98), char(0x80) };
    const std::wstring fits = LoggedFormat(std::string(1022, '%') + smile);
    CHECK(fits.size() == 2046);
    CHECK(fits[2044] == 0xD83D && fits[2045] == 0xDE00);
    const std::wstring dropped = LoggedFormat(std::string(1023, '%') + smile);
    CHECK(dropped.size() == 2046);
    CHECK(dropped.find_first_not_of(L'%') == std::wstring::npos);

    UELog::g_initialized.store(false);
    UELog::g_basicLogV = nullptr;
}

// ---------------------------------------------------------------------------
// Clearing a key setting and binding it again from the config page
//
// A made-up plugin with a menu key (Panel|OpenKey) and a second key
// (Lamp|FlashKey). Its callbacks live in this program, which stands in for the
// plugin's DLL. The calls are the ones the config page makes on a commit.
// ---------------------------------------------------------------------------

using Hooks::Input::KeybindSetting;

static const char* const kLantern = "LanternPlugin";
static const char* const kOpen    = "Panel|OpenKey";
static const char* const kFlash   = "Lamp|FlashKey";

static std::atomic<int> g_open{ 0 };
static std::atomic<int> g_flash{ 0 };

static void OnOpen(EModKey, EModKeyEvent event)
{
    if (event == EModKeyEvent::Pressed) ++g_open;
}

static void OnFlash(EModKey, EModKeyEvent event)
{
    if (event == EModKeyEvent::Pressed) ++g_flash;
}

static std::vector<KeybindSetting> OtherIs(const char* id, const char* value)
{
    return { { id, value } };
}

// The plugin loaded afresh, with nothing registered.
static void ResetLantern()
{
    Reset();
    Hooks::Input::ForgetModule(GetModuleHandleW(nullptr));
    TestDoubles::pluginModule = GetModuleHandleW(nullptr);
}

static void Register(const char* name, PluginKeybindCallback callback)
{
    Hooks::Input::RegisterKeybindByName(name, EModKeyEvent::Pressed, callback);
}

static void Unregister(const char* name, PluginKeybindCallback callback)
{
    Hooks::Input::UnregisterKeybindByName(name, EModKeyEvent::Pressed, callback);
}

static void Rebind(const char* id, const char* from, const char* to,
                   const std::vector<KeybindSetting>& others)
{
    Hooks::Input::UpdateKeybindByName(kLantern, id, from, to, others);
}

static bool NeedsReload(const char* id, bool blank, const std::vector<KeybindSetting>& others)
{
    return Hooks::Input::KeybindNeedsReload(kLantern, id, blank, others);
}

// How often each callback fires for one press of `vk`.
struct Heard
{
    int open;
    int flash;
};

static Heard Tap(int vk)
{
    g_open = 0;
    g_flash = 0;
    Press(vk);
    Release(vk);
    return { g_open.load(), g_flash.load() };
}

#define CHECK_HEARD(vk, wantOpen, wantFlash)                                     \
    do {                                                                         \
        const Heard h_ = Tap(vk);                                                \
        CHECK(h_.open == (wantOpen));                                            \
        CHECK(h_.flash == (wantFlash));                                          \
    } while (0)

// Every key and button once.
static Heard TapEverything()
{
    g_open = 0;
    g_flash = 0;
    for (int vk = 1; vk < 256; ++vk)
    {
        Press(vk);
        Release(vk);
    }
    for (const UINT msg : { WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN, WM_XBUTTONDOWN, WM_MOUSEWHEEL })
        ProcessWindowMessage(msg, MAKEWPARAM(0, WHEEL_DELTA), 0);
    return { g_open.load(), g_flash.load() };
}

static int NamedCount()
{
    int named = 0;
    Hooks::Input::GetRegistrationCounts(nullptr, &named, nullptr, nullptr);
    return named;
}

static void RebindClearedLive()
{
    ResetLantern();
    Register("F10", OnOpen);
    Register("F9", OnFlash);
    CHECK_HEARD(VK_F10, 1, 0);
    CHECK_HEARD(VK_F9, 0, 1);

    Rebind(kOpen, "F10", "", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F10, 0, 0);               // cleared: stops at once
    CHECK_HEARD(VK_F9, 0, 1);
    CHECK(NamedCount() == 1);                // a waiting entry is not a keybind
    CHECK(!NeedsReload(kOpen, true, OtherIs(kFlash, "F9")));
    CHECK(!NeedsReload(kFlash, false, OtherIs(kOpen, "")));

    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK_HEARD(VK_F10, 0, 0);
    CHECK_HEARD(VK_F9, 0, 1);
    CHECK(NamedCount() == 2);
    CHECK(!NeedsReload(kOpen, false, OtherIs(kFlash, "F9")));
}

// Both keys cleared and bound again in the other order, each to its own.
static void RebindTwoCleared()
{
    ResetLantern();
    Register("F10", OnOpen);
    Register("F9", OnFlash);
    Rebind(kOpen, "F10", "", OtherIs(kFlash, "F9"));
    Rebind(kFlash, "F9", "", OtherIs(kOpen, ""));
    CHECK(!NeedsReload(kOpen, true, OtherIs(kFlash, "")));
    CHECK(!NeedsReload(kFlash, true, OtherIs(kOpen, "")));
    Rebind(kFlash, "", "F7", OtherIs(kOpen, ""));
    CHECK_HEARD(VK_F7, 0, 1);
    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F7"));
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK_HEARD(VK_F7, 0, 1);
}

static void StartMenuBlankSecondSet()
{
    ResetLantern();
    Register("", OnOpen);
    Register("F9", OnFlash);
    const Heard before = TapEverything();
    CHECK(before.open == 0);
    CHECK(before.flash == 1);                // F9 only
    CHECK(!NeedsReload(kOpen, true, OtherIs(kFlash, "F9")));
    CHECK(!NeedsReload(kFlash, false, OtherIs(kOpen, "")));

    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK_HEARD(VK_F9, 0, 1);
    CHECK(!NeedsReload(kOpen, false, OtherIs(kFlash, "F9")));

    // From here it is an ordinary key: it clears and binds like any other.
    Rebind(kOpen, "F8", "", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F8, 0, 0);
    Rebind(kOpen, "", "F7", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F7, 1, 0);
}

// Two registrations made blank carry no setting name: neither may be given to
// either setting, and both settings say so.
static void StartBothBlank()
{
    ResetLantern();
    Register("", OnOpen);
    Register("", OnFlash);
    CHECK(NeedsReload(kOpen, true, OtherIs(kFlash, "")));
    CHECK(NeedsReload(kFlash, true, OtherIs(kOpen, "")));

    Rebind(kOpen, "", "F8", OtherIs(kFlash, ""));
    CHECK_HEARD(VK_F8, 0, 0);
    CHECK(NeedsReload(kOpen, false, OtherIs(kFlash, "")));
    CHECK(NeedsReload(kFlash, true, OtherIs(kOpen, "F8")));

    Rebind(kFlash, "", "F7", OtherIs(kOpen, "F8"));
    CHECK_HEARD(VK_F7, 0, 0);
    CHECK_HEARD(VK_F8, 0, 0);
    CHECK(NeedsReload(kFlash, false, OtherIs(kOpen, "F8")));

    // Changed again while out of step, then cleared: still not live.
    Rebind(kOpen, "F8", "F6", OtherIs(kFlash, "F7"));
    CHECK_HEARD(VK_F6, 0, 0);
    CHECK(NeedsReload(kOpen, false, OtherIs(kFlash, "F7")));
    Rebind(kOpen, "F6", "", OtherIs(kFlash, "F7"));
    CHECK(NeedsReload(kOpen, true, OtherIs(kFlash, "F7")));
    const Heard after = TapEverything();
    CHECK(after.open == 0);
    CHECK(after.flash == 0);

    // The label goes with the plugin.
    Hooks::Input::ForgetModule(GetModuleHandleW(nullptr));
    CHECK(!NeedsReload(kFlash, false, OtherIs(kOpen, "")));
}

// The second setting registers nothing while blank, so the one blank
// registration may be the menu's. It is not handed to the second setting.
static void BlankNotGivenToAnotherSetting()
{
    ResetLantern();
    Register("", OnOpen);
    Rebind(kFlash, "", "F7", OtherIs(kOpen, ""));
    CHECK_HEARD(VK_F7, 0, 0);
    CHECK(NeedsReload(kFlash, false, OtherIs(kOpen, "")));
    CHECK(NeedsReload(kOpen, true, OtherIs(kFlash, "F7")));
}

// A plugin that bound the blank callback to a fixed key of its own: that
// blank is no longer given to a setting.
static void BlankUsedByThePlugin()
{
    ResetLantern();
    Register("", OnOpen);
    Register("F6", OnOpen);
    Rebind(kFlash, "", "F7", OtherIs(kOpen, "F6"));
    CHECK_HEARD(VK_F7, 0, 0);
    CHECK_HEARD(VK_F6, 1, 0);
}

static void WaitingEntriesNeverFire()
{
    ResetLantern();
    Register("", OnOpen);                    // registered blank
    Register("F9", OnFlash);
    Rebind(kFlash, "F9", "", OtherIs(kOpen, ""));   // cleared
    CHECK(NamedCount() == 0);

    const Heard heard = TapEverything();
    CHECK(heard.open == 0);
    CHECK(heard.flash == 0);

    // A waiting entry has no key; a dispatch for no key must not find it.
    Hooks::Input::DispatchCombo(EModKey::Unknown, EModKeyMod_None, EModKeyEvent::Pressed);
    Hooks::Input::Dispatch(EModKey::Unknown, EModKeyMod_None, EModKeyEvent::Pressed);
    CHECK(g_open.load() == 0);
    CHECK(g_flash.load() == 0);
}

static void ClearsThenUnregisters()
{
    // By the blank value the setting holds at shutdown.
    ResetLantern();
    Register("F10", OnOpen);
    Rebind(kOpen, "F10", "", {});
    Unregister("", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 0, 0);
    CHECK(!NeedsReload(kOpen, false, {}));

    // By the name it was registered with.
    ResetLantern();
    Register("F10", OnOpen);
    Rebind(kOpen, "F10", "", {});
    Unregister("F10", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 0, 0);

    // A blank registration taken back before it was ever given a key.
    ResetLantern();
    Register("", OnOpen);
    Unregister("", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 0, 0);
    CHECK(!NeedsReload(kOpen, false, {}));
}

// A plugin that moves its own binding when told of the change, which happens
// before the config page's commit reaches the registry. One press, one call.
// A plugin with its own key picker binds the new key and, having registered
// blank, has no old name to unregister.
static void OwnBindAfterBlankClaimReplacesIt()
{
    ResetLantern();
    Register("", OnFlash);
    Rebind(kFlash, "", "F7", {});
    CHECK_HEARD(VK_F7, 0, 1);
    Register("F6", OnFlash);
    CHECK_HEARD(VK_F7, 0, 0);
    CHECK_HEARD(VK_F6, 0, 1);
    CHECK(NamedCount() == 1);
    CHECK(!NeedsReload(kFlash, false, {}));
    CHECK(!Hooks::Input::HasKeybindPending(kLantern));

    // The same key the page gave it: still one, now under a name it knows.
    ResetLantern();
    Register("", OnFlash);
    Rebind(kFlash, "", "F7", {});
    Register("F7", OnFlash);
    CHECK_HEARD(VK_F7, 0, 1);
    CHECK(NamedCount() == 1);
    Unregister("F7", OnFlash);
    CHECK(NamedCount() == 0);

    // Another callback's claimed key stays.
    ResetLantern();
    Register("", OnOpen);
    Rebind(kOpen, "", "F8", {});
    Register("F6", OnFlash);
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK_HEARD(VK_F6, 0, 1);
}

static void SelfHandlingPluginFiresOnce()
{
    // Unregisters the old name and registers the new one, blank included.
    ResetLantern();
    Register("F10", OnOpen);
    Unregister("F10", OnOpen);
    Register("", OnOpen);
    Rebind(kOpen, "F10", "", {});
    CHECK_HEARD(VK_F10, 0, 0);
    Unregister("", OnOpen);
    Register("F8", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK(NamedCount() == 1);
    CHECK(!NeedsReload(kOpen, false, {}));

    // Leaves a blank name alone: nothing to unregister, nothing registered.
    ResetLantern();
    Register("F10", OnOpen);
    Unregister("F10", OnOpen);
    Rebind(kOpen, "F10", "", {});
    Register("F8", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK(NamedCount() == 1);
    CHECK(!NeedsReload(kOpen, false, {}));

    // The loader parked the entry; the plugin binds the new key itself.
    ResetLantern();
    Register("F10", OnOpen);
    Rebind(kOpen, "F10", "", {});
    Register("F8", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK(NamedCount() == 1);

    // Started blank, and binds the new key itself without unregistering.
    ResetLantern();
    Register("", OnOpen);
    Register("F8", OnOpen);
    Rebind(kOpen, "", "F8", {});
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK(NamedCount() == 1);
    CHECK(!NeedsReload(kOpen, false, {}));

    // Adds the new key and keeps the old registration.
    ResetLantern();
    Register("F10", OnOpen);
    Register("F8", OnOpen);
    Rebind(kOpen, "F10", "F8", {});
    CHECK_HEARD(VK_F8, 1, 0);
    CHECK_HEARD(VK_F10, 0, 0);
    CHECK(NamedCount() == 1);
}

// Two settings on one key: clearing one cannot tell its registration from the
// other's, so neither moves and only the changed one says it is out of step.
static void SharedKeyIsNotGuessed()
{
    ResetLantern();
    Register("F10", OnOpen);
    Register("F10", OnFlash);
    Rebind(kOpen, "F10", "", OtherIs(kFlash, "F10"));
    CHECK_HEARD(VK_F10, 1, 1);
    CHECK(NeedsReload(kOpen, true, OtherIs(kFlash, "F10")));
    CHECK(!NeedsReload(kFlash, false, OtherIs(kOpen, "")));

    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F10"));
    CHECK_HEARD(VK_F8, 0, 0);
    CHECK_HEARD(VK_F10, 1, 1);
    CHECK(NeedsReload(kOpen, false, OtherIs(kFlash, "F10")));

    // Back on the key both are still bound to: nothing waits for a reload.
    Rebind(kOpen, "F8", "F10", OtherIs(kFlash, "F10"));
    CHECK(!NeedsReload(kOpen, false, OtherIs(kFlash, "F10")));
}

static void NonBlankRebindMovesAtOnce()
{
    ResetLantern();
    Register("F10", OnOpen);
    Register("F9", OnFlash);
    Rebind(kOpen, "F10", "Ctrl+F8", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F10, 0, 0);
    SetKeyDown(VK_LCONTROL, true);
    CHECK_HEARD(VK_F8, 1, 0);
    SetKeyDown(VK_LCONTROL, false);
    CHECK_HEARD(VK_F9, 0, 1);

    // The plugin still unregisters by the name it first used.
    Unregister("F10", OnOpen);
    CHECK(NamedCount() == 1);
}

// The same for a plain re-bind: moving both would put one setting's callback on
// the other's key, and a later clear and bind would carry it along.
static void SharedKeyRebindIsNotGuessed()
{
    ResetLantern();
    Register("F10", OnOpen);
    Register("F10", OnFlash);
    Rebind(kFlash, "F10", "F6", OtherIs(kOpen, "F10"));
    CHECK_HEARD(VK_F10, 1, 1);
    CHECK_HEARD(VK_F6, 0, 0);
    CHECK(NeedsReload(kFlash, false, OtherIs(kOpen, "F10")));
    CHECK(!NeedsReload(kOpen, false, OtherIs(kFlash, "F6")));

    Rebind(kFlash, "F6", "F10", OtherIs(kOpen, "F10"));
    CHECK(!NeedsReload(kFlash, false, OtherIs(kOpen, "F10")));

    // One callback for two settings, brought together on one key: it is
    // registered once, and stays for the setting that did not move.
    ResetLantern();
    Register("F9", OnOpen);
    Register("F8", OnOpen);
    Rebind(kFlash, "F8", "F9", OtherIs(kOpen, "F9"));
    CHECK_HEARD(VK_F9, 1, 0);
    CHECK(NamedCount() == 1);
    Rebind(kFlash, "F9", "F7", OtherIs(kOpen, "F9"));
    CHECK_HEARD(VK_F9, 1, 0);
    CHECK_HEARD(VK_F7, 0, 0);
    CHECK(NeedsReload(kFlash, false, OtherIs(kOpen, "F9")));
}

// A setting out of step still holds the key its callback is on, whatever the
// config page shows for it.
static void OutOfStepSettingHoldsItsKey()
{
    ResetLantern();
    Register("F10", OnOpen);
    Register("F10", OnFlash);
    Rebind(kOpen, "F10", "", OtherIs(kFlash, "F10"));
    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F10"));
    Rebind(kFlash, "F10", "", OtherIs(kOpen, "F8"));
    Rebind(kFlash, "", "F7", OtherIs(kOpen, "F8"));
    CHECK_HEARD(VK_F7, 0, 0);
    CHECK_HEARD(VK_F10, 1, 1);
    CHECK(NeedsReload(kOpen, false, OtherIs(kFlash, "F7")));
    CHECK(NeedsReload(kFlash, false, OtherIs(kOpen, "F8")));

    // A plain re-bind, with the other setting cleared.
    ResetLantern();
    Register("F10", OnOpen);
    Register("F10", OnFlash);
    Rebind(kOpen, "F10", "", OtherIs(kFlash, "F10"));
    Rebind(kFlash, "F10", "F6", OtherIs(kOpen, ""));
    CHECK_HEARD(VK_F6, 0, 0);
    CHECK_HEARD(VK_F10, 1, 1);
    CHECK(NeedsReload(kOpen, true, OtherIs(kFlash, "F6")));
    CHECK(NeedsReload(kFlash, false, OtherIs(kOpen, "")));
}

// A plugin may spell a key name differently from the ini.
static void ClearFindsAKeySpeltDifferently()
{
    ResetLantern();
    Register("ctrl+f8", OnOpen);
    Rebind(kOpen, "Ctrl+F8", "", {});
    SetKeyDown(VK_LCONTROL, true);
    CHECK_HEARD(VK_F8, 0, 0);
    SetKeyDown(VK_LCONTROL, false);
    CHECK(NamedCount() == 0);
}

// One callback on a set key and a blank one. The config page gives the blank one
// a key, then the plugin's own picker binds the callback elsewhere without
// unregistering: the page's key goes, and its setting says so.
static void SharedCallbackLosingAClaimedKeyIsLabelled()
{
    ResetLantern();
    Register("F9", OnFlash);
    Register("", OnFlash);
    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F9"));
    CHECK_HEARD(VK_F8, 0, 1);
    CHECK(!NeedsReload(kOpen, false, OtherIs(kFlash, "F9")));
    Register("F7", OnFlash);
    CHECK_HEARD(VK_F8, 0, 0);
    CHECK_HEARD(VK_F7, 0, 1);
    CHECK_HEARD(VK_F9, 0, 1);
    CHECK(NeedsReload(kOpen, false, OtherIs(kFlash, "F7")));
    CHECK(!NeedsReload(kFlash, false, OtherIs(kOpen, "F8")));

    // Bound to the key the page gave it, nothing is lost.
    ResetLantern();
    Register("F9", OnFlash);
    Register("", OnFlash);
    Rebind(kOpen, "", "F8", OtherIs(kFlash, "F9"));
    Register("F8", OnFlash);
    CHECK_HEARD(VK_F8, 0, 1);
    CHECK(!NeedsReload(kOpen, false, OtherIs(kFlash, "F9")));
}

static void PendingOnlyWhenSomethingCanBeLabelled()
{
    ResetLantern();
    CHECK(!Hooks::Input::HasKeybindPending(kLantern));
    Register("F10", OnOpen);
    CHECK(!Hooks::Input::HasKeybindPending(kLantern));
    Register("", OnFlash);
    CHECK(Hooks::Input::HasKeybindPending(kLantern));
    Rebind(kFlash, "", "F7", OtherIs(kOpen, "F10"));
    CHECK(!Hooks::Input::HasKeybindPending(kLantern));
    Rebind(kOpen, "F10", "", OtherIs(kFlash, "F10"));
    CHECK(Hooks::Input::HasKeybindPending(kLantern));
    Hooks::Input::ForgetModule(GetModuleHandleW(nullptr));
    CHECK(!Hooks::Input::HasKeybindPending(kLantern));
}

static const std::vector<KeybindSetting> kNoOthers;

static bool LabelCheckRunsWithoutAFault()
{
    __try
    {
        Hooks::Input::HasKeybindPending(kLantern);
        Hooks::Input::KeybindNeedsReload(kLantern, kOpen, true, kNoOthers);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

// The config page asks every frame, while another thread may be unloading the
// plugin: its module handle is only a number to compare.
static void LabelCheckLeavesTheModuleAlone()
{
    ResetLantern();
    Register("", OnOpen);
    void* gone = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    CHECK(gone != nullptr);
    TestDoubles::pluginModule = static_cast<HMODULE>(gone);
    CHECK(LabelCheckRunsWithoutAFault());
    CHECK(!Hooks::Input::HasKeybindPending(kLantern));
    TestDoubles::pluginModule = GetModuleHandleW(nullptr);
    CHECK(Hooks::Input::HasKeybindPending(kLantern));
    VirtualFree(gone, 0, MEM_RELEASE);
}

// A key cleared while its press is being dispatched does not fire.
static void OnOpenClearsBoth(EModKey, EModKeyEvent)
{
    ++g_open;
    Rebind(kOpen, "F9", "", {});
}

static void ClearedDuringDispatch()
{
    ResetLantern();
    Register("F9", OnOpenClearsBoth);
    Register("F9", OnFlash);
    CHECK_HEARD(VK_F9, 1, 0);
}

int main()
{
    RunTest("IsGameThread: false on every thread before the first tick", GameThreadBeforeFirstTick);
    RunTest("IsGameThread: true only on the thread that ticks", GameThreadAfterTick);

    RunTest("IsKeyHeld: single keys", SingleKey);
    RunTest("IsKeyHeld: modifier chords", ModifierChords);
    RunTest("IsKeyHeld: Shift+K with Ctrl also held", ExtraModifierHeld);
    RunTest("IsKeyHeld: a modifier bound as a plain key", ModifierAsKey);
    RunTest("IsKeyHeld: mouse buttons", MouseButtons);
    RunTest("IsKeyHeld: swapped mouse buttons", SwappedMouseButtons);
    RunTest("IsKeyHeld: Tilde follows the keyboard layout", TildeFollowsLayout);
    RunTest("IsKeyHeld: unknown names", UnknownNames);
    RunTest("IsKeyHeld: no focus", NoFocus);
    RunTest("IsKeyHeld: no game window yet", NullWindow);
    RunTest("IsKeyHeld: a key pressed while typing", PressedWhileTyping);
    RunTest("IsKeyHeld: a key held before typing", HeldBeforeTyping);
    RunTest("IsKeyHeld: a key released during a keybind capture", ReleasedDuringCapture);
    RunTest("IsKeyHeld: Escape, typing-exempt keys and mouse buttons", TypingExemptions);
    RunTest("IsKeyHeld: a key with a keybind", KeybindAndPollAgree);
    RunTest("IsKeyHeld: a key nobody watches skips the scan", UnwatchedKeySkipsTheScan);
    RunTest("IsKeyHeld: allocates nothing", AllocatesNothing);
    RunTest("IsKeyHeld: any thread", AnyThread);
    RunTest("InputArbitration: plugin windows are exclusive only off the cursor screens", ExclusiveCapture);
    RunTest("InputArbitration: widgets take the mouse over cursor screens by opt-in and menu hover", WidgetClickThrough);
    RunTest("InputArbitration: a text field owns the keyboard in the shared modes", SharedKeyboard);
    RunTest("InputArbitration: a release reaches the game for a press it saw", ReleasePassthrough);
    RunTest("InputArbitration: a text field's keys stay kept, a held key still gets its release", ReleasePassthroughTextField);
    RunTest("InputKey: a key's UE name finds that key", KeyNameResolvesToItself);
    RunTest("InputKey: names without a mod key are never blocked", NamesWithoutAModKey);
    RunTest("InputKey: the wheel survives a blocked LeftControl", WheelWithBlockedControl);
    RunTest("InputKey: a held blocked key does not block another key", BlockedKeyHeldOtherPressed);
    RunTest("InputKey: a blocking combo needs its own modifiers", BlockingComboModifiers);
    RunTest("ForgetPluginBlocking: an unloading plugin's blocking goes", ForgetPluginBlockingDropsItsOwners);
    RunTest("Deny: no key press, releases still arrive", DeniedPluginHearsReleasesOnly);
    RunTest("Deny: a denied exact bind shadows nothing", DeniedExactBindShadowsNothing);
    RunTest("Deny: no key taken from the game", DeniedPluginBlocksNoKey);
    RunTest("Deny: a long plugin name matches whole", DeniedLongName);
    RunTest("Deny: no held key inside a denied mod's call", DeniedPluginPollsNoHeldKey);
    RunTest("UELog: percent signs reach the engine escaped", UELogEscapesPercent);
    RunTest("ForgetModule: an unloading plugin's keybinds go",ForgetModuleDropsItsKeybinds);
    RunTest("ForgetModule: an unloading plugin's game-thread tasks go", ForgetModuleDropsItsGameThreadTasks);
    RunTest("UIState: mask filter, once per change", UIStateMaskAndOncePerChange);
    RunTest("UIState: first comparison is against 0", UIStateFirstComparisonIsAgainstZero);
    RunTest("UIState: duplicate registration ignored", UIStateDuplicateIgnored);
    RunTest("UIState: unregister inside a callback", UIStateUnregisterInsideCallback);
    RunTest("UIState: an unloading plugin's callbacks go", UIStateForgetModule);
    RunTest("UIState: menu read runs only on demand", UIStateMenuReadDemand);
    RunTest("UIState: menu bits stay set while a screen closes", UIStateMenuBits);
    RunTest("UIState: build menu open needs the cursor flag", UIStateBuildMenuOpen);
    RunTest("UIState: a throwing callback does not stop the rest", UIStateThrowingCallback);
    RunTest("Rebind: a cleared key stops at once and binds again live", RebindClearedLive);
    RunTest("Rebind: two cleared keys each get their own back", RebindTwoCleared);
    RunTest("Rebind: started with the menu key blank, second key set", StartMenuBlankSecondSet);
    RunTest("Rebind: started with both keys blank", StartBothBlank);
    RunTest("Rebind: a blank registration is not given to another setting", BlankNotGivenToAnotherSetting);
    RunTest("Rebind: a blank the plugin used itself is not given away", BlankUsedByThePlugin);
    RunTest("Rebind: waiting entries never fire", WaitingEntriesNeverFire);
    RunTest("Rebind: unregister takes a waiting entry", ClearsThenUnregisters);
    RunTest("Rebind: a plugin that rebinds itself fires once", SelfHandlingPluginFiresOnce);
    RunTest("Rebind: a plugin's own bind replaces a claimed one", OwnBindAfterBlankClaimReplacesIt);
    RunTest("Rebind: two settings on one key are not guessed apart", SharedKeyIsNotGuessed);
    RunTest("Rebind: a shared key is not moved by guess", SharedKeyRebindIsNotGuessed);
    RunTest("Rebind: an out-of-step setting holds its key", OutOfStepSettingHoldsItsKey);
    RunTest("Rebind: a clear finds a key spelt differently", ClearFindsAKeySpeltDifferently);
    RunTest("Rebind: a shared callback losing its key is labelled", SharedCallbackLosingAClaimedKeyIsLabelled);
    RunTest("Rebind: pending only when a label can show", PendingOnlyWhenSomethingCanBeLabelled);
    RunTest("Rebind: the label check reads no module memory", LabelCheckLeavesTheModuleAlone);
    RunTest("Rebind: a set key still moves at once", NonBlankRebindMovesAtOnce);
    RunTest("Rebind: a key cleared during its dispatch does not fire", ClearedDuringDispatch);
    // Last: DisableMenuRead lasts for the process.
    RunTest("UIState: DisableMenuRead stops the menu read", UIStateMenuReadDisabled);

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
