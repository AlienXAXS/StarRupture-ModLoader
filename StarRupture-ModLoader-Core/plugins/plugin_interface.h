#pragma once

#include <windows.h>
#include <atomic>
#include <cstddef>
#include <cstdint>

// PLUGIN_NEEDS_INTERFACE: the interface level your plugin needs.
//   Set it for the whole project (PreprocessorDefinitions), e.g. PLUGIN_NEEDS_INTERFACE=77.
//   Unset, it is PLUGIN_INTERFACE_BASELINE (75). Allowed: 72 up to PLUGIN_INTERFACE_VERSION_MAX.
//   Fill PluginInfo::interfaceVersion with PLUGIN_DECLARED_INTERFACE. A loader older than that refuses the plugin.
//   Members added after your level are not declared: using one is a compile error (the compiler says the member does not exist; the comment beside the member gives the level to raise to).
//   Raise it only when the compiler tells you to. The loader itself builds with PLUGIN_INTERFACE_HOST_BUILD and sees all.
//   Members are hidden, and so are PluginReload, PLUGIN_RELOAD_* and the PluginLoadSetting and
//   PluginUnloadSetting helpers below 73. Other flags and constants are not: PLUGIN_FIELD_ANY_SIZE and PluginCond_* came in at 74,
//   PLUGIN_FIELD_LATE and PluginWindowFlags_MenuMouseWhereUncovered at 75. Use one only when your need covers its
//   level; an older loader refuses the request or ignores the flag, and the feature stays off.
//
// PLUGIN_OPTIONAL_INTERFACE: the highest level your plugin uses only when the loader has it.
//   Unset, it is your need. Allowed: your need up to PLUGIN_INTERFACE_VERSION_MAX. Your plugin still declares
//   only its need, so it loads on every loader that has that level.
//   Add PLUGIN_EXPORT_HOST_INFO() to one .cpp file (leaving it out is a link error once the optional level is
//   above the need); a loader that has interface 80 then tells the plugin its own level, after GetPluginInfo and
//   before OnPluginLoadHooks and PluginInit. Ask for a newer member through its PluginOpt accessor
//   (PluginOptRegistry, PluginOptImages, PluginOptHostRules, PluginOptDL_AddTexturedTriangles,
//   PluginOptServerAddress, PluginOptHostRulesState, PluginOptHostDenied, PluginOptSendToServerPlugin,
//   PluginOptSendToClientPlugin, PluginOptConfigOnChanged, PluginOptConfigOffChanged, PluginOptConfigAdmin):
//   it returns nullptr
//   unless the loader reported a level that has the member. Loaders
//   below 80 never report, so on them every accessor above the plugin's need returns nullptr, even for a member
//   that loader has. The plugin never reads past a loader's table.
//   PluginHostHas(n) says whether the loader is known to have level n (the need always counts).

// v19: Introduced IPluginSelf.  MIN bumped to 19.
// v20: Added OnBeforeWorldEndPlay / OnAfterWorldEndPlay.  MIN remains 19.
// v21: Added IPluginNativePointers.  MIN remains 19.
// v22: Added IPluginHttpServer (hooks->HttpServer).
//   Static file route registration (AddRoute/RemoveRoute), raw-request
//      filter hook (RegisterOnRawRequest/UnregisterOnRawRequest), and
//  raw-response route registration (AddRawRoute/RemoveRawRoute).
//      URL scheme: /<pluginName>/<routeName>/...  (case-insensitive).
//      Static files are served from <exe_dir>\Plugins\<pluginName>\<folderName>\.
//      Raw-response routes let plugins handle arbitrary URL prefixes and write
//      any response body + content-type directly (e.g. JSON API endpoints).
//   Server builds only; nullptr on client/generic builds.
//      MIN remains 19.
// v23 - SR Hotfix update 22/04/2026 118961
// v24: Added scaling/metrics functions to IModLoaderImGui (GetFontSize, GetTextLineHeight,
//      GetTextLineHeightWithSpacing, GetFrameHeight, GetFrameHeightWithSpacing, CalcTextSize,
//      SetWindowFontScale, GetContentRegionAvail, GetDisplaySize).
//      Added PluginWindowHints struct and windowHints field to PluginWidgetDesc.
//      MIN remains 23.
// v31: Added extra_window_flags to PluginWindowHints.
//      Allows plugins to pass additional ImGuiWindowFlags (e.g. NoTitleBar, NoResize).
//      0 = no extra flags (default behaviour unchanged). MIN remains 26.
// v32: Added IPluginClientSessionInfo (client only, null on server/generic).
//      Exposes GetSessionOnlineMode, IsMultiplayer, IsServer query functions.
// v33: Added pluginTarget field to PluginInfo. Every plugin must now declare
//      PLUGIN_TARGET_CLIENT or PLUGIN_TARGET_SERVER. The loader rejects plugins
//      that don't match the current build target.
// v34: Game had an update, needed interface bump
// v35: Added layout/sidebar functions to IModLoaderImGui:
//      BeginChild, EndChild, PushStyleColor, PopStyleColor,
//      PushStyleVarFloat, PushStyleVarVec2, PopStyleVar,
//      PushItemWidth, PopItemWidth, SetCursorPosX, GetCursorPosX,
//      BeginTable, TableNextColumn, EndTable, IsItemClicked,
//      GetWindowWidth, GetWindowHeight, Dummy.
//      Also wired SetWindowFontScale which was declared but not populated.
//      MIN remains 34.
//      -- Mass expansion of IModLoaderImGui — added ~100 additional ImGui
//      functions covering: window queries, scroll, groups, extended cursor
//      control, all drag/slider variants, listbox, tab bar, menus, popups,
//      tooltips, full table API, item state predicates, disabled regions,
//      clip rect, mouse queries, color utilities, and misc helpers.
//      MIN remains 34.
//      --- Added MakeTextKey to IPluginTextUtils (trampoline for FTextKey::FTextKey),
//      letting plugins build the Namespace/Key FTextKey arguments required by
//      AsLocalizable_Advanced.  MIN remains 34.
// v36: Replaced IPluginClientSessionInfo with IPluginNetModeInfo (server + client,
//      null on generic). The old offset-based UCrSessionSubsystem reads were
//      replaced with an AOB-resolved trampoline to AActor::InternalGetNetMode,
//      exposed via the new EPluginNetMode enum (mirrors engine ENetMode) so
//      plugins can compare against typed names instead of raw integers.
//      MIN should be bumped, but no one is using it yet.
//      --- Added object/package lookup address resolvers to IPluginEngineEvents:
//      GetStaticFindObjectByPathAddress, GetStaticFindObjectByNameAddress,
//      GetStaticFindObjectSafeByPathAddress, GetStaticFindObjectSafeByNameAddress,
//      GetStaticFindObjectFastAddress, GetFindPackageAddress,
//      GetPackageFullyLoadAddress, GetLoadPackageAddress,
//      GetAssetDataFastGetAssetAddress -- AOB-resolved during early modloader
//      startup (Hooks::ObjectLookup), exposed as raw trampoline addresses.
//      MIN remains 34.
// v37: Added IPluginImGuiTextures (client only, null on server/generic).
//      Lets plugins load images from file or memory (WIC: PNG/JPG/BMP/GIF/TIFF),
//      from raw RGBA pixels, or directly from a live SDK::UTexture2D*, and render
//      them via Image/ImageButton without any direct D3D12 access.
//      Up to 64 textures may be live at once.
//      hooks->ImGuiTextures->{LoadFromFile, LoadFromMemory, LoadFromRGBA,
//      LoadFromUTexture2D, FreeTexture, GetSize, Image, ImageButton}.
//      LoadFromUTexture2D copies the engine texture to a modloader-owned resource.
//      MIN remains 34.
// v38: IPluginImGuiTextures: raised texture slot cap 64 -> 2048.
//      Added GetFreeSlotCount(), GetCapacity().
//      Load functions now throw std::out_of_range when all slots are in use
//      (previously returned nullptr silently).
//      LoadFromUTexture2D now gates on FD3D12Resource::DefaultResourceState --
//      returns nullptr (without throwing) when streaming is still in flight.
//      Image/ImageButton silently skip rendering if the engine resource is not
//      yet in a shader-readable state (same check, re-evaluated each draw call).
//      MIN remains 34.
// v39: All Load* functions now take a mandatory name parameter (const char*).
//      The name is logged when the texture is rendered and on load errors to
//      make it easier to identify which texture is causing problems.
//      LoadFromUTexture2D now copies the engine texture to a modloader-owned
//      resource, so the handle survives engine GC/eviction.  Plugins must call
//      FreeTexture when done; handles are no longer auto-expired each frame.
//      MIN remains 34.
// v40: Added IPluginSplash (client only, null on server/generic).
//      Lets plugins push status messages and progress updates to the startup
//      splash window during PluginInit, giving users feedback when a plugin
//      takes several seconds to initialise.
//      hooks->Splash->{SetStatus, SetProgress, SetSubStatus, SetSubProgress, ClearSubBar}.
//      All text parameters are UTF-8 const char* (converted to wchar internally).
//      Safe to call from PluginInit; no-ops on server/generic builds.
//      MIN remains 34.
// v41: Added AcquireSplashHold / ReleaseSplashHold to IPluginSplash.
//      Lets plugins that PostToGameThread during PluginInit keep the splash
//      open until the async work completes.  Call AcquireSplashHold before
//      returning from PluginInit, then ReleaseSplashHold when the game-thread
//      callback finishes.  The init thread waits up to 30 s for all holds to
//      drain before closing the splash.  Safe to call from any thread.
//      MIN remains 34.
// v42: Needed version bump as game updated
// v43: Added IPluginUIEvents::RegisterOnPanelWindowClosed /
//      UnregisterOnPanelWindowClosed -- fires PluginPanelClosedCallback(handle)
//      when a panel window is closed, either via the ImGui titlebar X button
//      or via a plugin calling SetPanelClose.
//      Added IPluginUIEvents::AcquireInputCapture / ReleaseInputCapture --
//      lets any plugin request that the modloader suppress game mouse/
//      keyboard input (same as while a panel/modloader window is open),
//      independent of panel/widget state. Reference-counted via opaque
//      tokens; input stays suppressed until every acquired token is released.
//      MIN remains 42 (additive fields appended to IPluginUIEvents).
// v44: Added IPluginCraftingEvents (hooks->Crafting) -- RegisterOnCraftingFinished /
//      UnregisterOnCraftingFinished, fired by ACrCrafter::NativeOnItemCraftingComplete
//      (AOB-resolved native signal handler, not a UFUNCTION) whenever any crafting
//      building (Crafter, Forge, Refinery, Factory, Assembler, Exporter,
//      FoodProcessor, ItemPrinter, etc.) finishes crafting an item. Callback
//      receives the ACrCrafter* (as void*), its UCrCraftingComponent* (as void*,
//      may be null), and the crafter's FMassEntityHandle Index/SerialNumber.
//      Added CraftingFinished() to IPluginNativePointers (appended at end).
//      hooks->Crafting is appended at the end of IPluginHooks (not inserted
//      in the middle) to preserve struct layout for v42/v43 plugins.
//      MIN remains 42.
// v45: IPluginImGuiTextures texture slot cap raised 2048 -> 4096.
//      Textures are now shared and refcounted by name (case-insensitive):
//      if Load* is called with a name that matches an already-loaded,
//      in-use texture, the existing GPU resource is reused and its
//      refcount is incremented instead of creating a new copy. Each
//      successful Load* call must be paired with exactly one FreeTexture
//      call; the underlying resource is only released once the refcount
//      reaches zero. Plugins sharing a texture name must ensure the
//      underlying image data is identical -- the first registration wins.
//      MIN remains 42.
// v46: New game update, min/max bump
// v47: Added IPluginObjectWalker (hooks->ObjectWalker) -- walks SDK::UObject::
//      GObjects on demand and lets plugins find objects by class/object name
//      and invoke a UFunction on one by name via ProcessEvent. On-demand only
//      (every call walks tens of thousands of GObjects entries synchronously);
//      there is no hook into UObject construction, so nothing fires live as
//      objects spawn -- callers must trigger a walk and cache results.
//      InvokeUFunctionByName/InvokeResolvedUFunction perform no parameter
//      marshaling: paramsBuffer must already match the target UFunction's
//      native Params layout, since this SDK dump exposes no params-size field
//      to validate against. Appended at the end of IPluginHooks to preserve
//      layout for existing plugins. MIN remains 46.
//      --- Added IPluginDelegateHook (hooks->Delegate) -- lets a plugin
//      splice a synthetic UFunction into an existing UE5 multicast delegate
//      (e.g. SDK::UCrSaveSubsystem::OnAfterSave) and get a parameterless
//      callback when it broadcasts, without the maintainer hand-writing a
//      dedicated AOB-scanned hook module for it. Never touches a real
//      UClass's FuncMap/AllFunctionsCache, so other code resolving the same
//      function name by name is unaffected. Multiple concurrent hooks,
//      including several on the same delegate, are supported via opaque
//      DelegateHookHandle values. Appended at the end of IPluginHooks.
//      v47 is unreleased, so this and IPluginObjectWalker land in the same
//      version; MIN remains 46.
//      --- IPluginObjectWalker reworked while still unreleased (no plugins
//      built against the visitor-based shape yet): WalkAllObjects /
//      FindObjectsByClassName / FindObjectsByName replaced with *Into
//      variants that fill a plugin-owned PluginObjectInfo buffer instead of
//      invoking a callback -- no allocation crosses the DLL boundary in
//      either direction. Each takes a PluginObjectLookupMode to filter
//      CDOs/archetypes out of GObjects without the plugin needing to know
//      raw EObjectFlags bit values. Return value is the total match count
//      (may exceed capacity; caller can re-call with a bigger buffer if
//      truncated). FindFirstObjectByName/InvokeUFunctionByName/
//      ResolveUFunction/InvokeResolvedUFunction are unchanged.
//      --- Added IPluginObjectProperties (hooks->ObjectProperties) --
//      resolves a UPROPERTY/FProperty by class name + property name (walks
//      the live UClass's ChildProperties + SuperStruct chain), then reads/
//      writes it through typed accessors (Bool/Int/Float/Object) or a raw
//      escape hatch (GetPropertyRawPtr). Because FProperty::Offset is looked
//      up fresh against the running build's reflection metadata every call,
//      a game update that reshuffles struct layout does not require
//      touching any plugin that goes through this interface instead of
//      casting raw SDK structs and reading at a compiled-in offset -- only
//      the property *name* needs to stay the same.
//      String/Name properties are read-only (FString/FName own their own
//      backing storage; writing one in place safely needs the engine's own
//      allocator, out of scope here). Does not cover plain native C++
//      members with no UPROPERTY/FProperty entry -- those have no reflection
//      metadata to look up by name. v47 is unreleased, so this lands in the
//      same version as IPluginObjectWalker/IPluginDelegateHook above.
//      Appended at the end of IPluginHooks. MIN remains 46.
// v48: Added ImDrawList direct-drawing access to IModLoaderImGui (appended at
//      the end of the struct, so existing v34+ plugins keep working unchanged).
//      GetWindowDrawList/GetBackgroundDrawList/GetForegroundDrawList return an
//      opaque PluginDrawList (== ImDrawList*) handle valid for the current
//      frame only -- do not cache it across frames. Covers shape primitives
//      (Line, Rect(Filled), RectFilledMultiColor, Quad(Filled),
//      Triangle(Filled), Circle(Filled), Ngon(Filled), Ellipse(Filled),
//      Text/TextSized, Polyline, ConvexPolyFilled, BezierCubic/Quadratic),
//      images via existing PluginTextureHandle (Image, ImageQuad,
//      ImageRounded), the stateful Path* builder API (PathClear/LineTo/ArcTo/
//      ArcToFast/EllipticalArcTo/BezierCubicCurveTo/BezierQuadraticCurveTo/
//      Rect/FillConvex/Stroke), and draw-list-local clip rect stack
//      (PushClipRect/PushClipRectFullScreen/PopClipRect/GetClipRectMin/Max).
//      Colors are packed 0xAABBGGRR ImU32 -- build them with the existing
//      GetColorU32FromVec4/GetColorU32FromCol helpers. MIN remains 46.
// v49: IPluginUIEvents::RegisterOnConfigChanged/UnregisterOnConfigChanged now
//      take a leading `const IPluginSelf* self` parameter, matching the
//      self-first convention already used by IPluginLogger/IPluginConfig.
//      self is the same pointer received in PluginInit -- pass it straight
//      through, no plugin-name string needed. The modloader uses it to scope
//      FireConfigChanged so a plugin's callback only fires for edits to its
//      own config file, instead of broadcasting every plugin's config
//      changes to every registered listener. Breaking signature change:
//      MIN bumped to 49.

// v50 - 29/07/2026: Added IPluginDebugDraw, reachable as hooks->HUD->DebugDraw
//      (client only -- the whole HUD interface is null on server/generic).
//      Reimplements all sixteen UKismetSystemLibrary::DrawDebug* nodes, which
//      are dead on this shipping build: ENABLE_DRAW_DEBUG is 0, so every body
//      compiled away to nothing and only the exec thunks survive, parsing
//      their parameters off the FFrame and returning without drawing. The
//      DrawDebugType pin on the trace nodes is inert for the same reason. What
//      is still alive is the renderer -- UWorld::LineBatchers[4] (all four
//      NewObject'd and registered by UWorld::UpdateWorldComponents) and
//      ULineBatchComponent::DrawLines -- so this builds the same geometry and
//      hands it to the engine's own batchers via a new AOB-scanned hook module
//      (hooks/game/debug_draw/).
//      Covers Line, Point, Circle, Sphere, Box, Capsule, Cylinder,
//      ConeInDegrees, Arrow, CoordinateSystem, Plane, Frustum, Camera (both an
//      ACameraActor* form and a location/rotation/FOV form), String,
//      FloatHistoryTransform and FloatHistoryLocation, plus FlushPersistentLines
//      and ClearAllStrings.
//      DrawString takes a trailing fontScale (1.0f = the engine's small font at
//      native size; the engine applies it with no distance falloff). Added
//      while v50 was still unreleased, so the signature was amended in place
//      rather than appending a second function -- no plugin has been built
//      against the earlier shape.
//      Two primitives deviate from the engine because only DrawLines survived
//      as an out-of-line function: DrawPoint (engine uses BatchedPoints) is a
//      three-axis cross, and DrawPlane / the float-history graphs (engine uses
//      BatchedMeshes) draw outlines instead of filled quads.
//      Callable from any thread: the batchers are game-thread only, but the
//      wrappers copy every argument and defer to GameThreadDispatch when the
//      caller is elsewhere, so drawing from an ImGui panel callback (which
//      runs on the render thread) just works.
//      The new field is appended at the end of IPluginHUDEvents and all the
//      geometry structs are new, so nothing existing shifts: MIN remains 49.

// v51: Added IPluginUIEvents::AcquireInputPassthrough / ReleaseInputPassthrough
//      -- a cooperative counterpart to the v43 AcquireInputCapture pair.
//      AcquireInputCapture is all-or-nothing: while a token is held the game
//      receives no mouse or keyboard input at all. That is right for a modal
//      settings panel and wrong for an always-on widget UI the player is meant
//      to keep playing underneath (a timeline editor, a build planner, an
//      overlay with draggable handles) -- those currently freeze the player out
//      until the window is closed. A passthrough token instead puts the
//      modloader in cooperative mode: ImGui is fed every message and draws and
//      owns the cursor exactly as before, but the game is only cut out of the
//      input classes ImGui actually wants that frame -- mouse while the cursor
//      is over an ImGui window or dragging a widget (io.WantCaptureMouse), and
//      keyboard while a text field has focus (io.WantCaptureKeyboard /
//      WantTextInput). Everything else, including the WM_INPUT raw-mouse deltas
//      UE5 uses for camera look, reaches the game untouched.
//      Exclusive capture always wins: while any modloader window, plugin panel
//      or v43 capture token is active, passthrough tokens have no effect and
//      behaviour is exactly what it was before. Tokens are refcounted across
//      all plugins the same way, and must be released in PluginShutdown.
//      Appended at the end of IPluginUIEvents, so nothing existing shifts:
//      MIN remains 49.

// v52: Added IModLoaderImGui::GetMouseWheel / GetMouseWheelH. The v36 mouse
//      query block covers buttons, position, dragging and hovering but never
//      exposed the wheel, so a plugin drawing its own scrollable or zoomable
//      surface (a timeline, a map, a graph) had no way to read it at all --
//      ImGui consumes the WM_MOUSEWHEEL itself and the plugin never sees the
//      message. Both return the per-frame delta straight off ImGuiIO, in the
//      usual ImGui units (one notch = 1.0). Appended at the end of the
//      function table, which is append-only: MIN remains 49.

// v53: IPluginNetworkChannel now works on a listen host (a client build that is
//      hosting the session).  Previously SendPacketToClient, SendPacketToAllClients,
//      RegisterServerMessageHandler and ExcludeFromBroadcast were compiled as
//      unconditional no-ops on client builds, so a listen host could not talk to
//      its own clients at all -- only a dedicated server build could.  Authority is
//      a runtime property, not a build-time one, so all four are now real on client
//      builds and gated per call on the net mode (ListenServer or DedicatedServer).
//
//      Behaviour change, no layout change: IsServer() now reports net authority
//      rather than "was this the server build". It was hardcoded false on client
//      builds; it returns true on a listen host and stays false on a pure client
//      and in Standalone. This is the point of the change -- the natural guard
//      `if (Network->IsServer()) Broadcast(...)` starts working on a listen host
//      without touching plugin code. A plugin that used IsServer() to ask which
//      DLL it was loaded into should use PluginInfo::pluginTarget instead, or
//      hooks->NetMode->GetNetMode() for the full four-way answer.
//
//      On a listen host both send functions skip the host's own player controller:
//      an RPC aimed at it executes in-process rather than going over the wire, so
//      it would loop back into this same process's client handlers (and arrive
//      twice). "All clients" means all remote clients on both builds. Host-side
//      code already holds the authoritative data and can call its own handler
//      directly. No struct changed: MIN remains 49.

// v54: Plugin networking moved onto the Unreal control channel and the previous
//      transport was DELETED, not deprecated. Envelopes used to ride two game
//      RPCs -- ClientSaveStringToTxt (server->client) and ServerExecuteConsoleCommand
//      (client->server); both hooks are gone. IPluginNetworkChannel is unchanged
//      in shape and every function behaves the same from a plugin's point of view.
//
//      Two consequences plugins can observe:
//
//      - IPluginNativePointers::ClientMessageExec is now ALWAYS nullptr, on every
//        build, because the hook it exposed no longer exists. The field is kept so
//        the struct layout does not shift under already-built plugins. Nothing
//        else in that struct moved.
//
//      - There is no fallback transport and no capability negotiation, and one
//        cannot be added: asking a peer whether it speaks the wire would itself
//        have to travel over the wire. Sending to a peer whose loader lacks a
//        working control channel does not degrade -- the engine closes that
//        connection on an unrecognised control message. Every peer in a session
//        must therefore run a loader whose control-channel patterns resolved --
//        which is why those patterns are REQUIRED at preflight: a game update
//        that moves one disables the entire mod loader rather than starting a
//        session where networked plugins are silently inert. Plugins do not need
//        to handle a "networking unavailable" state, because there is no build
//        in which the loader runs without it.
//
//      No struct changed: MIN remains 49.

// v55: Server->client sends are now gated on a client plugin manifest. A joining
//      client reports every plugin it has loaded, with versions; the authority
//      records that per connection and delivers a packet from plugin P version V
//      only to clients that reported P at a version it is compatible with: the
//      same version string, or one the two plugins declare compatible (see the
//      OPTIONAL GetPluginWireInfo export near PLUGIN_WIRE_INFO_FUNC_NAME; a plugin
//      that declares nothing is held to the same version string, as at first).
//
//      No signature changed -- SendPacketToClient and SendPacketToAllClients
//      already took `const IPluginSelf* self`, which carries both name and
//      version, so the loader could already attribute every packet to its sender.
//
//      What changed for plugin authors, and it is worth reading twice:
//
//      - SendPacketToAllClients no longer means "every client". It means every
//        client that has your plugin at your version string, or at a version your
//        plugin and theirs declare compatible. A version bump on one side stops
//        delivery between the two unless the plugins declare the new pair
//        compatible -- which is the point, since two builds disagreeing about
//        their own packet layout is the failure this prevents. The loader now
//        says so: when a client's plugin cannot exchange data with yours it logs
//        one WARN naming the plugin and both versions, and (client side) a
//        matching WARN. Other skipped sends are logged at Debug/Trace.
//
//      - A client that has not (yet) reported receives nothing. A manifest is sent
//        at world begin play and retried before the client's first outgoing
//        packet, so there is a window early in a join where a broadcast reaches
//        nobody. Send state on request, or after your own client-ready signal,
//        rather than assuming a broadcast at join lands.
//
//      - This is also a safety improvement: a client not running the loader can
//        never report, so it can never be sent a control bunch, so it can no
//        longer be disconnected by one (see v54).
//
//      Operators can inspect all of this with the `clients` console command.
//      No struct changed: MIN remains 49.

// v56 (2026-08-05): Handshake before the wire, and a client-ready signal.
//
//      THE BUG THIS FIXES: a client sent its manifest the moment it had a world,
//      unprompted. On a server not running the loader that control bunch is an
//      unrecognised message type, and the engine's response to one is to close
//      the connection (ControlChannelMessageUnknown). Joining a vanilla server
//      with the loader installed therefore disconnected you.
//
//      v54 claimed capability negotiation was impossible. That was true only
//      IN-BAND: a probe sent as a control bunch is the very thing that kills a
//      vanilla peer. Out of band it works fine. The authority now greets each
//      joining client through APlayerController::ClientMessage -- an ordinary
//      replicated engine RPC, which a client without the loader hands to a
//      viewport console that shipping builds never create, so it does nothing at
//      all there. Nothing is put on the control channel in either direction until
//      that greeting has been seen, so no peer can be disconnected by us again.
//
//      Plugins do not see the handshake. What they see is that a client is now
//      "ready" at a defined moment, and that moment is LATER than player-join:
//
//      - IsClientReady(pc, self) is exactly the predicate SendPacketToClient
//        gates on -- that client reported YOUR plugin at YOUR version. It is
//        false during the join window even for a client that will be ready a
//        moment later.
//
//      - RegisterClientReadyCallback fires once per client, per plugin, when that
//        becomes true. Send join-time state from there, NOT from a player-joined
//        hook: a packet sent at PostLogin is dropped, because the client has not
//        reported yet. Registering late is safe -- the callback fires immediately
//        for every client already ready, so a hot-reloaded plugin still learns
//        about the clients already in the session.
//
//      - IsServerReady / RegisterServerReadyCallback are the client-side mirror:
//        true once the authority has acknowledged our manifest, which is the
//        point from which SendPacketToServer can actually arrive. The callback
//        carries the authority's loader build tag.
//
//      The loader deliberately does NOT buffer and replay packets sent before a
//      peer is ready. It cannot: payloads are opaque bytes, so it cannot tell a
//      stale position update (worse than useless when replayed three seconds
//      late) from state that is still valid. Sends to a peer that is not ready
//      are dropped, and now warn once per plugin per connection instead of
//      logging at Debug -- if you see that warning, move the send into the ready
//      callback.
//

// v62 (2026-09-02): AOB scanning moved into its own load phase, and out of
//      IPluginSelf. BREAKING -- MIN and MAX both move to 62.
//
//      THE PROBLEM: a plugin resolved its patterns from PluginInit, which runs
//      long after the loader finished its own preflight and installed its own
//      hooks. A plugin whose AOB stopped matching after a game update therefore
//      loaded anyway, then either did nothing or wrote a detour over whatever
//      now lived at the address it guessed. The loader had no idea, and neither
//      did the user, until something behaved strangely mid-session.
//
//      WHAT CHANGED:
//
//      - IPluginSelf::scanner is GONE, and so is IPluginScanner. This is the
//        breaking part: a plugin built against v61 reads self->hooks out of
//        what is now a shorter struct. Every plugin must be rebuilt.
//
//      - New optional export OnPluginLoadHooks(IPluginSelf*, IPluginHookScanner*)
//        (PLUGIN_LOAD_HOOKS_FUNC_NAME). It runs after GetPluginInfo and before
//        PluginInit, and the IPluginHookScanner it is handed is the only way to
//        pattern scan. That table refuses calls made outside the event, so
//        stashing it does not buy a plugin its old behaviour back.
//
//      - Resolve* names each address. ANY MISS REFUSES THE PLUGIN -- one is
//        enough, and required vs optional does not change that. The loader
//        skips PluginInit, frees the DLL, and adds the miss to a report shown
//        in a popup (client) and by the hookfailures console command (both),
//        with a copy-to-clipboard button so a user can hand a plugin author
//        something actionable.
//
//        ResolveOptional / ReportWarning still exist and still mean something
//        to the plugin -- optional is the resolve whose null return the plugin
//        is expected to handle rather than assume -- but they are a LABEL on
//        the report, not a lighter verdict. A plugin that asked the loader for
//        an address and did not get it is a plugin running against a build it
//        was not made for, and which half of it still works is not a question
//        the loader (or the user staring at the game) can answer.
//
//      - self->hooks is null for the duration of the event, on purpose. A
//        plugin that misses a pattern is unloaded, so anything it registered or
//        detoured during the event would be left pointing into a freed module.
//        Resolve in the event, install in PluginInit.


// v63 (2026-09-04): Added IPluginConsole (hooks->Console) -- ModConsole command
//      registration and output sinks, on every build. Purely additive: the
//      field is appended at the end of IPluginHooks and nothing existing
//      shifts, so MIN remains 62.
//
//      ModConsole is the loader's own command registry -- one registry, two
//      front-ends (the ImGui developer console on client builds, the -console
//      window on any build). It was internal, so a plugin had no way to add a
//      command to either, and no way to get text back out of one: every engine
//      console function on a dedicated server returns void, and the only
//      text-returning path (APlayerController::ConsoleCommand) is client-only.
//
//      RegisterCommand adds a named command, with aliases, usage/help text for
//      `help`, an opaque userData, and a gameThread flag that makes the loader
//      run the handler on the next engine tick instead of on whichever console
//      thread typed it -- set it for anything touching engine state.
//
//      A handler is handed an opaque PluginConsoleSink and writes through
//      Write/Printf/Clear. Output is line-oriented and typed (Output / Notice /
//      Error) so the front-end can colour it, and the same command prints the
//      same lines wherever it was typed.
//
//      Execute runs any command line -- yours, another plugin's, or a built-in
//      -- and delivers its output to your own callback instead of to a console
//      window, which is what makes a command's result available to something
//      that is not a person looking at a screen (an RCON bridge, an HTTP
//      route). It returns false if the first token is not a registered command.
//
//      Three rules, each of which is a crash the loader had to make impossible:
//
//      - A sink is valid ONLY inside the call it was handed to. Do not stash it
//        and write from a thread later: the front-end owns it, and by then it
//        may be gone. Writes through a stale sink are dropped with a log line.
//
//      - Unregister in PluginShutdown. Handler addresses point into your
//        module; the loader drops every command a plugin owns before freeing
//        it and re-validates a queued gameThread handler before calling it,
//        but a command that outlives its DLL is not a state worth reaching.
//
//      - Output can arrive on the game thread. A gameThread command's handler,
//        and the Execute callbacks for one, run on a later tick, from a
//        different thread than the one that called Execute. Both must be
//        thread-safe, and userData must outlive the call.
//
//      Names are case-insensitive and global. RegisterCommand returns false
//      rather than shadowing a built-in or another plugin's command, so check
//      it -- and prefix anything generic with your plugin's name.

// v64 (2026-09-07): Added IPluginGameMenu (hooks->GameMenu) -- rows in the
//      game's own main menu and pause menu. Client only; nullptr on
//      server/generic builds, so null-check it.
//
//      The loader registers one of these itself: MOD LOADER, between OPTIONS
//      and CREDITS, opening the overlay. AddEntry puts yours next to it.
//
//      MIN stays at 63. IPluginGameMenu is a new pointer appended to the end
//      of IPluginHooks, so nothing a v63 plugin reads by offset moved, and a
//      v63 plugin that never looks at the new field is unaffected.
//
//      Three things worth knowing before you use it:
//
//      - onClick runs on the game thread, inside the menu widget's click
//        handler. Do not block in it. Opening a window or setting a flag is
//        the shape this is for.
//
//      - Remove your entries in PluginShutdown. The callback is an address in
//        your module; the loader drops a plugin's entries before freeing it
//        and re-checks that the address is still in a loaded module before
//        calling it, but neither of those is a reason to leave one behind.
//
//      - IsAvailable() can be false. The injection rests on two AOB patterns,
//        and a game update can move them. That is not fatal to the loader --
//        it just means no rows appear -- so a plugin whose only UI entry point
//        is a menu row should check, and offer a keybind as well.
// v65 - Game update
// v66 - Game Update

