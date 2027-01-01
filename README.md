# Widget Studio

Keep files, folders, and shortcuts in expandable **spaces** on your Windows desktop. Open a space by hovering or clicking. With monitor profiles enabled, you can unplug a display, keep working from a temporary space, and restore the layout when the display returns.

[**Download Widget Studio 0.8.2 · Windows x64 ZIP**](https://github.com/Inal-Eleev627/widget-studio/releases/download/v0.8.2/WidgetStudio-0.8.2-x64.zip) · [Release notes and SHA-256](https://github.com/Inal-Eleev627/widget-studio/releases/tag/v0.8.2) · [English guide](docs/QUICKSTART.en.txt) · [Инструкция на русском](docs/QUICKSTART.txt)

![The Design space expands under the pointer, reveals eight items, and collapses when the pointer leaves](docs/media/drop.gif)

[Get started](#quick-start) · [Monitor profiles](#monitor-profiles) · [Folders](#folder-conversion) · [Styles](#styles-and-motion) · [Controls](#controls) · [Storage and recovery](#storage-and-recovery) · [Build](#build-from-source) · [Benchmarks](#benchmarks) · [License](#license)

## Quick start

1. Extract the entire **Windows x64 ZIP** into a new folder. Keep `WidgetStudio.exe`, `WidgetRuntime.exe`, and `assets` together. The GitHub source archives require a [build](#build-from-source).
2. Run `WidgetStudio.exe`. Select **EN** or **RU** beside **Help**. Studio remembers your language.
3. Choose **Add widget** under **Spaces**, press **F2** to name the space, and try **Simulate** in the preview.
4. Click **Apply** or press **Ctrl+S**. Hover over the space on your desktop and drag in a file. The first real item replaces the samples.

You can close Studio after applying changes. **Widget Runtime** keeps the spaces on your desktop. Double-click its tray icon to reopen Studio. Choose **Exit widgets** to stop Runtime, or run `WidgetRuntime.exe` to start it again.

**Start with Windows** is on by default. After you first open Studio, Windows starts Widget Runtime in the background when you sign in. The switch beside **Monitors** takes effect immediately for your account. If you move the application folder, open Studio from its new location to update the startup path.

![The editor shows saved spaces on the left, a desktop preview in the middle, and settings on the right](docs/media/studio.webp)

## Monitor profiles

**New since 0.7.11.** Studio remembers which desktop items belong to each display. Disconnecting an external display keeps spaces on the remaining display in place. Changing resolution or scaling adjusts the layout to the available work area.

### Set up your displays

1. Connect the displays in **Extend** mode and arrange your icons. For exact positioning, turn off **View → Auto arrange icons** in the Windows desktop menu.
2. In Studio, press **Ctrl+M**. Turn on **Remember monitor layouts**. This feature is off by default.
3. Leave **Temporary spaces for disconnected monitors** and **Automatically restore layouts** enabled for automatic transfer and return.
4. Click **Apply**, then **Refresh**. Check the profiles and item counts before unplugging a display.

### Disconnect and reconnect

Each disconnected display with items gets a labeled Drop on the right of the primary desktop. Its outline follows the display orientation. The default sizes are 180 px collapsed and 1,200 px expanded, limited by the work area. Enable **Combine disconnected monitors in one space** for a single Drop. You can rename profiles and choose a tint in **Monitors**.

Open a temporary Drop to use the original files. When the display returns, Studio moves the items back and asks Explorer to place their icons. With automatic restoration off, press **Ctrl+M** and choose **Restore last layout**.

> [!IMPORTANT]
> Temporary Drops move accessible files, folders, and shortcut files into individual directories on the same volume. Original paths change until restoration. Moving a public desktop item affects all users of that computer. Virtual system icons, locked files, and items Studio cannot safely move may remain visible. Read [Storage and recovery](#storage-and-recovery) before using profiles with shared files.

### Use a different monitor

Right-click an empty area of the temporary Drop, select the profile, then choose a connected display.

| Command | Result |
| --- | --- |
| **Use once** | Restore on this display without saving a binding. |
| **Add to profile** | Remember this display as another destination for the profile. |
| **Prefer for profile** | Give this display priority when several linked displays are connected. Windows keeps its primary display setting. |

Studio checks whether the items fit the target work area at its current scale. If positions need adjustment, review the proposed layout before accepting. If there is too little space, the current layout stays intact.

## Folder conversion

Run Studio once to register the Explorer commands for your account. Right-click a folder. On Windows 11 choose **Show more options** or press **Shift+F10**.

- For a desktop folder, choose **Convert to space**.
- For another folder, choose **Move to Desktop and convert to space**. The space appears on the desktop and the folder stays on its original volume.

**Conversion immediately moves the whole folder into storage.** Shortcuts or scripts that use its old path may stop working. If Windows requests permission to create storage, cancelling leaves the source in place.

| Goal | Action | Result |
| --- | --- | --- |
| Restore a folder | Right-click the space and choose **Restore folder…** | Current contents return to the original path. A space created in Studio becomes a desktop folder. An occupied name stops the operation. |
| Hide a space | Toggle the eye in Studio and click **Apply** | Its contents, folder, and settings stay in place. |
| Remove a widget | Select it in Studio, press **Delete**, and click **Apply** | The folder stays on disk. Studio shows its location if it contains files. |
| Migrate an older linked folder | Choose **Move folder into space** in the desktop space menu | Studio moves the folder into storage and keeps the space settings. |

**Duplicate** copies appearance and references the original items. Deleting a referenced file deletes the original. Restoring a duplicate creates Windows shortcuts for external references.

## Styles and motion

Choose a style from the list above the right panel. Use **Collapsed**, **Expanded**, and **Simulate** to check the result. **New** and **Pending changes** stay in the editor until you click **Apply**. Desktop file operations take effect immediately.

| Style | Appearance and controls |
| --- | --- |
| **Drop** | Choose water tint, transparency, blur, and hover ripple. Pick one of six shapes or draw a closed outline. |
| **Nebula** | Set **Flow strength** or toggle **Inward edge flow**. Filaments move inward across about 16% of the local radius. The center and outer halo stay still. |
| **Nova** | Plasma loops form and fade at different points around the expanded rim. Adjust **Shimmer strength** under **Style**. |
| **Eclipse** | Golden filaments move along the rim as the flare brightens and fades over six seconds. Adjust the shimmer or switch it off. |

For **Drop** and **Nebula**, the **Shape** tab stores separate collapsed and expanded outlines. Freehand paths close automatically. Nebula's [preset gallery](docs/design/nebula-gallery.md) includes Classic, Butterfly, Helix, Cat’s Eye, Hourglass, and Crab. Choose **∞ Infinity** or draw a crossing path to create a bright knot at each intersection. [Nova and Eclipse](docs/design/solar.md) use fixed shapes. Switching back restores the saved outlines.

- **Style** sets collapsed and expanded sizes and the icon mode. **Match desktop** is the default. Choose **Small**, **Medium**, **Large**, or **Adaptive** as needed.
- **Motion** sets the opening duration from 300 to 1,600 ms. New spaces start at 450 ms. Closing takes 80% of that time. **Lock position**, **Expand on click**, and **Snap to desktop icon grid** work independently for each space.
- **Title** controls visibility, font, emphasis, color, shadow, and placement for each state. Drag the title in the preview or enter a position. Enable **Title below shape** for a centered desktop caption. Ordinary spaces start with the collapsed title hidden.

Click a number to edit it. **Enter** or **Tab** confirms, **Esc** cancels, and out-of-range values snap to the nearest limit.

| Collapsed title | Expanded shape |
| --- | --- |
| [![A purple drop with its title visible and the Title controls open](docs/media/title.webp)](docs/media/title.webp) | [![The same space expanded into a hexagon with the outline editor open](docs/media/shape.webp)](docs/media/shape.webp) |

## Controls

### On the desktop

- **Keep several spaces open.** Enable **Expand on click** in **Motion** or the space menu. Click a collapsed space to open it. Click an empty spot in the upper quarter of the expanded shape to close just that space.
- **Move a space.** Drag the handle at the top of the collapsed shape. Nebula uses a small star. **Lock position** prevents moving the space while keeping its items movable. Near a screen edge, a space opens toward the available room.
- **Align and sort.** Enable **Snap to desktop icon grid** to align the base of a collapsed space with desktop icons. In a regular space, choose **Sort by** for name, size, type, or date modified. Folders come first. Dragging an icon switches back to manual order.
- **Arrange items.** Drag to an empty spot or onto another icon to swap them. Drag outside the outline to transfer files through Explorer. Windows normally moves within a volume and copies across volumes. Hold **Ctrl** to copy, **Shift** to move, or **Ctrl+Shift** to create a shortcut.
- **Browse large spaces.** Scroll with the wheel and use the indicator on the right to track your position. Hover over an icon or label to see file details. **Ctrl+A** includes items outside the view. Choose **Open space folder** to browse the directory in Explorer.

### Keyboard and mouse in regular spaces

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

Temporary monitor Drops have a different command set. **Delete** and **Shift+Delete** are disabled there. Right-clicking an item opens its Windows context menu. Choosing **Delete** in that menu acts on the actual item.

### In Studio

| Action | Keys |
| --- | --- |
| Navigate the space list | Up, Down, Home, End, Page Up, Page Down |
| Rename, duplicate, or remove a widget | F2, Ctrl+D, Delete |
| Open the selected widget's menu | Shift+F10 |
| Apply changes | Ctrl+S |
| Open monitor profiles | Ctrl+M |
| Open help | F1 |

## Storage and recovery

Open `%LOCALAPPDATA%\WidgetStudio` in Explorer to find the settings for your Windows account.

| File or directory | Purpose |
| --- | --- |
| `spaces.ini` | Spaces, appearance, paths, sorting, placements, and external references |
| `ui.ini` | Language preference |
| `Spaces\<id>\` | Contents of an ordinary space on the profile volume |
| `monitor-settings.bin` | Monitor options, profile names, and device bindings |
| `monitor-layout.bin` | Screen layouts, icon positions, and the transfer journal |
| `MonitorStorage\<id>\` | One temporarily moved item per directory, keeping duplicate names separate |

On other volumes Studio uses directories such as `D:\WidgetStudio\Spaces\` and `D:\WidgetStudio\MonitorStorage\`. The shortcut file itself moves. Its target stays where it was.

### What happens to my changes?

- **Edited or renamed files** return with their changes. Studio tracks a rename by file identity. When an editor saves by replacing a file, Studio can recognize a single replacement at the expected path.
- **Deleted files** stay deleted from the layout. The journal stores locations and identities, not file contents. To recover a deleted item, check the Windows Recycle Bin or your backups. Deleting a `.lnk` or `.url` removes only the shortcut.
- **Items dragged back to the remaining desktop** stay there when the original monitor returns.
- **Name conflicts and locked files** can delay a transfer. Studio preserves both sides of a name conflict. Close the file or move the conflicting item, then retry from **Monitors**.
- **Interrupted transfers** resume from the last saved journal when Runtime restarts. Keep `monitor-layout.bin` and all `MonitorStorage` directories until recovery finishes. Studio checks the original and temporary locations before taking further action.

## Updates and removal

**Update.** Extract the full ZIP into a separate directory and run the new `WidgetStudio.exe`. Studio prompts you about unsaved edits and switches running widgets to the new version. The two executables are unsigned.

**Remove or downgrade.** Turn off **Start with Windows**. Disable temporary spaces and apply the change. Verify that your files have returned, including those from disconnected monitors. Restore any converted folders you want back, then exit Studio and choose **Exit widgets** from the tray. Back up your settings and files before using an older version. Earlier builds may not understand a pending journal or large collections.

To unregister the Explorer commands, run `.\WidgetStudio.exe --remove-folder-menu` from the application folder. The next normal launch registers the commands again.

## Build from source

Use Windows x64, PowerShell 7, and CMake 3.24 or newer. In Visual Studio Installer, install **Desktop development with C++** and a Windows SDK that includes `fxc.exe`. Run the following in the repository root.

```powershell
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
cmake --install out/windows-x64 --config Release --prefix out/WidgetStudio
& .\out\WidgetStudio\WidgetStudio.exe
```

The installed folder contains the editor, Runtime, assets, both quick start guides, and [LICENSE](LICENSE). For Debug, use the `debug` build and test presets, then install with `--config Debug`.

### Verify monitor transfers

Run `ctest --preset release -R monitor --output-on-failure` for the monitor suite. It covers profile matching, snapshot validation, Shell capture, transfers in temporary directories, and simulated disconnects with delayed Explorer updates.

For a physical check, put test files and a shortcut on a second display. [Enable profiles](#set-up-your-displays), check the item counts, and disconnect that display. Edit a file through the temporary Drop. Reconnect and verify the saved edit and icon positions. Check that the first screen's spaces stayed in place.

### Additional checks

Run these separately in an interactive Windows session. The last check creates and removes an empty desktop folder. It uses isolated settings and requires the desktop and temporary directory to share a volume.

```powershell
$bin = ".\out\windows-x64\bin\Release"
& "$bin\WidgetRuntime.exe" --desktop-test
& "$bin\WidgetRuntime.exe" --idle-test
& "$bin\conversion_tests.exe" --live-desktop
```

The desktop check tests hidden widgets under Explorer. The idle check measures two stationary widgets for 60 seconds.

## Benchmarks

From a Git checkout in an interactive Windows session, run `.\benchmarks\run.ps1 -Open` in PowerShell 7. To compare with 0.6.1, include commit `14ac4c7` in your checkout and run `.\benchmarks\run.ps1 -CompareBaseline -Stress -Idle -Open`. This adds large collections and 60 seconds of idle measurement per version.

The runner writes JSON reports under `benchmarks/results/`, keyed by product version and full Git commit. A successful rerun replaces the report for that key. Use `.\benchmarks\view.ps1 -Open` to compare median and p95 timings, resource use, and idle behavior in the offline charts. See the [benchmark guide](benchmarks/README.md).

If CTest picks Windows PowerShell for `benchmarks.reports`, install PowerShell 7 and refresh the cached path with `cmake --preset windows-x64 -Ubench_shell`.

## Project layout

| Directory | Responsibility |
| --- | --- |
| [src/studio](src/studio) | Editor, preview, monitor settings, and version handoff |
| [src/runtime](src/runtime) | Desktop windows, tray, input, and monitor sessions |
| [src/core](src/core) | Spaces, localization, Shell operations, layout planning, and the transfer journal |
| [src/widgets/drop](src/widgets/drop) | Expansion and collapse timing |
| [src/graphics](src/graphics) and [shaders](shaders) | Icon layout, hit testing, styles, and HLSL shaders |
| [src/platform](src/platform) | Explorer commands, application icons, and frame scheduling |
| [tests](tests) and [benchmarks](benchmarks) | Automated checks and performance comparisons |

Studio and Runtime share a C++20 renderer built on Direct3D 11, Direct2D, and DirectWrite. DirectComposition presents desktop surfaces. Layered windows and WARP provide fallbacks. Runtime requests icons for visible items, cancels obsolete loads, and limits its icon cache. Collapsing a space shrinks its surface. Hiding it releases its window and graphics resources.

## Contributing

Include the Windows version, scaling, widget settings, and reproduction steps in a bug report. For display issues, include monitor orientation, work areas, and connection order. For transfer issues, mention whether the source and destination share a volume. Remove personal paths and filenames from screenshots.

Add a regression test for behavior changes and run the Release and Debug suites. See the [development guidelines](AGENTS.md) and [performance checks](docs/performance.md) in Russian. Submit a pull request from a public fork. You keep copyright in your contributions and license them under the same terms as the project.

## License

Widget Studio is source-available under the [Widget Studio License 1.0](LICENSE). Personal use and internal company use are permitted. Public forks must remain public under the same license. Local development and testing can stay private.

Before distributing or deploying a modified build, including internally, publish its complete source and build instructions. Include a link to the exact public revision. The license prohibits monetization, including sales, paid features, advertising, and bundling with paid offerings.
