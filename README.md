# ExSplit
A dual-pane file manager for Windows, in the spirit of Norton Commander – but built from two real Windows Explorer views side by side in one window.
Because each pane is a genuine Explorer view (`IExplorerBrowser`), everything you already know just works: drag and drop between panes, Ctrl+C / Ctrl+V, 
right-click context menus, rename, delete, thumbnails, column sorting and the navigation tree.

## Features
- Two Explorer panes in one window with a draggable splitter
- Address bar per pane – type a path and press Enter
- **F5** copies and **F6** moves the selection to the folder in the other pane (standard Windows copy dialog with progress and conflict handling)
- Remembers the last folder in each pane between sessions
- Per-monitor DPI aware – sharp on scaled and mixed-DPI setups
- Single small native executable, no dependencies, no installer

## Keyboard
| Key                 | Action                           |
|---------------------|----------------------------------|
| F5                  | Copy selection to the other pane |
| F6                  | Move selection to the other pane |
| Alt+← / Backspace   | Back                             |
| Alt+→               | Forward                          |
| Alt+↑               | Parent folder                    |
| Enter (address bar) | Go to the typed path             |

All other keys behave as in Explorer (Delete, F2, Ctrl+A, Ctrl+C, Ctrl+V …).

## Usage
```
ExSplit.exe [left path] [right path]
```
Without arguments the panes open where you left them last time. Paths given on the command line take precedence.
The last used folders are stored in `ExSplit.ini` next to the executable. If a saved folder no longer exists (for example a removed USB drive), that pane opens `C:\`.

## Building
Requires Visual Studio (2022 17.14 or later) with the *Desktop development with C++* workload.

1. Open the solution / project in Visual Studio.
2. Project settings:
   - **Advanced → Character Set:** Use Multi-Byte Character Set
   - **Linker → System → SubSystem:** Windows (/SUBSYSTEM:WINDOWS)
3. Build.
All required libraries are linked via `#pragma comment(lib, …)` in the source, so no extra linker settings are needed.

### Files
| File          | Purpose                |
|---------------|------------------------|
| `ExSplit.cpp` | The whole application  |
| `Exsplit.rc`  | Resource script (icon) |
| `resource.h`  | Resource IDs           |
| `ExSplit.ico` | Application icon       |

## Requirements
Windows 10 or Windows 11.

## License
See [LICENSE](LICENSE).
# ExSplit
A dual-pane file manager for Windows, in the spirit of Norton Commander – but built from two real Windows Explorer views side by side in one window.
Because each pane is a genuine Explorer view (`IExplorerBrowser`), everything you already know just works: drag and drop between panes, Ctrl+C / Ctrl+V, 
right-click context menus, rename, delete, thumbnails, column sorting and the navigation tree.

## Features
- Two Explorer panes in one window with a draggable splitter
- Address bar per pane – type a path and press Enter
- **F5** copies and **F6** moves the selection to the folder in the other pane (standard Windows copy dialog with progress and conflict handling)
- Remembers the last folder in each pane between sessions
- Per-monitor DPI aware – sharp on scaled and mixed-DPI setups
- Single small native executable, no dependencies, no installer

## Keyboard
| Key                 | Action                           |
|---------------------|----------------------------------|
| F5                  | Copy selection to the other pane |
| F6                  | Move selection to the other pane |
| Alt+← / Backspace   | Back                             |
| Alt+→               | Forward                          |
| Alt+↑               | Parent folder                    |
| Enter (address bar) | Go to the typed path             |

All other keys behave as in Explorer (Delete, F2, Ctrl+A, Ctrl+C, Ctrl+V …).

## Usage
```
ExSplit.exe [left path] [right path]
```
Without arguments the panes open where you left them last time. Paths given on the command line take precedence.
The last used folders are stored in `ExSplit.ini` next to the executable. If a saved folder no longer exists (for example a removed USB drive), that pane opens `C:\`.

## Building
Requires Visual Studio (2022 17.14 or later) with the *Desktop development with C++* workload.

1. Open the solution / project in Visual Studio.
2. Project settings:
   - **Advanced → Character Set:** Use Multi-Byte Character Set
   - **Linker → System → SubSystem:** Windows (/SUBSYSTEM:WINDOWS)
3. Build.
All required libraries are linked via `#pragma comment(lib, …)` in the source, so no extra linker settings are needed.

### Files
| File          | Purpose                |
|---------------|------------------------|
| `ExSplit.cpp` | The whole application  |
| `Exsplit.rc`  | Resource script (icon) |
| `resource.h`  | Resource IDs           |
| `ExSplit.ico` | Application icon       |

## Requirements
Windows 10 or Windows 11.

## License
See [LICENSE](LICENSE).