// v67 (2026-09-19): Added IPluginPak (hooks->Pak) -- runtime pak mounting and
//      asset loading, on every build. Purely additive: the pointer is appended
//      at the end of IPluginHooks and nothing existing shifts, so MIN remains
//      66. See PakLoading.md for the full guide.
//
//      WHAT IT DOES: mounts a .pak (and the .utoc/.ucas IoStore container that
//      sits next to it, when there is one) into the running engine through the
//      same entry point the engine's own chunk downloader uses --
//      FPakPlatformFile::HandleMountPakDelegate, which is what
//      FCoreDelegates::MountPak is bound to -- and unmounts it again through
//      its partner. Three AOB patterns, identical in both binaries, and all
//      optional at preflight: IsAvailable() is false when one is missing and
//      every mount call then returns PLUGIN_PAK_UNAVAILABLE.
//
//      IoStore, not just paks: this game ships cooked content as IoStore
//      containers, and the UE5 package loader only finds packages through the
//      package store. A bare .pak with .uasset files inside mounts fine and
//      is useless -- LoadObject will not find anything in it. Cook mods as
//      IoStore (the .pak/.utoc/.ucas triplet, same base name) and keep the
//      three files together; the engine opens the .utoc by changing the
//      pak's extension. The pak's own file index still serves loose files
//      (ini, txt, anything not a package), so a legacy pak is not rejected.
//
//      Three ways in, one registry:
//        MountFile     -- a pak on disk (absolute, or relative to your plugin's
//                         folder under Plugins\<name>\).
//        MountMemory   -- a pak (and optional container) you already hold in
//                         memory. The engine can only read paks through its
//                         file layer, so the bytes are written to
//                         ModLoader\PakCache\<plugin>\<name>.* first and
//                         mounted from there; a content hash sidecar skips the
//                         write when the cache already matches.
//        MountResource -- the same, sourced from RCDATA resources in your own
//                         DLL, so a plugin can ship as one file.
//
//      The registry is what stops a pak being mounted twice. Mounting a path
//      the engine already has -- by you, by another plugin, by a plugin that
//      has since been unloaded, or by the game at startup (~mods, LogicMods)
//      -- returns PLUGIN_PAK_ALREADY_MOUNTED with the existing handle, which
//      is a success, and adopts an orphaned mount as yours. Nothing is mounted
//      a second time, because the engine would happily do that and serve
//      whichever copy sorted first.
//
//      Unmount is real but not safe by construction. The engine drops the pak
//      and its container, but cannot un-load objects already created from its
//      packages: they stay alive with their bulk data (texture mips, audio,
//      streamed mesh LODs) now unreachable, and the next streaming request
//      into them is undefined behaviour. The loader cannot see which live
//      objects came from which container, so it does not try to decide for
//      you. Unmount when nothing you loaded from the pak is still referenced
//      -- typically between sessions, never with actors from it in the world.
//      Plugin unload does NOT unmount: the pak stays, its record is marked
//      orphaned, and a later mount of the same path adopts it. The console's
//      `pak unmount` is the operator's override.
//
//      Mounting runs on the game thread. From PluginInit (main thread parked)
//      or a game-thread callback the call is direct; from any other thread
//      it is queued to the next tick and waited on, and PLUGIN_PAK_TIMEOUT
//      means the request is still queued, not that it failed.
//
//      Order: paks are searched highest order first. The engine derives an
//      order from the path -- 3 for a pak under Content/Paks, 0 for anywhere
//      else -- so a pak mounted from a plugin folder with the engine default
//      would lose every file collision to the game's own paks.
//      PLUGIN_PAK_ORDER_DEFAULT therefore means 100, above every stock pak,
//      matching the engine's own "_P" patch-pak convention. Pass an explicit
//      value to sit elsewhere.
//
//      Asset helpers: LoadObject / LoadClass wrap StaticLoadObject so a plugin
//      does not have to build the call itself; SpawnActor spawns a class at a
//      location through UGameplayStatics. All three are game-thread only and
//      obey the same dispatch rule as mounting.
//
//      ModActor: PluginPakMountOptions::modActorClass names a Blueprint class
//      (e.g. "/Game/Mods/MyMod/ModActor.ModActor_C") the loader spawns in
//      every world that begins play while the pak is mounted -- the UE4SS
//      BPModLoader convention, so a Blueprint mod authored for that loader
//      works under this one unchanged. PreBeginPlay is called on the actor
//      before its BeginPlay and PostBeginPlay after, when the class defines
//      them. onModActorSpawned lets the plugin take the actor from there.

// v68: Typed and unique pattern scanning.
//      Added PluginScanKind, PluginScanFlags, PluginScanRequest and
//      IPluginHookScanner::Resolve (appended at the BOTTOM of the struct, so
//      the offset of every existing member is unchanged and MIN stays at 66).
//
//      BEHAVIOUR CHANGE, and it applies to plugins built against older
//      headers too, because it lives in the loader rather than the ABI:
//
//        * A pattern must now match EXACTLY ONCE in the image. Two matches
//          refuses the plugin. Previously the first match won, silently, and
//          was then memoized into scan_cache.ini -- so a pattern that stopped
//          being unique after a game update resolved to whichever copy sat at
//          the lower address, on every launch, with no symptom until something
//          behaved strangely mid-session.
//
//        * Resolve() additionally checks that the address IS what the caller
//          declared: a function entry, an address inside a function, code,
//          data, or a vtable. A pattern that resolves into the middle of an
//          unrelated function is refused, and the failure report says which
//          function and by how many bytes.
//
//      The pre-existing ResolveRequired/ResolveOptional/ResolveRequiredUnique
//      entry points still work and still compile unchanged. They scan with
//      kind PLUGIN_SCAN_ANY -- uniqueness is enforced for them, the structural
//      check is not -- and the failure report labels them unvalidated. Prefer
//      Resolve() for anything new: PLUGIN_SCAN_UNSPECIFIED is deliberately 0 so
//      a request that forgets to declare a kind is refused with a message
//      saying so, rather than defaulting into the weakest check.
//
// v69 (2026-09-24): Added IPluginConsole::ExecuteWithEngine (appended at the
//      BOTTOM of IPluginConsole, so nothing a v66-v68 plugin reads by offset
//      moved and MIN stays at 66).
//
//      Execute only runs registered commands and returns false for anything
//      else, so a plugin bridging a remote console (RCON, an HTTP route) had
//      to either keep a command table of its own or give up on engine
//      commands -- cvars, `log`, the CrRepGraph.* / Net.* families. The
//      fallthrough to the engine existed, but only inside the two front-ends.
//
//      ExecuteWithEngine takes a line exactly as a person would type it into
//      the -console window: mod loader and plugin commands first, the engine
//      for anything else, a leading '!' for engine-only. Every command it runs
//      -- registry or engine, whatever that command's own gameThread flag says
//      -- runs on the game thread, so both callbacks always fire from there.
//
//      Execute is unchanged. A v63 plugin may rely on its false return meaning
//      "not a registered command", and turning that into "ran it on the
//      engine" would change what the plugin does without it being rebuilt.
//
// v70 (2026-10-05): Mouse wheel input, and FreeTexture made safe to call at
//      any time. Both reported by a plugin author building a client plugin
//      that zooms with the wheel and creates textures at runtime.
//
//      Added PluginWheelModifiers, PluginMouseWheelEvent,
//      PluginMouseWheelCallback and IPluginInputEvents::RegisterMouseWheel /
//      UnregisterMouseWheel (appended at the BOTTOM of IPluginInputEvents, so
//      nothing a v66-v69 plugin reads by offset moved and MIN stays at 66).
//      Before this, a plugin had no way to see the wheel during gameplay:
//      GetMouseWheel reads ImGuiIO, which is only fed the mouse while a window
//      has exclusive capture, and keybinds have no wheel keys and cannot
//      consume. The one workaround was subclassing the game window.
//
//      BEHAVIOUR CHANGE, loader-side, so it applies to plugins built against
//      older headers too: FreeTexture no longer destroys the texture
//      immediately. It retires it -- the handle stops drawing at once, and the
//      resource and descriptor slot are released only after the GPU has
//      finished every frame that could have drawn them. Destroying on the spot
//      raced the render thread: a game-thread FreeTexture between a render
//      callback recording the descriptor and that frame's GPU work completing
//      released a resource the command list still used (or let a Load* rewrite
//      the SRV under it), and the GPU faulted. No plugin can tell the
//      difference except that the crash is gone and a freed slot becomes
//      reusable a frame or two later.
//
// v71 (2026-10-30): Read-only UI state, so a plugin can tell what is on
//      screen without detecting it itself, and two new config entry types.
//      Every addition is appended at the BOTTOM of its struct or enum, so
//      nothing a v70 plugin reads by offset moved and MIN stays at 70.
//
//      Added IPluginGameMenu::IsPauseMenuOpen (the game's Escape menu is
//      active) and IPluginUIEvents::IsOverlayOpen (a loader or plugin
//      window has exclusive input capture). Both are safe from any thread.
//
//      Added IModLoaderImGui::IsKeyPressed, taking a Win32 virtual-key code.
//      Keybinds are not dispatched while a text field has focus, so a plugin
//      with a search box had no way to read Up/Down to move a highlight.
//
//      Added PluginWindowFlags_PauseMenuMouseInputs. While the pause menu is
//      open and no window has exclusive capture, ImGui is fed the mouse (the
//      game shows its own cursor there), but only a widget with this flag
//      takes it: it can be hovered, clicked and dragged, and a click on it is
//      kept from the menu. Every other widget window stays click-through, as
//      before (child windows inside it are ImGui windows of their own).
//      The keyboard stays with the game, except that a focused text field
//      keeps its keys. Nothing changes under exclusive capture. A plugin
//      panel or AcquireInputCapture token is not exclusive over those
//      screens: see AcquireInputCapture.
//
//      Added ConfigValueType::Choice (a dropdown on the config page) and
//      ConfigValueType::Hidden (a value the plugin saves by itself, which the
//      page offers to clear instead of drawing a field for). See ConfigEntry.
//      ConfigEntry itself is unchanged: a Choice carries its choices in
//      description, so the loader reads a v70 plugin's entry array exactly as
//      before, and a v70 plugin cannot hand it either new value. A v71 loader
//      built before these two were added draws both as plain text fields.
//
// v72 (2026-10-31): Per-build locators, field requests and the Game-SDK
//      globals, so one plugin build can run on several game builds. Every
//      addition is appended at the BOTTOM of its struct, so nothing a v70 or
//      v71 plugin reads by offset moved and MIN stays at 70.
//
//      Added PluginScanCandidate and, appended to PluginScanRequest,
//      candidates / candidateCount: the locators a plugin knows for one
//      hookName on other game builds (PLUGIN_SCAN_REQUEST_INIT sets them to
//      null, 0, which is the v70 behaviour). Added PluginFieldRequest,
//      PluginFieldCandidate, PluginFieldResult and IPluginHookScanner::
//      ResolveField, which gives a plugin the offset of a game-class member on
//      the running build. Added PluginSdkGlobals and IPluginEngineEvents::
//      GetSdkGlobals, the Game-SDK globals as the loader found them.
//      PluginScanCandidate and PluginFieldCandidate are passed in arrays with
//      no stride, so their size is frozen (static_assert below); a later
//      version that needs more adds a new struct. PluginScanRequest,
//      IPluginHookScanner and IPluginEngineEvents have every earlier member
//      offset pinned by static_assert; the structs v71 appends to have their
//      v70 end pinned.
//
//      This is a version of its own, not more of v71, because v71 loaders
//      already exist without these: their hook scanner and engine event
//      tables end before ResolveField and GetSdkGlobals, and neither table has
//      a size field a plugin could check. A v71 loader refuses a v72 plugin
//      and shows it as needing a newer mod loader, instead of letting it call
//      past the end of a table.
//
//      Also in v72: PLUGIN_SCAN_FLAG_MAP_KEY (hookName names a key in the
//      loader's own version map, a global one or this plugin's own site, and
//      pattern and candidates become this plugin's fallback, or null); a tail
//      on PluginInfo, gameBuiltCL and mapFlags, that says which game build the
//      plugin's Game-SDK was generated from (filled by default from
//      PLUGIN_GAME_BUILT_CL, so an unchanged six-member initializer still
//      compiles and carries it); IPluginInputEvents::IsKeyHeld;
//      IPluginEngineEvents::IsGameThread. The loader reads the PluginInfo tail
//      only from a plugin that declares interface 72 or later, because a v70
//      or v71 PluginInfo ends where the tail starts. A test DLL built against
//      an earlier draft of v72 has no tail, so the loader reads past its
//      PluginInfo: rebuild it.
//
// v73 (2026-11-01): Features. Added IPluginHookScanner::DeclareFeature and
//      PluginFeatureDesc. A plugin names the keys a part of it needs; a miss
//      on one of them turns that feature off instead of refusing the plugin.
//      The loader refuses a plugin only when it cannot load at all: an
//      interface newer than it supports, a build it was not written for, a
//      missing core global, or a miss on a key no feature lists.
//      DeclareFeature is appended at the BOTTOM of IPluginHookScanner, so
//      nothing a v70-v72 plugin reads by offset moved and MIN stays at 70.
//      It is a version of its own because v72 loaders already exist without
//      it (their scanner table ends at ResolveField): a v72 loader refuses a
//      v73 plugin as needing a newer mod loader.
//
//      The loader no longer refuses a plugin for an older interface; a v70
//      to v72 plugin gets the slots it was built with. What an older plugin
//      may not do is read this game build's data where its own build had it,
//      so it is judged by the game build it was written for: v70 and v71 as
//      CL-127004, and anything before v70 as a build before CL-127004, which
//      no supported build is. Such a plugin is never called, which also keeps
//      one from before the v62 break away from tables it cannot read. The
//      plugin list says which build it needs (VersionMap.md, "Admission").
//      MIN is the oldest interface whose plugins can run on a build this
//      loader supports; the auto-updater skips plugin updates below it.
//
//      Also in v73: a plugin can say when it may be loaded and unloaded while
//      the game runs. Two settings, one for load and one for unload (reload is
//      both), each PluginReload::ANYTIME, MENU or RESTART, are packed into the
//      spare bits of PluginInfo::mapFlags (PluginLoadSetting and
//      PluginUnloadSetting build the value). No member moved: a plugin built
//      before this has those bits 0, which reads as ANYTIME for both, so it
//      behaves as it always did. A plugin can also mark itself busy at run
//      time with IPluginEngineEvents::SetBusyReason, which makes the loader
//      refuse an unload or reload until it clears the reason. The loader never
//      calls into the plugin to ask. SetBusyReason is appended at the BOTTOM of
//      IPluginEngineEvents. A refusal never touches the plugin and is never
//      applied to game shutdown. See PluginDevelopment.md, "Load and unload
//      settings".
//
// v74 (2026-11-03): Size the next ImGui window. Added
//      IModLoaderImGui::SetNextWindowSize and SetNextWindowSizeConstraints
//      (direct wrappers of the ImGui calls), so a plugin can size and bound a
//      popup before BeginPopupModal. Without them a modal that has no
//      AlwaysAutoResize flag opens as a strip a few pixels wide and ImGui
//      saves that size. Also added the named constants
//      PluginWindowFlags_AlwaysAutoResize and PluginCond_Always / _Once /
//      _FirstUseEver / _Appearing, so a plugin needs no ImGui header and no raw
//      numbers for them (PluginWindowFlags_NoSavedSettings already existed).
//      The two calls are appended at the BOTTOM of IModLoaderImGui, so
//      nothing a v70-v73 plugin reads by offset moved and MIN stays at 70. It
//      is a version of its own because v73 loaders already exist without them
//      and the table has no size field a plugin could check: a v73 loader
//      refuses a v74 plugin and shows it as needing a newer mod loader,
//      instead of letting it call past the end of the table. A plugin that
//      must also run on a v73 loader declares 73 and does not call them.
//
//      Also in v74: the game's UI state, kept by the loader so a plugin does
//      not detect it itself. Added PluginUIState (bits for in gameplay, the
//      pause menu, the game cursor, any menu, the map, the inventory, the
//      build menu and the station screens), PluginUIStateCallback and
//      IPluginGameMenu::GetUIState, RegisterOnUIStateChanged and
//      UnregisterOnUIStateChanged. Appended at the BOTTOM of IPluginGameMenu
//      after IsPauseMenuOpen, so nothing a v70-v73 plugin reads by offset
//      moved and MIN stays at 70. The state is 64 bits wide so a later loader
//      can add bits without a new interface version; a plugin ignores bits it
//      does not know.
//
//      Also in v74: PLUGIN_FIELD_ANY_SIZE, a flag on a reflected
//      PluginFieldRequest (size 0) that takes whatever size the game reflects
//      and returns it in PluginFieldResult::size. A loader before v74 refuses
//      the request as a size mismatch, so a plugin that must also run there
//      declares 73 and sends the size it was compiled with. A size of 0
//      without the flag is a size mismatch, as before.
//
// v75 (2026-11-04): Panel title-bar buttons and collapse. PluginPanelDesc gained
//      titleBarFn, an optional callback the loader runs inside the title bar it
//      draws for the panel, right after the title text, so a plugin can add its
//      own small buttons there with the usual SameLine layout (a collapse
//      button, say). The panel registry's IPluginUIEvents gained
//      IsPanelCollapsed and SetPanelCollapsed: a collapsed panel shrinks to
//      its title bar, keeps its width and does not call renderFn, and
//      expanding it again restores the size it had. The loader does not save
//      the collapsed state; a plugin that wants it kept saves it in its own
//      config and calls SetPanelCollapsed after RegisterPanel.
//      titleBarFn is appended at the END of PluginPanelDesc, and the two calls
//      at the BOTTOM of IPluginUIEvents, so nothing a v70-v74 plugin reads by
//      offset moved and MIN stays at 70. The loader reads titleBarFn only from
//      a plugin that declares interface 75 or later: a smaller descriptor from
//      an older plugin ends before the field, and is never read past its end.
//      A v75 plugin is refused by a v74 loader, which has neither the field
//      nor the calls.
//      A plugin that uses nothing from v75 may declare 74. A loader before
//      1.23.0 refuses a plugin newer than its maximum.
//
//      Also in v75: a widget that takes the mouse over a game menu only where no menu
//      widget is under the cursor. Added PluginWindowFlags_MenuMouseWhereUncovered
//      (1 << 29), loader-only like PauseMenuMouseInputs. Over the Escape menu and
//      the game's other cursor screens a widget was either click-through
//      (the default) or took the mouse everywhere it is drawn
//      (PauseMenuMouseInputs). With the new flag it takes the mouse where no
//      widget of the game's menu is hovered, and is click-through where one is, so
//      the menu's buttons stay clickable under it and the rest of the widget
//      stays usable. The loader asks the game whether a menu widget is hovered
//      once per tick, so the answer can be one frame old. If a menu's root is
//      hit-testable across the whole screen, the widget stays click-through
//      everywhere there. PauseMenuMouseInputs wins when both are set.
//      Flags only: no struct or table changed and MIN stays at 70. A loader
//      older than v75 passes the bit to ImGui, which ignores it, so the widget
//      stays click-through there.
//
//      Also in v75: PLUGIN_FIELD_LATE, a flag on a reflected PluginFieldRequest
//      for a member of a Blueprint class's function, whose class is not loaded
//      when plugins load. The request is pending instead of refused, and the
//      plugin repeats it from the game thread after OnPluginLoadHooks (the one
//      scanner call allowed there) until it resolves. Flag only: no struct or
//      table changed, MIN stays at 70, and the version went to 75 with it. A loader
//      without the flag refuses the Blueprint class (it knows native ones
//      only), which turns off the feature that lists the key.
//
// v76 was never released: no released loader has a maximum above 75.
//
// v77 (2026-11-13): Image library (hooks->Images, client only, null on server and generic
//      builds). One place in the loader that loads game images -- item icons
//      first -- when a plugin is about to draw them, shrinks each to one
//      stored size and keeps the copy for the session. IPluginImages is
//      appended at the END of IPluginHooks, so nothing a v70-v75 plugin reads
//      by offset moved and MIN stays at 70.
//      An image is named by a PluginImageId, which stays the same for the
//      whole session: asking for the same item name or object path again,
//      after a RELOAD say, gives the same id, and the copy is still there.
//      There is nothing to release. The loader serves the images that were
//      drawn most recently first, drops a request nobody has drawn lately,
//      and past its memory cap evicts the image drawn least recently; Get
//      asks for an evicted image again.
//      Item, Path, Get, GetSized, State and Canonical are callable from any thread, render
//      callbacks included, and never wait for the game. Get, State and Canonical take
//      no lock; GetSized takes none except for a moment when a size is first asked
//      for steadily. Item and Path take an internal lock for a moment, so ask once and
//      keep the id. Item, Path and FromTexture only hand out the id; the image is
//      read when Get is called for it (or by preload, for a set in use).
//      FromTexture gives the same id as Path of the texture's object path,
//      and Canonical maps any id to the one id of its image: the id of the
//      texture path for an item that has been resolved, the id itself before
//      that, so a plugin can compare images by id.
//      GetSized is Get for an image drawn at a known pixel size: once the size has
//      been drawn steadily it returns a copy made for exactly that size, to be
//      drawn 1:1; until then it returns what Get returns.
//      UseSets records which sets of images the plugin draws from, for
//      background preload.
//      A plugin using v77 image-library functionality must declare 77 or later;
//      a plugin declaring 77 is refused by a loader whose maximum is lower.
//      Plugins that do not use v77 functionality may declare an older interface,
//      subject to their actual API requirements.
//      LoadFromUTexture2D and the rest of IPluginImGuiTextures are unchanged.
//
// v78 (2026-11-18): Adds DL_AddTexturedTriangles and the PluginDrawVertex,
//      PluginDrawIndex and PluginDrawResult types for synchronous bulk textured
//      indexed-triangle submission. First supported by ModLoader 1.25.0. The
//      function is appended to IModLoaderImGui, preserving the existing table
//      prefix, and MIN stays at 70. A plugin declaring 78 is refused by a loader
//      whose maximum is 77, such as ModLoader 1.24.0. A plugin that does not use
//      v78 functionality may deliberately declare 77 or 75, subject to its
//      actual API requirements. Declaring 77 while calling the new function can
//      read past a 1.24.0 loader's function table; every plugin calling
//      DL_AddTexturedTriangles must declare 78. The header hides it while
//      PLUGIN_NEEDS_INTERFACE is below 78.
//      The batch uses fixed 16-bit indices into at most 65,535 vertices, and
//      each draw list's vertex and index buffers together may total no more than
//      16 MiB, including data already in the buffers and the incoming batch.
//      Textures must be live handles from IPluginImages::Get or
//      IPluginImGuiTextures. Call only from a render callback, never Tick.
//      InvalidArgument is returned when index_count is not a multiple of three
//      or any index is outside vertex_count.
// --- v78 ---
//
// v79 (2026-11-21): Adds IPluginHostRules and IPluginHooks::HostRules, for a
//      server plugin that decides, player by player, which mod features a client
//      may use. The pointer is appended after Images, preserving the existing
//      prefix, and MIN stays at 70. A plugin declaring 79 is refused by a loader
//      whose maximum is lower. A server plugin that wants to run on an older
//      loader declares the older version and does not use the calls: below 79
//      the HostRules pointer does not exist, and reading it reads past the
//      table. Before v80 the loader has no call that reports its own interface
//      version; v80 adds PluginSetHostInfo, below.
//      The header hides HostRules while PLUGIN_NEEDS_INTERFACE is below 79.
//      The table is null on a generic build. Later versions add members
//      after the ones here.
// --- v79 ---
//
// v80 (2026-11-23): Adds IPluginRegistry and IPluginHooks::Registry, with
//      GetPluginVersion (whether another plugin is loaded and enabled, and its
//      version) and GetDeclaredFeatures (the features every running plugin
//      declares, as tab-separated text; the loader also writes it to
//      Logs\declared-features.v1.txt) and GetFeatureCatalog (the signed plugin
//      catalog the project publishes next to the version object map, as text,
//      from the loader's cache). The pointer is appended after
//      HostRules, preserving the existing prefix, and MIN stays at 70. A
//      plugin that uses it declares 80, so a loader below 80 refuses it (below
//      80 the Registry pointer does not exist, and reading it reads past the
//      table).
//
//      v80 also adds IPluginNetworkChannel::GetServerAddress, appended after
//      UnregisterServerReadyCallback: a client plugin reads the address of the
//      server it is connected to, as its own connection reports it, as lower-case
//      UTF-8 text, so a pairing secret can be pinned to that server. It returns
//      -1 when there is no address to give. A plugin that uses it declares 80, so
//      a loader below 80 refuses it (below 80 the member does not exist, and
//      reading it reads past the table). Later versions add members after the
//      ones here.
//
//      v80 also adds an optional export, PluginSetHostInfo (see
//      PLUGIN_EXPORT_HOST_INFO), so a plugin can use a member newer than its
//      declared need only when the loader has it. After GetPluginInfo and before
//      OnPluginLoadHooks and PluginInit the loader calls it once with a
//      PluginHostInfo holding its own PLUGIN_INTERFACE_VERSION_MAX; an export that
//      faults is handled like a fault in PluginInit. A loader below 80 never calls
//      it, and ignores the export. A plugin that does not export it is untouched.
// --- v80 ---
//
// v81 (2026-11-26): Adds IPluginNetworkChannel::GetHostRulesState, appended
//      after GetServerAddress: a client plugin reads whether the rule set of the
//      server it joined is in effect on the plugins' feature flags. Optional use
//      needs no higher declared need: ask through PluginOptHostRulesState.
// --- v81 ---
//
// v82 (2026-11-26): Adds IPluginNetworkChannel::IsDeniedByHost, appended after
//      GetHostRulesState: a client plugin reads whether the server it joined has
//      turned it off as a whole. Optional use needs no higher declared need: ask
//      through PluginOptHostDenied.
// --- v82 ---
//
// v83 (2026-11-26): Adds IPluginNetworkChannel::SendPacketToServerPlugin and
//      SendPacketToClientPlugin, appended after IsDeniedByHost: a send addressed
//      to a named plugin on the other side, for two plugins that work together.
//      Receiving is unchanged. Optional use needs no higher declared need: ask
//      through PluginOptSendToServerPlugin and PluginOptSendToClientPlugin.
//      Also adds the PluginMapFlags bit PLUGIN_HANDLES_HOST_DENY. While a server
//      has a plugin turned off as a whole, the loader takes its hooks out of the
//      call path unless the plugin sets that bit: see the notes at the bit. No
//      layout change, and the bit needs no higher declared need.
// --- v83 ---
//
// v84 (2026-11-30): Appends PluginSdkGlobals::findFunctionByName after gworld:
//      the address of the engine's UClass::FindFunctionByName on the running
//      build, so a plugin's Game-SDK can look its Blueprint events up on any
//      build the version object map has a row for. Read it only when structSize
//      covers it. No vtable or slot moves, and no earlier member moves.
// --- v84 ---
//
// v85 (2026-11-30): Appends IPluginConfig::RegisterOnChanged and
//      UnregisterOnChanged after ValidateConfig, on every build: a plugin is told
//      when one of its own settings is changed through the loader. It is the same
//      list as IPluginUIEvents::RegisterOnConfigChanged, which only a client
//      build has. Optional use needs no higher declared need: ask through
//      PluginOptConfigOnChanged and PluginOptConfigOffChanged. No earlier
//      member moves.
//      Also appends IPluginHooks::ConfigAdmin after Registry, on every build:
//      IPluginConfigAdmin lists, reads and changes the settings running plugins
//      declare. Optional use asks through PluginOptConfigAdmin.
// --- v85 ---
//
#define PLUGIN_INTERFACE_VERSION_MIN 70
#define PLUGIN_INTERFACE_VERSION_MAX 85
#define PLUGIN_INTERFACE_VERSION 85

// The lowest level every loader since v1.23.0 accepts (their MAX is 75 or higher). A plugin that
// does not set PLUGIN_NEEDS_INTERFACE gets this one.
#define PLUGIN_INTERFACE_BASELINE 75

#ifndef PLUGIN_NEEDS_INTERFACE
#  ifdef PLUGIN_INTERFACE_HOST_BUILD
#    define PLUGIN_NEEDS_INTERFACE PLUGIN_INTERFACE_VERSION_MAX
#  else
#    define PLUGIN_NEEDS_INTERFACE PLUGIN_INTERFACE_BASELINE
#  endif
#endif

static_assert(PLUGIN_NEEDS_INTERFACE >= 72 && PLUGIN_NEEDS_INTERFACE <= PLUGIN_INTERFACE_VERSION_MAX,
	"PLUGIN_NEEDS_INTERFACE must be between 72 and PLUGIN_INTERFACE_VERSION_MAX: set it in your project's "
	"PreprocessorDefinitions to the lowest level your plugin uses, or remove it to get the baseline");

// What a plugin declares in PluginInfo::interfaceVersion: the level it needs,
// not the level of the header it was built with.
#define PLUGIN_DECLARED_INTERFACE PLUGIN_NEEDS_INTERFACE

// A plugin that mixes values across files (75 here, 79 there) fails to link.
#if defined(_MSC_VER)
#  define PLUGIN_INTERFACE_STRINGIZE2(x) #x
#  define PLUGIN_INTERFACE_STRINGIZE(x) PLUGIN_INTERFACE_STRINGIZE2(x)
#  pragma detect_mismatch("PluginNeedsInterface", PLUGIN_INTERFACE_STRINGIZE(PLUGIN_NEEDS_INTERFACE))
#endif

// The highest level the plugin uses only when the loader has it (v80). Unset, it is the need.
#ifndef PLUGIN_OPTIONAL_INTERFACE
#  define PLUGIN_OPTIONAL_INTERFACE PLUGIN_NEEDS_INTERFACE
#endif

static_assert(PLUGIN_OPTIONAL_INTERFACE >= PLUGIN_NEEDS_INTERFACE && PLUGIN_OPTIONAL_INTERFACE <= PLUGIN_INTERFACE_VERSION_MAX,
	"PLUGIN_OPTIONAL_INTERFACE must be between PLUGIN_NEEDS_INTERFACE and PLUGIN_INTERFACE_VERSION_MAX");

#if defined(_MSC_VER)
#  pragma detect_mismatch("PluginOptionalInterface", PLUGIN_INTERFACE_STRINGIZE(PLUGIN_OPTIONAL_INTERFACE))
#endif

// What a loader that has interface 80 tells a plugin that exports PluginSetHostInfo, once per
// load, after GetPluginInfo and before PluginInit. structSize is sizeof of the struct the
// loader fills; fields are only ever appended. hostInterface is the loader's own
// PLUGIN_INTERFACE_VERSION_MAX.
struct PluginHostInfo
{
	uint32_t structSize;
	uint32_t hostInterface;
};
static_assert(sizeof(PluginHostInfo) == 8, "v80 layout");

typedef void (*PluginSetHostInfoFunc)(const PluginHostInfo* info);
#define PLUGIN_SET_HOST_INFO_FUNC_NAME "PluginSetHostInfo"

// The level the loader reported, 0 until it does. A loader below 80 never calls the export.
inline std::atomic<uint32_t>& PluginHostLevelStore()
{
	static std::atomic<uint32_t> level{ 0 };
	return level;
}

// The body of the PluginSetHostInfo export. PLUGIN_EXPORT_HOST_INFO() calls it.
inline void PluginRecordHostInfo(const PluginHostInfo* info)
{
	if (info && info->structSize >= offsetof(PluginHostInfo, hostInterface) + sizeof(uint32_t))
		PluginHostLevelStore().store(info->hostInterface, std::memory_order_release);
}

// The interface level of the running loader: the one it reported, else the level this plugin
// declares (every loader that loaded the plugin has at least that).
inline uint32_t PluginHostLevel()
{
	const uint32_t reported = PluginHostLevelStore().load(std::memory_order_acquire);
	return reported ? reported : static_cast<uint32_t>(PLUGIN_DECLARED_INTERFACE);
}

// True when the running loader has interface level n.
inline bool PluginHostHas(uint32_t n)
{
	return PluginHostLevel() >= n;
}

// A plugin that asks for a member above its need must export PluginSetHostInfo, or no
// accessor would ever turn on. Naming the symbol here makes a missing
// PLUGIN_EXPORT_HOST_INFO() a link error (LNK2001) instead of a silent null.
#if defined(_MSC_VER) && !defined(PLUGIN_INTERFACE_HOST_BUILD) && PLUGIN_OPTIONAL_INTERFACE > PLUGIN_NEEDS_INTERFACE
#  pragma comment(linker, "/include:PluginSetHostInfo")
#endif

// Put this once in one .cpp file of the plugin. It defines the PluginSetHostInfo export.
#define PLUGIN_EXPORT_HOST_INFO()                                                              \
	extern "C" __declspec(dllexport) void PluginSetHostInfo(const PluginHostInfo* info)         \
	{                                                                                           \
		PluginRecordHostInfo(info);                                                             \
	}

enum class PluginLogLevel { Trace = 0, Debug = 1, Info = 2, Warn = 3, Error = 4 };
enum class ConfigValueType { String, Integer, Float, Boolean, Keybind, Choice /* v71 */, Hidden /* v71 */ };

// Network mode — mirrors the engine's ENetMode enum, letting plugins compare
// against nicely-typed names instead of raw integers when querying GetNetMode().
//   Standalone      = solo/offline, no networking
//   DedicatedServer = headless server, no local players
//   ListenServer    = server with a local player
//   Client          = connected to a remote server
enum class EPluginNetMode : uint8_t
{
    Standalone      = 0,
    DedicatedServer = 1,
    ListenServer    = 2,
    Client          = 3,
    Unknown         = 255
};

// One setting in a plugin's config schema. The loader reads the entry array
// with this exact layout, so it is frozen: never reorder or extend it.
//
// Choice (v71): one of a fixed set of strings, drawn on the config page as a
//   dropdown. description holds the description, then each choice after a '|':
//     "Planner the button opens|StarRupture Planner|starrupturecalc.com|Custom"
//   Spaces around each '|' are ignored. The INI stores the choice as written.
//   A stored value is matched ignoring case, and one that matches no choice is
//   shown as defaultValue, so read it the same way. defaultValue should be one
//   of the choices.
//
// Hidden (v71): a value the plugin saves by itself, such as where a window
//   was dragged. The config page draws no field for it. Instead, a section
//   holding Hidden entries ends with one Clear button that sets all of them
//   back to defaultValue, firing OnConfigChanged for each one it changes. The
//   INI stores the text as written; read and write it with whichever
//   Read*/Write* suits the value. A number counts as its default when it has
//   the same value, so WriteFloat's "-1.000000" matches a default of "-1".
struct ConfigEntry
{
	const char* section;
	const char* key;
	ConfigValueType type;
	const char* defaultValue;
	const char* description;
	float rangeMin;
	float rangeMax;
};

struct ConfigSchema { const ConfigEntry* entries; int entryCount; };

struct IPluginSelf; // forward — defined after all sub-interfaces

struct IPluginLogger
{
	void (*Log)(PluginLogLevel level, const IPluginSelf* self, const char* message);
	void (*Trace)(const IPluginSelf* self, const char* format, ...);
	void (*Debug)(const IPluginSelf* self, const char* format, ...);
	void (*Info) (const IPluginSelf* self, const char* format, ...);
	void (*Warn) (const IPluginSelf* self, const char* format, ...);
	void (*Error)(const IPluginSelf* self, const char* format, ...);
};

// Told that one of the plugin's own settings changed. The text pointers are
// valid only during the call. The call runs on the thread that made the change:
// the render thread for the loader's Config tab, the game thread for
// IPluginConfigAdmin::SetSetting. It can run while the plugin's own code runs on
// another thread, PluginShutdown included.
typedef void (*PluginConfigChangedCallback)(const char* section, const char* key, const char* newValue);

