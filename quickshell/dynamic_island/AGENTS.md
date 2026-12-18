# dynamic_island/

Custom QML/QuickShell Dynamic Island overlay for Hyprland — macOS-style floating capsule that morphs into expanded panels, backed by C++ plugins, a Python lyrics server, and a dedicated Qt6/QML Configuration App.

## STRUCTURE

```
dynamic_island/
├── shell.qml                    # Entry point: Scope → UserConfig → DynamicIslandWindow per screen
├── CMakeLists.txt               # Unified CMake build (IslandBackend, config-app, CTest, sync-runtime)
├── cmake/SyncRuntime.cmake      # Atomic runtime sync helper for IslandBackend/ & config-app
├── open-settings.sh             # Shell launcher for dynamic-island-config-app
├── dynamic-island-config-app    # Compiled settings app executable (Qt6/QML)
│
├── IslandBackend/               # Runtime QML module output loaded by QuickShell
│
├── qml/                         # Modular QML UI layers
│   ├── core/
│   │   ├── DynamicIslandWindow.qml  # Core state machine (all island states & capsule transforms)
│   │   ├── FloatingPopupShell.qml   # Shared animated floating popup card container
│   │   ├── IslandTelemetryBridge.qml # System/media/battery/power/brightness/volume bridge
│   │   ├── MediaLyricsBridge.qml    # MPRIS player tracking & synced lyrics proxy bridge
│   │   ├── PersistentTimerRing.qml  # Compact persistent Pomodoro/Timer ring indicator
│   │   ├── UserConfig.qml           # Global config (fonts, pet toggle, mouse bindings, AI endpoint)
│   │   ├── HyprlandData.qml         # Hyprland IPC data provider (hyprctl clients/monitors/workspaces)
│   │   ├── WallpaperThumbnailCache.qml # ImageMagick wallpaper thumbnail generator
│   │   └── qmldir                   # Module registration for core components
│   ├── island/
│   │   ├── ExpandedPlayerLayer.qml  # Media player: album art, track info, controls, visualizer
│   │   ├── NotificationLayer.qml    # Desktop notification banner display
│   │   ├── OsdLayer.qml             # Volume/brightness/capslock progress + text
│   │   ├── SplitIconLayer.qml       # Transient icon-only capsule for status changes
│   │   ├── SwipeCavaBars.qml        # 8-bar audio visualizer component
│   │   ├── SwipeCustomInfoLayer.qml # Left-swipe system info (CPU, RAM, disk, temp, CAVA)
│   │   └── SwipeLyricsLayer.qml     # Right-swipe synchronized lyrics display
│   ├── controlcenter/
│   │   ├── ControlCenterLayer.qml   # macOS-style control center: volume/brightness, wifi/bt, clock
│   │   ├── ConnectivityDetailPanel.qml # WiFi/Bluetooth detail sub-panels (scan, connect, pairing)
│   │   ├── VolumeMixerLayer.qml     # Per-app volume mixer (PulseAudio)
│   │   └── ClipboardLayer.qml       # Clipboard history viewer (15 items)
│   ├── productivity/
│   │   ├── CalendarLayer.qml        # Monthly calendar with navigation
│   │   ├── PomodoroLayer.qml        # Pomodoro timer (25/5 min, session counter)
│   │   ├── StopwatchLayer.qml       # Stopwatch with lap times
│   │   ├── TimerLayer.qml           # Countdown timer with numpad input
│   │   └── TodoPopup.qml            # Markdown-based TODO list (reads ~/.local/share/todo.md)
│   ├── workspace/
│   │   ├── WorkspaceLayer.qml       # Workspace number label on capsule switch
│   │   ├── WorkspaceOverviewLayer.qml # Hyprland workspace overview grid
│   │   └── WorkspaceOverviewWindow.qml # Individual window thumbnail (drag/focus/close)
│   └── extras/
│       ├── AiPromptLayer.qml        # AI chat interface (Ollama/OpenAI compatible)
│       ├── AppLauncherLayer.qml     # Application launcher & built-in island commands
│       ├── DropzoneLayer.qml        # Drag-and-drop file shelf / dropzone layer
│       └── PetCat.qml               # Animated desktop pet cat (900+ lines, Canvas-drawn)
│
├── config-app/                  # Dynamic Island Settings Application (Qt6 C++ & QML)
│   ├── Main.qml                 # Main window & navigation sidebar
│   ├── General.qml              # General behavior & capsule settings
│   ├── Wallpaper.qml            # Visual wallpaper selector & customizer
│   ├── WallpaperSettings.qml    # Wallpaper transition/caching settings
│   ├── FontSettings.qml         # Font selection & typography previews
│   ├── Shortcut.qml             # Interactive shortcut & keybinding editor
│   ├── Interaction.qml          # Gestures, edge triggers, click behaviors
│   ├── TlpSettings.qml          # TLP battery & power management settings
│   ├── ApplicationLauncherSettings.qml # App launcher favorites page
│   ├── backend.cpp / .hpp       # C++ backend bridge (settings persistence, system control)
│   ├── shortcut_utils.cpp / .hpp # Shortcut formatting, legacy migration, and JSON helpers
│   ├── tests/                   # Qt Test suite (shortcut_config_tests.cpp)
│   ├── CMakeLists.txt           # Build config for the config application
│   └── dynamic-island-config.desktop # Desktop launcher entry
│
├── tests/                       # Root unit test suites (C++ QTest + Python unittest)
│   ├── backend_tests.cpp        # UserConfigBackend, FileShelfModel, StyleTokensBackend tests
│   └── test_bin_helpers.py      # Python unittest suite for bin/ helpers
│
├── backend/                     # Modern C++ backend source (IslandBackend QML module)
│   ├── BluetoothPairingAgent.cpp/.h # BlueZ DBus Bluetooth pairing agent
│   ├── CompositorBackend.cpp/.h     # Hyprland compositor hooks & window signals
│   ├── FileShelfModel.cpp/.h        # Drag-and-drop file shelf model for DropzoneLayer
│   ├── StyleTokensBackend.cpp/.h    # Dynamic design tokens & styling
│   ├── SysBackend.cpp/.h            # Battery, audio, brightness, lyrics pipe, Hyprland IPC
│   ├── SystemServices.cpp/.h        # Systemd / system service controllers
│   ├── UserConfigBackend.cpp/.h     # User configuration store & persistence
│   ├── WifiController.cpp/.h        # NetworkManager WiFi controller via DBus
│   └── WifiNetworkModel.cpp/.h      # WiFi network list model for QML
│
├── bin/                         # Python & shell backend helpers
│   ├── clean_lyrics_proxy.py    # HTTP lyrics proxy (port 8765, LRCLib + SQLite cache)
│   ├── lyricsmpris              # Shell wrapper for MPRIS synced lyrics engine
│   ├── lyricsmpris_pipe.py      # Python MPRIS synced-lyrics pipe client
│   ├── get_volume_mixer.py      # PulseAudio sink-inputs JSON exporter
│   ├── append_clip.py           # Clipboard history manager (15-item JSON store)
│   └── nmcli_backend.py         # NetworkManager CLI wrapper
│
├── shaders/                     # GLSL compositor shaders
│   └── nightlight.glsl          # Hyprland night-light screen shader
│
└── fonts/                       # Bundled TTF fonts (Pacifico)
```

