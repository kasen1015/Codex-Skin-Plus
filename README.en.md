# Codex-Skin-Plus

[简体中文](README.md) | English

[![Latest release](https://img.shields.io/github/v/release/kasen1015/Codex-Skin-Plus?label=version&color=007ec6)](https://github.com/kasen1015/Codex-Skin-Plus/releases/latest) [![Windows support](https://img.shields.io/badge/platform-Windows-0078D4)](#current-scope) [![GitHub Stars](https://img.shields.io/github/stars/kasen1015/Codex-Skin-Plus?style=flat&logo=github&label=Stars&color=f4c542)](https://github.com/kasen1015/Codex-Skin-Plus/stargazers) [![Total EXE downloads](https://img.shields.io/github/downloads/kasen1015/Codex-Skin-Plus/Codex-Skin-Plus.exe?label=EXE%20downloads&color=2ea44f&displayAssetName=false)](https://github.com/kasen1015/Codex-Skin-Plus/releases) [![MIT License](https://img.shields.io/github/license/kasen1015/Codex-Skin-Plus?label=license&color=97ca00)](LICENSE)

Customize the Windows Codex desktop app with themes and a matching task bubble for your desktop pet.

This started with a small annoyance: the pet's task bubble felt too large. A tiny pet sat next to a big black box. I wanted a smaller bubble, a more transparent background, and text colors I could adjust.

When I used Codex Dream Skin, switching themes took a while, and I had to quit and reopen Codex to see the changes. Trying several themes meant repeating that process. Themes and pet bubbles also needed separate tools.

Codex-Skin-Plus brings both into one settings window, with separate presets and apply controls. **Once connected, it can switch themes while Codex is running, without restarting Codex for each change.**

![Theme applied to Codex: a Juzizhou wallpaper with a translucent sidebar and composer](docs/images/theme-result.png)

## Switch themes while Codex is running

Select a theme and click **应用主题** (Apply theme). The new appearance is applied to the current Codex window. You can change the wallpaper, colors, and transparency while using Codex, then select and apply another theme without interrupting your chat to restart the app.

On first use, Codex may need to be fully closed and started through the tool if no usable debugging connection is available. After that connection is established, theme changes can be applied directly. If a later Codex update or restart makes the connection unavailable, follow the connection status shown in the tool.

## Keep the appearance, reduce the extra work

With the previous skinning tool, I sometimes experienced sluggishness and a noticeable increase in memory usage in Codex. I liked the visual effects and wanted less overhead during everyday use. This version therefore revisits the resident processes, page observers, and image loading as well as combining the features.

The main changes are:

- **A smaller resident component:** a C++ / Win32 background process handles the connection and system tray. It does not require Node, PowerShell, or .NET processes to keep running.
- **Settings run only when needed:** the Qt Quick settings process exits when you close its window. The background process continues maintaining the appearance.
- **Less repeated work during streamed responses:** text updates are handled separately from structural changes, avoiding repeated full-page component matching as a response grows.
- **Wallpapers are cached for the display size:** original images are preserved. Display caches use the window's actual pixel dimensions, and color analysis results are reused.
- **Resources are managed across theme changes:** themes and pet bubbles share a debugging connection. Full styles are not resent when the applied revision is unchanged. Switching themes cleans up old observers, image URLs, and style resources.

These changes aim to reduce extra processes, repeated scans, and repeated loading while retaining the themes' blur, shadows, and animations.

## Codex themes: wallpaper, colors, and transparency

The theme page follows **Select a preset → Adjust its appearance → Apply**. You can preview changes before applying them to Codex.

![Theme settings with a theme library, appearance preview, transparency controls, and color pickers](docs/images/theme-settings.png)

The tool imports compatible local theme ZIP packages and can copy existing themes from a local Codex Dream Skin library. The themes shown in the screenshots were imported from a local library.

Replace the background image, adjust the background, panel, text, and accent colors with color pickers, and set transparency with its own control. There is no need to edit JSON for a color change. **主题文件夹** (Theme folder), next to the import button, opens the theme library used by this tool.

Wallpapers fill the window while preserving their aspect ratio, so changing the window's shape may crop part of the image. Background settings include horizontal and vertical positioning controls to keep the subject where you want it.

![Background positioning dialog with an image preview and horizontal and vertical controls](docs/images/background-position.png)

Save your changes to the current preset or save a separate copy. Original theme files are preserved, and your adjustments are stored separately.

## Desktop pet bubbles: smaller and more transparent

**Codex's official settings do not currently provide task-bubble styling controls for desktop pets.** I also have not found a dedicated alternative for changing this part of the interface, so bubble customization is a main feature of Codex-Skin-Plus.

The bubble page provides controls for card width, corner radius, opacity, background blur, font size, and text colors. Titles support gradients. Cards can be made narrower and aligned with the pet's right edge.

![Pet bubble settings showing the current Seedy pet and a glass-style bubble preview](docs/images/pet-settings.png)

Styles are applied to Codex's existing task bubbles, keeping their task states and interactions. The settings window provides previews for **进行中** (In progress), **已完成** (Completed), and **悬浮** (Hover).

The preview reads the assets of the pet currently selected in Codex and displays its first frame as a still image. It updates when you change pets. If the assets cannot be read, a placeholder character is shown.

Themes and bubble presets can be saved and switched independently. For example, you can keep your wallpaper and apply a softer bubble palette without changing the rest of the appearance.

## Undo edits you do not want to keep

Both pages provide **撤销编辑** (Undo edits). The button appears when there are unsaved changes and restores the selected preset's last saved settings.

- **保存方案** (Save preset): save the current parameters for later use.
- **撤销编辑** (Undo edits): discard unsaved changes to the current preset.
- **应用主题 / 应用气泡** (Apply theme / Apply bubble): apply the appearance you are editing to Codex.
- **恢复原样** (Restore original appearance): remove the corresponding module's styling and restore Codex's original appearance.

Undoing edits does not automatically change the appearance already applied to Codex. To apply the restored preset parameters, click the corresponding apply button again.

## Getting started

The settings interface currently uses Chinese. The instructions below include the actual button and menu labels so you can find them in the app.

1. Download [Codex-Skin-Plus.exe](https://github.com/kasen1015/Codex-Skin-Plus/releases/latest/download/Codex-Skin-Plus.exe) and double-click it. No installation is required; the first launch prepares the runtime files automatically.
2. Click the connection button in the upper-right corner. The tool tries to reuse an available debugging session. If it asks you to restart, fully quit Codex, then connect and launch it through the tool.
3. Choose **Codex 主题** (Codex themes) or **桌宠气泡** (Pet bubbles), select a preset, make your adjustments, and click the corresponding apply button. Once connected, further theme changes are applied to the running window.
4. You can close the settings window after applying your changes. The background process keeps the appearance active. Double-click the program or use its system tray menu to reopen settings.

The **GitHub** button at the top opens the [source repository](https://github.com/kasen1015/Codex-Skin-Plus).

From v3.0.8 onward, **更多 → 检查更新** (More → Check for updates) checks GitHub for the latest stable release. When an update is available, click **下载并更新** (Download and update). The tool downloads and verifies the package, saves your drafts, and restarts itself. Themes, bubble presets, and interface preferences are preserved; Codex does not need to restart. The initial download still uses the single-file executable linked above. If checking or downloading fails, you can continue using the current version.

Exiting the entire tool stops the background process and removes the styles injected by this tool.

## Separate settings and background processes

The background process uses C++ and Win32 for the system tray, connection management, and style application. Settings use Qt Quick and run only while the settings window is open. The resident background process does not load Qt or keep Node, PowerShell, or .NET processes running.

Themes and bubbles share a local CDP debugging connection, targeting the main interface and pet pages separately. Styling uses page CSS and scripts; it does not modify Codex's `app.asar`.

These optimizations address the extra overhead introduced by skinning. Actual responsiveness still depends on the Codex version, hardware, conversation length, wallpaper dimensions, and blur settings. More performance comparisons across machines are still needed.

## Current scope

This project currently targets the **Windows Codex desktop app**. It supports local theme management and applying appearance changes while Codex is running. It does not currently include an online theme catalog or theme downloads.

Theme compatibility depends on Codex's page structure. A desktop app update that changes relevant elements may require further adaptation. The tool reports theme and bubble status separately. If no task card is present, the bubble module waits for one to appear.

Source code is in [src](src). A [source archive](https://github.com/kasen1015/Codex-Skin-Plus/releases/latest/download/Codex-Skin-Plus-source.zip) is also available.

## License

This project's own code is licensed under the [MIT License](LICENSE). Reused code and third-party components retain their respective copyright notices and licenses.

## Acknowledgments

The theme format and parts of the page styling implementation reference and reuse [Codex-Dream-Skin](https://github.com/Fei-Away/Codex-Dream-Skin), with compatibility based on commit `6fc42df48a6a5365011f55cc349e20c038e56d1d`.

Thank you to the original author. The upstream MIT license is retained in [Dream-Skin-MIT.txt](src/许可/Dream-Skin-MIT.txt). Notices for Qt, miniz, and other components are in [the third-party notices](src/许可/第三方组件说明.txt).