struct IPluginConfig
{
	bool  (*ReadString)(const IPluginSelf* self, const char* section, const char* key, char* outValue, int maxLen, const char* defaultValue);
	bool  (*WriteString)(const IPluginSelf* self, const char* section, const char* key, const char* value);
	int   (*ReadInt)(const IPluginSelf* self, const char* section, const char* key, int defaultValue);
	bool  (*WriteInt)(const IPluginSelf* self, const char* section, const char* key, int value);
	float (*ReadFloat)(const IPluginSelf* self, const char* section, const char* key, float defaultValue);
	bool  (*WriteFloat)(const IPluginSelf* self, const char* section, const char* key, float value);
	bool  (*ReadBool)(const IPluginSelf* self, const char* section, const char* key, bool defaultValue);
	bool  (*WriteBool)(const IPluginSelf* self, const char* section, const char* key, bool value);
	bool  (*InitializeFromSchema)(const IPluginSelf* self, const ConfigSchema* schema);
	void  (*ValidateConfig)(const IPluginSelf* self, const ConfigSchema* schema);
#if PLUGIN_NEEDS_INTERFACE >= 85
	// v85, every build. Told when one of this plugin's own settings is changed
	// through the loader; the plugin's own Write* calls tell nobody. Pass the
	// IPluginSelf received in PluginInit. Both are safe to call from any thread
	// and from inside a callback. Registering the same callback again adds
	// nothing. UnregisterOnChanged does not wait: a call already under way on
	// another thread can still be running, or about to run, when it returns, so
	// free nothing the callback uses on the strength of it. One can also start
	// while PluginShutdown runs, so keep what the callback uses in static state
	// that PluginShutdown never frees, such as an atomic flag. The loader keeps
	// the plugin's DLL loaded while a callback is running, and drops its
	// callbacks when it unloads the plugin.
	void  (*RegisterOnChanged)(const IPluginSelf* self, PluginConfigChangedCallback callback);    // v85
	void  (*UnregisterOnChanged)(const IPluginSelf* self, PluginConfigChangedCallback callback);  // v85
#endif
};

struct PluginXRef { uintptr_t address; bool isRelative; };

// ---------------------------------------------------------------------------
// What a pattern is supposed to resolve TO.
//
// Declaring this is what lets the loader tell "the pattern matched" apart from
// "the pattern matched the right thing". A pattern that lands 0x37 bytes inside
// an unrelated function still matches; without a kind, the loader hands that
// address back and a detour gets written over it.
//
// PLUGIN_SCAN_UNSPECIFIED is 0 on purpose. A zero-initialised request is a
// request that forgot to say what it wants, and that is refused with a message
// rather than quietly defaulting to the weakest check. PLUGIN_SCAN_ANY sits at
// the bottom of the list for the same reason: opting out of the structural
// check should be a decision, not the thing you land on first.
// ---------------------------------------------------------------------------
enum PluginScanKind
{
    // Refused. Declare one of the kinds below.
    PLUGIN_SCAN_UNSPECIFIED    = 0,

    // The primary entry point of a compiled function, per the executable's
    // exception directory -- and long enough (14 bytes) to hold a detour.
    // A separated/cold chunk of a function fails this: it is a real code
    // address that no caller ever enters.
    PLUGIN_SCAN_FUNCTION_START = 1,

    // Anywhere inside a function that has unwind info. For mid-function
    // anchors: a specific call site, a compare you want to patch, a jump table.
    PLUGIN_SCAN_IN_FUNCTION    = 2,

    // Any executable section. Use for hand-written thunks and stubs that
    // legitimately have no unwind info and so fail FUNCTION_START.
    PLUGIN_SCAN_CODE           = 3,

    // Initialised, non-executable data: string tables, static structs, the
    // bytes behind a global.
    PLUGIN_SCAN_DATA           = 4,

    // Data, and the first `vtableSlots` pointers at that address each point at
    // the start of a function. Catches the usual vtable-pattern mistake of
    // landing one slot early or on an unrelated pointer array.
    PLUGIN_SCAN_VTABLE         = 5,

    // No structural check -- uniqueness only. The report labels these
    // unvalidated so whoever reads a bug report can see the check was skipped.
    PLUGIN_SCAN_ANY            = 6,
};

enum PluginScanFlags
{
    PLUGIN_SCAN_FLAG_NONE     = 0,

    // Labels the failure line [optional] instead of [required]. It does NOT
    // change the verdict: a miss refuses the plugin either way, unless a declared
    // feature lists the key (DeclareFeature). Mark what your
    // own code genuinely null-checks, so the report is readable by whoever has
    // to fix it.
    PLUGIN_SCAN_FLAG_OPTIONAL = 1 << 0,

    // Honour followRel32At. Opt-in by flag rather than by a sentinel value
    // because offset 0 is a perfectly ordinary place to decode a call from --
    // so a request that simply never set the field must not be read as asking
    // for one.
    PLUGIN_SCAN_FLAG_FOLLOW_REL32 = 1 << 1,

    // v72. hookName is a key in the loader's version map, and pattern and
    // candidates are this plugin's own fallback, each of which may be null.
    // Game exe only. The dedicated server's map is its own, served only on a
    // server build the loader has rows for; for a key with no row, or on any
    // other server build, a key runs on pattern and candidates alone. The
    // refused names below still apply.
    //
    // For FUNCTION_START and DATA the key is global, the same for every
    // plugin: "Class::Function" or a global's name, never with a '/'. For any
    // other kind it is this plugin's own site, "<PluginInfo name>/<hookName>",
    // kept under a fingerprint of the request: kind, pattern (as the loader
    // parses it), resultOffset and followRel32At (-1 without
    // PLUGIN_SCAN_FLAG_FOLLOW_REL32). A site names no symbol, so its rows are
    // right only for the request they were verified with: a site key needs
    // its own pattern, and a changed pattern or offset reads none of the old
    // rows.
    //
    // The map's row for the running build is tried first, then the
    // candidates' row for it, then an address every locator (pattern
    // included) agrees on. When a candidate with an rva is for this very exe
    // (changelist, stamp and size), the map's pick must land on that rva, or
    // the request fails as AMBIGUOUS. Rows the map holds under the key for
    // another kind, or for a site's other fingerprint, are not used. A key
    // with no rows the request can use runs on pattern and candidates alone,
    // and with neither is a recorded failure.
    //
    // Refused, as a recorded failure with nothing else tried: a key the map
    // marks absent on the running build for this request (a global key for
    // the plugins it lists, a site for its fingerprint); any key from a
    // plugin named ModLoader, whose keys are the loader's own; a site key
    // from either of two loaded plugins with the same name, whose sites the
    // map cannot tell apart. One "[Map]" log line per request says which row
    // answered it, or why not.
    PLUGIN_SCAN_FLAG_MAP_KEY = 1 << 2,
};

// v72. One locator for a hookName, verified on one game build. A plugin hands
// the loader every locator it knows through PluginScanRequest::candidates, and
// the loader picks the one for the build that is running: the row for the
// running changelist, else only an address every candidate agrees on.
//
// Passed in an array with no stride field, so this struct can never grow.
struct PluginScanCandidate
{
    uint32_t    gameCL;         // the changelist this locator was verified on
    uint32_t    imageStamp;     // that exe's PE TimeDateStamp; 0 = unknown
    uint32_t    imageSize;      // that exe's SizeOfImage

    // IDA-style AOB, as PluginScanRequest::pattern. null = an address-only row,
    // used only when gameCL, imageStamp and imageSize all match the running exe.
    const char* pattern;

    uint32_t    flags;          // PLUGIN_SCAN_FLAG_FOLLOW_REL32 only
    int32_t     resultOffset;   // as PluginScanRequest::resultOffset
    int32_t     followRel32At;  // as PluginScanRequest::followRel32At

    // The final address minus the image base, as found on that exe; 0 = none.
    // On that exact exe the resolve must land here, or it fails.
    uint32_t    rva;
};

// Passed by pointer to IPluginHookScanner::Resolve.
//
// structSize must be sizeof(PluginScanRequest) as your plugin sees it. The
// loader reads only that far, so fields appended to the END of this struct in
// a later interface version cost older plugins nothing. Use
// PLUGIN_SCAN_REQUEST_INIT and you cannot get it wrong.
struct PluginScanRequest
{
    uint32_t    structSize;

    // Name the thing being resolved ("UCrCrafter::FinishCrafting"), not the
    // pattern. This is what the log, the failure window and the clipboard text
    // show under your plugin's name.
    const char* hookName;

    // IDA-style AOB: "48 89 5C 24 ?? 57 48 83 EC 20", ?? = any byte.
    // null only with PLUGIN_SCAN_FLAG_MAP_KEY (v72).
    const char* pattern;

    int         kind;           // PluginScanKind
    uint32_t    flags;          // PluginScanFlags

    // Added to the match address BEFORE the kind check. Negative is fine: when
    // a report says your pattern landed 0x37 bytes inside a function, -0x37 is
    // the fix.
    int32_t     resultOffset;

    // With PLUGIN_SCAN_FLAG_FOLLOW_REL32 set: treat the byte at (match + this)
    // as an E8/E9 rel32 and resolve to its target instead of the match itself.
    // Ignored without the flag. Saves hand-decoding a call to reach the
    // function it points at -- and unlike doing it yourself, the target then
    // gets the kind check too.
    int32_t     followRel32At;

    // null = the game executable. Anything else scans that module only, and
    // gets no scan cache (the cache is keyed on the game's own version).
    HMODULE     module;

    // PLUGIN_SCAN_VTABLE only: how many leading slots must point at functions.
    // 0 means 1.
    uint32_t    vtableSlots;

    // --- v72 ---
    // Locators for this hookName on other game builds; null = none, which is
    // the v70 behaviour. pattern, kind and the rest above stay the request:
    // they are what the plugin was built against, and the kind check applies
    // whichever locator is picked. Main module only.
    const PluginScanCandidate* candidates;
    uint32_t                   candidateCount;
};

#define PLUGIN_SCAN_REQUEST_INIT { (uint32_t)sizeof(PluginScanRequest), \
                                   nullptr, nullptr, PLUGIN_SCAN_UNSPECIFIED, \
                                   PLUGIN_SCAN_FLAG_NONE, 0, -1, nullptr, 0, \
                                   nullptr, 0 }

static_assert(sizeof(void*) == 8, "The plugin interface is x64 only");
static_assert(sizeof(PluginScanCandidate) == 40, "PluginScanCandidate is frozen: arrays of it have no stride");
static_assert(offsetof(PluginScanRequest, structSize)     ==  0, "v70 layout");
static_assert(offsetof(PluginScanRequest, hookName)       ==  8, "v70 layout");
static_assert(offsetof(PluginScanRequest, pattern)        == 16, "v70 layout");
static_assert(offsetof(PluginScanRequest, kind)           == 24, "v70 layout");
static_assert(offsetof(PluginScanRequest, flags)          == 28, "v70 layout");
static_assert(offsetof(PluginScanRequest, resultOffset)   == 32, "v70 layout");
static_assert(offsetof(PluginScanRequest, followRel32At)  == 36, "v70 layout");
static_assert(offsetof(PluginScanRequest, module)         == 40, "v70 layout");
static_assert(offsetof(PluginScanRequest, vtableSlots)    == 48, "v70 layout");
static_assert(offsetof(PluginScanRequest, candidates)     == 56, "v72 starts where v71 ended");

// ---------------------------------------------------------------------------
// Game-class fields (v72) -- IPluginHookScanner::ResolveField
//
// A plugin that reads or writes a member of a game class names it here instead
// of trusting the offset it was compiled with, so a game update that moves the
// member does not turn the plugin's read into a read of something else.
//
//   reflected (no flag)     the offset comes from the running game's own
//                           reflection data, found by class and member name,
//                           so it is right on any build. The size must equal
//                           the request's, unless PLUGIN_FIELD_ANY_SIZE is set
//                           (with size 0): then any size is accepted and the
//                           member's size on this build comes back in
//                           PluginFieldResult::size, for a member whose type
//                           differs between builds (a float on one, a double
//                           on the next). With NATIVE the running build's
//                           own row serves the offset and its size comes
//                           back; no row for the running build is refused.
//                           With CHECK, BITFIELD, a size row or a non-zero
//                           size, the request is refused.
//   PLUGIN_FIELD_LATE       the class may not be loaded yet: a Blueprint generated
//                           class (WBP_InventorySlot_C), which the game loads
//                           with the screen that uses it and frees again. A
//                           request for a member of one of its functions
//                           (<Class>_<Function>, see SR_PARAM) that finds the
//                           class not loaded is not a failure: it returns false
//                           and is pending. A feature that lists the key is
//                           switched off for now (its `enabled` is set false,
//                           its config entries are greyed with a "waiting"
//                           reason) and the plugin still loads; a key no feature
//                           lists cannot wait and refuses the plugin as any miss
//                           does. The plugin repeats the same request from the
//                           game thread, any time after OnPluginLoadHooks has
//                           returned (the one scanner call that is allowed
//                           there), until it succeeds; the numbers then hold for
//                           the rest of the process, even when the class is
//                           freed. While it is pending the loader walks the
//                           game's objects at most once every two seconds per
//                           key; once resolved it never walks. A request made off
//                           the game thread stays pending. The plugin sets its
//                           own `enabled` flag once all the feature's keys
//                           resolved; the loader also writes it, as described
//                           at PluginFeatureDesc::enabled. A class that is loaded and has no
//                           such function or parameter is refused once, as for
//                           any request. With NATIVE, CHECK or BITFIELD the
//                           request is refused. A loader without this flag
//                           ignores it and refuses a Blueprint class (it only
//                           knows native ones), so the feature stays off there.
//   PLUGIN_FIELD_NATIVE     a member reflection does not describe. The offset
//                           comes from the row for the running changelist, or
//                           builtOffset on builtCL. On any other build it
//                           fails. In the client build the member must also
//                           lie inside its class as the running game reflects
//                           the class, or it fails. For a class reflection
//                           does not know at all (a plain C++ type such as
//                           FMassEntityManager) there is no size to bound by:
//                           the row for the running changelist stands alone,
//                           builtOffset is not used, and a build with no row
//                           fails. The server build does not bound a native
//                           member by its class, so it keeps builtOffset on
//                           builtCL.
//   PLUGIN_FIELD_CHECK      something the plugin keeps using at its compiled
//                           offset or size (a struct copied by value, an array
//                           its compiled code indexes). Fails unless the
//                           running build matches it. Not for reading a member
//                           (use no flag) or for only stepping through an
//                           array by the live size (a size row with no flag,
//                           SR_SIZE).
//   PLUGIN_FIELD_BITFIELD   a bool bitfield: the result is its byte offset and
//                           boolMask. Alone, both come from reflection; with
//                           NATIVE, from the rows. builtOffset is -1, so the
//                           builtCL row holds the compiled byte and mask, and
//                           with CHECK the running build must equal that row.
//
// member null asks for the size of className itself (with CHECK: that it is
// still `size`). A struct the game reflects answers from its reflection data,
// and the map's row for it (key = the class name alone, offset 0, size, mask 0)
// is only a cross-check. A struct the game does not reflect (a plain C++ type)
// is served from the row for the running changelist, and fails without one;
// NATIVE changes nothing for a size request.
//
// The rows are the loader's own version map's first, under the request's key,
// when that key names the same class and member (or a member the map records
// as renamed), then the request's candidates for any changelist the map has
// no row for. A candidate that disagrees with the map's row for its changelist
// fails the request. The dedicated server's map is its own, served only on a
// server build the loader has rows for; for a member with no row, or on any
// other server build, only the request's own candidates count, and a native
// member is bounded only when a row exists.
// ---------------------------------------------------------------------------
enum PluginFieldFlags
{
    PLUGIN_FIELD_FLAG_NONE = 0,
    PLUGIN_FIELD_NATIVE    = 1 << 0,
    PLUGIN_FIELD_CHECK     = 1 << 1,
    PLUGIN_FIELD_BITFIELD  = 1 << 2,
    PLUGIN_FIELD_ANY_SIZE  = 1 << 3,   // v74: take the reflected size (with NATIVE, the running build's row size, row required); size must be 0
    PLUGIN_FIELD_LATE      = 1 << 4,   // v75: the class may not be loaded yet (a Blueprint class); pending until it is, retry from the game thread
};

// One build's value for a field. Passed in an array with no stride field, so
// this struct can never grow.
struct PluginFieldCandidate
{
    uint32_t    gameCL;     // the changelist this row was verified on
    int32_t     offset;     // byte offset of the member in its class
    uint32_t    size;
    uint8_t     boolMask;   // bitfields only; 0 otherwise
    const char* member;     // the member's name on that build if it was renamed, else null
};

// Passed by pointer to IPluginHookScanner::ResolveField. structSize works as in
// PluginScanRequest; use PLUGIN_FIELD_REQUEST_INIT.
struct PluginFieldRequest
{
    uint32_t    structSize;

    // What the log and the failure window show, as hookName does for a scan.
    // By convention "Class::Member".
    const char* key;

    // The owning class or struct, by its short name ("ACrCharacterPlayerBase",
    // "FCrPackageTransportConnectionData"), or "/Script/<Module>.<Name>" when
    // the short name is not unique.
    const char* className;
    const char* member;         // null = the size of className itself

    uint32_t    flags;          // PluginFieldFlags
    uint32_t    size;           // sizeof the member as the plugin was compiled; 0 with PLUGIN_FIELD_ANY_SIZE = take the reflected size
    uint32_t    builtCL;        // the changelist the plugin's SDK was generated for
    int32_t     builtOffset;    // offsetof as compiled; -1 for a bitfield (its builtCL row holds it)

    const PluginFieldCandidate* candidates;
    uint32_t                    candidateCount;
};

#define PLUGIN_FIELD_REQUEST_INIT { (uint32_t)sizeof(PluginFieldRequest), \
                                    nullptr, nullptr, nullptr, PLUGIN_FIELD_FLAG_NONE, \
                                    0, 0, -1, nullptr, 0 }

// What ResolveField answers. Written only on success.
struct PluginFieldResult
{
    int32_t     offset;
    uint32_t    size;
    uint8_t     boolMask;       // bitfields only; 0 otherwise
};

static_assert(sizeof(PluginFieldCandidate) == 24, "PluginFieldCandidate is frozen: arrays of it have no stride");
static_assert(sizeof(PluginFieldResult) == 12, "PluginFieldResult has no structSize, so it is frozen");

// ---------------------------------------------------------------------------
// Features (v73) -- IPluginHookScanner::DeclareFeature
//
// A feature is a part of a plugin that can be off while the rest runs. A plugin
// declares its features, with the keys each one needs, before it resolves
// anything. A key that does not resolve on the running build then turns off
// the features that list it, and the plugin still loads. A key no feature
// lists stays core: a miss on it refuses the plugin, as it always did.
// A field key the loader's map lists as absent on the running build (the
// class or member arrives with a later build) turns the feature off the same
// way, and the report says "not in this game version" instead of a failure.
//
// The keys are the names the plugin passes to the loader: the hookName of a
// Resolve (for a map key, the key itself, not "<plugin>/<hookName>"), and the
// key of a PluginFieldRequest ("Class::Member").
// ---------------------------------------------------------------------------
struct PluginFeatureDesc
{
    uint32_t           structSize;      // sizeof(PluginFeatureDesc); use PLUGIN_FEATURE_DESC_INIT
    const char*        id;              // unique within the plugin, e.g. "mining-laser"
    const char*        title;           // what a player reads: "Mining laser tuning"
    const char* const* keys;            // the keys the feature needs; at least one
    uint32_t           keyCount;
    const char* const* configKeys;      // "Section.Key" config entries the feature drives, or "Section.*"; may be null
    uint32_t           configKeyCount;
    bool*              enabled;         // may be null. The loader sets *enabled = true when the feature is declared
                                        // and false if a key misses, before OnPluginLoadHooks returns. It also
                                        // writes it on the game thread when a server turns the feature off (false)
                                        // or hands it back (true, only if the game build has it), and again after a
                                        // late field resolve. Read it, never write it, and never keep a copy as
                                        // "what the build allows": the loader owns the flag until the plugin unloads.
                                        // Read it where the feature acts, and put back anything the feature changed
                                        // when it turns false. From a thread other than the game thread, read it
                                        // with std::atomic_ref<bool> (PluginMapFeature::On() does), so each read
                                        // goes to memory and sees the loader's latest value.
};

#define PLUGIN_FEATURE_DESC_INIT { (uint32_t)sizeof(PluginFeatureDesc),                                    nullptr, nullptr, nullptr, 0, nullptr, 0, nullptr }

// ---------------------------------------------------------------------------
// IPluginHookScanner -- pattern scanning, and the ONLY place a plugin gets it.
//
// A pointer to this table is handed to the optional OnPluginLoadHooks export
// (see PLUGIN_LOAD_HOOKS_FUNC_NAME at the bottom of this header) and is valid
// only for the duration of that call. Every function takes the same self the
// event was called with, and the loader rejects the call -- returning 0 and
// logging an error -- if that plugin has no scan session open. Stashing the
// table pointer and scanning later therefore does not work, by design: the
// loader has to know that every AOB a plugin depends on resolved BEFORE it
// decides whether to run PluginInit at all.
//
// Resolve* records the outcome under hookName, which is what the failure report
// and the log show the user -- name it after the thing being hooked
// ("UCrCraftingComponent::FinishCrafting"), not after the pattern.
//
// A MISS REFUSES THE PLUGIN, required or optional, and one is enough:
// PluginInit is never called, the DLL is freed, and every miss is listed in the
// failure window. The exception (v73) is a key that a declared feature lists
// (DeclareFeature): its miss turns that feature off, the plugin still loads,
// and the miss is listed in the same window.
//
// SO DOES A SECOND MATCH (v68). A pattern that matches more than once has not
// resolved to an address, it has resolved to a coin flip -- the old behaviour
// took whichever copy sat lower in the image and then cached that offset, so
// nothing ever looked wrong. The failure report lists every match with the
// function each one landed in, which is what it takes to fix the pattern.
//
// AND SO DOES LANDING ON THE WRONG KIND OF THING, for calls made through
// Resolve() with a PluginScanKind declared. See PluginScanRequest below.
//
// The two flavours differ only in the label the report shows:
//
//   Required -- this plugin cannot work without the address.
//   Optional -- the plugin handles a null return rather than assuming one, so
//               it will not fault on it. It still does not load: an address
//               that stopped resolving means this build of the plugin does not
//               match this build of the game, and neither the loader nor the
//               user can tell which parts of it are still doing what they think.
//
// So resolve everything you intend to use, and mark optional only what your own
// code genuinely null-checks -- it makes the report readable for whoever has to
// fix it, and it keeps the plugin from faulting inside the event itself.
//
// RESOLVE ONLY -- DO NOT INSTALL. OnPluginLoadHooks runs before the plugin is
// committed to, and the loader frees the DLL when any pattern misses. A detour
// written into game code during this event would then be a jump into a freed
// module. Store the addresses in your own statics here and install from
// PluginInit, which only runs once every pattern resolved. That is also why
// self->hooks is null for the duration of the event.
// ---------------------------------------------------------------------------
struct IPluginHookScanner
{
	// Main module (the game .exe). Returns 0 on a miss.
	uintptr_t (*ResolveRequired)(const IPluginSelf* self, const char* hookName, const char* pattern);
	uintptr_t (*ResolveOptional)(const IPluginSelf* self, const char* hookName, const char* pattern);

	// Same, scoped to one loaded module.
	uintptr_t (*ResolveRequiredInModule)(const IPluginSelf* self, const char* hookName, HMODULE module, const char* pattern);
	uintptr_t (*ResolveOptionalInModule)(const IPluginSelf* self, const char* hookName, HMODULE module, const char* pattern);

	// Several candidate patterns; succeeds only when exactly one of them matches
	// exactly once. outPatternIndex (may be null) receives which one did.
	uintptr_t (*ResolveRequiredUnique)(const IPluginSelf* self, const char* hookName, const char** patterns, int patternCount, int* outPatternIndex);
	uintptr_t (*ResolveOptionalUnique)(const IPluginSelf* self, const char* hookName, const char** patterns, int patternCount, int* outPatternIndex);

	// Raw scans, for resolving an address in steps (find a string reference,
	// walk back to the function that uses it, and so on). These record nothing
	// on their own: report the outcome yourself with ReportFailure /
	// ReportWarning, or feed the result into a Resolve* call that does.
	int (*FindAllPatternsInMainModule)(const IPluginSelf* self, const char* pattern, uintptr_t* outAddresses, int maxResults);
	int (*FindAllPatternsInModule)(const IPluginSelf* self, HMODULE module, const char* pattern, uintptr_t* outAddresses, int maxResults);
	int (*FindXrefsToAddress)(const IPluginSelf* self, uintptr_t targetAddress, uintptr_t start, size_t size, PluginXRef* outXRefs, int maxResults);
	int (*FindXrefsToAddressInModule)(const IPluginSelf* self, uintptr_t targetAddress, HMODULE module, PluginXRef* outXRefs, int maxResults);
	int (*FindXrefsToAddressInMainModule)(const IPluginSelf* self, uintptr_t targetAddress, PluginXRef* outXRefs, int maxResults);

	// Record something the plugin worked out for itself -- a vtable slot that
	// held an unexpected value, an offset that failed a sanity check, a
	// multi-step resolve that ended nowhere. Both refuse the plugin, exactly
	// like a missed pattern; the only difference is whether the report line
	// reads [required] or [optional].
	void (*ReportFailure)(const IPluginSelf* self, const char* hookName, const char* detail);
	void (*ReportWarning)(const IPluginSelf* self, const char* hookName, const char* detail);

	// True once anything at all has missed this session. Lets a plugin skip the
	// rest of a resolve chain it already knows cannot work -- it does not change
	// the outcome, which is decided when the event returns.
	bool (*HasFailures)(const IPluginSelf* self);

	// --- v68 -----------------------------------------------------------------

	// The typed resolve. Prefer this over the four Resolve* entry points above:
	// they are equivalent to a request with kind PLUGIN_SCAN_ANY, which checks
	// that the pattern is unique but not that it landed on the right kind of
	// thing.
	//
	// Returns the resolved address, or 0 on any failure -- and a failure is
	// recorded against the plugin either way, so there is nothing to report
	// yourself.
	//
	//   PluginScanRequest req = PLUGIN_SCAN_REQUEST_INIT;
	//   req.hookName = "UCrCrafter::FinishCrafting";
	//   req.pattern  = "48 89 5C 24 ?? 57 48 83 EC ??";
	//   req.kind     = PLUGIN_SCAN_FUNCTION_START;
	//   g_finishCrafting = scanner->Resolve(self, &req);
	//
	// Two verdicts, independently reported, because "it did not resolve" is not
	// actionable on its own:
	//   * the PATTERN must match exactly once in the image;
	//   * the FINAL address (after followRel32At and resultOffset) must be what
	//     `kind` says it is.
	uintptr_t (*Resolve)(const IPluginSelf* self, const PluginScanRequest* request);

	// --- v72 ---

	// The offset of one game-class member on the running build (see
	// PluginFieldRequest). True and *result written on success; false on any
	// failure, which is recorded against the plugin like a missed pattern.
	bool (*ResolveField)(const IPluginSelf* self, const PluginFieldRequest* request, PluginFieldResult* result);

	// --- v73 ---

	// Declares a feature (see PluginFeatureDesc). Call it before the resolves
	// for the keys it lists: a miss recorded before the declaration is a core
	// miss. True when declared; false, and nothing declared, when the call is
	// outside OnPluginLoadHooks, the description is malformed, or the id was
	// declared already. A feature that is not declared leaves its keys core.
	// Raise PLUGIN_NEEDS_INTERFACE to 73 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 73
	bool (*DeclareFeature)(const IPluginSelf* self, const PluginFeatureDesc* desc);   // since v73
#endif
};

static_assert(offsetof(IPluginHookScanner, ResolveRequired)                ==   0, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ResolveOptional)                ==   8, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ResolveRequiredInModule)        ==  16, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ResolveOptionalInModule)        ==  24, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ResolveRequiredUnique)          ==  32, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ResolveOptionalUnique)          ==  40, "v70 layout");
static_assert(offsetof(IPluginHookScanner, FindAllPatternsInMainModule)    ==  48, "v70 layout");
static_assert(offsetof(IPluginHookScanner, FindAllPatternsInModule)        ==  56, "v70 layout");
static_assert(offsetof(IPluginHookScanner, FindXrefsToAddress)             ==  64, "v70 layout");
static_assert(offsetof(IPluginHookScanner, FindXrefsToAddressInModule)     ==  72, "v70 layout");
static_assert(offsetof(IPluginHookScanner, FindXrefsToAddressInMainModule) ==  80, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ReportFailure)                  ==  88, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ReportWarning)                  ==  96, "v70 layout");
static_assert(offsetof(IPluginHookScanner, HasFailures)                    == 104, "v70 layout");
static_assert(offsetof(IPluginHookScanner, Resolve)                        == 112, "v70 layout");
static_assert(offsetof(IPluginHookScanner, ResolveField)                   == 120, "v72 starts where v71 ended");
#if PLUGIN_NEEDS_INTERFACE >= 73
static_assert(offsetof(IPluginHookScanner, DeclareFeature)                 == 128, "v73 starts where v72 ended");
#endif

typedef void* HookHandle;
namespace SDK { class UWorld; class UTexture2D; }

// ---------------------------------------------------------------------------
// Callback typedefs (v14+)
// ---------------------------------------------------------------------------
typedef void (*PluginEngineInitCallback)();
typedef void (*PluginEngineShutdownCallback)();
typedef void (*PluginEngineTickCallback)(float deltaSeconds);
typedef void (*PluginWorldBeginPlayCallback)(SDK::UWorld* world);
typedef void (*PluginAnyWorldBeginPlayCallback)(SDK::UWorld* world, const char* worldName);
typedef void (*PluginSaveLoadedCallback)();
typedef void (*PluginExperienceLoadCompleteCallback)();
typedef void (*PluginActorBeginPlayCallback)(void* actor);
typedef void (*PluginPlayerJoinedCallback)(void* playerController);
typedef void (*PluginPlayerLeftCallback)(void* exitingController);
typedef void (*PluginWorldEndPlayCallback)(SDK::UWorld* world, const char* worldName);
typedef void (*PluginHUDPostRenderCallback)(void* hud);
typedef void (*PluginNetworkMessageCallback)(const char* pluginName, const char* typeTag, const uint8_t* data, size_t size);
typedef void (*PluginNetworkServerMessageCallback)(void* senderPlayerController, const char* pluginName, const char* typeTag, const uint8_t* data, size_t size);

// v56 -- authority side. Fired once per client, per registered plugin, at the
// moment that client becomes a valid target for THAT plugin: it has reported the
// plugin at the registering plugin's version (or one declared compatible, see
// GetPluginWireInfo), and its player controller exists. This is strictly later
// than a player-joined hook; a packet sent from player-joined is dropped, one
// sent from here is not.
typedef void (*PluginClientReadyCallback)(void* playerController);

// v56 -- client side. Fired once per connection when the authority acknowledges
// our manifest, which is the point from which SendPacketToServer can arrive.
// serverBuildTag is the authority's loader build tag ("dev" on local builds).
typedef void (*PluginServerReadyCallback)(const char* serverBuildTag);
typedef void (*PluginGameThreadCallback)(void* context);

// v44 -- fired whenever any crafting building finishes crafting an item.
// crafter           : the ACrCrafter* (or subclass) that finished crafting, as void*
// craftingComponent : the building's UCrCraftingComponent*, as void* (may be null)
// entityIndex       : FMassEntityHandle::Index for the crafter's Mass entity
// entitySerial      : FMassEntityHandle::SerialNumber for the crafter's Mass entity
typedef void (*PluginCraftingFinishedCallback)(void* crafter, void* craftingComponent,
                                                int32_t entityIndex, int32_t entitySerial);

// v47 -- Hooks::DelegateHook. Splices a synthetic UFunction into an existing
// UE5 TMulticastInlineDelegate<...> (any arity) without touching any real
// UClass's FuncMap/AllFunctionsCache, so other code resolving the same
// function name by name is never affected. Deliberately parameterless --
// see IPluginDelegateHook below.
typedef uint64_t DelegateHookHandle;
typedef void (*PluginDelegateCallback)(void* userContext);

typedef bool (*PluginBeforeActivateSpawnerCallback)(void* spawner, bool bDisableAggroLock);
typedef void (*PluginAfterActivateSpawnerCallback)(void* spawner, bool bDisableAggroLock);
typedef bool (*PluginBeforeDeactivateSpawnerCallback)(void* spawner, bool bPermanently);
typedef void (*PluginAfterDeactivateSpawnerCallback)(void* spawner, bool bPermanently);
typedef bool (*PluginBeforeDoSpawningCallback)(void* spawner);
typedef void (*PluginAfterDoSpawningCallback)(void* spawner);

// ---------------------------------------------------------------------------
// Sub-interface structs (v14)
// ---------------------------------------------------------------------------
struct IPluginHookUtils
{
	HookHandle (*Install)(uintptr_t targetAddress, void* detourFunction, void** originalFunction);
	void       (*Remove)(HookHandle handle);
	bool       (*IsInstalled)(HookHandle handle);
};

struct IPluginMemoryUtils
{
	bool  (*Patch)(uintptr_t address, const uint8_t* data, size_t size);
	bool  (*Nop)(uintptr_t address, size_t size);
	bool  (*Read)(uintptr_t address, void* buffer, size_t size);
	void* (*Alloc)(size_t count, uint32_t alignment);
	void  (*Free)(void* ptr);
	bool  (*IsAllocatorAvailable)();
};

// v72. The four globals the Game-SDK carries as fixed offsets (Offsets:: in
// its Basic.hpp), which are right only for the build the SDK was generated
// for. Absolute addresses; 0 = that one did not resolve. Each plugin compiles
// its own copy of the SDK, so the loader handing its copy these values does
// not reach the plugin's: a plugin that walks GObjects or reads FNames calls
// its SDK's own InitManually with them.
//
//   gobjects      the engine's object array      (UObject::GObjects)
//   gnames        the engine's name pool         (FName name storage)
//   appendString  FName::AppendString            (FName::AppendString)
//   gworld        the engine's GWorld variable   (not the SDK's Offsets::GWorld,
//                                                 which is a different global)
//
// v84. findFunctionByName is the engine's UClass::FindFunctionByName, for
// looking a Blueprint event up by name on the running build:
//
//   UFunction* __fastcall(UClass* cls, FName name /* by value, 8 bytes */,
//                         int includeSuper)
//
// 0 = not supplied for this build. A loader older than v84 hands over a shorter
// struct: read the member only when structSize covers it. Call it on the game
// thread.
struct PluginSdkGlobals
{
    uint32_t    structSize;     // sizeof(PluginSdkGlobals) as the loader sees it
    uintptr_t   gobjects;
    uintptr_t   gnames;
    uintptr_t   appendString;
    uintptr_t   gworld;
    uintptr_t   findFunctionByName;   // v84
};

static_assert(offsetof(PluginSdkGlobals, gworld)             == 32, "v72 members never move");
static_assert(offsetof(PluginSdkGlobals, findFunctionByName) == 40, "v84 starts at the end of v72");