## WHERE TO LOOK

| Task | File |
|------|------|
| Island states/transitions | `qml/core/DynamicIslandWindow.qml` → `islandState` property |
| User settings (QML) | `qml/core/UserConfig.qml` → configurable properties |
| Settings App GUI | `config-app/Main.qml`, `open-settings.sh` |
| Add new UI layer | Create `qml/<category>/<Name>Layer.qml`, add Loader in `DynamicIslandWindow.qml` |
| C++ backend signals | `backend/SysBackend.h`, `backend/WifiController.h`, `backend/BluetoothPairingAgent.h` |
| File drop shelf | `qml/extras/DropzoneLayer.qml`, `backend/FileShelfModel.cpp` |
| Lyrics system | `bin/clean_lyrics_proxy.py` (HTTP) + `backend/SysBackend.cpp` (pipe) |
| IPC from Hyprland | `shell.qml` → IpcHandler targets (overview, todo, pomodoro, etc.) |
| AI chat config | `qml/core/UserConfig.qml` / `backend/UserConfigBackend.cpp` |

## CONVENTIONS

- **Entry**: `shell.qml` → creates `UserConfig` singleton → spawns `DynamicIslandWindow` per screen via `Variants`.
- **State machine**: `islandState` string property drives all transitions (normal, expanded, control_center, notification, timer, stopwatch, pomodoro, aiprompt, clipboard, volume_mixer, dropzone).
- **Loader pattern**: All heavy layers use `Loader` — instantiated on demand, destroyed on collapse to keep compositor footprint minimal.
- **IPC**: `IpcHandler` targets for external control from Hyprland keybinds (e.g. `qs ipc -p ~/.config/quickshell/dynamic_island/shell.qml call dynamic_island toggle` — legacy `tide` target also preserved as an alias).
- **C++ plugins**: Built via `CMakeLists.txt` into the `IslandBackend` QML module (providing `SysBackend`, `UserConfigBackend`, `CompositorBackend`, `SystemServices`, `WifiController`, `WifiNetworkModel`, `BluetoothPairingAgent`, `FileShelfModel`, `StyleTokensBackend`).

## ANTI-PATTERNS

- **Hardcoded paths**: Verify user paths; replace any `/home/dan/` or `/home/cipheroot/` references with dynamic `StandardPaths` or environment lookups.
- **Font inconsistency**: Ensure fonts respect `UserConfig` or `FontSettings` rather than hardcoding static family names across widgets.
- **Color redundancy**: Maintain Catppuccin Mocha harmony; prefer centralized style tokens (`StyleTokensBackend` / `Theme.qml`) when adding new layers.
