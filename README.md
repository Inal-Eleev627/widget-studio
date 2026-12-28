# Widget Studio

Group files, folders, and shortcuts into **spaces** on your Windows desktop. Hover over a drop to see its contents. Move the pointer away and the icons fold back into a drop of water.

[**Download Widget Studio 0.7.11 for Windows x64 (ZIP)**](https://github.com/Inal-Eleev627/widget-studio/releases/download/v0.7.11/WidgetStudio-0.7.11-x64.zip) · [Release notes](https://github.com/Inal-Eleev627/widget-studio/releases/tag/v0.7.11)

![The Design space expands under the pointer, reveals eight items, and collapses when the pointer leaves](docs/media/drop.gif)

[Quick start](#quick-start) · [Folder conversion](#folder-conversion) · [Customization](#customize-a-drop) · [Controls](#controls) · [Build from source](#build-from-source) · [Benchmarks](#benchmarks) · [License](#license)

## Monitor profiles in 0.8.0

With the extra displays connected, press **Ctrl+M** in Studio. Enable **Remember monitor layouts**, click **Apply**, then **Refresh**. Check the profiles before disconnecting a display.

Each disconnected profile opens as a temporary Drop on the right, with a landscape or portrait outline and a caption below. Use its context menu to deploy the profile to another display once or link that display for future use. Studio previews compatibility and asks before applying adjusted positions. Temporary Drops move desktop files, folders and shortcut files into individual `MonitorStorage` directories on the same volume. Paths change temporarily, including shared desktop paths for other users. Virtual icons and unavailable items stay in place. Studio journals transfers in `monitor-layout.bin` before moving anything. Keep both the journal and storage until restoration succeeds. Close locked files or resolve name conflicts and retry from **Monitors**. Auto-arrange may prevent exact restoration.

## Quick start

1. On **Windows x64**, extract the full application package. If you cloned the repository or downloaded its source ZIP, [build from source](#build-from-source) first.
2. Keep `WidgetStudio.exe`, `WidgetRuntime.exe`, and the `assets` folder together. Run `WidgetStudio.exe`. Select **EN** or **RU** next to **Help** to switch languages immediately. Studio remembers your choice.
3. Select a space or choose **Add widget** under **Spaces**. Press **F2** to name it. Select **Simulate** and hover over the preview to try it without changing your desktop.
4. Click **Apply** or press **Ctrl+S**. Hover over the drop on your desktop and drag files into it. The first real file replaces any sample icons.

Close the editor when you’re done. `WidgetRuntime.exe` keeps your spaces running. Double-click the tray icon to reopen Studio or choose **Exit widgets** from its menu to stop them. You can also run `WidgetRuntime.exe` directly to start saved spaces.

![Widget Studio with three spaces, a live preview, and controls for tint, size, transparency, blur, ripple, and icon size](docs/media/studio.webp)

## Folder conversion

Run Studio once to register its File Explorer commands for your Windows account. Right-click a folder. On Windows 11, open **Show more options** or press **Shift+F10**.

- On the desktop, choose **Convert to space**.
- Elsewhere, choose **Move to Desktop and convert to space**. The widget appears on the desktop. The files stay on their original volume.

**Conversion moves the entire folder immediately.** The drop keeps its name and uses the default style. The original path disappears, so shortcuts and scripts that use it may stop working.

### Restore, hide, or remove a space

| Goal | Action | What happens to the files |
| --- | --- | --- |
| Get a regular folder back | Right-click the water or the saved space in Studio and choose **Restore folder…** | Current contents return to the original path. A space created in Studio becomes a desktop folder. The space record is removed. |
| Temporarily hide a drop | Toggle the eye next to its name and click **Apply** | Its folder, contents, and settings stay in place. |
| Remove only the widget | Select the space in Studio, press **Delete**, and click **Apply** | Its storage folder stays on disk. Studio shows the location if the folder contains files. |

Restoration includes files added since conversion. It stops if the destination name is taken. For an older space still linked to a desktop folder, right-click the water and choose **Move folder into space** to migrate it while keeping its settings.

### Where files live

| Location | Contents |
| --- | --- |
| `%LOCALAPPDATA%\WidgetStudio\spaces.ini` | Widget settings, original paths, sorting, manual placements, and external references |
| `%LOCALAPPDATA%\WidgetStudio\ui.ini` | Language preference |
| `%LOCALAPPDATA%\WidgetStudio\Spaces\<id>\` | Space contents on the profile volume |
| `D:\WidgetStudio\Spaces\<id>\` | Example storage on another volume |

Studio creates a directory for each space and reads its contents from disk. Changes in Explorer appear in the drop. If Windows denies access during setup, Studio requests permission. Cancelling leaves the source in place.

**Duplicate** copies the appearance and references the original items. **Deleting a referenced file deletes the original.** Deleting a `.lnk` or `.url` shortcut removes only that shortcut. Restoring a duplicate turns external references into Windows shortcuts.

## Choose a space style

Select a space and open the list at the top of the right panel. Choose **Drop**, **Nebula**, **Nova** or **Eclipse**. Click **Apply** to update the desktop.

When expanded, **Nova** grows and fades entire plasma loops in different sectors of the rim. **Eclipse** moves its golden filaments while its flare slowly brightens and fades over six seconds. Both have a fixed silhouette. The **Shape** tab and your saved outlines return when you switch back to Drop or Nebula. Adjust **Shimmer strength** or disable motion under **Style**. See [visual verification](docs/design/solar.md).

For **Nebula**, under **Style**, adjust **Flow strength** or switch **Inward edge flow** off. Filaments travel inward across the luminous band for about 16% of the local radius. The outer halo and center stay still. Drag the small star at the top to move a collapsed nebula.

Under **Shape**, choose **Collapsed** or **Expanded**. Each state has its own [gallery](docs/design/nebula-gallery.md) with Classic, Butterfly, Helix, Cat’s Eye, Hourglass and Crab. Select **∞ Infinity** or draw a crossing path to create a bright knot at each intersection. Use **Simulate** to preview it, then **Apply** to update the desktop. Spaces without a saved style start as drops. Styles share the blur/strength slider value and motion switch.

## Customize a drop

Select a space in **My widgets**. **New** and **Pending changes** stay in the editor until you click **Apply**. **Applied** means the saved settings match the preview. File operations on the desktop take effect immediately.

| Tab | Settings |
| --- | --- |
| **Style** | Pick a water tint, transparency, blur, hover ripple, and icon size. Set the collapsed and expanded diameters independently, up to the monitor's work area. |
| **Motion** | Set the opening duration from 300 to 1,600 ms. Closing takes 80% of that time. Enable **Snap to desktop icon grid** to align the collapsed space with desktop icons. |
| **Shape** | Choose a circle, square, triangle, diamond, pentagon, or hexagon. Freehand outlines close automatically and may smooth deep indentations. **Restore drop shape** resets the outline. |
| **Title** | Show or hide the name. Set the font, size, color, bold, italic, underline, and shadow. Drag the title in the preview or enter its position. Under **Collapsed**, enable **Title below shape** for a centered desktop caption. |

Choose **Collapsed** or **Expanded** to edit the outline and title for that state. The collapsed title starts hidden. Click a number to enter a value directly. **Enter** or **Tab** confirms, **Esc** cancels, and out-of-range values snap to the nearest limit.

| Collapsed title | Expanded shape |
| --- | --- |
| [![A purple drop with its title visible and the Title controls open](docs/media/title.webp)](docs/media/title.webp) | [![The same space expanded into a hexagon with the outline editor open](docs/media/shape.webp)](docs/media/shape.webp) |

## Controls

### On the desktop

- **Inspect a file.** Rest the pointer on an icon or its label to see the full display name and details from Windows. The fields depend on the file type. You can also hover over folders and shortcuts.
- **Keep several spaces open.** Enable **Expand on click** for each space under **Motion** or in its desktop context menu. Click a collapsed space to expand it. Click an empty spot in the upper quarter of that shape to collapse just that space.
- **Lock position.** Enable this in the same menu or tab to prevent dragging the space. You can still select and move files.
- **Move a space.** Drag the small bubble at the top of a collapsed drop. Near a screen edge, the drop expands toward available space and returns to its saved position.
- **Align with desktop icons.** Right-click the water and choose **Snap to desktop icon grid**. The space aligns immediately and again when you release it after dragging. The lowest point of the collapsed shape, or the midpoint of a flat base, lines up with the bottom center of an icon. The caption stays below that point. Each space has its own setting.
- **Arrange icons.** Drag an item to an empty spot or onto another item to swap them. Scrollable rows snap to cells. Drag beyond the outline to transfer files through Explorer.
- **Sort.** Right-click the water and choose **Sort by**. Sort by name, size, type, or date modified in either direction. Folders come first. Moving an icon switches back to manual order.
- **Scroll.** Use the wheel in the drop or preview. A bead on the right tracks your position. Rows follow the outline and reserve space for the title and two-line labels.
- **Resize icons.** **Match desktop** is the default. Choose **Small**, **Medium**, **Large**, or **Adaptive** in Studio. A fixed size shrinks only when no complete cell fits.

Explorer normally moves files within a volume and copies them across volumes. While dragging, hold **Ctrl** to copy, **Shift** to move, or **Ctrl+Shift** to create a shortcut.

### Keyboard and mouse

| Desktop action | Control |
| --- | --- |
| Select or open | Click to select. Double-click or press Enter to open. |
| Select multiple items | Ctrl+click to toggle, Shift+click for a range, or drag a box across empty water. |
| Navigate | Arrow keys, Home, End. Press Ctrl+A to select all. |
| Copy, cut, paste | Ctrl+C, Ctrl+X, Ctrl+V |
| Create shortcuts | Ctrl+L for selected items or Ctrl+Shift+V to paste as a shortcut |
| Create a folder | Ctrl+Shift+N |
| Rename or inspect | F2 to rename, Alt+Enter for properties |
| Delete files | Delete, or Shift+Delete for permanent deletion after confirmation |
| Open a menu | Right-click a file or the water, or press Shift+F10 |
| Cancel a drag or clear selection | Esc |
| Refresh contents | F5 |

### In Studio

- **Navigate.** Use **Up** and **Down** to select a space, **Page Up** and **Page Down** to move eight rows, or **Home** and **End** to jump to either end.
- **Manage a space.** Press **F2** to rename, **Ctrl+D** to duplicate, **Delete** to remove the widget, or **Shift+F10** for its menu.
- **Save or get help.** Press **Ctrl+S** to apply changes or **F1** for help.

## Large collections

Studio has no fixed limit on the number of spaces or items per space. Scroll to reach files outside the current view. **Ctrl+A** selects the entire list, including items outside the view. Choose **Open space folder** to browse the directory in Explorer.

The runtime requests icons only for visible items. It cancels obsolete requests as you scroll and keeps recently used icons in a bounded cache. Collapsing a drop shrinks its composition surface. Hiding it releases the window and its graphics resources. Applying changes keeps unaffected windows, their selection, and their scroll position.

Large folders still need memory for names, paths, and sorting. Each visible space has its own window and graphics resources. Hide spaces you rarely use to reduce the desktop workload.

## Updates and removal

- To update, extract the new package into a separate directory and start its editor. Studio prompts you about unsaved changes and switches running widgets to the new version. Automatic startup is off.
- Older builds cannot load collections that exceed their limits. Back up `spaces.ini` before downgrading.
- Before uninstalling, restore any folders you want back, exit Studio and the widgets, then run `.\WidgetStudio.exe --remove-folder-menu`. The next normal launch registers the commands again.

## Build from source

Install **Desktop development with C++** and a Windows SDK that includes `fxc.exe` through Visual Studio Installer. Use CMake 3.24 or newer with a generator for your Visual Studio version. Run these commands in PowerShell 7 from the repository root.

```powershell
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
cmake --install out/windows-x64 --config Release --prefix out/WidgetStudio
& .\out\WidgetStudio\WidgetStudio.exe
```

The install step puts both executables, the assets, the English and Russian quick start guides, and [LICENSE](LICENSE) in `out/WidgetStudio/`. For a debug build, use the `debug` build and test presets and install with `--config Debug`.

If CTest still launches Windows PowerShell for `benchmarks.reports` after you install PowerShell 7, run `cmake --preset windows-x64 -Ubench_shell` to refresh the cached path.

### Additional checks

Run these individually from the repository root in an interactive Windows session. The last command temporarily adds an empty folder to your desktop.

```powershell
$bin = ".\out\windows-x64\bin\Release"
& "$bin\WidgetRuntime.exe" --desktop-test
& "$bin\WidgetRuntime.exe" --idle-test
& "$bin\conversion_tests.exe" --live-desktop
```

The desktop test checks hidden widgets under Explorer. The idle test measures two stationary widgets for 60 seconds. The live test checks that the folder icon disappears on conversion and returns on restore without pressing F5. It uses separate settings, cleans up the test folder, and requires the desktop and temporary directory to share a volume.

## Benchmarks

Use a Git checkout and an interactive Windows session. From the repository root, run a Release benchmark and open the offline charts in PowerShell 7.

```powershell
.\benchmarks\run.ps1 -Open
```

To compare against 0.6.1, make sure your checkout includes commit `14ac4c7`. The command below also tests large collections on the current build and measures 60 seconds of idle time per version.

```powershell
.\benchmarks\run.ps1 -CompareBaseline -Stress -Idle -Open
```

Each run writes one JSON file per build to `benchmarks/results/` and refreshes the offline `index.html`. The filename combines the product version and full Git commit. A successful rerun replaces the complete report for that key.

Run `.\benchmarks\view.ps1 -Open` to reopen saved reports. Select two builds to compare median and p95 timings, resource use, and idle behavior. See the [benchmark guide and measured results](benchmarks/README.md).

## Project layout

| Directory | Responsibility |
| --- | --- |
| [src/studio](src/studio) | Editor, preview, and version handoff |
| [src/runtime](src/runtime) | Desktop windows, input, and tray menu |
| [src/core](src/core) | Settings, storage, sorting, localization, and Windows Shell operations |
| [src/widgets/drop](src/widgets/drop) | Expansion and collapse timing |
| [src/graphics](src/graphics) and [shaders](shaders) | Icon layout, hit testing, water rendering, and HLSL shaders |
| [src/platform](src/platform) | Explorer commands, app icons, and frame scheduling |
| [benchmarks](benchmarks) | Manual performance tests and baseline comparison |
| [tests](tests) | Unit tests and Windows integration checks |

The editor and runtime share a C++20 renderer built on Direct3D 11, Direct2D, and DirectWrite. DirectComposition presents the desktop surface. The runtime can fall back to layered windows or WARP software rendering. Animation targets the monitor's refresh rate and stops requesting frames when the scene settles.

## Contributing

For a bug report, include the Windows version, display scaling, widget settings, and steps to reproduce. For a file transfer issue, mention whether the source and destination share a volume. Remove personal paths and filenames from screenshots.

For a code change, add a regression test where applicable and run the Release and Debug test suites. See the [development guidelines](AGENTS.md) and [performance checks](docs/performance.md) in Russian.

Submit a pull request from a public fork. You keep copyright in your contributions and license them under the same terms as the project.

## License

Widget Studio is source-available under the [Widget Studio License 1.0](LICENSE).

- **Personal and company use.** You can run Widget Studio at home or at work, including inside a for-profit company. You do not need to publish your files or settings.
- **Public forks.** You can clone, modify, build, and share the app for free. Keep every hosted fork public under the same license. Local development and testing can stay private.
- **Modified builds.** Before sharing or deploying a modified version, even internally, publish its complete source and build instructions. Include a link to the exact public revision with the build.
- **No monetization.** You cannot sell the app or a fork, charge for features or access, earn ad revenue from it, or bundle it with a paid product or service.