struct IPluginEngineEvents
{
	// RegisterOnInit: registered from PluginInit, the callback runs at once, inside
	// the call, on the loader's init thread, not the game thread (the game's main
	// thread is parked meanwhile). Do not wait for the game thread from it. If the
	// loader could not hook engine init, it runs later on the game thread.
	void      (*RegisterOnInit)(PluginEngineInitCallback);
	void      (*UnregisterOnInit)(PluginEngineInitCallback);
	void      (*RegisterOnShutdown)(PluginEngineShutdownCallback);
	void      (*UnregisterOnShutdown)(PluginEngineShutdownCallback);
	void      (*RegisterOnTick)(PluginEngineTickCallback);
	void    (*UnregisterOnTick)(PluginEngineTickCallback);
	uintptr_t (*GetStaticLoadObjectAddress)();           // v16
	void      (*PostToGameThread)(PluginGameThreadCallback fn, void* context); // v18

	// v36 -- resolved addresses of CoreUObject object/package lookup and loading
	// functions, scanned during early modloader startup. Each returns 0 if the
	// AOB scan failed to resolve the function on the running build.
	//
	//   GetStaticFindObjectByPathAddress     -> UObject* __fastcall StaticFindObject(UClass*, FTopLevelAssetPath*, bool)
	//   GetStaticFindObjectByNameAddress     -> UObject* __fastcall StaticFindObject(UClass*, UObject*, const wchar_t*, bool)
	//   GetStaticFindObjectSafeByPathAddress -> UObject* __fastcall StaticFindObjectSafe(UClass*, FTopLevelAssetPath*, bool)
	//   GetStaticFindObjectSafeByNameAddress -> UObject* __fastcall StaticFindObjectSafe(UClass*, UObject*, const wchar_t*, bool)
	//   GetStaticFindObjectFastAddress       -> UObject* __fastcall StaticFindObjectFast(UClass*, UObject*, FName, bool, EObjectFlags, EInternalObjectFlags)
	//   GetFindPackageAddress                -> UPackage* __fastcall FindPackage(UObject*, const wchar_t*)
	//   GetPackageFullyLoadAddress           -> void __fastcall UPackage::FullyLoad(UPackage*)
	//   GetLoadPackageAddress                -> UPackage* __fastcall LoadPackage(UPackage*, FScriptContainerElement*, unsigned int, FArchive*, const FLinkerInstancingContext*)
	//   GetAssetDataFastGetAssetAddress      -> UObject* __fastcall FAssetData::FastGetAsset(FAssetData*, bool, TMap<FName,FName,FDefaultSetAllocator,TDefaultMapHashableKeyFuncs<FName,FName,0>>*)
	uintptr_t (*GetStaticFindObjectByPathAddress)();
	uintptr_t (*GetStaticFindObjectByNameAddress)();
	uintptr_t (*GetStaticFindObjectSafeByPathAddress)();
	uintptr_t (*GetStaticFindObjectSafeByNameAddress)();
	uintptr_t (*GetStaticFindObjectFastAddress)();
	uintptr_t (*GetFindPackageAddress)();
	uintptr_t (*GetPackageFullyLoadAddress)();
	uintptr_t (*GetLoadPackageAddress)();
	uintptr_t (*GetAssetDataFastGetAssetAddress)();

	// --- v72 ---
	// The Game-SDK globals as the loader found them on the running build (see
	// PluginSdkGlobals). Null when the loader has none to give: it did not
	// resolve them, or (on a dedicated server) its map has no rows for the
	// running server build. Valid for the life of the process.
	const PluginSdkGlobals* (*GetSdkGlobals)();

	// True when the caller is on the game thread, where UObjects may be
	// touched. False on every thread until the game's first tick, the game
	// thread included, so a PluginInit at startup reads false; one run by a
	// RELOAD runs on the game thread after that tick and reads true. Read
	// false as "post it with PostToGameThread", never as "this is a worker
	// thread".
	bool (*IsGameThread)();

	// --- v73 ---

	// Marks the calling plugin busy: while reason is set, the loader refuses
	// to unload or reload it, before anything is shut down, and shows
	// "Unload blocked: <reason>" in the plugin list and on the console. Pass
	// null or "" to clear it. The reason is short plain text (cut at 80
	// characters). Safe to call from any thread, and the loader never calls
	// back to ask: it only reads the reason. self is the IPluginSelf given to
	// PluginInit. A plugin that unloads or reloads starts with no reason.
	// Raise PLUGIN_NEEDS_INTERFACE to 73 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 73
	void (*SetBusyReason)(const IPluginSelf* self, const char* reason);   // since v73
#endif
};

static_assert(offsetof(IPluginEngineEvents, RegisterOnInit)                       ==   0, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, UnregisterOnInit)                     ==   8, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, RegisterOnShutdown)                   ==  16, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, UnregisterOnShutdown)                 ==  24, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, RegisterOnTick)                       ==  32, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, UnregisterOnTick)                     ==  40, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetStaticLoadObjectAddress)           ==  48, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, PostToGameThread)                     ==  56, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetStaticFindObjectByPathAddress)     ==  64, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetStaticFindObjectByNameAddress)     ==  72, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetStaticFindObjectSafeByPathAddress) ==  80, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetStaticFindObjectSafeByNameAddress) ==  88, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetStaticFindObjectFastAddress)       ==  96, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetFindPackageAddress)                == 104, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetPackageFullyLoadAddress)           == 112, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetLoadPackageAddress)                == 120, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetAssetDataFastGetAssetAddress)      == 128, "v70 layout");
static_assert(offsetof(IPluginEngineEvents, GetSdkGlobals)                        == 136, "v72 starts where v71 ended");
static_assert(offsetof(IPluginEngineEvents, IsGameThread)                         == 144, "v72 layout");
#if PLUGIN_NEEDS_INTERFACE >= 73
static_assert(offsetof(IPluginEngineEvents, SetBusyReason)                        == 152, "v73 starts where v72 ended");
#endif

struct IPluginWorldEvents
{
	void (*RegisterOnWorldBeginPlay)(PluginWorldBeginPlayCallback);
	void (*UnregisterOnWorldBeginPlay)(PluginWorldBeginPlayCallback);
	void (*RegisterOnAnyWorldBeginPlay)(PluginAnyWorldBeginPlayCallback);
	void (*UnregisterOnAnyWorldBeginPlay)(PluginAnyWorldBeginPlayCallback);
	void (*RegisterOnSaveLoaded)(PluginSaveLoadedCallback);
	void (*UnregisterOnSaveLoaded)(PluginSaveLoadedCallback);
	void (*RegisterOnExperienceLoadComplete)(PluginExperienceLoadCompleteCallback);
	void (*UnregisterOnExperienceLoadComplete)(PluginExperienceLoadCompleteCallback);
	void (*RegisterOnBeforeWorldEndPlay)(PluginWorldEndPlayCallback);   // v20
	void (*UnregisterOnBeforeWorldEndPlay)(PluginWorldEndPlayCallback); // v20
	void (*RegisterOnAfterWorldEndPlay)(PluginWorldEndPlayCallback);    // v20
	void (*UnregisterOnAfterWorldEndPlay)(PluginWorldEndPlayCallback);  // v20
};

struct IPluginPlayerEvents
{
	void (*RegisterOnPlayerJoined)(PluginPlayerJoinedCallback);
	void (*UnregisterOnPlayerJoined)(PluginPlayerJoinedCallback);
	void (*RegisterOnPlayerLeft)(PluginPlayerLeftCallback);
	void (*UnregisterOnPlayerLeft)(PluginPlayerLeftCallback);
};

struct IPluginActorEvents
{
	void (*RegisterOnActorBeginPlay)(PluginActorBeginPlayCallback);
	void (*UnregisterOnActorBeginPlay)(PluginActorBeginPlayCallback);
};

// v44 -- crafting building events.
struct IPluginCraftingEvents
{
	// Fired by ACrCrafter::OnItemCraftingComplete whenever any crafting building
	// (Crafter, Forge, Refinery, Factory, Assembler, Exporter, FoodProcessor,
	// ItemPrinter, etc.) finishes crafting an item.
	void (*RegisterOnCraftingFinished)(PluginCraftingFinishedCallback);
	void (*UnregisterOnCraftingFinished)(PluginCraftingFinishedCallback);
};

struct IPluginSpawnerHooks
{
	void (*RegisterOnBeforeActivate)(PluginBeforeActivateSpawnerCallback callback);
	void (*UnregisterOnBeforeActivate)(PluginBeforeActivateSpawnerCallback callback);
	void (*RegisterOnAfterActivate)(PluginAfterActivateSpawnerCallback callback);
	void (*UnregisterOnAfterActivate)(PluginAfterActivateSpawnerCallback callback);
	void (*RegisterOnBeforeDeactivate)(PluginBeforeDeactivateSpawnerCallback callback);
	void (*UnregisterOnBeforeDeactivate)(PluginBeforeDeactivateSpawnerCallback callback);
	void (*RegisterOnAfterDeactivate)(PluginAfterDeactivateSpawnerCallback callback);
	void (*UnregisterOnAfterDeactivate)(PluginAfterDeactivateSpawnerCallback callback);
	void (*RegisterOnBeforeDoSpawning)(PluginBeforeDoSpawningCallback callback);
	void (*UnregisterOnBeforeDoSpawning)(PluginBeforeDoSpawningCallback callback);
	void (*RegisterOnAfterDoSpawning)(PluginAfterDoSpawningCallback callback);
	void (*UnregisterOnAfterDoSpawning)(PluginAfterDoSpawningCallback callback);
};

// ---------------------------------------------------------------------------
// Input (v15, client only)
// ---------------------------------------------------------------------------
enum class EModKey : uint32_t
{
	F1 = 0, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
	A, B, C, D, E, F, G, H, I, J, K, L, M,
	N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
	Zero, One, Two, Three, Four, Five, Six, Seven, Eight, Nine,
	Escape, Tab, CapsLock, SpaceBar, Enter, BackSpace, Delete, Insert,
	LeftShift, RightShift, LeftControl, RightControl, LeftAlt, RightAlt,
	Up, Down, Left, Right, Home, End, PageUp, PageDown,
	Tilde, Hyphen, Equals, LeftBracket, RightBracket, Backslash,
	Semicolon, Apostrophe, Comma, Period, Slash,
	NumPadZero, NumPadOne, NumPadTwo, NumPadThree, NumPadFour,
	NumPadFive, NumPadSix, NumPadSeven, NumPadEight, NumPadNine,
	Add, Subtract, Multiply, Divide, Decimal,
	LeftMouseButton, RightMouseButton, MiddleMouseButton,
	ThumbMouseButton, ThumbMouseButton2,
	Unknown
};

enum class EModKeyEvent : uint32_t { Pressed = 0, Released = 1 };

// Modifier bitmask used with combo keybinds (v28).
// Each flag covers both Left and Right variants of that modifier key.
enum EModKeyModifiers : uint32_t
{
	EModKeyMod_None  = 0,
	EModKeyMod_Ctrl  = 1 << 0,
	EModKeyMod_Shift = 1 << 1,
	EModKeyMod_Alt   = 1 << 2,
};

typedef void (*PluginKeybindCallback)(EModKey key, EModKeyEvent event);

// Combo callback — receives the base key, the modifier bitmask held at the
// moment of the transition, and the event type (v28).
typedef void (*PluginKeybindComboCallback)(EModKey key, EModKeyModifiers mods, EModKeyEvent event);

// Mouse wheel (v70). Sided modifier bits, unlike EModKeyModifiers: a wheel
// handler is exactly the code that wants to tell LeftCtrl from RightCtrl.
// The un-sided masks are convenience ORs for "either side".
enum PluginWheelModifiers : uint32_t
{
	PluginWheelMod_None       = 0,
	PluginWheelMod_LeftCtrl   = 1 << 0,
	PluginWheelMod_RightCtrl  = 1 << 1,
	PluginWheelMod_LeftShift  = 1 << 2,
	PluginWheelMod_RightShift = 1 << 3,
	PluginWheelMod_LeftAlt    = 1 << 4,
	PluginWheelMod_RightAlt   = 1 << 5,
	PluginWheelMod_LeftWin    = 1 << 6,
	PluginWheelMod_RightWin   = 1 << 7,

	PluginWheelMod_Ctrl  = PluginWheelMod_LeftCtrl  | PluginWheelMod_RightCtrl,
	PluginWheelMod_Shift = PluginWheelMod_LeftShift | PluginWheelMod_RightShift,
	PluginWheelMod_Alt   = PluginWheelMod_LeftAlt   | PluginWheelMod_RightAlt,
	PluginWheelMod_Win   = PluginWheelMod_LeftWin   | PluginWheelMod_RightWin,
};

// One wheel message. Exactly one of the two axes is non-zero per event:
// Windows delivers vertical (WM_MOUSEWHEEL) and horizontal (WM_MOUSEHWHEEL)
// as separate messages.
struct PluginMouseWheelEvent
{
	// sizeof(PluginMouseWheelEvent) as the loader built it. Fields may be
	// appended in later versions; check size before reading one newer than
	// the header you built against.
	uint32_t size;

	// Signed raw delta straight from the message. A notched wheel gives
	// multiples of 120 (WHEEL_DELTA); precision touchpads and free-spinning
	// wheels give smaller values, so accumulate rather than assuming 120.
	// Vertical: positive = wheel rotated forward, away from the user.
	// Horizontal: positive = tilted / scrolled right.
	int32_t  rawDelta;
	int32_t  rawDeltaH;

	// The same values divided by 120, so one notch = 1.0 -- the unit ImGui uses.
	float    delta;
	float    deltaH;

	// PluginWheelMod_* bits held when the message was generated.
	uint32_t modifiers;

	// Cursor position in screen coordinates, from the message itself.
	int32_t  screenX;
	int32_t  screenY;

	// True when a modloader/plugin window has exclusive input capture (the
	// UI cursor is up). The game is not receiving the wheel in that state
	// anyway, so the callback's return value is ignored and ImGui scrolls
	// as normal; the event is delivered so a handler can track state.
	bool     uiCapturing;
};

// Return true to consume the event: the game does not receive it, and
// handlers registered after this one are not called. Return false to pass.
// Called on the thread that pumps the game window's messages (the game thread).
typedef bool (*PluginMouseWheelCallback)(const PluginMouseWheelEvent* event, void* userData);

struct IPluginInputEvents
{
	// v15 — register by enum; fires on key transition regardless of modifier state.
	void (*RegisterKeybind)(EModKey key, EModKeyEvent event, PluginKeybindCallback callback);
	void (*UnregisterKeybind)(EModKey key, EModKeyEvent event, PluginKeybindCallback callback);

	// v15/v30 — register by name string.  Accepts plain key names ("F5") and
	// combo strings ("Ctrl+C", "Shift+F5", "Ctrl+Shift+Delete").  Modifier tokens
	// are case-insensitive.  The callback receives the base key and event; the
	// modifiers are implicit in the name you registered.
	// The modloader tracks these registrations and automatically re-registers
	// the keybind when the user rebinds it in the plugin config UI.
	void (*RegisterKeybindByName)(const char* combo, EModKeyEvent event, PluginKeybindCallback callback);
	void (*UnregisterKeybindByName)(const char* combo, EModKeyEvent event, PluginKeybindCallback callback);

	// v28 — advanced: register by enum + explicit modifier mask.  Fires only when
	// the key transitions with exactly those modifiers held.  The callback receives
	// the modifier mask at fire time.  Use this only when you need the mods passed
	// back; most plugins should use RegisterKeybindByName instead.
	void (*RegisterKeybindCombo)(EModKey key, EModKeyModifiers mods, EModKeyEvent event, PluginKeybindComboCallback callback);
	void (*UnregisterKeybindCombo)(EModKey key, EModKeyModifiers mods, EModKeyEvent event, PluginKeybindComboCallback callback);

	// v70 -- mouse wheel, delivered during normal gameplay (not only while a
	// modloader window has capture), with the option to consume it so the game
	// never sees it. Handlers run in registration order; the first to return
	// true stops the chain. (callback, userData) is the registration's
	// identity: registering the same pair twice is ignored, and Unregister
	// takes the same pair. A plugin's registrations are dropped automatically
	// when it is unloaded or reloaded, but unregister in PluginShutdown anyway.
	void (*RegisterMouseWheel)(PluginMouseWheelCallback callback, void* userData);
	void (*UnregisterMouseWheel)(PluginMouseWheelCallback callback, void* userData);

	// --- v72 ---
	// True while `keyName` is held: one key, optionally with Ctrl, Shift and
	// Alt, read as RegisterKeybindByName reads it ("F5", "Shift+K"). Like it,
	// a token the keybind table does not know is skipped and a later key
	// replaces an earlier one, so "Ctlr+K" reads as K; false when no known
	// key is left. Modifiers follow its callbacks' rule: a name with any needs
	// exactly those held ("Shift+K" is false while Ctrl is down as well), a
	// name without any ignores them. So do text fields: a key pressed while
	// one has focus (chat, a save name, an overlay input box) reads as not
	// held until it is released, and a key already held when the field took
	// focus stays held. Escape, mouse buttons and the keys the loader's own
	// windows exempt are never held back, and with [Input]
	// SuppressKeybindsWhileTyping=0 nothing is. The loader sees such a press
	// once a call has named the key, or a plugin has bound it; apart from
	// that, other plugins' binds do not change the answer. Mouse buttons are
	// the logical ones, as the callbacks see them. False while the game
	// window does not have focus, and while there is no game window to
	// check: before the overlay's first frame, or all session with the
	// overlay off. Any thread; allocates nothing.
	bool (*IsKeyHeld)(const char* keyName);
};

static_assert(offsetof(IPluginInputEvents, UnregisterMouseWheel) == 56, "v70 layout");
static_assert(offsetof(IPluginInputEvents, IsKeyHeld)            == 64, "v72 starts where v71 ended");

// Opaque handle for a texture registered through IPluginImGuiTextures (v37).
// Forward-declared here (fully defined again, identically, near
// IPluginImGuiTextures below) so IModLoaderImGui's draw-list Image* functions
// can take one without reordering the whole header.
typedef void* PluginTextureHandle;

// Opaque handle for an ImDrawList*, returned by GetWindowDrawList /
// GetBackgroundDrawList / GetForegroundDrawList (v48). Only valid for the
// duration of the current frame's render callback -- do not cache across
// frames.
typedef void* PluginDrawList;

// Native-compatible ImDrawVert data for bulk textured triangle submissions.
// Coordinates are screen-space position followed by texture UV; color uses
// ImGui's packed 0xAABBGGRR ImU32 convention. The loader consumes this data
// synchronously and does not retain the caller's buffer.
struct PluginDrawVertex
{
	float pos_x;
	float pos_y;
	float uv_x;
	float uv_y;
	uint32_t col;
};
static_assert(sizeof(PluginDrawVertex) == 20, "PluginDrawVertex ABI layout");
static_assert(offsetof(PluginDrawVertex, uv_x) == 8, "PluginDrawVertex UV offset");
static_assert(offsetof(PluginDrawVertex, col) == 16, "PluginDrawVertex color offset");

// Batch-local index type used by the current 16-bit ImDrawIdx configuration.
typedef uint16_t PluginDrawIndex;
static_assert(sizeof(PluginDrawIndex) == 2, "PluginDrawIndex ABI width");

// Result of a detectable bulk textured-triangle submission outcome. ImGui
// assertions and allocation failures are outside this recoverable contract.
enum PluginDrawResult : int
{
	PluginDrawResult_Ok                  =  0,
	// Null data, empty batch, index_count not a multiple of three, or an index
	// outside vertex_count.
	PluginDrawResult_InvalidArgument     = -1,
	PluginDrawResult_InvalidDrawList     = -2, // null handle or draw list without its required command state
	PluginDrawResult_InvalidTexture      = -3, // invalid, retired, or not-yet-ready texture handle
	PluginDrawResult_NativeLimitExceeded = -4, // native count, buffer-size, or 16-bit vertex range would overflow
};

// Flags for the rounding-corner parameters below. Mirrors ImDrawFlags.
#define PluginDrawFlags_None                     0
#define PluginDrawFlags_Closed                    (1 << 0)
#define PluginDrawFlags_RoundCornersTopLeft        (1 << 4)
#define PluginDrawFlags_RoundCornersTopRight        (1 << 5)
#define PluginDrawFlags_RoundCornersBottomLeft      (1 << 6)
#define PluginDrawFlags_RoundCornersBottomRight     (1 << 7)
#define PluginDrawFlags_RoundCornersNone           (1 << 8)
#define PluginDrawFlags_RoundCornersTop            (PluginDrawFlags_RoundCornersTopLeft | PluginDrawFlags_RoundCornersTopRight)
#define PluginDrawFlags_RoundCornersBottom         (PluginDrawFlags_RoundCornersBottomLeft | PluginDrawFlags_RoundCornersBottomRight)
#define PluginDrawFlags_RoundCornersLeft           (PluginDrawFlags_RoundCornersBottomLeft | PluginDrawFlags_RoundCornersTopLeft)
#define PluginDrawFlags_RoundCornersRight          (PluginDrawFlags_RoundCornersBottomRight | PluginDrawFlags_RoundCornersTopRight)
#define PluginDrawFlags_RoundCornersAll            (PluginDrawFlags_RoundCornersTopLeft | PluginDrawFlags_RoundCornersTopRight | PluginDrawFlags_RoundCornersBottomLeft | PluginDrawFlags_RoundCornersBottomRight)

// ---------------------------------------------------------------------------
// UI (v15–v16, client only; extended v24)
// ---------------------------------------------------------------------------
struct IModLoaderImGui
{
	void (*Text)(const char* text);
	void (*TextColored)(float r, float g, float b, float a, const char* text);
	void (*TextDisabled)(const char* text);
	void (*TextWrapped)(const char* text);
	void (*LabelText)(const char* label, const char* text);
	void (*SeparatorText)(const char* label);
	bool (*InputText)(const char* label, char* buf, size_t buf_size);
	bool (*InputInt)(const char* label, int* v, int step, int step_fast);
	bool (*InputFloat)(const char* label, float* v, float step, float step_fast, const char* format);
	bool (*Checkbox)(const char* label, bool* v);
	bool (*SliderFloat)(const char* label, float* v, float v_min, float v_max, const char* format);
	bool (*SliderInt)(const char* label, int* v, int v_min, int v_max, const char* format);
	bool (*Button)(const char* label);
	bool (*SmallButton)(const char* label);
	void (*SameLine)(float offset_from_start_x, float spacing);
	void (*NewLine)();
	void (*Separator)();
	void (*Spacing)();
	void (*Indent)(float indent_w);
	void (*Unindent)(float indent_w);
	void (*PushIDStr)(const char* str_id);
	void (*PushIDInt)(int int_id);
	void (*PopID)();
	bool (*BeginCombo)(const char* label, const char* preview_value);
	bool (*Selectable)(const char* label, bool selected);
	void (*EndCombo)();
	bool (*CollapsingHeader)(const char* label);
	bool (*TreeNodeStr)(const char* label);
	void (*TreePop)();
	bool (*ColorEdit3)(const char* label, float col[3]);
	bool (*ColorEdit4)(const char* label, float col[4]);
	void (*SetTooltip)(const char* text);
	bool (*IsItemHovered)();
	void (*SetNextItemWidth)(float item_width);

	// Font / text metrics
	float (*GetFontSize)();
	float (*GetTextLineHeight)();
	float (*GetTextLineHeightWithSpacing)();
	float (*GetFrameHeight)();
	float (*GetFrameHeightWithSpacing)();
	void  (*CalcTextSize)(const char* text, float* out_x, float* out_y, bool hide_text_after_double_hash, float wrap_width);

	// Per-window font scale (call inside your render callback)
	void  (*SetWindowFontScale)(float scale);

	// Content / display size queries
	void  (*GetContentRegionAvail)(float* out_x, float* out_y);
	void  (*GetDisplaySize)(float* out_x, float* out_y);

	// v35: Child windows
	bool (*BeginChild)(const char* id, float size_x, float size_y, bool border);
	void (*EndChild)();

	// v35: Style color / var stack
	void (*PushStyleColor)(int idx, float r, float g, float b, float a);
	void (*PopStyleColor)(int count);
	void (*PushStyleVarFloat)(int idx, float val);
	void (*PushStyleVarVec2)(int idx, float x, float y);
	void (*PopStyleVar)(int count);

	// v35: Item width / cursor control
	void  (*PushItemWidth)(float item_width);
	void  (*PopItemWidth)();
	void  (*SetCursorPosX)(float x);
	float (*GetCursorPosX)();

	// v35: Table layout
	bool (*BeginTable)(const char* id, int columns, int flags);
	void (*TableNextColumn)();
	void (*EndTable)();

	// v35: Misc queries
	bool  (*IsItemClicked)(int mouse_button);
	float (*GetWindowWidth)();
	float (*GetWindowHeight)();
	void  (*Dummy)(float size_x, float size_y);

	// -------------------------------------------------------------------------
	// v36: Window queries
	// -------------------------------------------------------------------------
	bool  (*IsWindowAppearing)();
	bool  (*IsWindowCollapsed)();
	bool  (*IsWindowFocused)(int flags);
	bool  (*IsWindowHovered)(int flags);
	void  (*GetWindowPos)(float* out_x, float* out_y);
	void  (*GetWindowSize)(float* out_x, float* out_y);
	void  (*SetNextWindowBgAlpha)(float alpha);

	// v36: Scroll
	float (*GetScrollX)();
	float (*GetScrollY)();
	void  (*SetScrollX)(float scroll_x);
	void  (*SetScrollY)(float scroll_y);
	float (*GetScrollMaxX)();
	float (*GetScrollMaxY)();
	void  (*SetScrollHereX)(float center_x_ratio);
	void  (*SetScrollHereY)(float center_y_ratio);

	// v36: Grouping / alignment
	void  (*BeginGroup)();
	void  (*EndGroup)();
	void  (*AlignTextToFramePadding)();

	// v36: Extended cursor control
	float (*GetCursorPosY)();
	void  (*SetCursorPosY)(float y);
	void  (*SetCursorPos)(float x, float y);
	void  (*GetCursorScreenPos)(float* out_x, float* out_y);
	void  (*SetCursorScreenPos)(float x, float y);
	void  (*GetCursorStartPos)(float* out_x, float* out_y);
	float (*CalcItemWidth)();
	void  (*PushTextWrapPos)(float wrap_local_pos_x);
	void  (*PopTextWrapPos)();

	// v36: Style extras (PushStyleVarX/Y from ImGui 1.87+)
	void  (*PushStyleVarX)(int idx, float val_x);
	void  (*PushStyleVarY)(int idx, float val_y);
	void  (*PushItemFlag)(int option, bool enabled);
	void  (*PopItemFlag)();

	// v36: Text helpers
	void  (*BulletText)(const char* text);
	void  (*Bullet)();

	// v36: Buttons / widgets
	bool  (*ButtonSized)(const char* label, float w, float h);
	bool  (*InvisibleButton)(const char* str_id, float w, float h);
	bool  (*ArrowButton)(const char* str_id, int dir);
	bool  (*RadioButton)(const char* label, bool active);
	bool  (*RadioButtonInt)(const char* label, int* v, int v_button);
	void  (*ProgressBar)(float fraction, float w, float h, const char* overlay);
	bool  (*CheckboxFlagsInt)(const char* label, int* flags, int flags_value);
	bool  (*SelectableFull)(const char* label, bool selected, int flags, float w, float h);
	bool  (*TextLink)(const char* label);

	// v36: Input extras
	bool  (*InputTextMultiline)(const char* label, char* buf, size_t buf_size, float w, float h);
	bool  (*InputTextWithHint)(const char* label, const char* hint, char* buf, size_t buf_size);
	bool  (*InputFloat2)(const char* label, float v[2]);
	bool  (*InputFloat3)(const char* label, float v[3]);
	bool  (*InputFloat4)(const char* label, float v[4]);
	bool  (*InputInt2)(const char* label, int v[2]);
	bool  (*InputInt3)(const char* label, int v[3]);
	bool  (*InputInt4)(const char* label, int v[4]);

	// v36: Drag widgets
	bool  (*DragFloat)(const char* label, float* v, float v_speed, float v_min, float v_max, const char* format);
	bool  (*DragFloat2)(const char* label, float v[2], float v_speed, float v_min, float v_max, const char* format);
	bool  (*DragFloat3)(const char* label, float v[3], float v_speed, float v_min, float v_max, const char* format);
	bool  (*DragFloat4)(const char* label, float v[4], float v_speed, float v_min, float v_max, const char* format);
	bool  (*DragInt)(const char* label, int* v, float v_speed, int v_min, int v_max, const char* format);
	bool  (*DragInt2)(const char* label, int v[2], float v_speed, int v_min, int v_max, const char* format);
	bool  (*DragInt3)(const char* label, int v[3], float v_speed, int v_min, int v_max, const char* format);
	bool  (*DragInt4)(const char* label, int v[4], float v_speed, int v_min, int v_max, const char* format);
	bool  (*DragFloatRange2)(const char* label, float* v_min, float* v_max, float speed, float mn, float mx, const char* format);
	bool  (*DragIntRange2)(const char* label, int* v_min, int* v_max, float speed, int mn, int mx, const char* format);

	// v36: Vertical sliders + angle slider
	bool  (*VSliderFloat)(const char* label, float w, float h, float* v, float v_min, float v_max, const char* format);
	bool  (*VSliderInt)(const char* label, float w, float h, int* v, int v_min, int v_max, const char* format);
	bool  (*SliderAngle)(const char* label, float* v_rad, float deg_min, float deg_max);

	// v36: Color pickers / button
	bool  (*ColorPicker3)(const char* label, float col[3]);
	bool  (*ColorPicker4)(const char* label, float col[4]);
	bool  (*ColorButton)(const char* desc_id, float r, float g, float b, float a, float w, float h);

	// v36: Plot
	void  (*PlotLines)(const char* label, const float* values, int values_count, int values_offset, const char* overlay, float scale_min, float scale_max, float graph_w, float graph_h);
	void  (*PlotHistogram)(const char* label, const float* values, int values_count, int values_offset, const char* overlay, float scale_min, float scale_max, float graph_w, float graph_h);

	// v36: Tree extras
	bool  (*TreeNodeExStr)(const char* label, int flags);
	void  (*TreePushStr)(const char* str_id);
	float (*GetTreeNodeToLabelSpacing)();
	void  (*SetNextItemOpen)(bool is_open, int cond);

	// v36: Listbox
	bool  (*BeginListBox)(const char* label, float w, float h);
	void  (*EndListBox)();

	// v36: Tab bar
	bool  (*BeginTabBar)(const char* str_id, int flags);
	void  (*EndTabBar)();
	bool  (*BeginTabItem)(const char* label, bool* p_open, int flags);
	void  (*EndTabItem)();
	bool  (*TabItemButton)(const char* label, int flags);

	// v36: Menu bar / menus / menu items
	bool  (*BeginMenuBar)();
	void  (*EndMenuBar)();
	bool  (*BeginMenu)(const char* label, bool enabled);
	void  (*EndMenu)();
	bool  (*MenuItem)(const char* label, const char* shortcut, bool selected, bool enabled);

	// v36: Popups
	bool  (*BeginPopup)(const char* str_id, int flags);
	bool  (*BeginPopupModal)(const char* name, bool* p_open, int flags);
	void  (*EndPopup)();
	void  (*OpenPopup)(const char* str_id, int popup_flags);
	void  (*CloseCurrentPopup)();
	bool  (*BeginPopupContextItem)(const char* str_id, int popup_flags);
	bool  (*BeginPopupContextWindow)(const char* str_id, int popup_flags);
	bool  (*IsPopupOpen)(const char* str_id, int flags);

	// v36: Tooltips
	bool  (*BeginTooltip)();
	void  (*EndTooltip)();
	bool  (*BeginItemTooltip)();
	void  (*SetItemTooltip)(const char* text);

	// v36: Table extras
	void  (*TableNextRow)(int row_flags, float min_row_height);
	bool  (*TableSetColumnIndex)(int column_n);
	void  (*TableSetupColumn)(const char* label, int flags, float init_width);
	void  (*TableSetupScrollFreeze)(int cols, int rows);
	void  (*TableHeadersRow)();
	void  (*TableHeader)(const char* label);
	int   (*TableGetColumnCount)();
	int   (*TableGetColumnIndex)();
	int   (*TableGetRowIndex)();
	const char* (*TableGetColumnName)(int column_n);
	void  (*TableSetBgColor)(int target, unsigned int color, int column_n);

	// v36: Item state predicates
	bool  (*IsItemActive)();
	bool  (*IsItemFocused)();
	bool  (*IsItemVisible)();
	bool  (*IsItemEdited)();
	bool  (*IsItemActivated)();
	bool  (*IsItemDeactivated)();
	bool  (*IsItemDeactivatedAfterEdit)();
	bool  (*IsItemToggledOpen)();
	bool  (*IsAnyItemHovered)();
	bool  (*IsAnyItemActive)();
	bool  (*IsAnyItemFocused)();
	void  (*GetItemRectMin)(float* out_x, float* out_y);
	void  (*GetItemRectMax)(float* out_x, float* out_y);
	void  (*GetItemRectSize)(float* out_x, float* out_y);
	void  (*SetItemDefaultFocus)();
	void  (*SetKeyboardFocusHere)(int offset);
	void  (*SetNextItemAllowOverlap)();

	// v36: Disabled regions
	void  (*BeginDisabled)(bool disabled);
	void  (*EndDisabled)();

	// v36: Clip rect
	void  (*PushClipRect)(float min_x, float min_y, float max_x, float max_y, bool intersect_current);
	void  (*PopClipRect)();

	// v36: Mouse queries
	bool  (*IsMouseDown)(int button);
	bool  (*IsMouseClicked)(int button, bool repeat);
	bool  (*IsMouseReleased)(int button);
	bool  (*IsMouseDoubleClicked)(int button);
	void  (*GetMousePos)(float* out_x, float* out_y);
	bool  (*IsMouseDragging)(int button, float lock_threshold);
	void  (*GetMouseDragDelta)(int button, float lock_threshold, float* out_x, float* out_y);
	void  (*ResetMouseDragDelta)(int button);
	void  (*SetMouseCursor)(int cursor_type);
	bool  (*IsMouseHoveringRect)(float min_x, float min_y, float max_x, float max_y, bool clip);

	// v36: Color utilities
	unsigned int (*GetColorU32FromCol)(int idx, float alpha_mul);
	unsigned int (*GetColorU32FromVec4)(float r, float g, float b, float a);
	void         (*GetStyleColorVec4)(int idx, float* out_r, float* out_g, float* out_b, float* out_a);
	void         (*ColorConvertRGBtoHSV)(float r, float g, float b, float* out_h, float* out_s, float* out_v);
	void         (*ColorConvertHSVtoRGB)(float h, float s, float v, float* out_r, float* out_g, float* out_b);

	// v36: Misc
	double        (*GetTime)();
	int           (*GetFrameCount)();
	bool          (*IsRectVisible)(float w, float h);
	const char*   (*GetClipboardText)();
	void          (*SetClipboardText)(const char* text);
	const char*   (*GetStyleColorName)(int idx);

	// -------------------------------------------------------------------------
	// v48: Direct drawing (ImDrawList)
	// -------------------------------------------------------------------------
	// Acquire a draw list. Only valid for the current frame's render callback --
	// do not cache the returned handle across frames.
	PluginDrawList (*GetWindowDrawList)();
	PluginDrawList (*GetBackgroundDrawList)();
	PluginDrawList (*GetForegroundDrawList)();

	// Shape primitives. Colors are packed 0xAABBGGRR ImU32 (see
	// GetColorU32FromVec4 / GetColorU32FromCol above).
	void (*DL_AddLine)(PluginDrawList dl, float x1, float y1, float x2, float y2, unsigned int col, float thickness);
	void (*DL_AddRect)(PluginDrawList dl, float min_x, float min_y, float max_x, float max_y, unsigned int col, float rounding, int flags, float thickness);
	void (*DL_AddRectFilled)(PluginDrawList dl, float min_x, float min_y, float max_x, float max_y, unsigned int col, float rounding, int flags);
	void (*DL_AddRectFilledMultiColor)(PluginDrawList dl, float min_x, float min_y, float max_x, float max_y, unsigned int col_upr_left, unsigned int col_upr_right, unsigned int col_bot_right, unsigned int col_bot_left);
	void (*DL_AddQuad)(PluginDrawList dl, float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, unsigned int col, float thickness);
	void (*DL_AddQuadFilled)(PluginDrawList dl, float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, unsigned int col);
	void (*DL_AddTriangle)(PluginDrawList dl, float x1, float y1, float x2, float y2, float x3, float y3, unsigned int col, float thickness);
	void (*DL_AddTriangleFilled)(PluginDrawList dl, float x1, float y1, float x2, float y2, float x3, float y3, unsigned int col);
	void (*DL_AddCircle)(PluginDrawList dl, float center_x, float center_y, float radius, unsigned int col, int num_segments, float thickness);
	void (*DL_AddCircleFilled)(PluginDrawList dl, float center_x, float center_y, float radius, unsigned int col, int num_segments);
	void (*DL_AddNgon)(PluginDrawList dl, float center_x, float center_y, float radius, unsigned int col, int num_segments, float thickness);
	void (*DL_AddNgonFilled)(PluginDrawList dl, float center_x, float center_y, float radius, unsigned int col, int num_segments);
	void (*DL_AddEllipse)(PluginDrawList dl, float center_x, float center_y, float radius_x, float radius_y, unsigned int col, float rot, int num_segments, float thickness);
	void (*DL_AddEllipseFilled)(PluginDrawList dl, float center_x, float center_y, float radius_x, float radius_y, unsigned int col, float rot, int num_segments);

	// Text drawn directly onto the draw list (bypasses layout/cursor).
	void (*DL_AddText)(PluginDrawList dl, float x, float y, unsigned int col, const char* text);
	void (*DL_AddTextSized)(PluginDrawList dl, float font_size, float x, float y, unsigned int col, const char* text);

	// points_xy is a flat array of (x,y) pairs, length == point_count * 2.
	void (*DL_AddPolyline)(PluginDrawList dl, const float* points_xy, int point_count, unsigned int col, int flags, float thickness);
	void (*DL_AddConvexPolyFilled)(PluginDrawList dl, const float* points_xy, int point_count, unsigned int col);
	void (*DL_AddBezierCubic)(PluginDrawList dl, float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, unsigned int col, float thickness, int num_segments);
	void (*DL_AddBezierQuadratic)(PluginDrawList dl, float x1, float y1, float x2, float y2, float x3, float y3, unsigned int col, float thickness, int num_segments);

	// Images -- tex must be a handle obtained from IPluginImGuiTextures (hooks->ImGuiTextures).
	void (*DL_AddImage)(PluginDrawList dl, PluginTextureHandle tex, float min_x, float min_y, float max_x, float max_y, float uv_min_x, float uv_min_y, float uv_max_x, float uv_max_y, unsigned int col);
	void (*DL_AddImageQuad)(PluginDrawList dl, PluginTextureHandle tex, float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4, float u1, float v1, float u2, float v2, float u3, float v3, float u4, float v4, unsigned int col);
	void (*DL_AddImageRounded)(PluginDrawList dl, PluginTextureHandle tex, float min_x, float min_y, float max_x, float max_y, float uv_min_x, float uv_min_y, float uv_max_x, float uv_max_y, unsigned int col, float rounding, int flags);

	// Stateful path builder: accumulate points with PathLineTo/PathArcTo/etc,
	// then emit a primitive with PathStroke or PathFillConvex. PathClear resets
	// the accumulated point list without emitting anything.
	void (*DL_PathClear)(PluginDrawList dl);
	void (*DL_PathLineTo)(PluginDrawList dl, float x, float y);
	void (*DL_PathArcTo)(PluginDrawList dl, float center_x, float center_y, float radius, float a_min, float a_max, int num_segments);
	void (*DL_PathArcToFast)(PluginDrawList dl, float center_x, float center_y, float radius, int a_min_of_12, int a_max_of_12);
	void (*DL_PathEllipticalArcTo)(PluginDrawList dl, float center_x, float center_y, float radius_x, float radius_y, float rot, float a_min, float a_max, int num_segments);
	void (*DL_PathBezierCubicCurveTo)(PluginDrawList dl, float x2, float y2, float x3, float y3, float x4, float y4, int num_segments);
	void (*DL_PathBezierQuadraticCurveTo)(PluginDrawList dl, float x2, float y2, float x3, float y3, int num_segments);
	void (*DL_PathRect)(PluginDrawList dl, float min_x, float min_y, float max_x, float max_y, float rounding, int flags);
	void (*DL_PathFillConvex)(PluginDrawList dl, unsigned int col);
	void (*DL_PathStroke)(PluginDrawList dl, unsigned int col, int flags, float thickness);

	// Draw-list-local clip rect stack (separate from the window-level clip
	// stack managed by PushClipRect/PopClipRect above).
	void (*DL_PushClipRect)(PluginDrawList dl, float min_x, float min_y, float max_x, float max_y, bool intersect_current);
	void (*DL_PushClipRectFullScreen)(PluginDrawList dl);
	void (*DL_PopClipRect)(PluginDrawList dl);
	void (*DL_GetClipRectMin)(PluginDrawList dl, float* out_x, float* out_y);
	void (*DL_GetClipRectMax)(PluginDrawList dl, float* out_x, float* out_y);

	// -------------------------------------------------------------------------
	// v52: Mouse wheel
	// -------------------------------------------------------------------------
	// Per-frame wheel delta in ImGui units (one notch = 1.0), read straight off
	// ImGuiIO -- needed by anything that draws its own zoomable or scrollable
	// surface with the draw-list API. ImGui is only fed the mouse while a
	// window has exclusive input capture, so these read 0 during gameplay; use
	// IPluginInputEvents::RegisterMouseWheel (v70) for the wheel at any time.
	float (*GetMouseWheel)();
	float (*GetMouseWheelH)();

	// --- v71 ---
	// ImGui::IsKeyPressed for a Win32 virtual-key code (VK_UP, VK_RETURN,
	// 'A', ...); repeat also reports ImGui's key repeat while held. Use the
	// sided modifier codes (VK_LSHIFT, VK_RCONTROL, ...). VK_SHIFT,
	// VK_CONTROL, VK_MENU and the VK_OEM_* keys other than VK_OEM_COMMA and
	// VK_OEM_PERIOD always report false; VK_RETURN is the main Enter key only.
	// ImGui sees every key the game window receives, so this works where a
	// keybind does not: while one of your text fields has focus. Call it from
	// your render callback, gated on your window being focused, or it fires
	// for keys meant for the game.
	bool (*IsKeyPressed)(int vk, bool repeat);

	// --- v74 ---
	// Each of these applies to the next window opened after it (BeginPopupModal
	// or a panel's own Begin) and to that window only; call them right before
	// the call that opens it, from your render callback. ImGui centres a modal
	// on the screen by itself, so there is no call to place it.
	//
	// ImGui::SetNextWindowSize. condition is a PluginCond_* value: _Always
	// forces the size every frame, _FirstUseEver sizes it once and lets the
	// player resize it, _Appearing sizes it each time it opens. 0 reads as
	// _Always. It overrides PluginWindowFlags_AlwaysAutoResize on each axis it
	// sets; pass 0 for an axis to keep that axis auto-fitted, e.g.
	// SetNextWindowSize(540, 0, PluginCond_Always) is a fixed width with an
	// auto height.
	// Raise PLUGIN_NEEDS_INTERFACE to 74 to use this and the next member.
#if PLUGIN_NEEDS_INTERFACE >= 74
	void (*SetNextWindowSize)(float width, float height, int condition);   // since v74

	// ImGui::SetNextWindowSizeConstraints, plain minimum and maximum (no
	// callback). A minimum width keeps an auto-sized window from collapsing to
	// a narrow strip. Pass FLT_MAX for a limit you do not want.
	void (*SetNextWindowSizeConstraints)(float min_width, float min_height, float max_width, float max_height);   // since v74
#endif

	// Submit one textured indexed triangle batch to a draw list obtained from a
	// draw-list getter during the current render callback. Indices are
	// zero-based into vertices. Counts are element counts and index_count must be
	// a nonzero multiple of three; malformed triangle lists or out-of-range
	// indices return PluginDrawResult_InvalidArgument. Counts must fit ImGui's
	// signed native count and buffer-size limits. The draw list's vertex and
	// index buffers together may use at most 16 MiB, including existing data and
	// this batch. On the current 16-bit ImDrawIdx build, a batch may contain at
	// most 65,535 vertices; callers split larger work.
	// The texture must be a live, ready handle from IPluginImages::Get or
	// IPluginImGuiTextures. Call only from a render callback, never Tick. Both
	// arrays must be contiguous, independent of draw-list storage, and remain
	// readable for this synchronous call only. Success means geometry was
	// recorded; rejection leaves the draw list unchanged.
	// A non-null draw-list handle's provenance and lifetime cannot be validated
	// by the loader, so callers must use a current-frame getter result. This
	// appended slot is an interface-78 extension; a plugin may use it
	// only with a loader that implements this expanded table.
	// Raise PLUGIN_NEEDS_INTERFACE to 78 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 78
	PluginDrawResult (*DL_AddTexturedTriangles)(PluginDrawList dl, PluginTextureHandle tex,
		const PluginDrawVertex* vertices, uint32_t vertex_count,
		const PluginDrawIndex* indices, uint32_t index_count);   // since v78
#endif
};

static_assert(offsetof(IModLoaderImGui, IsKeyPressed) == 2024, "v71 starts where v70 ended");
#if PLUGIN_NEEDS_INTERFACE >= 74
static_assert(offsetof(IModLoaderImGui, SetNextWindowSize) == 2032, "v74 starts where v73 ended");
static_assert(offsetof(IModLoaderImGui, SetNextWindowSizeConstraints) == 2040, "v74 appends in order");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 78
static_assert(offsetof(IModLoaderImGui, DL_AddTexturedTriangles) == 2048, "v78 bulk triangle API appends after v74");
#endif

typedef void (*PluginImGuiRenderCallback)(IModLoaderImGui* imgui);

// ---------------------------------------------------------------------------
// Texture API (v37, client only)
// ---------------------------------------------------------------------------

// Opaque handle returned by the texture load functions. NULL = invalid/failed.
typedef void* PluginTextureHandle;

// Interface for loading and rendering images without direct D3D12 access.
// Retrieved via hooks->ImGuiTextures (client only; nullptr on server/generic).
//
// THREADING RULES
// ---------------
// Load* functions copy to the GPU (LoadFromRGBA and LoadFromMemory block until
// it is done; LoadFromUTexture2D queues it) and MUST be called from a game-
// thread callback (OnExperienceLoadComplete, OnWorldBeginPlay, PluginInit, etc.)
// -- NOT from inside an ImGui render callback.  Calling them from the render
// thread blocks the GPU pipeline and will cause crashes with Streamline/DLSS.
//
// Typical usage pattern:
//   OnExperienceLoadComplete  ->  handle = LoadFromUTexture2D(tex, "MyTex")
//   ImGui render callback     ->  Image(handle, w, h)
//   PluginShutdown            ->  FreeTexture(handle)
//
// Image/ImageButton must be called from inside a plugin render callback while
// an ImGui frame is in progress.
//
// FreeTexture may be called from any thread at any time, including from a
// render callback that drew the same texture this frame (v70). It retires the
// texture: the handle is dead immediately (drawing it is a silent no-op), and
// the loader keeps the GPU resource and its descriptor slot alive until every
// frame that could have drawn it has finished on the GPU, then releases them.
// Before v70 FreeTexture destroyed the resource on the spot, which could crash
// the GPU if a frame already recorded with it had not been submitted yet.
//
// Up to GetCapacity() textures may be live at once. A retiring texture still
// occupies its slot for a frame or two, so GetFreeSlotCount does not count it.
// All Load* functions take a mandatory name parameter for log identification.
// They throw std::out_of_range if no slots are available.
// They return NULL (without throwing) only when D3D12 is not yet ready or
// when the specific resource cannot be loaded (bad file, null pointer, etc.).
// Call GetFreeSlotCount() before loading if you need to avoid the exception.
//
// Sharing/refcounting (v45): the name is also used as a sharing key
// (case-insensitive). If any Load* call is made with a name that matches an
// already-loaded, in-use texture, the existing GPU resource is reused and its
// refcount is incremented -- no new slot is consumed and no new GPU work is
// done. Every successful Load* call (whether it created a new texture or
// reused an existing one) must be paired with exactly one FreeTexture call;
// the underlying resource is only released once the refcount drops to zero.
// If multiple plugins use the same name, they must be referring to the same
// image -- the first registration's pixel data wins.
struct IPluginImGuiTextures
{
    // Load from a UTF-8 file path. Supports PNG, JPG, BMP, GIF, TIFF (via WIC).
    // Blocks the calling thread until the GPU upload completes.
    // Call from a game-thread callback, not from a render callback.
    // Returns NULL if D3D12 is not ready yet or if decoding fails.
    // Throws std::out_of_range if all slots are in use.
    PluginTextureHandle (*LoadFromFile)(const char* utf8_path, const char* name);

    // Load from encoded image bytes in memory (same formats as LoadFromFile).
    // data must remain valid only for the duration of this call.
    // Blocks the calling thread until the GPU upload completes.
    // Call from a game-thread callback, not from a render callback.
    // Throws std::out_of_range if all slots are in use.
    PluginTextureHandle (*LoadFromMemory)(const void* data, size_t size, const char* name);

    // Load from raw 32-bit RGBA pixels (4 bytes/pixel, top-left row-major).
    // data must remain valid only for the duration of this call.
    // Blocks the calling thread until the GPU upload completes.
    // Call from a game-thread callback, not from a render callback.
    // Throws std::out_of_range if all slots are in use.
    PluginTextureHandle (*LoadFromRGBA)(const unsigned char* rgba, int width, int height, const char* name);

    // Copy a UTexture2D into a modloader-owned GPU resource and return a handle.
    // The copy is queued on the GPU and the call returns without waiting for it;
    // the handle draws nothing (Image keeps its space) until the copy is done,
    // usually a frame or two later. Past 8 copies in one engine tick, or with 8
    // still on the GPU, a call first waits for the oldest one (up to 1 s); if
    // that wait runs out, it and every later call over those limits return NULL
    // until a copy finishes. A source whose memory is paging in is waited for
    // up to 250 ms; past that the call returns NULL, and so does every call
    // that would make a new copy until that source's memory is resident. If it
    // is still not resident after 10 s, no more engine textures are copied this
    // session. A name already loaded still returns its handle.
    // Call from a game-thread callback (OnExperienceLoadComplete etc.), NOT from
    // a render callback -- doing so will stall the render thread and crash with DLSS.
    // The copy is yours to keep; the engine may GC the source freely after this call.
    // Call FreeTexture when done -- handles persist until explicitly freed.
    // Returns NULL if D3D12 is not ready, the texture has no GPU resource yet or
    // is one the GPU writes, video memory is short or still paging in, the GPU
    // is behind on earlier copies, the version map has no rows for the texture
    // chain on this build, or the copy failed. NULL means not copied
    // (nothing to free): ask again on a later tick, and the call may succeed,
    // unless engine-texture copies have stopped for the session (the device was
    // lost, a source was not resident after 10 s, or the GPU could not report a
    // copy's end), which the log reports once. A build with no texture chain rows
    // does not change for the session, so do not keep retrying there.
    // Throws std::out_of_range if all slots are in use.
    PluginTextureHandle (*LoadFromUTexture2D)(SDK::UTexture2D* texture, const char* name);

    // Release the texture. Safe to call with NULL, from any thread, and while
    // the texture may still be in flight on the GPU (v70): the handle stops
    // drawing immediately, and the resource and slot are released once the
    // GPU has finished every frame that could reference them.
    // If the texture is shared (loaded by name more than once), this only
    // decrements its refcount -- the texture is retired once every owner has
    // called FreeTexture. Calling it again on a retired handle does nothing.
    void (*FreeTexture)(PluginTextureHandle handle);

    // Query the texture's natural dimensions. Either out pointer may be NULL.
    void (*GetSize)(PluginTextureHandle handle, int* out_width, int* out_height);

    // Render the texture at the current ImGui cursor position.
    // Pass width=0, height=0 to use the texture's natural size.
    void (*Image)(PluginTextureHandle handle, float width, float height);

    // Clickable image button. Returns true if clicked.
    // Pass width=0, height=0 to use the texture's natural size.
    bool (*ImageButton)(const char* str_id, PluginTextureHandle handle, float width, float height);

    // Returns the number of texture slots not currently in use. (v38)
    int (*GetFreeSlotCount)();

    // Returns the total texture slot capacity. (v38)
    int (*GetCapacity)();
};

// Flags for PluginWindowHints::extra_window_flags (v31).
// Values mirror ImGuiWindowFlags so plugins do not need imgui.h.
#define PluginWindowFlags_NoTitleBar        (1 << 0)
#define PluginWindowFlags_NoResize          (1 << 1)
#define PluginWindowFlags_NoMove            (1 << 2)
#define PluginWindowFlags_NoScrollbar       (1 << 3)
#define PluginWindowFlags_AlwaysAutoResize  (1 << 6)   // v74 name for the value a plugin always passed raw
#define PluginWindowFlags_NoBackground      (1 << 7)
#define PluginWindowFlags_NoSavedSettings   (1 << 8)
#define PluginWindowFlags_NoMouseInputs     (1 << 9)
// Condition values for SetNextWindowSize (v74), and for the
// size_cond / pos_cond of PluginWindowHints. Values mirror ImGuiCond. Pass one
// value, never a combination (ImGui treats it as a plain enum).
#define PluginCond_Always         (1 << 0)
#define PluginCond_Once           (1 << 1)
#define PluginCond_FirstUseEver   (1 << 2)
#define PluginCond_Appearing      (1 << 3)
// v71, loader-only (ImGui never sees it): the widget takes the mouse while
// the pause menu is open or a game screen shows the cursor, and no window has
// exclusive capture. Without it the window is click-through; child windows are not.
#define PluginWindowFlags_PauseMenuMouseInputs (1 << 30)
// v75, loader-only (ImGui never sees it): over the pause menu and the game's
// other cursor screens, with no window holding exclusive capture, the widget
// takes the mouse wherever no widget of the game's menu is under the cursor
// and is click-through where one is, so the menu's buttons keep their clicks.
// Without it (and without PauseMenuMouseInputs) the widget is click-through
// there; with PauseMenuMouseInputs it takes the mouse everywhere, and that wins.
// The loader reads the menu's hover once per tick, so a click right after the
// cursor moves onto a menu button can still land on the widget. Where it cannot
// tell (a screen that is not on the game's menu layer) the widget is click-through.
// Child windows inside the widget are ImGui windows of their own and always
// take the mouse.
#define PluginWindowFlags_MenuMouseWhereUncovered (1 << 29)

// Optional size/position hints for RegisterWidget windows.
// Set width/height to 0 for no size hint. Set pos_x/pos_y to -1 to skip positioning.
// size_cond / pos_cond: 0 = Always, 1 = FirstUseEver.
struct PluginWindowHints
{
	float width;
	float height;
	float pos_x;
	float pos_y;
	float pivot_x;
	float pivot_y;
	int   size_cond;
	int   pos_cond;
	int   extra_window_flags;  // v31: OR'd into ImGuiWindowFlags (except PauseMenuMouseInputs and MenuMouseWhereUncovered); 0 = default
};

struct PluginPanelDesc
{
	const char* buttonLabel;
	const char* windowTitle;
	PluginImGuiRenderCallback renderFn;

	// --- v75 ---
	// Optional. Called every frame the panel is open, with the cursor on the
	// title line right after the title text, inside the title bar the loader
	// draws. Draw small buttons there with imgui->SameLine(0, -1) between them
	// (SmallButton, Button, a glyph with SetItemTooltip). Ids are scoped to the
	// title bar, so a label may repeat one in renderFn. Runs also while the
	// panel is collapsed. Read only when the plugin declares interface 75 or
	// later; a plugin built before leaves it out and the loader never looks.
	// Raise PLUGIN_NEEDS_INTERFACE to 75 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 75
	PluginImGuiRenderCallback titleBarFn;
#endif
};

static_assert(offsetof(PluginPanelDesc, renderFn)   == 16, "v15 layout");
#if PLUGIN_NEEDS_INTERFACE >= 75
static_assert(offsetof(PluginPanelDesc, titleBarFn) == 24, "v75 starts where v15 ended");
#endif

typedef void* PanelHandle;
typedef void* WidgetHandle;

struct PluginWidgetDesc
{
	const char*               name;
	PluginImGuiRenderCallback renderFn;
	const PluginWindowHints*  windowHints;  // optional, may be nullptr
};

// v43: Fired when a panel window is closed -- either via the ImGui titlebar
// X button or via a plugin calling SetPanelClose (e.g. driving its own
// visibility toggle). handle identifies which panel was closed.
typedef void (*PluginPanelClosedCallback)(PanelHandle handle);

struct IPluginUIEvents
{
	PanelHandle  (*RegisterPanel)(const PluginPanelDesc* desc);
	// Panels and widgets keep drawing until PluginShutdown returns: unregister
	// them first in PluginShutdown, before freeing what renderFn reads.
	void         (*UnregisterPanel)(PanelHandle handle);
	// v49: self scopes the callback to this plugin's own config file -- pass
	// the same IPluginSelf* received in PluginInit.
	void         (*RegisterOnConfigChanged)(const IPluginSelf* self, PluginConfigChangedCallback callback);
	void         (*UnregisterOnConfigChanged)(const IPluginSelf* self, PluginConfigChangedCallback callback);
	void         (*SetPanelOpen)(PanelHandle handle);
	void       (*SetPanelClose)(PanelHandle handle);
	WidgetHandle (*RegisterWidget)(const PluginWidgetDesc* desc);      // v16
	void      (*UnregisterWidget)(WidgetHandle handle);   // v16
	void         (*SetWidgetVisible)(WidgetHandle handle, bool visible); // v16

	// v43: Notified whenever any panel is closed (X button or SetPanelClose).
	void (*RegisterOnPanelWindowClosed)(PluginPanelClosedCallback callback);
	void (*UnregisterOnPanelWindowClosed)(PluginPanelClosedCallback callback);

	// v43: Request that the modloader suppress game mouse/keyboard input,
	// the same way it does while a panel/modloader window is open. Useful
	// for plugins driving their UI via RegisterWidget (which does not
	// trigger capture on its own). Returns an opaque token; input stays
	// suppressed as long as at least one token (from any plugin) is held.
	// Over the Escape menu and the game's other cursor screens the token does
	// not suppress anything: the mouse is shared instead, so clicks, moves and
	// the wheel outside the plugin's windows reach the game's menu, and a
	// widget takes the mouse only with PluginWindowFlags_PauseMenuMouseInputs
	// (everywhere) or PluginWindowFlags_MenuMouseWhereUncovered (v75, where no
	// menu widget is under the cursor).
	// A focused text field still keeps its keys from the game.
	// Always call ReleaseInputCapture for every acquired token, including
	// during PluginShutdown -- a leaked token permanently suppresses input
	// until the modloader restarts.
	void* (*AcquireInputCapture)();
	void  (*ReleaseInputCapture)(void* token);

	// v51: Cooperative alternative to AcquireInputCapture. While a passthrough
	// token is held, ImGui receives every message and draws/owns the cursor
	// just as it does under an exclusive capture, but the game is only cut out
	// of the input classes ImGui actually wants that frame: mouse while the
	// cursor is over an ImGui window or dragging a widget, keyboard while a
	// text field has focus. Everything else -- including the WM_INPUT raw
	// mouse deltas UE5 uses for camera look -- still reaches the game, so the
	// player can keep moving with your UI on screen.
	//
	// Use this for always-on widget UIs the player is meant to interact with
	// the world underneath; use AcquireInputCapture for modal windows that
	// should freeze the game.
	//
	// Exclusive capture wins: while any modloader window, plugin panel, or
	// AcquireInputCapture token is active, passthrough tokens have no effect.
	// (Over the Escape menu and other cursor screens a plugin panel or
	// AcquireInputCapture token is not exclusive; see AcquireInputCapture.)
	// Refcounted across all plugins; always release every acquired token,
	// including during PluginShutdown.
	void* (*AcquireInputPassthrough)();
	void  (*ReleaseInputPassthrough)(void* token);

	// --- v71 ---
	// True while a loader or plugin window has exclusive input capture: the
	// mod loader window, a console or profiler window, any open plugin panel,
	// or an AcquireInputCapture token. The cursor is ImGui's and the game is
	// frozen. Over the Escape menu and the game's other cursor screens a plugin
	// panel or token does not count: it shares the mouse with the game instead,
	// so this stays false for it there. Safe from any thread.
	bool (*IsOverlayOpen)();

	// --- v75 ---
	// Raise PLUGIN_NEEDS_INTERFACE to 75 to use the next two members.
#if PLUGIN_NEEDS_INTERFACE >= 75
	// True while the panel is collapsed to its title bar. False for a null or
	// stale handle. Safe from any thread.
	bool (*IsPanelCollapsed)(PanelHandle handle);   // since v75
	// Collapse the panel to its title bar (true) or expand it again (false).
	// A collapsed panel keeps its width, shows only the title bar (with the
	// buttons titleBarFn draws and the close button) and does not call
	// renderFn. Expanding restores the size it had before. Works while the
	// panel is closed too: it then opens in that state. The state is kept for
	// the session but not saved by the loader. Ignored for a null or stale
	// handle. Safe from any thread; the window changes on the next frame.
	void (*SetPanelCollapsed)(PanelHandle handle, bool collapsed);   // since v75
#endif
};

static_assert(offsetof(IPluginUIEvents, IsOverlayOpen)      == 120, "v71 starts where v70 ended");
#if PLUGIN_NEEDS_INTERFACE >= 75
static_assert(offsetof(IPluginUIEvents, IsPanelCollapsed)   == 128, "v75 starts where v71 ended");
static_assert(offsetof(IPluginUIEvents, SetPanelCollapsed)  == 136, "v75 layout");
#endif

// ---------------------------------------------------------------------------
// In-world debug drawing (v50, client only) -- hooks->HUD->DebugDraw
//
// Reimplements the UKismetSystemLibrary::DrawDebug* set, which is entirely
// dead on shipping builds: ENABLE_DRAW_DEBUG is 0, so all sixteen bodies
// compiled away to nothing and only the exec thunks remain (they parse their
// parameters off the stack and return). The DrawDebugType pin on the trace
// nodes is inert for the same reason. What survives is the renderer --
// UWorld::LineBatchers and ULineBatchComponent::DrawLines -- so these
// functions build the same geometry and feed it to the engine's own batchers.
//
// THREADING: safe to call from any thread. The line batchers are UObjects and
// can only be touched on the game thread, but you do not have to arrange that
// -- the modloader converts your arguments to owned values up front and then
// either draws inline (if you were already on the game thread) or defers by a
// single frame. This matters because ImGui panel and widget callbacks run on
// the render thread, and those are the most natural place to want to draw.
//
// Nothing you pass is retained past the call, including the float-history
// sample array (it is deep-copied). The exception is actor pointers --
// DrawCamera's camera actor and DrawString's base actor -- which must stay
// valid for the frame.
//
// LIFETIME: style->duration <= 0 draws for a single frame. A positive duration
// (or style->bPersistent) routes into the persistent batcher, which survives
// the per-frame flush -- FlushPersistentLines clears it. This mirrors the
// engine's own GetDebugLineBatcher/GetDebugLineLifeTime rules.
//
// The geometry structs below are compiled into the plugin by value, so they
// are frozen: never reorder or extend them -- add a new struct instead.
// ---------------------------------------------------------------------------

struct PluginDebugVector  { double x, y, z; };
struct PluginDebugRotator { double pitch, yaw, roll; };   // degrees, UE convention
struct PluginDebugColor   { float  r, g, b, a; };         // linear, 0..1
struct PluginDebugPlane   { double x, y, z, w; };         // normal xyz + distance w

struct PluginDebugTransform
{
	PluginDebugVector  location;
	PluginDebugRotator rotation;
	PluginDebugVector  scale;
};

// Plugin-owned sample array. Read during the call and never retained.
struct PluginDebugFloatHistory
{
	const float* samples;
	int32_t      count;
	float        minValue;
	float        maxValue;
	bool         bAutoAdjustMinMax;   // recompute min/max from the samples
};

struct PluginDebugDrawStyle
{
	PluginDebugColor color;
	float            duration;      // <= 0: this frame only.  > 0: seconds.
	float            thickness;     // 0 = thin (single pixel) lines
	bool             bPersistent;   // never expires until FlushPersistentLines
	bool             bForeground;   // draw on top of world geometry
};

struct IPluginDebugDraw
{
	// False if ULineBatchComponent::DrawLines could not be resolved on this
	// build -- every Draw* below is then a silent no-op. Check once at init.
	bool (*IsAvailable)();

	void (*DrawLine)(const PluginDebugVector* start, const PluginDebugVector* end,
	                 const PluginDebugDrawStyle* style);

	// The engine draws this through BatchedPoints, which has no reachable entry
	// point here, so it is a three-axis cross of half-length `size` instead.
	void (*DrawPoint)(const PluginDebugVector* position, float size,
	                  const PluginDebugDrawStyle* style);

	// Circle lies in the plane spanned by yAxis/zAxis (pass {0,1,0} and {0,0,1}
	// for a world XY circle). Both are normalised internally.
	void (*DrawCircle)(const PluginDebugVector* center, float radius, int numSegments,
	                   const PluginDebugVector* yAxis, const PluginDebugVector* zAxis,
	                   bool bDrawAxis, const PluginDebugDrawStyle* style);

	void (*DrawSphere)(const PluginDebugVector* center, float radius, int segments,
	                   const PluginDebugDrawStyle* style);

	void (*DrawBox)(const PluginDebugVector* center, const PluginDebugVector* extent,
	                const PluginDebugRotator* rotation, const PluginDebugDrawStyle* style);

	void (*DrawCapsule)(const PluginDebugVector* center, float halfHeight, float radius,
	                    const PluginDebugRotator* rotation, const PluginDebugDrawStyle* style);

	void (*DrawCylinder)(const PluginDebugVector* start, const PluginDebugVector* end,
	                     float radius, int segments, const PluginDebugDrawStyle* style);

	void (*DrawConeInDegrees)(const PluginDebugVector* origin, const PluginDebugVector* direction,
	                          float length, float angleWidthDeg, float angleHeightDeg,
	                          int numSides, const PluginDebugDrawStyle* style);

	void (*DrawArrow)(const PluginDebugVector* start, const PluginDebugVector* end,
	                  float arrowSize, const PluginDebugDrawStyle* style);

	// Axes are drawn red/green/blue like the engine's version, so style->color
	// is ignored here. Everything else in the style still applies.
	void (*DrawCoordinateSystem)(const PluginDebugVector* location, const PluginDebugRotator* rotation,
	                             float scale, const PluginDebugDrawStyle* style);

	// The engine fills this quad via BatchedMeshes, which is unreachable, so it
	// is drawn as four border edges plus both diagonals, with the same yellow
	// normal arrow.
	void (*DrawPlane)(const PluginDebugPlane* plane, const PluginDebugVector* location,
	                  float size, const PluginDebugDrawStyle* style);

	void (*DrawFrustum)(const PluginDebugTransform* frustumTransform,
	                    const PluginDebugDrawStyle* style);

	// cameraActor must be an SDK::ACameraActor*; location/rotation come off the
	// actor and the FOV off its UCameraComponent. No-op if either is null.
	void (*DrawCamera)(void* cameraActor, float scale, const PluginDebugDrawStyle* style);

	// Same geometry with no actor lookup, for cameras you already have a
	// transform for.
	void (*DrawCameraAt)(const PluginDebugVector* location, const PluginDebugRotator* rotation,
	                     float fovDegrees, float scale, const PluginDebugDrawStyle* style);

	// Canvas-space text pinned to a world location, routed through
	// AHUD::AddDebugText (which AHUD::DrawDebugTextList still renders). text is
	// UTF-8. testBaseActor may be null, in which case the text is placed at an
	// absolute world location. Independent of the line batchers:
	// FlushPersistentLines does not clear these, ClearAllStrings does.
	//
	// WARNING: duration does NOT follow the same rule as the style duration
	// used everywhere else here. The HUD only treats exactly -1.0f as "never
	// expire"; every other value counts down, including 0, which vanishes on
	// the next HUD render. (Line durations are the opposite -- anything <= 0
	// lives forever in a persistent batcher.)
	//
	// fontScale multiplies the text size directly -- the engine assigns it
	// straight to the canvas text item's scale, with no distance falloff and no
	// clamping, so 2.0f is exactly twice the size at any range. 1.0f is the
	// default (the engine's small font at native size); anything <= 0 is
	// treated as 1.0f so a zeroed struct can't produce invisible text.
	void (*DrawString)(const PluginDebugVector* location, const char* text, void* testBaseActor,
	                   const PluginDebugColor* color, float duration, float fontScale);

	// drawSize uses x as the graph width and y as its height (z is unused).
	// The engine fills the graph body with a mesh; these draw the bounding
	// frame plus the sample polyline.
	void (*DrawFloatHistoryTransform)(const PluginDebugFloatHistory* history,
	                                  const PluginDebugTransform* drawTransform,
	                                  const PluginDebugVector* drawSize,
	                                  const PluginDebugDrawStyle* style);

	void (*DrawFloatHistoryLocation)(const PluginDebugFloatHistory* history,
	                                 const PluginDebugVector* drawLocation,
	                                 const PluginDebugVector* drawSize,
	                                 const PluginDebugDrawStyle* style);

	// Clears both persistent batchers, like the engine's
	// FLUSHPERSISTENTDEBUGLINES console command. Affects every plugin's
	// persistent lines, not just yours.
	void (*FlushPersistentLines)();

	// Clears every world-anchored debug string on the local HUD.
	void (*ClearAllStrings)();
};

struct IPluginHUDEvents
{
	void      (*RegisterOnPostRender)(PluginHUDPostRenderCallback callback);
	void  (*UnregisterOnPostRender)(PluginHUDPostRenderCallback callback);
	uintptr_t (*GetGatherPlayersDataAddress)();

	// v50 -- appended at the end, do not relocate. Never null on client builds
	// (the whole HUD interface is null on server/generic); check
	// DebugDraw->IsAvailable() for whether the underlying native resolved.
	IPluginDebugDraw* DebugDraw;
};

// ---------------------------------------------------------------------------
// Network channel (v17–v18)
// ---------------------------------------------------------------------------
struct IPluginNetworkChannel
{
	// True when this process holds net authority for the session, i.e. it is a
	// dedicated server OR a listen host. False on a pure client and in Standalone.
	// This is a runtime answer, not a build-time one -- a client build hosting a
	// game returns true here (v53; it was hardcoded false before).
	// For "which DLL am I in", use PluginInfo::pluginTarget.
	bool (*IsServer)();

	// Authority-only: no-ops (with a warning logged) when IsServer() is false.
	// Both skip the listen host's own player controller, which has no connection.
	//
	// v55: both also skip any client that has not reported THIS plugin in its
	// manifest at this version or at one the two plugins declare compatible
	// (GetPluginWireInfo). "All clients" therefore means "all remote clients
	// running a build of me that can read my packets". See the v55 note at the top
	// of this file before assuming a broadcast reached anyone.
	void (*SendPacketToClient)(void* playerController, const IPluginSelf* self, const char* typeTag, const uint8_t* data, size_t size);
	void (*SendPacketToAllClients)(const IPluginSelf* self, const char* typeTag, const uint8_t* data, size_t size);
	void (*RegisterMessageHandler)(const IPluginSelf* self, const char* typeTag, PluginNetworkMessageCallback callback);
	void (*UnregisterMessageHandler)(const IPluginSelf* self, const char* typeTag, PluginNetworkMessageCallback callback);
	void (*SendPacketToServer)(const IPluginSelf* self, const char* typeTag, const uint8_t* data, size_t size);  // v18
	void (*RegisterServerMessageHandler)(const IPluginSelf* self, const char* typeTag, PluginNetworkServerMessageCallback callback); // v18
	void (*UnregisterServerMessageHandler)(const IPluginSelf* self, const char* typeTag, PluginNetworkServerMessageCallback callback); // v18
	void (*ExcludeFromBroadcast)(void* playerController);    // v18
	void (*UnexcludeFromBroadcast)(void* playerController);  // v18

	// ---- Readiness (v56) -- see the v56 note at the top of this file ----------
	//
	// Authority side. IsClientReady is the exact predicate SendPacketToClient
	// gates on: this client has reported YOUR plugin at your version or at one
	// your plugin and theirs declare compatible. False on a
	// pure client, for the listen host's own controller, and during the join
	// window -- a client is NOT ready when a player-joined hook fires.
	bool (*IsClientReady)(void* playerController, const IPluginSelf* self);

	// Fires once per client when IsClientReady(pc, self) becomes true. Registering
	// after clients are already ready fires immediately for each of them, so a
	// reloaded plugin does not miss the session it was loaded into. No-ops with a
	// warning when this process is not the authority.
	void (*RegisterClientReadyCallback)(const IPluginSelf* self, PluginClientReadyCallback callback);
	void (*UnregisterClientReadyCallback)(const IPluginSelf* self, PluginClientReadyCallback callback);

	// Client side. True once the authority has acknowledged our manifest. Always
	// false on the authority itself (there is no server to be ready) -- a listen
	// host's own code does not need the wire to reach itself.
	bool (*IsServerReady)();

	// Fires when IsServerReady() becomes true; fires immediately if it already is.
	void (*RegisterServerReadyCallback)(const IPluginSelf* self, PluginServerReadyCallback callback);
	void (*UnregisterServerReadyCallback)(const IPluginSelf* self, PluginServerReadyCallback callback);

	// v80 -- appended at the end, do not relocate. Client side: the address of the
	// server this client is connected to, as its own connection reports it, as
	// UTF-8 text "ip:port", lower-cased, so a plugin can pin a pairing secret to
	// the server instead of trusting anything the server says about itself.
	//
	// Same text convention as GetDeclaredFeatures: returns the full length of the
	// text without the NUL, writes it NUL-terminated and cut to size, and with a
	// null buf and a size of 0 only measures.
	//
	// Call it from Tick, once IsServerReady() is true. Not from PluginInit, not
	// from a render or ImGui callback, not from a worker thread: it reads game
	// objects, which only the game thread may. A plugin that needs the text in a
	// render callback copies it during Tick into its own variable. The loader
	// never logs the text, and neither should a plugin.
	//
	// Returns -1 when there is no address to give, and then the plugin must not
	// pin and must not answer a pairing challenge. That is: a dedicated server or
	// a generic build, no world or network driver, no connection to a server (main
	// menu, travelling, single player, the listen host itself), a game build whose
	// address call the loader could not place, a call from a thread other than the
	// game thread, a call that faulted, an empty text, or the engine's own text
	// "Invalid" (a connection with no address).
	//
	// The text is whatever the engine prints for the route. A direct connection
	// prints the IPv4 address and port, for example "203.0.113.7:7780"; a relay or
	// peer route may print something else. Pin the text as it is, and treat a
	// changed text as a different server.
	// Raise PLUGIN_NEEDS_INTERFACE to 80 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 80
	int (*GetServerAddress)(char* buf, size_t size);   // since v80
#endif

	// v81 -- appended at the end, do not relocate. Client side: whether a rule set
	// from the joined server is in effect.
	//
	//   1  the server sent a rule set, and every PluginFeatureDesc::enabled flag
	//      already reflects it. A set that denies nothing counts too.
	//   0  the server runs the mod loader and no rule set is in effect: none has
	//      arrived, or none will.
	//  -1  anything else: single player, a listen host, a dedicated server, a
	//      generic build, no connection, or a server without the mod loader.
	//
	// The value turns 1 only after the flags were written, and leaves 1 before the
	// flags are handed back, so on the game thread a 1 never goes with a stale
	// flag. It can change at any time (the set arrives after the join, and ends
	// with the connection), so read it again rather than keeping it. It reads
	// atomics only and is safe from any thread. A thread other than the game
	// thread may see the value and the flags a moment apart: act on them on the
	// game thread.
	// Raise PLUGIN_NEEDS_INTERFACE to 81 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 81
	int (*GetHostRulesState)();   // since v81
#endif

	// v82 -- appended at the end, do not relocate. Client side: whether the joined
	// server's host has turned this plugin off as a whole. Pass your own self.
	//
	//   1  turned off.
	//   0  not turned off. Also single player, a listen host, a dedicated server,
	//      a generic build and no rule set.
	//
	// While it is 1 the loader:
	//   - draws none of the plugin's widgets, menu rows or HUD post-render
	//     callbacks, runs no menu row clicks and greys its config page;
	//   - closes its open panels the normal way, so panel-closed callbacks run.
	//     They do not reopen on an allow, and SetPanelOpen does nothing;
	//   - gives it no key presses, wheel turns or console commands, and takes
	//     no key from the game on its behalf;
	//   - for what the plugin does inside a call the loader makes into it:
	//     IsKeyHeld is false and the DebugDraw Draw* functions draw nothing
	//     (the clearing calls still work). An input capture or passthrough token
	//     taken in such a call, before or during the deny, has no effect until
	//     an allow. Releasing it works as always.
	//
	// "Inside a call" goes by the loader call running on the thread, not by whose
	// code is executing. Anything reached during a call into this plugin counts
	// as this plugin, including another plugin's detour or exported function.
	// This plugin's detour or exported function, reached during a call into
	// another plugin, counts as that one. So a deny can also catch what another
	// plugin does there.
	//
	// It cannot block what the plugin does outside any such call: on its own
	// threads, or in a detour the game calls outside every loader call. A token
	// taken, a key read or a shape drawn there works as before, so a plugin that
	// can hold a capture or passthrough token must release it when it reads 1.
	// Nor does it undo or stop what the plugin does by other means: debug shapes
	// already drawn, UI it makes through the engine, patches and other changes
	// to the game, direct reads of the keyboard or mouse, and its network
	// traffic. Ticks, key releases, events and its other callbacks still run, so
	// the plugin can undo its changes. From v83 its hooks are taken out of the
	// call path unless it sets PLUGIN_HANDLES_HOST_DENY: see PluginMapFlags.
	//
	// It can change at any time and goes back to 0 when the host allows the plugin
	// again or the connection ends, so read it each tick rather than keeping it.
	// While it is 1, a key release can arrive with no press before it. Safe from
	// any thread.
	// Raise PLUGIN_NEEDS_INTERFACE to 82 to use this.
#if PLUGIN_NEEDS_INTERFACE >= 82
	int (*IsDeniedByHost)(const IPluginSelf* self);   // since v82
#endif

	// v83 -- appended at the end, do not relocate. Send to a named plugin on the
	// other side, which need not be a copy of yours. The packet is the one the
	// plain sends make, with targetPlugin where your own name would be, so it
	// reaches the handler the target registered itself for typeTag
	// (RegisterServerMessageHandler or RegisterMessageHandler); its pluginName
	// argument is the target's own name. The receiver is not told who sent it:
	// if that matters, say so in the payload, and treat it as unproven.
	//
	// SendPacketToServerPlugin is the client side, SendPacketToClientPlugin the
	// authority side (dedicated server or listen host). Both return:
	//   1  queued.
	//   0  not ready. To the server: no connection, or IsServerReady() is false.
	//      To a client: it has not reported its plugins yet, or the controller
	//      has no connection (the listen host's own controller has none). Also
	//      returned when the send itself fails.
	//  -1  the other side does not have targetPlugin loaded. To the server this
	//      is known only from a list the server sends after you join; until it
	//      arrives, or from an older server, the packet goes out and returns 1.
	//      From v83 a server sends its list again about a second after its
	//      plugins change; an older one sends it only when you report, so a
	//      plugin it loads later returns -1 until then. A very long list can be
	//      cut short, and a plugin left out of it returns -1.
	//  -2  bad arguments, nothing sent: a null self, controller, name or tag; an
	//      empty name or tag, or one over 256 bytes or holding a control
	//      character; a name holding ':' or starting with '$' (the loader's
	//      own); data null while size is above 0; size above 65536.
	//  -3  wrong side: SendPacketToServerPlugin on the authority, or
	//      SendPacketToClientPlugin anywhere else.
	//
	// A size of 0 is allowed. The sender's version is not checked, so put your
	// own protocol version in the payload. One check can still drop a packet
	// after a 1: if the client also has a plugin with the target's name, at a
	// version the loader does not pair with the server's copy, the server drops
	// what that client sends it. 1 does not promise that the target
	// registered a handler. Call them from the game thread, as for
	// SendPacketToServer and SendPacketToClient: the loader does not move a send
	// to the game thread for you.
	// Raise PLUGIN_NEEDS_INTERFACE to 83 to use these.
#if PLUGIN_NEEDS_INTERFACE >= 83
	int (*SendPacketToServerPlugin)(const IPluginSelf* self, const char* targetPlugin,
		const char* typeTag, const uint8_t* data, size_t size);   // since v83
	int (*SendPacketToClientPlugin)(void* playerController, const IPluginSelf* self, const char* targetPlugin,
		const char* typeTag, const uint8_t* data, size_t size);   // since v83
#endif
};

static_assert(offsetof(IPluginNetworkChannel, UnregisterServerReadyCallback) == 15 * sizeof(void*), "v56 layout");
#if PLUGIN_NEEDS_INTERFACE >= 83
static_assert(offsetof(IPluginNetworkChannel, GetServerAddress)              == 16 * sizeof(void*), "v80 starts where v56 ended");
static_assert(offsetof(IPluginNetworkChannel, GetHostRulesState)             == 17 * sizeof(void*), "v81 starts where v80 ended");
static_assert(offsetof(IPluginNetworkChannel, IsDeniedByHost)                == 18 * sizeof(void*), "v82 starts where v81 ended");
static_assert(offsetof(IPluginNetworkChannel, SendPacketToServerPlugin)      == 19 * sizeof(void*), "v83 starts where v82 ended");
static_assert(offsetof(IPluginNetworkChannel, SendPacketToClientPlugin)      == 20 * sizeof(void*), "v83 second slot");
static_assert(sizeof(IPluginNetworkChannel)                                  == 21 * sizeof(void*), "v83 layout");
#elif PLUGIN_NEEDS_INTERFACE >= 82
static_assert(offsetof(IPluginNetworkChannel, GetServerAddress)              == 16 * sizeof(void*), "v80 starts where v56 ended");
static_assert(offsetof(IPluginNetworkChannel, GetHostRulesState)             == 17 * sizeof(void*), "v81 starts where v80 ended");
static_assert(offsetof(IPluginNetworkChannel, IsDeniedByHost)                == 18 * sizeof(void*), "v82 starts where v81 ended");
static_assert(sizeof(IPluginNetworkChannel)                                  == 19 * sizeof(void*), "v82 layout");
#elif PLUGIN_NEEDS_INTERFACE >= 81
static_assert(offsetof(IPluginNetworkChannel, GetServerAddress)              == 16 * sizeof(void*), "v80 starts where v56 ended");
static_assert(offsetof(IPluginNetworkChannel, GetHostRulesState)             == 17 * sizeof(void*), "v81 starts where v80 ended");
static_assert(sizeof(IPluginNetworkChannel)                                  == 18 * sizeof(void*), "v81 layout");
#elif PLUGIN_NEEDS_INTERFACE >= 80
static_assert(offsetof(IPluginNetworkChannel, GetServerAddress)              == 16 * sizeof(void*), "v80 starts where v56 ended");
static_assert(sizeof(IPluginNetworkChannel)                                  == 17 * sizeof(void*), "v80 layout");
#else
static_assert(sizeof(IPluginNetworkChannel)                                  == 16 * sizeof(void*), "v56 layout");
#endif

// ---------------------------------------------------------------------------
// Native pointers (v21)
// ---------------------------------------------------------------------------
struct IPluginNativePointers
{
	uintptr_t (*EngineLoopInit)();
	uintptr_t (*GameEngineInit)();
	uintptr_t (*EngineLoopExit)();
	uintptr_t (*EnginePreExit)();
	uintptr_t (*EngineTick)();
	uintptr_t (*WorldBeginPlay)();
	uintptr_t (*WorldEndPlay)();
	uintptr_t (*SaveLoaded)();
	uintptr_t (*ExperienceLoadComplete)();
	uintptr_t (*ActorBeginPlay)();
	uintptr_t (*PlayerJoined)();
	uintptr_t (*PlayerLeft)();
	uintptr_t (*SpawnerActivate)();
	uintptr_t (*SpawnerDeactivate)();
	uintptr_t (*SpawnerDoSpawning)();
	uintptr_t (*HUDPostRender)();   // client only (nullptr on server/generic)
	// v54: ALWAYS nullptr. The ClientSaveStringToTxt transport this exposed was
	// removed when networking moved to the control channel. Slot retained so the
	// struct layout does not shift for already-built plugins.
	uintptr_t (*ClientMessageExec)();

	// v44 -- trampoline address of ACrCrafter::NativeOnItemCraftingComplete.
	// Cast to: void(__fastcall*)(void* thisPtr, uint64_t entityHandle, uint64_t signalName)
	uintptr_t (*CraftingFinished)();
};

// ---------------------------------------------------------------------------
// Text utilities
// ---------------------------------------------------------------------------
struct IPluginTextUtils
{
	// Trampoline address of the original FText::AsLocalizable_Advanced, or 0 if the hook
	// failed to install. Cast to:
	//   FText*(__fastcall*)(FText* result, const FTextKey* Namespace, const FTextKey* Key, const wchar_t* String)
	uintptr_t (*AsLocalizable_Advanced)();

	// Resolved native address of SDK::UKismetTextLibrary::Conv_TextToString, or 0 if not found.
	// Cast to: FString*(__fastcall*)(FString* result, const FText* InText)
	uintptr_t (*Conv_TextToString)();

	// Trampoline address of the original FTextKey::FTextKey(const wchar_t*), or 0 if the hook
	// failed to install. Use this to build the Namespace/Key arguments required by
	// AsLocalizable_Advanced -- FTextKey is just an interned-string-table index and cannot
	// be constructed any other way.
	// Cast to: void(__fastcall*)(FTextKey* this, const wchar_t* InStr)
	uintptr_t (*MakeTextKey)();
};

// ---------------------------------------------------------------------------
// HTTP server (v22, server only)
// ---------------------------------------------------------------------------

// HTTP verb reported to OnRawRequest filter callbacks.
enum class HttpMethod : uint8_t
{
	Get = 0, Post = 1, Put = 2, Delete = 3,
	Patch = 4, Options = 5, Head = 6, Other = 7,
};

// Return value for OnRawRequest filter callbacks.
enum class HttpRequestAction : uint8_t
{
	Approve = 0, // Continue processing (route handlers, then original engine handler).
	Deny    = 1, // Send 403 Forbidden; stop all further processing.
};

// Read-only snapshot of the incoming request. Pointers valid only for the callback duration.
// body is NOT null-terminated — use bodyLen.
struct PluginHttpRequest
{
	const char* url;     // UTF-8, null-terminated, e.g. "/remote/object/call"
	const char* body;    // Raw body bytes; nullptr when bodyLen == 0
	size_t      bodyLen;
	HttpMethod  method;
};

// Signature for raw-request filter callbacks.
typedef HttpRequestAction (*PluginHttpRequestFilterCallback)(const PluginHttpRequest* req);

// ---------------------------------------------------------------------------
// Raw-response routes (v22)
//
// A plugin-owned HTTP handler. The modloader calls the callback whenever an
// incoming URL starts with /<pluginName>/<urlPrefix>/ (case-insensitive).
// The plugin populates PluginHttpResponse to control what is sent back.
// If the callback leaves body/bodyLen at zero, a 200 with an empty body is sent.
// To send a non-200 status, set statusCode accordingly.
// The callback is always called from the HTTP connection thread — do NOT block
// indefinitely or access UObjects without proper synchronisation.
// ---------------------------------------------------------------------------

// Response descriptor filled by the plugin's route callback.
// All fields must remain valid until the callback returns.
// The modloader copies body bytes and the content-type string before returning.
struct PluginHttpResponse
{
	int      statusCode;   // HTTP status code, e.g. 200, 404, 500. Default: 200.
	const char* contentType;  // MIME type string, e.g. "application/json". Default: "text/plain".
	const char* body; // Response body bytes. May be nullptr when bodyLen == 0.
	size_t      bodyLen;      // Byte count of body. 0 produces an empty body.
};

// Callback signature for raw-response routes.
// req  : read-only incoming request snapshot — same semantics as filter callbacks.
// resp : output descriptor — plugin fills this before returning.
//        All pointer fields in resp must stay valid until the function returns;
// the modloader copies them immediately after.
typedef void (*PluginHttpRouteCallback)(const PluginHttpRequest* req, PluginHttpResponse* resp);

// ============================================================
// IPluginHttpServer — HTTP intercept interface (v22, server only)
//
// hooks->HttpServer is nullptr on client and generic builds.
//
// URL scheme:  /<pluginName>/<routeName>/...  (always case-insensitive)
//   Static files:   /<self->name>/<folderName>/path/to/file.html
//          → served from <exe_dir>\Plugins\<self->name>\<folderName>\
//   Raw routes:     /<self->name>/<urlPrefix>/any/sub/path
//          → callback receives the full original URL
//
// Processing order for every incoming request:
//   1. Raw-request filters  — RegisterOnRawRequest / UnregisterOnRawRequest
//        First Deny sends 403 and stops all further processing.
//   2. Raw-response routes  — AddRawRoute / RemoveRawRoute
//   Plugin-owned handler; plugin writes status, content-type, and body.
//   3. Static-file routes   — AddRoute / RemoveRoute
//        Files served from disk with a 200 and an inferred MIME type.
//   4. Pass-through     — original engine handler (produces 404 for unknown paths).
// ============================================================
struct IPluginHttpServer
{
	// -----------------------------------------------------------------------
	// Static-file routes
	// -----------------------------------------------------------------------

	// Register a static-file route.
	// URL matched (case-insensitive): /<self->name>/<folderName>/...
	// Files served from:     <exe_dir>\Plugins\<self->name>\<folderName>\
	// Returns false if already registered or folderName is empty/null.
	bool (*AddRoute)(const IPluginSelf* self, const char* folderName);

	// Unregister a static-file route. No-op if not registered.
	void (*RemoveRoute)(const IPluginSelf* self, const char* folderName);

	// -----------------------------------------------------------------------
	// Raw-request filters
	// -----------------------------------------------------------------------

	// Register a raw-request filter. Fires for every HTTP request before routes.
	// Return Deny to send 403; return Approve to continue. First Deny wins.
	void (*RegisterOnRawRequest)(PluginHttpRequestFilterCallback callback);

	// Unregister a raw-request filter. No-op if not registered.
	// From ModLoader 1.28.0 this does not wait for a call of the filter already
	// running on another thread (earlier loaders did). The loader keeps the plugin
	// DLL loaded until that call returns, but not memory the plugin frees itself:
	// if the filter uses any, count its calls and free it once none is running.
	void (*UnregisterOnRawRequest)(PluginHttpRequestFilterCallback callback);

	// -----------------------------------------------------------------------
	// Raw-response routes (v22)
	// -----------------------------------------------------------------------

	// Register a plugin-owned HTTP handler.
	// urlPrefix  : route name, e.g. "api".
	// Matched URL (case-insensitive): /<self->name>/<urlPrefix>/...
	// callback   : called when a matching request arrives; plugin fills PluginHttpResponse.
	// Returns false if already registered or urlPrefix is empty/null.
	bool (*AddRawRoute)(const IPluginSelf* self, const char* urlPrefix, PluginHttpRouteCallback callback);

	// Unregister a previously added raw-response route. No-op if not registered.
	// Like UnregisterOnRawRequest, it does not wait for a running call.
	// Always call during PluginShutdown to avoid dangling callback pointers.
	void (*RemoveRawRoute)(const IPluginSelf* self, const char* urlPrefix);
};

// ---------------------------------------------------------------------------
// Net mode info (v36) — server + client, null on generic
// ---------------------------------------------------------------------------
struct IPluginNetModeInfo
{
    // Returns the current network mode via AActor::InternalGetNetMode, resolved
    // by AOB scan and invoked directly as a trampoline (no hook/detour).
    // Returns Unknown if the function could not be resolved or no actor is
    // available yet to query (e.g. called before world begin play).
    EPluginNetMode (*GetNetMode)();

    // Convenience: true if GetNetMode() is ListenServer or Client, i.e. an
    // active multiplayer session as opposed to a Standalone game.
    bool (*IsMultiplayer)();

    // Convenience: true if GetNetMode() is DedicatedServer or ListenServer.
    bool (*IsServer)();
};

// ---------------------------------------------------------------------------
// Splash feedback (v40, client only; null on server/generic)
// ---------------------------------------------------------------------------
// Lets plugins push messages and progress to the secondary sub-bar on the
// startup splash window during PluginInit, giving users feedback when a plugin
// takes several seconds to initialise.  The main status/progress bar is
// owned by the modloader.  All text is UTF-8.  Safe to call from any thread.
struct IPluginSplash
{
    // Returns true while the splash window is open and visible.
    // Guard all other calls with this -- returns false after startup completes
    // or when the plugin is hot-reloaded after the splash has already closed.
    bool (*IsVisible)();

    // Update the secondary status label shown below the main progress bar.
    // Pass an empty string or call ClearSubBar to hide the secondary section.
    void (*SetSubStatus)(const char* text);

    // Update the secondary progress bar fill (0.0 to 1.0).
    void (*SetSubProgress)(float fraction);

    // Hide the secondary bar and clear its label.
    void (*ClearSubBar)();

    // Acquire a hold to keep the splash open past the normal startup close.
    // Call during PluginInit before PostToGameThread if your async work needs
    // to update the splash.  You MUST call ReleaseSplashHold exactly once when
    // that work finishes (or fails).  Holds are ref-counted.  No-op if the
    // splash is already closed.  Safe to call from any thread.
    void (*AcquireSplashHold)();

    // Release a hold previously acquired with AcquireSplashHold.  When all
    // holds are released the splash is allowed to proceed to close.
    // Safe to call from any thread.
    void (*ReleaseSplashHold)();
};

// ---------------------------------------------------------------------------
// Top-level hooks interface (v14+)
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// v47 -- GObjects walking, object lookup by class/name, raw UFunction
// invocation via ProcessEvent. On-demand only; see changelog comment above.
// ---------------------------------------------------------------------------
// className/objectName are fixed buffers, not pointers -- the *Into functions
// fill outArray and return, so nothing can point at a temporary that has
// already been destroyed by the time the caller reads the array. Truncated
// (rather than failing) if a name is longer than the buffer.
struct PluginObjectInfo
{
	void*   object;
	char    className[128];
	char    objectName[256];
	uint32_t nameNumber;
	uint32_t objectFlags;
	int32_t  objectIndex;
};

// Filters layered on top of the existing BeginDestroyed/FinishDestroyed skip,
// so plugins never need to know raw EObjectFlags bit values themselves.
enum PluginObjectLookupMode : int32_t
{
	PluginObjectLookup_Both         = 0, // CDOs, archetypes, and live instances
	PluginObjectLookup_InstanceOnly = 1, // skips ClassDefaultObject + ArchetypeObject
	PluginObjectLookup_CDOOnly      = 2, // only ClassDefaultObject
};

struct IPluginObjectWalker
{
	// True once GObjects is populated (i.e. after EngineInit). Plugins must
	// gate all other calls on this returning true.
	bool (*IsReady)();

	// Fills outArray (capacity entries max) with every UObject in GObjects
	// matching mode, in GObjects order. Returns the TOTAL number of matches
	// found, which may exceed capacity -- compare the return value against
	// capacity to detect truncation and re-call with a bigger buffer if
	// needed. outArray is plugin-owned; nothing is allocated by the modloader.
	// EXPENSIVE: tens of thousands of entries. Caller is responsible for
	// caching results -- do not call this every tick.
	int (*WalkAllObjectsInto)(PluginObjectLookupMode mode, PluginObjectInfo* outArray, int capacity);

	// Convenience: only matches objects whose class short-name matches exactly.
	int (*FindObjectsByClassNameInto)(const char* className, PluginObjectLookupMode mode,
		PluginObjectInfo* outArray, int capacity);

	// Exact FName string match (ignores instance number); returns first hit or null.
	void* (*FindFirstObjectByName)(const char* objectName);

	// Exact FName string match; matches all instances (handles Name_N collisions).
	int (*FindObjectsByNameInto)(const char* objectName, PluginObjectLookupMode mode,
		PluginObjectInfo* outArray, int capacity);

	// Invoke className::funcName on object via ProcessEvent. paramsBuffer must
	// match the UFunction's native Params struct layout exactly -- no
	// marshaling is performed. Returns false if object/class/function could
	// not be resolved.
	bool (*InvokeUFunctionByName)(void* object, const char* className, const char* funcName, void* paramsBuffer);

	// Resolve once, call many times (avoids repeated name lookups in a loop
	// that still must remain caller-triggered, not engine-tick-triggered).
	void* (*ResolveUFunction)(const char* className, const char* funcName);
	bool (*InvokeResolvedUFunction)(void* object, void* resolvedFunction, void* paramsBuffer);
};

// v47 -- Hooks::DelegateHook (engine-side: hooks/game/delegate_hook/).
// Lets a plugin react to an existing UE5 multicast delegate (e.g.
// SDK::UCrSaveSubsystem::OnAfterSave) without the maintainer hand-writing a
// dedicated AOB-scanned hooks/game/<event>/ module for it.
//
// Mechanism (see delegate_hook.h/.cpp for full detail): a brand-new,
// privately-named UFunction is cloned from an existing native UFunction
// (used purely as a safe field-layout template -- its actual behavior is
// irrelevant and never invoked, so hostClassName/hostFuncName are OPTIONAL;
// leave them null to use the modloader's own built-in template instead of
// hunting one down yourself) and spliced into the target delegate's
// InvocationList. UClass::FindFunctionByName is hooked to resolve this
// synthetic name privately; every other name -- i.e. everything else in the
// game -- takes the real, unmodified path. No real UClass's FuncMap/
// AllFunctionsCache is ever touched, so nothing else that resolves the same
// real function name is affected.
//
// Deliberately parameterless: PluginDelegateCallback receives only
// userContext, not the delegate's broadcast arguments. Multiple concurrent
// hooks are supported, including several hooks on the very same delegatePtr
// -- each Hook() call gets its own independent handle.
struct IPluginDelegateHook
{
	// delegatePtr must point at a live TMulticastInlineDelegate<...> member
	// (any arity -- InvocationList is always TArray<FScriptDelegate>).
	// hostObject is the object the delegate will report as broadcasting on
	// (becomes the FWeakObjectPtr in the spliced FScriptDelegate) -- usually
	// the same object delegatePtr lives on.
	//
	// hostClassName/hostFuncName are OPTIONAL -- pass nullptr for both (the
	// common case) to use the modloader's built-in template UFunction. Only
	// the template's native FunctionFlags/layout are copied; its actual
	// behavior is irrelevant and never invoked, so there's no reason to
	// supply your own unless you have a specific reason not to depend on the
	// modloader's built-in default.
	//
	// Returns 0 on failure (template not resolved, FindFunctionByName hook
	// unavailable, or InvocationList could not be grown); otherwise a handle
	// for Unhook/IsHooked.
	DelegateHookHandle (*Hook)(void* delegatePtr, void* hostObject,
		const char* hostClassName, const char* hostFuncName,
		PluginDelegateCallback callback, void* userContext);

	// Removes the spliced FScriptDelegate entry and frees the synthetic
	// clone. False if handle is not (or no longer) active.
	bool (*Unhook)(DelegateHookHandle handle);

	// True if handle currently has an active hook installed via this module.
	bool (*IsHooked)(DelegateHookHandle handle);
};

// v47 -- Hooks::ObjectProperties. Lets a plugin read/write a UPROPERTY by
// name instead of casting to a raw SDK struct and reading a compiled-in
// offset, so a game update that reshuffles struct layout (a Dumper-7
// re-export) does not require recompiling the plugin -- only the property
// *name* has to stay the same. PluginPropertyHandle is an opaque FProperty*.
//
// Typed accessors validate the property's reflection type before touching
// memory and return false on a mismatch. GetPropertyRawPtr is the escape
// hatch for kinds with no typed accessor here (Array/Map/Set/Delegate/...).
//
// Does NOT cover plain native C++ members with no UPROPERTY/FProperty entry
// -- those have no reflection metadata to look up by name and still need a
// hand-derived raw offset.
typedef void* PluginPropertyHandle;

enum class PluginPropertyKind : int32_t
{
	Unknown = 0,
	Bool,
	Int,    // any signed/unsigned integer width 1-8 bytes
	Float,  // FloatProperty or DoubleProperty
	Name,
	Str,
	Object, // raw-pointer-backed UObject* only (not Weak/Soft/LazyObjectProperty)
	Struct,
	Array,
	Enum,
	Unsupported, // recognized property type with no typed accessor here
};

struct IPluginObjectProperties
{
	bool (*IsReady)();

	// Resolve a property by class name + property name (walks the class's
	// ChildProperties + SuperStruct chain). Returns null if not found.
	PluginPropertyHandle (*FindPropertyByName)(const char* className, const char* propertyName);

	// Convenience: resolves object's class then calls FindPropertyByName.
	PluginPropertyHandle (*FindPropertyOnObject)(void* object, const char* propertyName);

	PluginPropertyKind (*GetPropertyKind)(PluginPropertyHandle property);
	size_t  (*GetPropertySize)(PluginPropertyHandle property);     // ElementSize * ArrayDim
	int32_t (*GetPropertyArrayDim)(PluginPropertyHandle property);

	// Raw escape hatch: container + property's offset, no type checking.
	void* (*GetPropertyRawPtr)(void* container, PluginPropertyHandle property);

	// Typed getters/setters. Each validates the property's reflection type
	// before touching memory; returns false on type mismatch or null args.
	bool (*GetBoolProperty)(void* container, PluginPropertyHandle property, bool* outValue);
	bool (*SetBoolProperty)(void* container, PluginPropertyHandle property, bool value);

	bool (*GetIntProperty)(void* container, PluginPropertyHandle property, int64_t* outValue);
	bool (*SetIntProperty)(void* container, PluginPropertyHandle property, int64_t value);

	bool (*GetFloatProperty)(void* container, PluginPropertyHandle property, double* outValue);
	bool (*SetFloatProperty)(void* container, PluginPropertyHandle property, double value);

	bool (*GetObjectProperty)(void* container, PluginPropertyHandle property, void** outValue);
	bool (*SetObjectProperty)(void* container, PluginPropertyHandle property, void* value);

	// Read-only -- see file header comment above on why String/Name have no setter.
	bool (*GetStringProperty)(void* container, PluginPropertyHandle property, char* outBuffer, int bufferSize);
	bool (*GetNameProperty)(void* container, PluginPropertyHandle property, char* outBuffer, int bufferSize);

	// For struct-typed properties: the nested type's class name, so callers
	// can recurse FindPropertyByName on inner fields. Empty string if the
	// property is not a struct property.
	bool (*GetPropertyStructTypeName)(PluginPropertyHandle property, char* outBuffer, int bufferSize);
};

// ---------------------------------------------------------------------------
// Console commands (v63) -- every build
// ---------------------------------------------------------------------------
// Registers into ModConsole, the mod loader's own command registry, which is
// shared by both front-ends: the ImGui developer console on client builds and
// the Win32 console window on any build launched with -console. A command
// registered once is available in whichever of those the user has, and is
// listed by `help` under the registering plugin's name.
//
// These are mod loader commands, not engine commands -- the client console
// tries this registry first and falls through to the engine console for
// anything it does not recognise, so engine commands are unaffected.
// ---------------------------------------------------------------------------

// Line kinds mirror ModConsole::LineKind; the front-end colours them.
enum class PluginConsoleLineKind : int
{
    Output = 0,   // normal command output
    Notice = 1,   // dimmed supporting text (headers, hints)
    Error  = 2,   // something went wrong
};

// Opaque handle to the console output sink for one command invocation.
//
// Valid ONLY for the duration of the handler call it was passed to. The
// front-end owns the sink; keeping the handle and writing through it later
// (from a worker thread, say) is a use-after-free, and the loader answers it
// by dropping the write and logging rather than by crashing -- but the write
// is still lost. Print everything before returning.
typedef void* PluginConsoleSink;

// argv[0] is the command name exactly as the user typed it (which may be one
// of its aliases); argv[1..argc-1] are the arguments, with "quoted runs"
// already collapsed into single arguments. argv is valid for the call only.
typedef void (*PluginConsoleHandler)(const char* const* argv, int argc,
                                     PluginConsoleSink sink, void* userData);

// Execute output. Called once per line, on whichever thread ran the command --
// the game thread for a gameThread command, otherwise the calling thread.
typedef void (*PluginConsoleOutputCallback)(PluginConsoleLineKind kind,
                                            const char* text, void* userData);

// Fires after the last line of an Execute, on the same thread that wrote it.
typedef void (*PluginConsoleCompleteCallback)(void* userData);

struct PluginConsoleCommandDesc
{
    const char* name;        // primary name, case-insensitive, no spaces
    const char* aliases;     // space-separated alternates, may be null
    const char* usage;       // e.g. "mystuff <player> [amount]", may be null
    const char* help;        // one line, shown by `help`, may be null
    PluginConsoleHandler handler;
    void*       userData;    // passed back to handler; may be null

    // Run the handler on the game thread (next engine tick) instead of on the
    // console thread that typed the command. Required for anything touching
    // engine state; the command is queued, so Execute/typing returns before
    // the handler has run.
    bool        gameThread;
};

struct IPluginConsole
{
    // Add a command. The loader copies every string in desc, so they need not
    // outlive the call.
    //
    // False when a required field is missing, or when the name or one of its
    // aliases is already taken -- names are global and case-insensitive across
    // built-ins and every plugin. Check the return value and prefix generic
    // names with your plugin's own.
    bool (*RegisterCommand)(const IPluginSelf* self, const PluginConsoleCommandDesc* desc);

    // Remove one of your commands by its registered primary name (not an
    // alias). False if you do not own a command by that name.
    bool (*UnregisterCommand)(const IPluginSelf* self, const char* name);

    // Remove all of your commands; returns how many went. The loader does this
    // for you before unloading your DLL, but call it in PluginShutdown anyway.
    int (*UnregisterAllCommands)(const IPluginSelf* self);

    // True if any command (built-in or plugin) answers to this name or alias.
    bool (*HasCommand)(const char* name);

    // Write one line to the sink your handler was given. Ignored (and logged)
    // if the sink is no longer the one being served.
    void (*Write)(PluginConsoleSink sink, PluginConsoleLineKind kind, const char* text);
    void (*Printf)(PluginConsoleSink sink, PluginConsoleLineKind kind, const char* format, ...);

    // Wipe the hosting console's scrollback, where it has one. No-op otherwise.
    void (*Clear)(PluginConsoleSink sink);

    // Run a command line and receive its output through your own callback
    // instead of a console window -- the way to get a textual result out of a
    // command from code.
    //
    // False, having run nothing, when the first token is not a registered
    // command. True once the command has *started*: a gameThread command is
    // still queued at that point, and both callbacks fire later, on the game
    // thread. userData must stay alive until onComplete has fired.
    bool (*Execute)(const IPluginSelf* self, const char* line,
                    PluginConsoleOutputCallback onLine,
                    PluginConsoleCompleteCallback onComplete,
                    void* userData);

    // --- v69 ---

    // Run a command line the way the -console window does: registered
    // commands first, the engine (cvars, exec commands) for anything else, and
    // a leading '!' to skip straight to the engine. An unknown command is
    // reported as an Error line through onLine, not by the return value.
    //
    // Everything runs on the game thread, including registered commands that
    // did not ask for it -- so nothing ever runs inline on the caller's
    // thread, and both callbacks always fire later, from the game thread.
    // Engine output is whatever the command wrote to its FOutputDevice; a
    // command that only logs through GLog returns no lines.
    //
    // False, having run nothing, only for a null or empty argument. On true,
    // onComplete fires exactly once (unless your plugin is unloaded first) and
    // userData must stay alive until it has. It cannot fire before the engine
    // ticks, so never block the game thread waiting for it.
    bool (*ExecuteWithEngine)(const IPluginSelf* self, const char* line,
                              PluginConsoleOutputCallback onLine,
                              PluginConsoleCompleteCallback onComplete,
                              void* userData);
};

// ---------------------------------------------------------------------------
// Game menu entries (v64) -- client only
//
// A row in the game's own main menu or pause menu, alongside NEW GAME,
// OPTIONS and the rest, rather than in a mod loader window. The loader builds
// it out of the menu's own button class, so it looks and sounds like every
// other row and takes part in gamepad navigation.
// ---------------------------------------------------------------------------
typedef void* GameMenuEntryHandle;

// Invoked on the GAME THREAD when the row is clicked. Keep it short.
typedef void (*PluginGameMenuCallback)(void* userData);

// Which menus a row appears in. Combine with |.
enum PluginGameMenuTarget : int
{
	PLUGIN_GAME_MENU_MAIN  = 1 << 0,   // the title screen menu
	PLUGIN_GAME_MENU_PAUSE = 1 << 1,   // the in-game pause menu
};

// Where the row sits. Deliberately a small set of named positions rather than
// a numeric index: the stock rows change between game versions, and an index
// that meant "after Options" in one build means something else in the next.
enum PluginGameMenuAnchor : int
{
	PLUGIN_GAME_MENU_ANCHOR_TOP           = 0,  // above the first stock row
	PLUGIN_GAME_MENU_ANCHOR_AFTER_OPTIONS = 1,  // directly below OPTIONS
	PLUGIN_GAME_MENU_ANCHOR_BOTTOM        = 2,  // below the last stock row
};

struct PluginGameMenuEntryDesc
{
	// Unique within your plugin, ASCII, and stable across reloads -- it is how
	// you name the row again after a reload, and it appears in the log.
	const char* id;

	// The button text, ASCII. Rendered by the game's own button style, which
	// upper-cases it; pass it upper-cased anyway so it reads the same if that
	// ever changes.
	const char* label;

	int                    targets;    // bitmask of PluginGameMenuTarget
	int                    anchor;     // PluginGameMenuAnchor
	PluginGameMenuCallback onClick;
	void*                  userData;   // passed straight back to onClick
};

// v74. The game's UI state: bits of the uint64_t that RegisterOnUIStateChanged
// reports (GetUIState returns the first three only). More than one is set at
// a time: the map open in gameplay reads IN_GAMEPLAY | CURSOR_UP | ANY_MENU |
// MAP. A later loader may add bits without a new interface version, so
// ignore bits you do not know and never compare the whole state with a
// fixed value.
enum PluginUIState : uint64_t
{
	// A gameplay world (ChimeraMain) has begun play and not ended. False at
	// startup, on the splash and in the main menu.
	PLUGIN_UI_IN_GAMEPLAY  = 1ull << 0,

	// The game's pause menu (the Escape screen) is active, as IsPauseMenuOpen
	// reports it.
	PLUGIN_UI_PAUSE_MENU   = 1ull << 1,

	// The game shows its own mouse cursor (the player controller's
	// bShowMouseCursor): the menus, the pause menu and the machine screens. The
	// build menu counts too while it is open (once any plugin has registered
	// for a menu bit). It is not open while a building is being placed.
	PLUGIN_UI_CURSOR_UP    = 1ull << 2,

	// A screen is on the game's menu layer: the map, the inventory, the build
	// menu, a machine or station screen, the pause menu and the rest. The
	// bits below name some of them; a screen without a bit of its own shows
	// as ANY_MENU alone.
	//
	// The menu bits (this one and the four below) are set from the moment a
	// screen is pushed until it is fully gone, close animation included: a
	// screen that is closing still counts. They do not mean the screen is
	// the active one, so a plugin that acts on a screen's widget checks that
	// it is still active before it does.
	PLUGIN_UI_ANY_MENU     = 1ull << 3,

	// The map is on the menu layer.
	PLUGIN_UI_MAP          = 1ull << 4,

	// The player's inventory is on the menu layer.
	PLUGIN_UI_INVENTORY    = 1ull << 5,

	// The build menu is open: on the game-menu layer, active, with the cursor up.
	PLUGIN_UI_BUILD_MENU   = 1ull << 6,

	// A station's own screen is on the menu layer: the corporate terminal,
	// the development station or the equipment upgrade station. Other
	// machines' screens show as ANY_MENU only.
	PLUGIN_UI_STATION_MENU = 1ull << 7,
};

// Called on the GAME THREAD when a bit you registered for changes. oldState
// and newState are the whole state (every bit, not only yours) before and
// after the change.
typedef void (*PluginUIStateCallback)(uint64_t oldState, uint64_t newState, void* userData);

struct IPluginGameMenu
{
	// Add a row. The loader copies every string in desc, so they need not
	// outlive the call. Null when the descriptor is incomplete, when you have
	// already used that id, or when all entry slots are taken.
	//
	// A row added while a menu is on screen appears the next time that menu is
	// built, not immediately.
	GameMenuEntryHandle (*AddEntry)(const IPluginSelf* self, const PluginGameMenuEntryDesc* desc);

	// Remove one of your rows. False if the handle is not one of yours.
	bool (*RemoveEntry)(const IPluginSelf* self, GameMenuEntryHandle handle);

	// Remove all of your rows; returns how many went. The loader does this for
	// you before unloading your DLL, but call it in PluginShutdown anyway.
	int (*RemoveAllEntries)(const IPluginSelf* self);

	// False when the menu hooks did not install -- entries can still be
	// registered, they just will not appear. Worth checking if a menu row is
	// the only way into your UI.
	bool (*IsAvailable)();

	// --- v71 ---
	// True while the game's pause menu (the Escape screen) is active, as its
	// CommonUI activation flag reports; false in the main menu and in play.
	// On a screen the menu opens (options and so on) the game decides whether
	// that flag stays set, so do not rely on either answer there. Sampled
	// once per game tick, so it lags by up to a frame. Safe from any thread.
	// Always false when the pause hook did not install.
	bool (*IsPauseMenuOpen)();

	// --- v74 ---
	// Raise PLUGIN_NEEDS_INTERFACE to 74 to use the next three members.
#if PLUGIN_NEEDS_INTERFACE >= 74
	// The game's UI state as PluginUIState bits: IN_GAMEPLAY, PAUSE_MENU and
	// CURSOR_UP. Safe from any thread: one atomic read of the state as of the
	// last game tick, so it lags by up to a frame.
	//
	// The menu bits (ANY_MENU and the ones after it) are never set here. The
	// loader reads them from the game only while a plugin has a
	// RegisterOnUIStateChanged callback for one of them; for the menu bits,
	// register a callback.
	uint64_t (*GetUIState)();   // since v74

	// Calls callback on the GAME THREAD whenever a bit in mask changes (pass
	// ~0ull for every bit), with the whole state before and after the change.
	// The first comparison is against 0: on the first game tick after you
	// register, you are called if a bit in mask is already set. Register in
	// PluginInit with the bits you care about; any thread. The same callback
	// and userData pair registered twice is ignored. The loader drops your
	// registrations when your plugin unloads or reloads, but call
	// UnregisterOnUIStateChanged in PluginShutdown anyway.
	void (*RegisterOnUIStateChanged)(uint64_t mask, PluginUIStateCallback callback, void* userData);

	// Removes a registration, matched by callback and userData. Any thread,
	// including from inside the callback.
	void (*UnregisterOnUIStateChanged)(PluginUIStateCallback callback, void* userData);   // since v74
#endif
};

static_assert(offsetof(IPluginGameMenu, IsPauseMenuOpen)            == 32, "v71 starts where v70 ended");
#if PLUGIN_NEEDS_INTERFACE >= 74
static_assert(offsetof(IPluginGameMenu, GetUIState)                 == 40, "v74 starts where v71 ended");
static_assert(offsetof(IPluginGameMenu, RegisterOnUIStateChanged)   == 48, "v74 layout");
static_assert(offsetof(IPluginGameMenu, UnregisterOnUIStateChanged) == 56, "v74 layout");
#endif

// ---------------------------------------------------------------------------
// Pak mounting and asset loading (v67) -- all builds
//
// Mount pak files (and their IoStore containers) into the running engine,
// keep track of what is mounted so nothing is mounted twice, and load or
// spawn what is inside. See the v67 changelog entry above and PakLoading.md
// for the rules that matter -- IoStore vs bare paks, why unmount is your
// risk, and the threading model.
// ---------------------------------------------------------------------------
typedef void* PluginPakHandle;

enum PluginPakResult : int
{
	PLUGIN_PAK_OK                 = 0,    // mounted (or unmounted) by this call
	PLUGIN_PAK_ALREADY_MOUNTED    = 1,    // success: the engine already had it; outHandle names the existing mount
	PLUGIN_PAK_UNAVAILABLE        = -1,   // the engine entry points did not resolve on this build (IsAvailable() == false)
	PLUGIN_PAK_INVALID_ARGUMENT   = -2,   // null/empty argument, or a memory image with a .utoc but no .ucas
	PLUGIN_PAK_FILE_NOT_FOUND     = -3,   // the pak path does not exist
	PLUGIN_PAK_ENGINE_REFUSED     = -4,   // FPakPlatformFile::Mount returned failure -- unreadable, bad magic, encrypted, bad container; the engine log (LogPakFile) says which
	PLUGIN_PAK_CACHE_WRITE_FAILED = -5,   // MountMemory/MountResource could not write the ModLoader\PakCache folder
	PLUGIN_PAK_RESOURCE_NOT_FOUND = -6,   // MountResource: a named resource is not in the module
	PLUGIN_PAK_NOT_MOUNTED        = -7,   // Unmount: the handle is not a live mount
	PLUGIN_PAK_NOT_OWNER          = -8,   // Unmount: the mount belongs to another plugin, or the engine mounted it at startup
	PLUGIN_PAK_TIMEOUT            = -9,   // the game thread did not run the request within the wait; it is still queued
	PLUGIN_PAK_FAULT              = -10,  // the engine call raised an exception (logged with the address)
};

// Search priority for a mount. Higher wins a file collision. The default
// resolves to 100 -- above every stock pak, the engine's own "_P" patch
// convention. See the v67 notes for why the engine's own default would not do.
#define PLUGIN_PAK_ORDER_DEFAULT (-1)

// Fired on the GAME THREAD after the loader spawns a pak's ModActor in a
// world, once per world begin play. `actor` and `world` are AActor* / UWorld*.
typedef void (*PluginPakModActorCallback)(PluginPakHandle pak, void* actor, void* world, void* userData);

struct PluginPakMountOptions
{
	int order;                                   // PLUGIN_PAK_ORDER_DEFAULT or an explicit value

	// Optional. Full object path of a Blueprint class inside the pak, e.g.
	// "/Game/Mods/MyMod/ModActor.ModActor_C". Spawned by the loader in every
	// world that begins play while the pak is mounted (and immediately, if a
	// world is already in play when you mount). Null to opt out.
	const char*               modActorClass;
	PluginPakModActorCallback onModActorSpawned;   // optional, may be null
	void*                     userData;            // passed back to onModActorSpawned
};

// A pak held in memory. `name` is the cache file base name (no extension);
// utoc/ucas are optional and go together -- a .utoc without its .ucas is an
// error. The buffers are only read during the call.
struct PluginPakMemoryImage
{
	const char* name;
	const void* pak;   size_t pakSize;
	const void* utoc;  size_t utocSize;
	const void* ucas;  size_t ucasSize;
};

struct PluginPakInfo
{
	PluginPakHandle handle;         // null for a pak the loader does not track (the game's own, ~mods, LogicMods)
	char pakPath[512];              // absolute, forward slashes, UTF-8
	char mountPoint[256];           // the pak's mount point, e.g. "../../../StarRupture/Content/"
	char owner[64];                 // plugin name, "console", or "" when nobody in the loader mounted it
	int  order;
	int  pakchunkIndex;             // -1 when the name carries no pakchunkN
	int  numFiles;                  // entries in the pak's own index only; IoStore packages are not counted
	bool ownedByYou;                // owner == the self you passed
	bool ownerUnloaded;             // mounted by a plugin that has since been unloaded (orphaned)
};

struct IPluginPak
{
	// False when the pak entry points did not resolve on this build. Every
	// Mount* call then returns PLUGIN_PAK_UNAVAILABLE; the asset helpers
	// still work, since they do not depend on those patterns.
	bool (*IsAvailable)();

	// Mount a pak file on disk. pakPath is UTF-8, absolute or relative to
	// Plugins\<your plugin>\. options may be null for defaults. On
	// PLUGIN_PAK_OK or PLUGIN_PAK_ALREADY_MOUNTED, *outHandle (if non-null)
	// receives the mount's handle.
	PluginPakResult (*MountFile)(const IPluginSelf* self, const char* pakPath,
	                             const PluginPakMountOptions* options, PluginPakHandle* outHandle);

	// Mount a pak you hold in memory. Written to the ModLoader\PakCache folder
	// (per plugin, <name>.pak + .utoc/.ucas) and mounted from there; the write is skipped
	// when the cached copy already has the same content. If that path is
	// already mounted and the content differs, the mount is left alone and
	// PLUGIN_PAK_ALREADY_MOUNTED is returned with a warning in the log --
	// the engine holds the file open, and a restart picks the new bytes up.
	PluginPakResult (*MountMemory)(const IPluginSelf* self, const PluginPakMemoryImage* image,
	                               const PluginPakMountOptions* options, PluginPakHandle* outHandle);

	// MountMemory sourced from RCDATA resources in `module` (your own DLL's
	// HMODULE, typically saved in DllMain). Resource names are the string or
	// decimal id the .rc used; utocResource/ucasResource may be null for a
	// legacy pak. cacheName is the cache base name, or null to use
	// pakResource.
	PluginPakResult (*MountResource)(const IPluginSelf* self, void* module,
	                                 const char* pakResource, const char* utocResource, const char* ucasResource,
	                                 const char* cacheName, const PluginPakMountOptions* options,
	                                 PluginPakHandle* outHandle);

	// Unmount one of your mounts. Read the v67 notes before calling this
	// with anything loaded from the pak still alive.
	PluginPakResult (*Unmount)(const IPluginSelf* self, PluginPakHandle handle);

	// True when the engine currently has this path mounted, whoever mounted it.
	bool (*IsMounted)(const char* pakPath);

	// Copy every pak the engine has mounted into out (up to maxOut), loader
	// bookkeeping attached where there is any. Returns the total count, which
	// may exceed maxOut; call again with a bigger buffer if it does. self may
	// be null (ownedByYou is then always false).
	int (*GetMountedInto)(const IPluginSelf* self, PluginPakInfo* out, int maxOut);

	// StaticLoadObject by full object path, e.g. "/Game/Mods/MyMod/T_Icon.T_Icon".
	// Returns the UObject* or null. Game thread only (dispatched and waited on
	// from elsewhere, like mounting).
	void* (*LoadObject)(const char* objectPath);

	// Same, for a class: "/Game/Mods/MyMod/BP_Thing.BP_Thing_C". Returns UClass*.
	void* (*LoadClass)(const char* classPath);

	// Spawn actorClass (a UClass* from LoadClass) in the current world at
	// location/rotation (either may be null for origin/identity). Returns the
	// AActor* or null. Game thread only, same dispatch rule.
	void* (*SpawnActor)(void* actorClass, const PluginDebugVector* location, const PluginDebugRotator* rotation);

	// Human-readable name for a result code, for your own log lines.
	const char* (*ResultToString)(PluginPakResult result);
};

// ---------------------------------------------------------------------------
// Image library (v77) -- client only
//
// Retrieved via hooks->Images (nullptr on server/generic). An id names one game
// image for the whole session. The loader reads the image the first time it is
// wanted, keeps a small copy, and gives the copy up only when its memory cap is
// reached (the image drawn least recently first). There is no Release.
//
// THREADING RULES
// ---------------
// Item, Path, Get, GetSized, State, UseSets and Canonical can be called from any thread,
// including an ImGui render callback, and never wait for the game. Item and Path
// take an internal lock for a moment: ask once and keep the id. FromTexture reads a
// game object, so it is game thread only.
// ---------------------------------------------------------------------------

// An id names one game image for the whole session. 0 is never valid.
typedef uint32_t PluginImageId;

enum PluginImageState : int32_t
{
	PLUGIN_IMAGE_NONE     = 0, // id 0, unknown, not asked for yet (Get asks), failed, over the cap, no version map rows on this build, or the library is off
	PLUGIN_IMAGE_WAITING  = 1, // asked for, being read
	PLUGIN_IMAGE_READY    = 2, // Get returns a texture
	PLUGIN_IMAGE_NO_IMAGE = 3, // the item or building resolved and has no image
};

enum PluginImageSet : uint32_t
{
	PLUGIN_IMAGE_SET_ITEMS     = 1u << 0,
	PLUGIN_IMAGE_SET_BUILDINGS = 1u << 1,
};

struct IPluginImages
{
	// Any thread. Never waits for the game. The same name or path always gives the same id,
	// so ask once and keep it. These only hand out the id; Get is what asks for the image.
	// An item with no unique name (the Ammo item and the building blueprints, for example) is
	// asked for by the name of its data asset: the asset name, the class name or the default
	// object's name ("I_X", "I_X_C" or "Default__I_X_C"), in any case. A unique name wins over
	// an asset name. A name the game never set names no item: "" returns 0 (State is NONE), and
	// "None" (any case) returns an id that ends as PLUGIN_IMAGE_NO_IMAGE once Get has asked for it.
	PluginImageId (*Item)(const IPluginSelf* self, const char* uniqueItemName);
	PluginImageId (*Path)(const IPluginSelf* self, const char* textureObjectPath); // "/Game/.../T_X.T_X"

	// Game thread only (returns 0 and logs once elsewhere). Keeps no pointer.
	// The same id as Path gives for the texture's object path.
	PluginImageId (*FromTexture)(const IPluginSelf* self, SDK::UTexture2D* texture);

	// Any thread, render callbacks included. Null until READY. Valid for this frame only:
	// pass it straight to Image or DL_AddImage and never keep it.
	// Marks the image as seen, and asks for it again if it was evicted.
	PluginTextureHandle (*Get)(PluginImageId id);
	int (*State)(PluginImageId id); // a PluginImageState

	// The sets this plugin draws from, for background preload (PluginImageSet
	// bits). 0 clears. Dropped when the plugin unloads.
	void (*UseSets)(const IPluginSelf* self, uint32_t sets);

	// Any thread, no lock. The one id for the image that id names: for an id from
	// Item, the id of its texture path once the item has been resolved, and the
	// id unchanged before that. A path id, PLUGIN_IMAGE_NONE (0) and an unknown
	// id come back unchanged. Two ids name the same image when their Canonical
	// values are equal.
	PluginImageId (*Canonical)(PluginImageId id);

	// Any thread, render callbacks included. Get for an image drawn at pixelSize screen pixels on
	// its longer side (a whole number). Once pixelSize has been asked for steadily (about half a
	// second of frames at the same size; a size that keeps changing never qualifies) the loader makes a
	// copy of the stored picture resampled to exactly that size and keeps it. From then on this
	// returns that copy, and sets *outWidth and *outHeight (either may be null) to its size in
	// pixels: draw it at that size, 1:1, with the same uv range 0..1. Until the copy is ready, for
	// a pixelSize of 0 or less, and for a pixelSize of 256 or more, it returns what Get returns and
	// sets *outWidth and *outHeight to 0: draw it scaled into your box as before. Same lifetime
	// rules as Get: valid for this frame only. Copies are dropped when not drawn for a while and
	// when the image is evicted, and then the answer is the stored picture again.
	PluginTextureHandle (*GetSized)(PluginImageId id, int pixelSize, int* outWidth, int* outHeight);
};

static_assert(sizeof(PluginImageId) == 4, "v77 layout");
static_assert(offsetof(IPluginImages, Item)        ==  0, "v77 layout");
static_assert(offsetof(IPluginImages, Path)        ==  8, "v77 layout");
static_assert(offsetof(IPluginImages, FromTexture) == 16, "v77 layout");
static_assert(offsetof(IPluginImages, Get)         == 24, "v77 layout");
static_assert(offsetof(IPluginImages, State)       == 32, "v77 layout");
static_assert(offsetof(IPluginImages, UseSets)     == 40, "v77 layout");
static_assert(offsetof(IPluginImages, Canonical)   == 48, "v77 layout");
static_assert(offsetof(IPluginImages, GetSized)    == 56, "v77 layout");
static_assert(sizeof(IPluginImages)                == 64, "v77 layout");

// v79 -- authority side. Fired on the game thread for a connected client whose
// mod loader reported its feature list ("$ML:feat"): once when the list first
// arrives and again each time the client sends a changed one, at most once per
// second per player (a list that arrives sooner is held and acted on when the
// second is over). playerController is that client's controller, valid for this
// call only. From here a server
// plugin can call SetRulesForConnection for that player. A client with an older
// loader that sends no list never fires it, and a plugin that registers later is
// not told about clients that reported before.
typedef void (*PluginClientFeaturesCallback)(void* playerController);

// v79 -- authority side. Fired on the game thread, at most once per join, for a
// connected client whose mod loader or a mod is older than the minimums the
// server set with SetVersionMinimums. playerController is that client's
// controller, valid for this call only. plainReason is one line of plain words
// for the player, valid for this call only (copy it). The loader only reports:
// it never removes anyone, so the plugin decides what to do (an admin may be
// exempt) and does the removal itself.
typedef void (*PluginClientBelowMinimumCallback)(void* playerController, const char* plainReason);

// v79 -- admin prompt, authority side. Fired on the game thread, from the tick and
// outside all locks, when the player behind playerController answered the prompt
// AskAdmin opened: notMe is false and code is what they typed (1 to 64 bytes,
// no control characters), or notMe is true and code is "" (they chose "not me").
// playerController and code are valid for this call only (copy the code if it is
// needed later). The loader does not judge the code: the plugin does, and
// answers with AdminMessage. The loader never logs a code and clears its own
// queued copy once the callbacks have run; it cannot reach copies in network
// buffers or the one the plugin keeps. It allows one answer per 500 ms per player
// and sets no limit on attempts: a plugin counts wrong codes itself and, after a
// few, closes the prompt with AdminMessage(close = true).
typedef void (*PluginAdminAnswerCallback)(void* playerController, bool notMe, const char* code);

// v79 -- the rules a server sends to its clients' mod loaders, which switch a
// feature off on the client when a rule denies it. Authority only: on any other
// process (and on a generic build, where the table itself is null) a call warns
// once and does nothing or returns false. Every function runs on the game
// thread (Tick, or a callback fired from it); callbacks run there too.
//
// The text calls take one rule per line:
//     # comment (a line starting with # or ;, and blank lines, are skipped)
//     default=allow|deny        what a feature with no rule gets; once
//     message=<one line>        written to the player's ModLoader.log when a feature is off; once
//     Plugin.feature=allow|deny one feature of one mod
//     Plugin.*=allow|deny       every feature of one mod
// A key splits at its first dot, so a plugin whose own name contains a dot cannot
// be addressed in the text (its rows would never match).
// They return true when the text was read and applied, and false when it was
// not: the text is then left as it was, and, when error is not null and
// errorSize is more than 0, error holds a NUL-terminated "line N: ..." reason
// cut to errorSize; error may be null. Empty or null text is a set that allows
// everything. The rules reach every client that reported its features at once,
// with no further call.
//
// SetRules is the set for every connection that has none of its own.
// SetRulesForConnection is that player's own set, which replaces the global one
// for them whole (default, message and rows). The host console list
// ("features hostoff", "features hostmessage") is added to the global set only,
// so it does not reach a connection with a set of its own. ClearConnection puts
// the player back on the global set. A player's own set is forgotten when the
// player disconnects or the world ends. SetRulesForConnection is false (error:
// "no connection for this player controller") for the listen host's own
// controller and for a controller that is gone.
//
// v79 -- minimum versions. SetVersionMinimums takes one rule per line, read the
// same way (error, return value, empty or null text = all off):
//     # comment
//     loader=1.27.0            the oldest ModLoader allowed; empty = off
//     RuptureTimer=0.11.0      the oldest version of one mod (name ignores case)
//     ProductionViewer=wire    the player's copy must be one the wire check accepts
// A version is [v]N.N[.N[.N]], optionally followed by - or + and text. The text
// is ignored when versions are compared: 1.26.0-dev.3 counts as 1.26.0, so it is
// below 1.27.0. A dev build (a version the loader cannot read), a mod the player
// does not have and a vanilla player (no mod loader) are never below. A client
// whose loader is too old to report its version counts as below a set loader
// minimum after 30 seconds with no report; time the game stalled (more than 2
// seconds between engine ticks, a level load for example) does not count toward
// the 30. When a client is below,
// RegisterOnClientBelowMinimum's
// callback fires once for that join, from the tick, outside all locks. Changing
// the table checks the clients already connected that have not fired yet.
//
// v79 -- GetClientFeatures reads what one client's loader reported, as LF-separated
// text: a first line "loader=<build tag> interface=<plugin interface version>",
// then one line "<Plugin>.<featureId>=on|off" for each feature it reported.
struct IPluginHostRules
{
	bool (*SetRules)(const char* text, char* error, size_t errorSize);
	bool (*SetRulesForConnection)(void* playerController, const char* text, char* error, size_t errorSize);
	void (*ClearConnection)(void* playerController);
	void (*RegisterOnClientFeatures)(const IPluginSelf* self, PluginClientFeaturesCallback callback);
	void (*UnregisterOnClientFeatures)(const IPluginSelf* self, PluginClientFeaturesCallback callback);
	// v79 -- version minimums (see above). true = text read and stored; false =
	// text left as it was, error holds "line N: ...". Not authority: false.
	bool (*SetVersionMinimums)(const char* text, char* error, size_t errorSize);
	void (*RegisterOnClientBelowMinimum)(const IPluginSelf* self, PluginClientBelowMinimumCallback callback);
	void (*UnregisterOnClientBelowMinimum)(const IPluginSelf* self, PluginClientBelowMinimumCallback callback);
	// v79 -- the client's reported loader and features as text (see above). Game
	// thread, authority only. Returns the full text length without the NUL, and
	// writes the text NUL-terminated and cut to size; buf may be null with size 0
	// to measure. -1: not authority, no connection for this controller (the listen
	// host's own, or one that is gone), or the client sent no report (an older
	// loader, or no mod loader).
	int (*GetClientFeatures)(void* playerController, char* buf, size_t size);
	// v79 -- admin prompt. Authority only, game thread. AskAdmin opens a prompt on
	// that player's screen asking for an admin code. true = the request was sent;
	// false = not authority, no connection for this controller (the listen host's
	// own, or one that is gone), or the player's loader sent no feature report
	// (an older loader, or no mod loader: it has no prompt to open). Asking again
	// while a prompt is open reopens it. Only a player that was asked can answer:
	// an answer from anyone else is dropped. The answer reaches the callbacks of
	// RegisterOnAdminAnswer, at most one per half second per player. The
	// player's loader does not show a new ask for 60 seconds after the player
	// dismissed the prompt (the call still returns true).
	bool (*AskAdmin)(void* playerController);
	// Shows one line of text (cut to 200 bytes; control characters become spaces)
	// in that player's open prompt. close = false: the prompt stays open for
	// another try. close = true: the prompt shows the line and closes. true = sent;
	// false = not authority, no connection, no feature report, text null, or the
	// player has no open prompt (never asked, or already closed).
	bool (*AdminMessage)(void* playerController, const char* text, bool close);
	// The callback gets at most one answer per 500 ms per player and the loader sets
	// no attempt limit: count wrong codes in the plugin and close the prompt
	// (AdminMessage with close) after a few.
	void (*RegisterOnAdminAnswer)(const IPluginSelf* self, PluginAdminAnswerCallback callback);
	void (*UnregisterOnAdminAnswer)(const IPluginSelf* self, PluginAdminAnswerCallback callback);
};

static_assert(offsetof(IPluginHostRules, SetRules)                       ==   0, "v79 layout");
static_assert(offsetof(IPluginHostRules, SetRulesForConnection)          ==   8, "v79 layout");
static_assert(offsetof(IPluginHostRules, ClearConnection)                ==  16, "v79 layout");
static_assert(offsetof(IPluginHostRules, RegisterOnClientFeatures)       ==  24, "v79 layout");
static_assert(offsetof(IPluginHostRules, UnregisterOnClientFeatures)     ==  32, "v79 layout");
static_assert(offsetof(IPluginHostRules, SetVersionMinimums)             ==  40, "v79 layout");
static_assert(offsetof(IPluginHostRules, RegisterOnClientBelowMinimum)   ==  48, "v79 layout");
static_assert(offsetof(IPluginHostRules, UnregisterOnClientBelowMinimum) ==  56, "v79 layout");
static_assert(offsetof(IPluginHostRules, GetClientFeatures)              ==  64, "v79 layout");
static_assert(offsetof(IPluginHostRules, AskAdmin)                       ==  72, "v79 layout");
static_assert(offsetof(IPluginHostRules, AdminMessage)                   ==  80, "v79 layout");
static_assert(offsetof(IPluginHostRules, RegisterOnAdminAnswer)          ==  88, "v79 layout");
static_assert(offsetof(IPluginHostRules, UnregisterOnAdminAnswer)        ==  96, "v79 layout");
static_assert(sizeof(IPluginHostRules)                                   == 13 * sizeof(void*), "v79 layout");

// ---------------------------------------------------------------------------
// IPluginRegistry (v80) -- questions about the other plugins
// ---------------------------------------------------------------------------
//
// Read-only. Every build target.
//
// GetPluginVersion asks whether a plugin is loaded and enabled, and which
// version it is. name is the plugin's PluginInfo name, compared without regard
// to case. On true, out holds the version as NUL-terminated text and cap is its
// size in bytes. True only while the plugin is running: a plugin that is not
// there, is disabled, was unloaded (the overlay's RELOAD button unloads a
// plugin before it loads it again), is part-way through a shutdown or reload, or
// was switched off after a crash returns false, and out is left as an empty string. Also false for a null or
// empty name, and when cap is too small for the whole version: out is then
// empty, never a cut version, so a buffer of 64 bytes is always enough. out may
// be null to ask only whether the plugin is running.
//
// Call it from Tick, or from PluginInit for a plugin that was running already;
// not from a render callback, because it takes the plugin list's lock and a
// reload holds that lock while it waits for running render callbacks to finish.
// It never touches a game object, a file or the heap. A plugin that has not
// finished its own PluginInit (the caller included) reads as not loaded. No
// pointer is returned, so nothing the caller holds can go stale. The answer is
// true for the instant of the call: the plugin can be reloaded a moment later,
// so ask again each time it matters (every few seconds, not once at start).
//
// A plugin that declares interface 80 is refused by an older loader, so the
// pointer is there whenever the plugin runs (null on a generic build; check it):
//
//     char version[64];
//     if (hooks->Registry && hooks->Registry->GetPluginVersion("BetterCheats", version, sizeof(version))) { ... }
//
// GetDeclaredFeatures copies the features the running plugins declare (the
// ones the loader lists under "features") into buf as UTF-8 text. It returns
// the full length of the text without the terminating NUL, writes the text
// NUL-terminated and cut to size, and with a null buf and a size of 0 only
// measures, so a caller can ask for the length first and allocate. It returns
// -1 only before the loader has finished starting the plugins. Call it from
// Tick, not from PluginInit: during startup every plugin is still initialising,
// so a PluginInit call gets -1. Never call it from a render callback.
//
// The text is the same as the file Logs\declared-features.v1.txt, except that
// the file is a snapshot written once the plugins have started and again after
// a reload, while the accessor is always live. Plugins that load in the preload
// stage are not listed. Fields are separated by a tab, rows by a line feed:
//
//     format<TAB>1
//     kind<TAB>declared-features
//     game_cl<TAB><game CL>
//     loader<TAB><loader version>
//     plugin<TAB><name><TAB><version>                         one per running plugin
//     feature<TAB><plugin><TAB><id><TAB><on|off><TAB><title>  one per declared feature
//
// "on" means the feature is on in this running game build (not switched off for
// it). A plugin name can hold a space, so split a row on tabs only. Titles have
// tabs and other control characters turned into spaces and are cut to 80 bytes
// at a UTF-8 character boundary. Rows are sorted by plugin, then id, without
// regard to case.
//
// GetFeatureCatalog copies the plugin catalog, the project's own list of
// plugins and the features they declare, into buf as UTF-8 text, with the same
// convention as GetDeclaredFeatures: it returns the full length without the
// terminating NUL, writes the text NUL-terminated and cut to size (a cut can
// fall inside a character, so measure first and allocate), and with a null buf
// and a size of 0 only measures. It returns -1 when the loader holds no
// verified catalog: nothing has been published or fetched yet, the cached file
// is missing or failed its check, and always on a server build for now. Call it
// from Tick, like the other two. It touches no game object and no file, but
// keep it out of render callbacks all the same.
//
// The catalog is published by the project's CI next to the version object map
// and signed with the same key. The loader checks the signature, fetches it
// once per launch, keeps the last good copy on disk and refuses an older
// file, so the text is a snapshot of the last verified file. It can be older
// than the plugin set that is running, and a feature the catalog lists need
// not be one a running plugin declares: compare with GetDeclaredFeatures for
// what is running now. Until a catalog is published the accessor returns -1.
// An older loader (interface below 80) has no GetFeatureCatalog member, and
// refuses a plugin that declares 80, so a plugin that gets this far has it.
//
// The rows are tab-separated like GetDeclaredFeatures, but the header rows
// and the <off> field differ (<off> names the builds a feature is off in,
// where GetDeclaredFeatures says on or off for the running build), so read
// them with a parser of their own, in this order:
//
//     format<TAB>1
//     seq<TAB><n>                                              the catalog's own number, rising
//     kind<TAB>plugin-catalog
//     plugin<TAB><name><TAB><version>                          one per plugin
//     feature<TAB><plugin><TAB><id><TAB><off><TAB><title>      one per feature
//
// <off> is "-" when the feature is on in every game build, "*" when it is off
// in every build, or the game CLs it is off in (decimal, ascending, separated
// by commas, no spaces). Split a row on tabs only: a plugin name can hold a
// space.
struct IPluginRegistry
{
	bool (*GetPluginVersion)(const char* name, char* out, size_t cap);
	int  (*GetDeclaredFeatures)(char* buf, size_t size);
	int  (*GetFeatureCatalog)(char* buf, size_t size);    // v80, appended after GetDeclaredFeatures
};

static_assert(offsetof(IPluginRegistry, GetPluginVersion)    == 0 * sizeof(void*), "v80 layout");
static_assert(offsetof(IPluginRegistry, GetDeclaredFeatures) == 1 * sizeof(void*), "v80 layout");
static_assert(offsetof(IPluginRegistry, GetFeatureCatalog)   == 2 * sizeof(void*), "v80 layout");
static_assert(sizeof(IPluginRegistry)                        == 3 * sizeof(void*), "v80 layout");

// IPluginConfigAdmin lists, reads and changes the settings that running plugins
// declare in their config schema, and nothing else: no undeclared key and no
// file named by the caller. Call all three on the game thread, from Tick, never
// from a render callback.
//
// ListSettings and GetSetting use GetDeclaredFeatures' text convention: they
// return the full length without the terminating NUL, write the text
// NUL-terminated and cut to size, and with a null buf and a size of 0 only
// measure. A negative return is one of the codes below.
//
// ListSettings rows are UTF-8, fields separated by a tab, rows by a line feed.
// A setting row is one line, wrapped here:
//
//     format<TAB>1
//     kind<TAB>config-settings
//     plugin<TAB><name><TAB><version>                         one per running plugin with a schema
//     setting<TAB><plugin><TAB><section><TAB><key><TAB><type><TAB><flags><TAB>
//         <min><TAB><max><TAB><default><TAB><value><TAB><choices><TAB><description>
//
// <type> is string, integer, float, boolean, keybind or choice. <flags> is "-"
// or a comma list of secret, restart (a change takes effect after a restart),
// readonly (it cannot be set here) and hasvalue (a secret whose value, as the
// declaring plugin's ReadString gives it, is not empty; an ini without the key
// gives the schema default). A secret's <default> and <value> are empty. <min>
// and <max> are "-" when there is no range.
// <choices> are joined with '|', "-" for any other type. <description> is the
// text before the first '|', without its leading [secret] and [restart] tags. In
// every text field a backslash, tab, CR and LF are written \\, \t, \r and \n:
// split on real tabs and line feeds first, then unescape each field. Plugins are
// sorted by name without regard to case, settings kept in schema order, and
// Hidden entries are left out.
//
// A setting is secret if it is tagged [secret], if its key contains
// "password", "apikey", "secret" or "token", or if it is a String whose key
// ends in "key", all without regard to case.
//
// GetSetting gives one value, unescaped, as the declaring plugin's ReadString
// would. Into a smaller buffer it is cut as ReadString cuts it, never inside a
// UTF-8 character.
//
// SetSetting returns 0 when it changed the value, 1 when it already was that
// value, or a code below. An integer or float is compared as the number the
// declaring plugin's ReadInt or ReadFloat gives, and stored text that is no
// number never matches; anything else is compared as text. For a secret it
// never returns 1: any value it accepts returns 0, and a real set writes it and
// tells of it as a change, so the answer does not show what is stored.
// The declaring plugin hears of a change through its change callbacks. A value is refused
// rather than adjusted: one outside its type or range, one with a control
// character, a String of 768 bytes or more, one with a space at either end or
// inside a pair of surrounding quotes, and one the plugin's ini cannot hold.
// With PLUGIN_CONFIG_SET_CHECK_ONLY it answers as a real set would, writes
// nothing and tells nobody (a failing write only shows on a real set).
//
// caller is the calling plugin's own self, as PluginInit received it. The loader
// only reads its name, to say in its log who made a change or a refused call.
// Null is accepted and logged as "?". The pointer is not checked: pass the
// plugin's own self or null.
#define PLUGIN_CONFIG_SET_CHECK_ONLY 0x1u

#define PLUGIN_CONFIG_ADMIN_NOT_READY    (-1)  // before the plugins have started
#define PLUGIN_CONFIG_ADMIN_NO_PLUGIN    (-2)  // no running plugin of that name with a schema
#define PLUGIN_CONFIG_ADMIN_NO_SETTING   (-3)  // not in its schema
#define PLUGIN_CONFIG_ADMIN_BAD_VALUE    (-4)
#define PLUGIN_CONFIG_ADMIN_REFUSED      (-5)  // Get of a secret; Set of a keybind or hidden entry; unknown flags
#define PLUGIN_CONFIG_ADMIN_WRITE_FAILED (-6)
#define PLUGIN_CONFIG_ADMIN_WRONG_THREAD (-7)
#define PLUGIN_CONFIG_ADMIN_BUSY         (-8)  // SetSetting from inside a change callback

struct IPluginConfigAdmin
{
	int (*ListSettings)(char* buf, size_t size);
	int (*GetSetting)(const char* plugin, const char* section, const char* key, char* out, size_t size);
	int (*SetSetting)(const IPluginSelf* caller, const char* plugin, const char* section,
	                  const char* key, const char* value, unsigned flags);
};

static_assert(offsetof(IPluginConfigAdmin, ListSettings) == 0 * sizeof(void*), "v85 layout");
static_assert(offsetof(IPluginConfigAdmin, GetSetting)   == 1 * sizeof(void*), "v85 layout");
static_assert(offsetof(IPluginConfigAdmin, SetSetting)   == 2 * sizeof(void*), "v85 layout");
static_assert(sizeof(IPluginConfigAdmin)                 == 3 * sizeof(void*), "v85 layout");

struct IPluginHooks
{
	IPluginSpawnerHooks*   Spawner;        // v14
	IPluginHookUtils*  Hooks;    // v14
	IPluginMemoryUtils*    Memory;         // v14
	IPluginEngineEvents*   Engine;         // v14
	IPluginWorldEvents*    World;          // v14
	IPluginPlayerEvents* Players;        // v14
	IPluginActorEvents*    Actors;       // v14
	IPluginInputEvents*    Input;          // v15 — client only, null on server
	IPluginUIEvents*  UI;          // v15 — client only, null on server
	IPluginHUDEvents*      HUD;// v16 — client only, null on server
	IPluginNetworkChannel* Network;   // v17 — server+client; null on generic
	IPluginNativePointers* NativePointers; // v21
	IPluginHttpServer*     HttpServer;     // v22 — server only, null on client/generic
	IPluginNetModeInfo*    NetMode;          // v36 — server + client; null on generic
	IPluginTextUtils*      Text;             // FText localization helpers (AsLocalizable_Advanced, Conv_TextToString)
	IPluginImGuiTextures*  ImGuiTextures;    // v37 — client only; null on server/generic
	IPluginSplash*         Splash;           // v40 — client only; null on server/generic
	IPluginCraftingEvents* Crafting;       // v44 -- appended at end to preserve layout for v42/v43 plugins
	IPluginObjectWalker*   ObjectWalker;   // v47 -- appended at end, do not relocate
	IPluginDelegateHook*   Delegate;       // v47 -- appended at end, do not relocate
	IPluginObjectProperties* ObjectProperties; // v47 -- appended at end, do not relocate
	IPluginConsole*        Console;         // v63 -- appended at end, do not relocate
	IPluginGameMenu*       GameMenu;        // v64 -- client only, null on server/generic; appended at end, do not relocate
	IPluginPak*            Pak;             // v67 -- all builds; appended at end, do not relocate
	// Raise PLUGIN_NEEDS_INTERFACE to 77 to use Images, 79 for HostRules, 80 for Registry,
	// 85 for ConfigAdmin.
#if PLUGIN_NEEDS_INTERFACE >= 77
	IPluginImages*         Images;          // v77 -- client only, null on server/generic; appended at end, do not relocate
#endif
#if PLUGIN_NEEDS_INTERFACE >= 79
	IPluginHostRules*      HostRules;       // v79 -- server and client builds, null on generic; absent below v79; appended at end, do not relocate
#endif
#if PLUGIN_NEEDS_INTERFACE >= 80
	IPluginRegistry*       Registry;        // v80 -- every build; absent below v80; appended at end, do not relocate
#endif
#if PLUGIN_NEEDS_INTERFACE >= 85
	IPluginConfigAdmin*    ConfigAdmin;     // v85 -- every build; absent below v85; appended at end, do not relocate
#endif
};

static_assert(offsetof(IPluginHooks, Pak)    == 184, "v67 layout");
#if PLUGIN_NEEDS_INTERFACE >= 77
static_assert(offsetof(IPluginHooks, Images) == 192, "v77 starts where v67 ended");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 79
static_assert(offsetof(IPluginHooks, HostRules) == 200, "v79 starts where v77 ended");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 80
static_assert(offsetof(IPluginHooks, Registry)  == 208, "v80 starts where v79 ended");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 85
static_assert(offsetof(IPluginHooks, ConfigAdmin) == 216, "v85 starts where v80 ended");
#endif

// ---------------------------------------------------------------------------
// Optional newer members (v80)
//
// A plugin that declares its need as N may still use a member added after N when the
// running loader has it. The member itself is hidden below the need, so the accessor is
// the only door: it exists only when PLUGIN_OPTIONAL_INTERFACE is at least the member's
// level, and returns nullptr unless the loader reported that level (PluginHostHas). It
// reads the slot at the member's frozen offset. Where the member is visible (a level the
// plugin needs, or the loader's own host build) the offset is checked against it, so a
// wrong number cannot compile.
//
//   PLUGIN_EXPORT_HOST_INFO()                      // once, in one .cpp file
//   if (IPluginRegistry* reg = PluginOptRegistry(self->hooks)) { ... }   // null on an older loader
// ---------------------------------------------------------------------------
constexpr size_t PLUGIN_OPT_OFFSET_IMAGES                 = 192;    // IPluginHooks::Images, v77
constexpr size_t PLUGIN_OPT_OFFSET_ADD_TEXTURED_TRIANGLES = 2048;   // IModLoaderImGui::DL_AddTexturedTriangles, v78
constexpr size_t PLUGIN_OPT_OFFSET_HOST_RULES             = 200;    // IPluginHooks::HostRules, v79
constexpr size_t PLUGIN_OPT_OFFSET_REGISTRY               = 208;    // IPluginHooks::Registry, v80
constexpr size_t PLUGIN_OPT_OFFSET_SERVER_ADDRESS         = 128;    // IPluginNetworkChannel::GetServerAddress, v80
constexpr size_t PLUGIN_OPT_OFFSET_HOST_RULES_STATE       = 136;    // IPluginNetworkChannel::GetHostRulesState, v81
constexpr size_t PLUGIN_OPT_OFFSET_HOST_DENIED            = 144;    // IPluginNetworkChannel::IsDeniedByHost, v82
constexpr size_t PLUGIN_OPT_OFFSET_SEND_TO_SERVER_PLUGIN  = 152;    // IPluginNetworkChannel::SendPacketToServerPlugin, v83
constexpr size_t PLUGIN_OPT_OFFSET_SEND_TO_CLIENT_PLUGIN  = 160;    // IPluginNetworkChannel::SendPacketToClientPlugin, v83

#if PLUGIN_NEEDS_INTERFACE >= 77
static_assert(offsetof(IPluginHooks, Images) == PLUGIN_OPT_OFFSET_IMAGES, "optional offset: Images");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 78
static_assert(offsetof(IModLoaderImGui, DL_AddTexturedTriangles) == PLUGIN_OPT_OFFSET_ADD_TEXTURED_TRIANGLES, "optional offset: DL_AddTexturedTriangles");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 79
static_assert(offsetof(IPluginHooks, HostRules) == PLUGIN_OPT_OFFSET_HOST_RULES, "optional offset: HostRules");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 80
static_assert(offsetof(IPluginHooks, Registry) == PLUGIN_OPT_OFFSET_REGISTRY, "optional offset: Registry");
static_assert(offsetof(IPluginNetworkChannel, GetServerAddress) == PLUGIN_OPT_OFFSET_SERVER_ADDRESS, "optional offset: GetServerAddress");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 81
static_assert(offsetof(IPluginNetworkChannel, GetHostRulesState) == PLUGIN_OPT_OFFSET_HOST_RULES_STATE, "optional offset: GetHostRulesState");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 82
static_assert(offsetof(IPluginNetworkChannel, IsDeniedByHost) == PLUGIN_OPT_OFFSET_HOST_DENIED, "optional offset: IsDeniedByHost");
#endif
#if PLUGIN_NEEDS_INTERFACE >= 83
static_assert(offsetof(IPluginNetworkChannel, SendPacketToServerPlugin) == PLUGIN_OPT_OFFSET_SEND_TO_SERVER_PLUGIN, "optional offset: SendPacketToServerPlugin");
static_assert(offsetof(IPluginNetworkChannel, SendPacketToClientPlugin) == PLUGIN_OPT_OFFSET_SEND_TO_CLIENT_PLUGIN, "optional offset: SendPacketToClientPlugin");
#endif

constexpr size_t PLUGIN_OPT_OFFSET_CONFIG_ON_CHANGED      = 80;     // IPluginConfig::RegisterOnChanged, v85
constexpr size_t PLUGIN_OPT_OFFSET_CONFIG_OFF_CHANGED     = 88;     // IPluginConfig::UnregisterOnChanged, v85
constexpr size_t PLUGIN_OPT_OFFSET_CONFIG_ADMIN           = 216;    // IPluginHooks::ConfigAdmin, v85
static_assert(offsetof(IPluginConfig, ValidateConfig) == 72, "v70 layout");
#if PLUGIN_NEEDS_INTERFACE >= 85
static_assert(offsetof(IPluginConfig, RegisterOnChanged) == PLUGIN_OPT_OFFSET_CONFIG_ON_CHANGED, "optional offset: RegisterOnChanged");
static_assert(offsetof(IPluginConfig, UnregisterOnChanged) == PLUGIN_OPT_OFFSET_CONFIG_OFF_CHANGED, "optional offset: UnregisterOnChanged");
static_assert(offsetof(IPluginHooks, ConfigAdmin) == PLUGIN_OPT_OFFSET_CONFIG_ADMIN, "optional offset: ConfigAdmin");
static_assert(sizeof(IPluginConfig) == 12 * sizeof(void*), "v85 layout");
#else
static_assert(sizeof(IPluginConfig) == 10 * sizeof(void*), "v70 layout");
#endif

// The slot of a table at a byte offset, read only after PluginHostHas said the table has it.
template<class T>
inline T PluginOptSlot(const void* table, size_t offset)
{
	return *reinterpret_cast<const T*>(static_cast<const char*>(table) + offset);
}

#if PLUGIN_OPTIONAL_INTERFACE >= 77
// IPluginHooks::Images. Client only, null on server/generic as the member is.
inline IPluginImages* PluginOptImages(const IPluginHooks* hooks)
{
	return (hooks && PluginHostHas(77)) ? PluginOptSlot<IPluginImages*>(hooks, PLUGIN_OPT_OFFSET_IMAGES) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 78
typedef PluginDrawResult (*PluginAddTexturedTrianglesFunc)(PluginDrawList dl, PluginTextureHandle tex,
	const PluginDrawVertex* vertices, uint32_t vertex_count,
	const PluginDrawIndex* indices, uint32_t index_count);

// IModLoaderImGui::DL_AddTexturedTriangles.
inline PluginAddTexturedTrianglesFunc PluginOptDL_AddTexturedTriangles(const IModLoaderImGui* imgui)
{
	return (imgui && PluginHostHas(78)) ? PluginOptSlot<PluginAddTexturedTrianglesFunc>(imgui, PLUGIN_OPT_OFFSET_ADD_TEXTURED_TRIANGLES) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 79
// IPluginHooks::HostRules. Null on a generic build as the member is.
inline IPluginHostRules* PluginOptHostRules(const IPluginHooks* hooks)
{
	return (hooks && PluginHostHas(79)) ? PluginOptSlot<IPluginHostRules*>(hooks, PLUGIN_OPT_OFFSET_HOST_RULES) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 80
typedef int (*PluginGetServerAddressFunc)(char* buf, size_t size);

// IPluginHooks::Registry.
inline IPluginRegistry* PluginOptRegistry(const IPluginHooks* hooks)
{
	return (hooks && PluginHostHas(80)) ? PluginOptSlot<IPluginRegistry*>(hooks, PLUGIN_OPT_OFFSET_REGISTRY) : nullptr;
}

// IPluginNetworkChannel::GetServerAddress.
inline PluginGetServerAddressFunc PluginOptServerAddress(const IPluginNetworkChannel* network)
{
	return (network && PluginHostHas(80)) ? PluginOptSlot<PluginGetServerAddressFunc>(network, PLUGIN_OPT_OFFSET_SERVER_ADDRESS) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 81
typedef int (*PluginGetHostRulesStateFunc)();

// IPluginNetworkChannel::GetHostRulesState.
inline PluginGetHostRulesStateFunc PluginOptHostRulesState(const IPluginNetworkChannel* network)
{
	return (network && PluginHostHas(81)) ? PluginOptSlot<PluginGetHostRulesStateFunc>(network, PLUGIN_OPT_OFFSET_HOST_RULES_STATE) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 82
typedef int (*PluginIsDeniedByHostFunc)(const IPluginSelf* self);

// IPluginNetworkChannel::IsDeniedByHost. Null on an older loader: take it as "not turned off".
inline PluginIsDeniedByHostFunc PluginOptHostDenied(const IPluginNetworkChannel* network)
{
	return (network && PluginHostHas(82)) ? PluginOptSlot<PluginIsDeniedByHostFunc>(network, PLUGIN_OPT_OFFSET_HOST_DENIED) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 83
typedef int (*PluginSendToServerPluginFunc)(const IPluginSelf* self, const char* targetPlugin,
	const char* typeTag, const uint8_t* data, size_t size);
typedef int (*PluginSendToClientPluginFunc)(void* playerController, const IPluginSelf* self, const char* targetPlugin,
	const char* typeTag, const uint8_t* data, size_t size);

// IPluginNetworkChannel::SendPacketToServerPlugin and SendPacketToClientPlugin. Null on an older loader.
inline PluginSendToServerPluginFunc PluginOptSendToServerPlugin(const IPluginNetworkChannel* network)
{
	return (network && PluginHostHas(83)) ? PluginOptSlot<PluginSendToServerPluginFunc>(network, PLUGIN_OPT_OFFSET_SEND_TO_SERVER_PLUGIN) : nullptr;
}

inline PluginSendToClientPluginFunc PluginOptSendToClientPlugin(const IPluginNetworkChannel* network)
{
	return (network && PluginHostHas(83)) ? PluginOptSlot<PluginSendToClientPluginFunc>(network, PLUGIN_OPT_OFFSET_SEND_TO_CLIENT_PLUGIN) : nullptr;
}
#endif

#if PLUGIN_OPTIONAL_INTERFACE >= 85
typedef void (*PluginConfigOnChangedFunc)(const IPluginSelf* self, PluginConfigChangedCallback callback);

// IPluginConfig::RegisterOnChanged and UnregisterOnChanged. Null on an older loader.
inline PluginConfigOnChangedFunc PluginOptConfigOnChanged(const IPluginConfig* config)
{
	return (config && PluginHostHas(85)) ? PluginOptSlot<PluginConfigOnChangedFunc>(config, PLUGIN_OPT_OFFSET_CONFIG_ON_CHANGED) : nullptr;
}

inline PluginConfigOnChangedFunc PluginOptConfigOffChanged(const IPluginConfig* config)
{
	return (config && PluginHostHas(85)) ? PluginOptSlot<PluginConfigOnChangedFunc>(config, PLUGIN_OPT_OFFSET_CONFIG_OFF_CHANGED) : nullptr;
}

// IPluginHooks::ConfigAdmin. Null on an older loader.
inline IPluginConfigAdmin* PluginOptConfigAdmin(const IPluginHooks* hooks)
{
	return (hooks && PluginHostHas(85)) ? PluginOptSlot<IPluginConfigAdmin*>(hooks, PLUGIN_OPT_OFFSET_CONFIG_ADMIN) : nullptr;
}
#endif

// ---------------------------------------------------------------------------
// Plugin build target
// ---------------------------------------------------------------------------
enum PluginTarget : int
{
    PLUGIN_TARGET_CLIENT = 0,
    PLUGIN_TARGET_SERVER = 1,
};

#define PLUGIN_TARGET_CLIENT_ONLY  PLUGIN_TARGET_CLIENT
#define PLUGIN_TARGET_SERVER_ONLY  PLUGIN_TARGET_SERVER

// ---------------------------------------------------------------------------
// Plugin metadata and identity
// ---------------------------------------------------------------------------
// v72. The game build (Perforce changelist, the CL-<n> of the exe's
// ProductVersion) that the Game-SDK this plugin compiles was generated from.
// The Plugin SDK's PluginGameBuild.props defines it, from the plugin's
// PluginGameBuiltCL property (its project, its Shared.props, or
// /p:PluginGameBuiltCL=<CL> on the build) or else the Game-SDK's
// build_cl.txt; 0 = not known. PLUGIN_MAP_MIGRATED needs it set.
#ifndef PLUGIN_GAME_BUILT_CL
#define PLUGIN_GAME_BUILT_CL 0u
#endif

// v72. PluginInfo::mapFlags.
enum PluginMapFlags : uint32_t
{
    // Everything this plugin reads from the game per build comes from the
    // loader: its game functions through the version map, its game-class
    // members through ResolveField, its struct sizes through a size row (live
    // for an array it steps through, checked for a struct it copies), and the
    // Game-SDK globals through GetSdkGlobals. Only such a plugin may run on a
    // game build other than gameBuiltCL.
    PLUGIN_MAP_MIGRATED = 1u << 0,

    // v83. "I handle being turned off as a whole by the joined server"
    // (IsDeniedByHost reads 1). Setting it promises that for as long as that
    // lasts, nothing the plugin's hooks do changes the game: each detour only
    // calls its original and hands back the result (or its effect sits behind
    // a feature that is now off, or a per-call IsDeniedByHost check), what was
    // already applied is undone, and it all comes back on an allow. The loader
    // then leaves the plugin's hooks running.
    //
    // Without it, for as long as the plugin is turned off as a whole, the
    // loader takes these out of the call path:
    //   - detours installed with Hooks->Install. A call runs the next live
    //     detour on that function, or the original game function when there is
    //     none, and so does a cut detour's own call to its original;
    //   - IPluginDelegateHook::Hook callbacks, which are not called.
    // Declaring features does not exempt a plugin. The loader switches both
    // ways on the game thread, and Hooks->Remove works as always. A call
    // already inside a detour on another thread finishes it, so the switch is
    // not instant for that call. A detour installed after the loader has marked
    // the plugin turned off starts cut. Two kinds can run until later: for a
    // plugin loaded off the game thread while joined, the mark waits for the
    // game thread, so its detours run until then; and a detour installed from
    // DllMain, before the loader tracks the plugin, goes in live and is cut
    // only when the loader next switches hooks. On a reload that is marked as
    // soon as it is tracked, that waits for another change in what is turned
    // off.
    //
    // Loader events, world end among them, keep firing, and IsDeniedByHost
    // lists what else changes. Not touched either way: byte patches, direct
    // writes to the game, vtable swaps and any hook made without the loader,
    // the plugin's own threads, and ticks. A preload plugin's hooks are not
    // cut. So set the bit, and keep the promise, when the plugin cannot have
    // its detours skipped: detours that work as a pair, or a patch that is
    // only right while a detour runs.
    //
    // A loader that does not know the bit ignores it and never cuts hooks. It
    // is read from interface 72 on and needs no higher declared need.
    PLUGIN_HANDLES_HOST_DENY = 1u << 12,
};

// v73. When a plugin may be loaded, or unloaded, while the game runs. Stored
// in PluginInfo::mapFlags (bits 8-9 for load, 10-11 for unload; bits 1-7 stay
// free for more map flags), so the default of 0 is ANYTIME for both and a
// plugin built before v73 reads as ANYTIME without any change.
//
//   ANYTIME  no restriction. The default.
//   MENU     only while no game world is running (the main menu, the splash).
//            The loader refuses it while a world is running, with
//            "Return to the main menu to reload this plugin".
//   RESTART  load: only when the loader loads plugins at startup. Unload: never
//            at run time; the plugin is shut down only when the game exits.
//            The loader says "This plugin requires a game restart".
//
// A reload is an unload followed by a load, so it needs both to allow it.
// Game shutdown unloads every plugin whatever these say.
// Raise PLUGIN_NEEDS_INTERFACE to 73 to use PluginReload and the two setting helpers:
// the loader reads the bits only from a plugin that declares 73 or later.
#if PLUGIN_NEEDS_INTERFACE >= 73
enum class PluginReload : uint32_t
{
    ANYTIME = 0,
    MENU    = 1,
    RESTART = 2,
};

constexpr uint32_t PLUGIN_RELOAD_LOAD_SHIFT   = 8;
constexpr uint32_t PLUGIN_RELOAD_UNLOAD_SHIFT = 10;
constexpr uint32_t PLUGIN_RELOAD_MASK         = 3;

// The mapFlags bits for a load or unload setting; OR them with the other flags:
//   info.mapFlags = PLUGIN_MAP_MIGRATED | PluginLoadSetting(PluginReload::MENU)
//                                       | PluginUnloadSetting(PluginReload::MENU);
constexpr uint32_t PluginLoadSetting(PluginReload when)   { return static_cast<uint32_t>(when) << PLUGIN_RELOAD_LOAD_SHIFT; }
constexpr uint32_t PluginUnloadSetting(PluginReload when) { return static_cast<uint32_t>(when) << PLUGIN_RELOAD_UNLOAD_SHIFT; }
#endif

struct PluginInfo
{
	const char* name;
	const char* version;
	const char* author;
	const char* description;
	int interfaceVersion;
	int pluginTarget;  // PluginTarget value -- required

	// --- v72 ---
	// Read only when interfaceVersion is 72 or later. The defaults fill them
	// for a plugin that keeps the six-member initializer above.
	uint32_t gameBuiltCL = PLUGIN_GAME_BUILT_CL;   // see PLUGIN_GAME_BUILT_CL
	uint32_t mapFlags    = 0;                      // PluginMapFlags; v73 also keeps the load and unload settings here (PluginReload)
};

static_assert(offsetof(PluginInfo, pluginTarget) == 36, "v70 layout");
static_assert(offsetof(PluginInfo, gameBuiltCL)  == 40, "v72 starts where v71 ended");
static_assert(offsetof(PluginInfo, mapFlags)     == 44, "v72 layout");
static_assert(sizeof(PluginInfo)                 == 48, "v72 layout");

struct IPluginSelf
{
	const char*     name;
	const char*     version;
	IPluginLogger*  logger;
	IPluginConfig*  config;

	// Null for the duration of OnPluginLoadHooks -- that event resolves
	// addresses, it does not install anything (see IPluginHookScanner).
	// Populated before PluginInit and for the whole life of the plugin.
	IPluginHooks*   hooks;
};

typedef PluginInfo* (*GetPluginInfoFunc)();
typedef bool        (*PluginInitFunc)(IPluginSelf* self);
// The render thread keeps drawing your panels and widgets until PluginShutdown
// returns. Unregister them first (UnregisterPanel, UnregisterWidget), before
// you free anything their render functions read.
typedef void        (*PluginShutdownFunc)();

// OPTIONAL fourth export. Called once per load, after GetPluginInfo and before
// PluginInit, and the only context in which a plugin can pattern scan. Resolve
// every AOB you depend on here; if ANY of them misses -- required or optional --
// the loader refuses the plugin: PluginInit is never called, the DLL is freed,
// and the miss is listed in the failure window. A key that a declared feature
// lists (IPluginHookScanner::DeclareFeature) turns that feature off instead.
//
// Plugins that do not scan simply do not export it.
//
//   extern "C" __declspec(dllexport)
//   void OnPluginLoadHooks(IPluginSelf* self, IPluginHookScanner* scan)
//   {
//       g_finishCrafting = scan->ResolveRequired(self,
//           "UCrCraftingComponent::FinishCrafting",
//           "40 55 53 56 57 41 56 48 8D 6C 24 ??");
//   }
typedef void        (*PluginLoadHooksFunc)(IPluginSelf* self, IPluginHookScanner* scanner);

// OPTIONAL fifth export: GetPluginWireInfo. A plugin that sends packets to or
// from another copy of itself (IPluginNetworkChannel) says here which versions of
// itself it can talk to. No interface version bump: an older loader never looks
// for the export, so a plugin that has it still loads there and behaves as if it
// had declared nothing.
//
// A plugin that does not export it keeps the original rule: its packets flow only
// between copies with identical version strings.
//
//   wireId         A number for the packet layout. Bump it whenever the layout
//                  changes (a field added, removed, moved or resized, or a field
//                  that means something else) and leave it alone when it does
//                  not. Two copies that declare the same non-zero wireId are
//                  compatible, whatever their version strings. 0 means "no wire
//                  id": it never matches another 0.
//   acceptVersions Optional list of other version strings this copy can exchange
//                  packets with, separated by ';', e.g. "0.11.0;0.11.1". Each
//                  element is compared exactly with the other side's version
//                  string, never as a prefix or a range. null or "" for none. An
//                  element cannot contain ';'. A list longer than 512 characters
//                  is ignored, with a WARN in the log, and the plugin then keeps
//                  its wireId alone.
//
// The two loaders compare the declarations of both sides, and packets flow when
// the version strings are equal, OR both declared the same non-zero wireId, OR
// either side's acceptVersions lists the other side's version. The accept list of
// ONE side is enough, so a new build can list the released build it still speaks
// to without that older build changing at all. List only versions with the SAME
// packet layout as this one.
//
// When a pair is not compatible, the loader sends nothing for that plugin and
// logs one WARN naming the plugin and both versions; when a pair with different
// version strings is accepted it logs one INFO saying why. Your own receive
// checks (schema byte, size) stay worthwhile as a second layer.
//
// Both sides need a loader that has this feature. If the server's loader does not,
// it keeps requiring identical version strings, and a client's declaration cannot
// change that; the client's log then says the server sends no wire table.
//
// Return a pointer to a static struct that stays valid while the DLL is loaded.
//
// Worked example. RuptureTimer 0.12 keeps the 0.11.0 packet layout and its
// schema constant is 2. Its server build declares the schema as its wire id and
// lists the released version it still speaks:
//
//   static const PluginWireInfo kWire = { kSchemaVersion /* 2 */, "0.11.0" };
//   extern "C" __declspec(dllexport) const PluginWireInfo* GetPluginWireInfo() { return &kWire; }
//
// A 0.11.0 client (which exports nothing) then receives the 0.12 server's
// packets. When 0.13 changes the layout, it declares kSchemaVersion 3 and drops
// "0.11.0" from the list.
struct PluginWireInfo
{
	uint32_t    wireId;
	const char* acceptVersions;
};
typedef const PluginWireInfo* (*PluginWireInfoFunc)();

#define PLUGIN_GET_INFO_FUNC_NAME   "GetPluginInfo"
#define PLUGIN_INIT_FUNC_NAME       "PluginInit"
#define PLUGIN_SHUTDOWN_FUNC_NAME   "PluginShutdown"
#define PLUGIN_LOAD_HOOKS_FUNC_NAME "OnPluginLoadHooks"
#define PLUGIN_WIRE_INFO_FUNC_NAME  "GetPluginWireInfo"
