# MViewer Newcomer Guide

English | [简体中文](NEWCOMER_GUIDE.zh_CN.md)

This is a walkthrough for the first time you open MViewer: what the software is for, a five-minute path through the main window, then one section per major feature with what it does and how to open it. The complete shortcut tables live in the [User Guide](USER_GUIDE.md), or press **F1** in the app (**Help → Keyboard Shortcuts**). **Help → User Guide** shows a shorter in-app summary of everyday paths.

This text matches the current release **v1.0.237**. For installers, use the latest version on [GitHub Releases](https://github.com/lgxgizh/mviewer/releases).

---

## Contents

- [What it is, and who it is for](#what-it-is-and-who-it-is-for)
- [Install and open](#install-and-open)
- [Main window layout](#main-window-layout)
- [A five-minute start](#a-five-minute-start)
- [Browse and manage images](#browse-and-manage-images)
- [The viewer: large images and pixel inspection](#the-viewer-large-images-and-pixel-inspection)
- [Compare two or more images](#compare-two-or-more-images)
- [USM sharpen, YUV, and RAW / gray](#usm-sharpen-yuv-and-raw--gray)
- [Analysis, plugins, and Python scripts](#analysis-plugins-and-python-scripts)
- [Export, reports, and session packages](#export-reports-and-session-packages)
- [Workspaces, projects, and session recovery](#workspaces-projects-and-session-recovery)
- [Preferences, language, theme, and updates](#preferences-language-theme-and-updates)
- [Actions that change the original file](#actions-that-change-the-original-file)
- [The same key in different windows](#the-same-key-in-different-windows)
- [Where to get help](#where-to-get-help)

---

## What it is, and who it is for

MViewer is not a general-purpose image viewer. It is a visual analysis tool for image-algorithm engineers who need to compare and validate different processing results — camera ISP output, computer-vision pipelines, or two SDK versions, for example.

The usual path is: **browse a folder → compare 2–8 images → measure a region of interest → export a report or an adjusted file when you need to take the result with you**. The thumbnail gallery is only the entry point; comparison and analysis are the core.

You can still open everyday photos with it, but it earns its keep when two pictures look almost the same and you need to see where they differ.

---

## Install and open

The official packages on [GitHub Releases](https://github.com/lgxgizh/mviewer/releases) are for **Windows**:

- `MViewer-<version>-Setup.exe` — installer, with Start Menu and desktop shortcuts and an uninstaller.
- `MViewer-<version>-portable.zip` — portable zip; extract and run. You do not need a separate Qt install. The package tries to include the Visual C++ runtime DLLs; if those were not found when it was built, a clean Windows machine without `vc_redist` may still need the Visual C++ redistributable.

**Linux** is also a supported platform. You can build from source with `build.sh` in the repository (see the project [README](../README.md) and [docs/build.md](build.md)). GitHub Releases currently publish the Windows installer and portable zip only; there is no Linux package attached to the release.

Ways to open images or a folder:

1. After startup, click “Open Folder…” in the empty window, or use **File → Open Folder...** (**Ctrl+O**).
2. **File → Open File...** (**Ctrl+Shift+O**) opens a single file.
3. Drag images or a folder into the window.
4. Pass an image, a directory, a workspace (`.mvws`), or a project (`.mvproj`) from the command line, a file association, or a drag-and-drop.
5. **File → Recent Folders** / **Recent Files** returns to a recently used location.

---

## Main window layout

The main window is roughly:

```
┌─────────────────────────────────────────────────────────────┐
│  Menus: File / Edit / View / Tools / Help                    │
├─────────────────────────────────────────────────────────────┤
│  Toolbar: back, forward, up, path box, refresh;              │
│           right side: view segment, file type, Compare,      │
│           filename filter                                    │
├────────────┬────────────────────────────────────────────────┤
│  Sidebar   │  Thumbnail gallery (grid / list / details /     │
│  Folders   │  filmstrip, …). Sort and Advanced Filter sit    │
│  Preview   │  above the gallery.                             │
├────────────┴────────────────────────────────────────────────┤
│  Status bar: selection, image info, prompts                  │
└─────────────────────────────────────────────────────────────┘
```

- **Left sidebar**: “Folders” (directory tree) on top, “Preview” of the current image below. Toggle it from **View** with **Sidebar**.
- **Path box**: focus it with **Ctrl+F** or **Alt+D**. Type a directory path and press Enter to jump there.
- **Center gallery**: images in the current folder. A single click selects an image and updates the left preview; a **double-click** or **Enter** opens the standalone **viewer** window.
- The **Analysis Panel** (**F7**) and **Global Search** panel (**Ctrl+Shift+F**) stay closed until you need them.
- **View → Browse Layout** hides the analysis and search panels and keeps folder and preview navigation, which is handy for focused browsing.
- **View → Focus Browse Mode** (**F6**) hides the sidebar so the gallery fills the window.

Compare and the viewer are separate windows, not a canvas docked in the main window.

---

## A five-minute start

This path covers a typical first session: open a folder, view a large image, compare two images, draw an ROI, inspect pixels, and take a result with you.

1. **Open an image folder**  
   Press **Ctrl+O** (**File → Open Folder...**), or drop a folder onto the window. Thumbnails load asynchronously.

2. **View one image large**  
   Click to select it, check the left preview, then double-click or press **Enter** to open the viewer. Scroll to zoom; double-click toggles “Fit to Window” and 100% actual size. Move the pointer over the image to read coordinates and color in the status bar or in the analysis panel’s pixel inspector. **Esc** leaves the current tool or floating panel first, then closes the viewer.

3. **Compare two images**  
   Back in the main window, **Ctrl+click** two images in the gallery (up to 8), then press **P** or **C** (**View → Compare Mode**), or choose **Compare** from the context menu. With fewer than two images, the status bar explains why; nothing fails silently.

4. **Look at the difference and draw a region of interest**  
   With two images you can use **S** for split, **W** for swipe, **B** for flicker, **O** for overlay, or **K** for checkerboard. The bottom strip shows **PSNR / SSIM**. **Right-drag** on an image to draw an ROI; statistics appear beside the box, with the full table in the inspector. Hold **Space** and the pane under the pointer temporarily shows the other image; release to restore it.

5. **Take the result with you**  
   In Compare, **Ctrl+C** / **Ctrl+S** copy or save what is on screen, including ROI boxes and statistics chips. For an analysis report, return to the main window and use **File → Export Report...**. Rotate, flip, and tonal adjustments in a compare pane are previews only and **do not overwrite the original**. To write the adjusted result to a new file, use **Export Adjusted Image...** on the pane’s context menu.

More compare detail and the full key tables are in the [User Guide](USER_GUIDE.md), sections 2 and 14.

---

## Browse and manage images

### Open, select, and move around

- **Ctrl+click** / **Shift+click** to multi-select; **Ctrl+A** selects all, **Ctrl+Shift+A** deselects, **Ctrl+Shift+I** inverts the selection.
- **←** / **→** previous / next (wrapping); **Home** / **End** first / last; **PageUp** / **PageDown** jump a page of 10. The same keys work in the viewer.
- **Alt+←** / **Alt+→** move back / forward in this session’s browse history; **Ctrl+Alt+←** / **Ctrl+Alt+→** move between directories you have opened. In the viewer, and in the split / triple browse panes, the mouse side buttons also walk directory history.
- **Alt+↑** goes up one level; **F5** refreshes the tree and the gallery.

### Gallery views and thumbnail size

The toolbar has a three-button view segment: **Grid**, **Details**, and **Filmstrip**. Clicking **Grid** switches to grid view; the Grid button also stays lit for Large icons / Small icons / Compact. Clicking **Details** switches to details view (List also lights that button). You can also use these shortcuts:

| View | How to open it |
| --- | --- |
| Grid | **Ctrl+1**, or **G**, or the **Grid** button |
| Large icons | No toolbar button or shortcut. Set **Default view mode** to **Large icons** under **Tools → Preferences... → General**; the current gallery switches and the Grid button stays lit |
| Small icons | **Ctrl+5** |
| List | **Ctrl+2** |
| Details | **Ctrl+3**, or **D**, or the **Details** button |
| Filmstrip | **Ctrl+4**, or the **Filmstrip** button |
| Compact | **Ctrl+6** |

With focus in the gallery, **Ctrl++** / **Ctrl+-** change thumbnail size and **Ctrl+Alt+9** resets it. **Ctrl+0** always fits the current image to the window (and does the same in the viewer).

### Sort, filter, and search

The **Sort:** control above the gallery can sort by **File Name**, **Date**, **Size**, **Resolution**, **Type**, **Camera**, or **Lens**. The arrow switches ascending / descending. Ties are broken by file name.

The box on the right of the toolbar **filters by filename** (placeholder: “Filter by filename...”). Next to it is the **file type** multi-select. **Advanced Filter**, on the sort bar above the gallery, adds camera, lens, and ISO filters, plus the **Include Subfolders**, **Metadata**, and **Recently viewed** checkboxes. **Include Subfolders** scans into subdirectories; **Metadata** extends the filename filter to metadata. **Clear Filters** clears the filename, camera / lens / ISO, **Include Subfolders**, **Metadata**, and **Recently viewed** conditions. **Reset Filters** clears the search box and **Recently viewed**. Neither button turns the default-hidden file-type groups back on.

For a fuller search, use **View → Global Search** (**Ctrl+Shift+F**). The panel can search file names, metadata, analysis results, or paths, and has **Rebuild Index**.

**Note:** the type filter hides **camera RAW** and **headerless gray** (`.gray` / `.grey`) by default. **Sensor dumps (`.raw`) stay visible** by default; do not confuse them with camera RAW. If camera RAW or `.gray` / `.grey` files are in the folder but you do not see them, open the type filter and check the matching groups.

### Split and triple browse

- **View → Split Browse View** (**Ctrl+Shift+S**) opens a second gallery on the right. The pane header has back / forward / up, a path box, **Browse...**, **Clone Left**, **Swap**, and close.
- **View → Triple Browse View** adds a third pane, with the same kind of browse / clone / swap / close controls (the third pane can follow the left directory, or swap with it). Triple browse has no dedicated shortcut; turn it on or off from that menu.
- Click a pane to make it active (the active pane has a highlighted border). **Delete**, rotate, and flip apply to the union of the selections in the open panes.
- **Edit → Copy to Other Pane** (**Ctrl+Alt+C**) and **Move to Other Pane** (**Ctrl+Shift+M**) send the active pane’s selection to the directory shown in the other pane. These items are disabled when both panes show the same directory. The confirmation dialog names the source and destination (you can turn the prompt off in Preferences). Name collisions are saved as `name_1.ext`. Menu-driven copies and moves can be undone with **Ctrl+Z**.

### Slideshow, animations, and color management

- **View → Slideshow** (**S** in the browse window): the default is 3 seconds per image, looping. Change the interval (500–30000 ms) and whether it loops in Preferences. Press **S** again or **Esc** to stop. You need an image selected before it starts.
- GIF, animated WebP, and multi-page TIFF are supported. In the viewer, **Space** plays / pauses, and **,** / **.** step one frame (or page).
- **View → Color Management (CMS)**: when on, colors are converted with the display ICC profile; when off, RGB passes through. The same setting is on the General page of Preferences.

### Supported file formats

MViewer opens common bitmaps, camera RAW, headerless sensor dumps, some HDR formats, and raw YUV. The gallery groups formats roughly as follows:

- **Everyday images:** JPEG, PNG, WebP, TIFF, GIF, BMP; HEIC / AVIF as well when the corresponding Qt image plugin is available. Other extensions Qt can decode appear under “Other formats”.
- **Camera RAW:** for example `.cr2` / `.cr3`, `.nef`, `.arw`, `.dng`, `.rw2`, and others (the live decoder list is authoritative). By default the embedded preview JPEG is shown, which is fast; the status bar tells you whether you are looking at that preview or a full decode.
- **Sensor dumps:** `.raw` is always treated as headerless sensor data (Bayer or monochrome samples), never as camera RAW.
- **Headerless gray:** `.gray` / `.grey`.
- **HDR:** `.exr`, `.pfm`.
- **YUV:** `.yuv`, `.y4m`, plus any extensions mapped in Preferences (defaults include `.nv12`, `.nv21`, `.i420`, `.yuy2`, and others). `.y4m` is header-driven.

### File actions in the gallery

From the thumbnail context menu, the Edit menu, or shortcuts:

- **Open**, **Rename** (**F2**), **Copy** (**Ctrl+C** puts the selected files on the clipboard so you can paste them in File Explorer), **Copy To...**, **Move...** (**Ctrl+M**).
- **Move to Recycle Bin** (**Delete**), **Open Recycle Bin** (**Edit → Open Recycle Bin**), **Show in File Manager** (**Ctrl+E**).
- **Copy path** (**Ctrl+Shift+C**), **Copy filename**.
- When the pointer or focus is on the image list, **Ctrl+V** pastes a clipboard image into the current folder; otherwise the pasted snapshot opens in the viewer.
- **Ctrl+Z** / **Ctrl+Y** undo and redo delete, rename, copy, move, rotate, and flip. The Edit menu names the action that will be undone.

In the full-image viewer, **Delete** and **F2** apply only to the image on screen, not to a multi-selection in the gallery.

---

## The viewer: large images and pixel inspection

The viewer is a separate window. Besides zoom and paging, it offers channel isolation, exposure checks, display adjustment, and review markup.

### Zoom and the pixel grid

- Scroll to zoom freely; **+** / **-** (or **Ctrl++** / **Ctrl+-**) zoom in / out.
- **0**, **Ctrl+0**, or **F** fits the window; **1** is 100% actual size; **2** is 200%.
- Double-click toggles fit and 100%.
- **View → Zoom Presets**: 50%, 100% (Actual Size), 200%, 400%, 800% (Pixel Grid).
- **View → Pixel Grid** shows the inspection grid at 800% and above.
- **Ctrl+L** (viewer context menu “Lock Zoom Ratio”) locks the zoom.
- **F11** toggles full screen; **Esc** leaves annotate or the line-profile tool first, then closes Display Adjust / scopes / the FFT spectrum, then clears a real ROI (and leaves box-select mode). A click without a real drag does not take an extra Esc. After that it closes the info overlay, leaves full screen, or closes the viewer.

### Channels, zebra, and false color

From the viewer context menu, or **Shift+1…6**:

- **Shift+1**: original RGB (no overlay)
- **Shift+2…4**: red / green / blue channel
- **Shift+5**: luminance Y
- **Shift+6**: HSV-V (value)

The same menu has over/underexposure **zebra** and **False Color** for clipping checks. **Tools → Analysis Overlay / Scopes...** opens a dialog to pick the overlay and the zebra threshold. Defaults live on the Analyze page of Preferences. Compare also supports **Shift+1…6** (R/G/B/Y/V).

### Display Adjust

In the viewer, press **G**, or choose **Display Adjust (G)** from the context menu, to open the **Display Adjust** panel:

- **Exposure (EV)**: about −3.0 to +3.0 EV
- **Gamma**
- **Auto-Stretch**
- **Load 3D LUT…**
- **Reset**

These adjustments affect the display only; they are not written to the file. In Compare, **View → Compare Adjust (G)** (shortcut **G**, enabled only while a compare session is open) applies exposure / gamma / auto-stretch / 3D LUT to both panes. If the UI language is Simplified Chinese and that item is not translated yet, the menu may still show the English **Compare Adjust (G)**.

### Line profile, scopes, and review tools

All of these are on the viewer context menu; some have shortcuts:

- **Line Profile (L)**: drag a line to plot R/G/B/luminance along it.
- **Scopes (W)**: luma waveform / RGB parade / vectorscope; further presses cycle then close. **Shift+W** closes immediately.
- **Annotate (A)**: drag a box; **Shift-drag** draws an arrow; right-click deletes. **Add Text Label (T)** adds text. Saved annotations stay visible after you leave A, and a corner badge shows the count.
- **Export Review Image…**: burns annotations into an exported image.
- **Color Checker dE00…**: computes ColorChecker ΔE00.
- **A/B Blind Test…**: compare without knowing which image is A or B.
- **FFT Spectrum**: frequency-domain view.
- **Load CV Boxes…**: overlay computer-vision detection boxes.

### Image info and the pixel inspector

- **View → Image Info** (**Ctrl+I**), or **I** / **M**: toggles the info overlay and the floating metadata panel (format, dimensions, bit depth, channels, color space, DPI, EXIF orientation, ICC, and embedded EXIF / XMP). **Esc** closes them.
- The analysis panel (**F7**) includes a **Pixel Inspector**: hover the image for coordinates and color in RGB, HSV, Lab, YUV, YCbCr, XYZ, or HEX, with a 1×1 to 7×7 neighborhood and a freeze option. The same panel has histogram, focus, metadata, and plugin pages. It analyzes **the current image only**; two-image comparison belongs in Compare.
- The viewer context menu can copy the color under the cursor as Hex (**Shift+C**), RGB (**Shift+B**), Float 0–1, or HSV, or copy the coordinates.
- When the viewer is full screen, the context-menu **Analyze** item leaves full screen first and then opens the panel in the main window.

---

## Compare two or more images

### Entering Compare

Select **2–8 images** in the gallery, then:

- press **P** or **C**
- use **View → Compare Mode**
- or choose **Compare** from the context menu

While browsing a single image, **Space** also quick-compares it in place with the next image (in the viewer, **Space** plays or pauses an animation — see “The same key in different windows”). You can also select 2–8 images across split or triple browse panes.

The images to compare are always chosen by hand in the browser. Compare no longer offers previous-pair / next-pair switching.

### Two-image modes and differences

With exactly two images:

| Key | Mode |
| --- | --- |
| **B** | Flicker |
| **S** | Split |
| **W** | Swipe |
| **O** | Overlay |
| **K** | Checkerboard |

Overlay opacity and checkerboard size sliders appear with their mode. **,** / **.** nudge overlay opacity; **[** / **]** change the difference threshold.

**Show Difference**, or **H**, turns on the difference heatmap. The bottom strip shows **PSNR / SSIM** live. **Align** registers the images with an integer-pixel translation before metrics are computed (you can also make this the default on the Compare page of Preferences). The toolbar can also overlay a histogram or the file name on each compare pane.

### ROI, sync, and pane actions

- **Right-drag** draws an ROI. A right-click without dragging opens the pane menu (including **Export Adjusted Image...**); dragging still draws an ROI.
- The box header shows the reference label (A / B). The HUD shows region statistics. Multi-level synchronized selection and TSV measurement export are supported. **Alt+Arrow** moves the ROI by 1 pixel; **Shift+Arrow** moves it by 10. **Ctrl+Alt+Arrow** resizes the ROI (add **Shift** for a 10-pixel step).
- **Z** / **D** toggle sync zoom / sync pan. **Ctrl+wheel** / **Ctrl+drag** zoom or pan only the image under the pointer, even when sync is on.
- **R** is the synced crosshair; **L** is the pixel link (RGB and delta at corresponding points); **X** swaps the current image with the reference.
- **Alt+R** toggles synced rotate / flip (when checked, it applies to all compare images).
- Hold **1–8** to preview image N in the pane under the pointer; release to restore. Layout presets are **Ctrl+2 / Ctrl+4 / Ctrl+8**. **Ctrl+1** is 100% actual size; **0** / **Ctrl+0** / **F** fit the window. When **Uniform Pixel Scale** is checked, every pane fits at the same scale.
- **I** toggles the Compare sidebar. **?** shows the hint strip at the bottom.
- **Esc** closes Display Adjust first (if open), then clears any ROI — including unsynced per-pane boxes — then exits Compare on a further press.

### Rotate, flip, and adjust in Compare are previews

The sidebar buttons or **Ctrl+R** / **Ctrl+Shift+R** / **Ctrl+Shift+H** / **Ctrl+Alt+V** change only the current pane’s display and **do not overwrite the file**. The adjust panel can set brightness, contrast, gamma, white balance, and USM sharpening per pane, also without writing the file. **Export Adjusted Image...** writes those adjustments (including rotate / flip and crop) at full resolution to a new PNG or TIFF, named `<original>_adjusted.png` by default.

**Ctrl+C** / **Ctrl+S** in Compare copy or save what is on screen, including ROI boxes and statistics chips.

---

## USM sharpen, YUV, and RAW / gray

### USM Sharpen Compare

With one image selected, press **Ctrl+U** (**Tools → USM Sharpen Compare...**; also on the gallery and viewer context menus). The dialog opens maximized, original on the left and the sharpened result on the right.

**Preset** templates provide starting points. The UI names are **Standard General Sharpen**, **Light detail boost**, **Portrait Skin Protection**, **Landscape and architecture clarity**, and **Strong edge enhancement**. Editing amount, radius, or threshold switches the preset to **Custom**. **Sharpen luma only** helps avoid color fringing.

Hold **Space** to see the other side under the pointer. **0** fits the window, **1** is 100%, **2** is 200%. **Ctrl+C** copies the sharpened result; **Ctrl+S** saves it as a new file. The **original is not overwritten**.

### YUV parameters and compare

For raw YUV files, the gallery context menu offers:

- **YUV Parameters...**: set resolution, pixel format, and related options for this file.
- **Compare YUV (PSNR / SSIM)...**: per-frame Y / U / V and 6:1:1-weighted PSNR and SSIM.

The default extension-to-pixel-format map is edited under **Tools → Preferences... → YUV**.

### Full RAW decode, and `.raw` / `.gray` parameters

- **View → Decode Full RAW** (**Ctrl+Shift+D**, also on the viewer context menu) decodes sensor data for the current camera RAW. Run it again while a decode is in progress to cancel.
- **Preferences → General → RAW display** can prefer the embedded preview, fully decode when the preview is under 90% of the sensor, or always decode full RAW.
- **`.raw` files**: size is first read from a `4096x3072`-style token in the file name and checked against the file size. **RAW Parameters...** on the context menu changes only this file for the current run; defaults are on **Preferences → RAW**. What you see is a fast preview (black level, white balance, gain, demosaic, and gamma). Rotate / flip are disabled in the ordinary viewer (the files are read-only there); temporary rotate in Compare still works.
- **`.gray` / `.grey` files**: **Gray Parameters...** sets size and storage; defaults are on **Preferences → Gray**.

The full RAW / gray parameter reference is in the [User Guide](USER_GUIDE.md), section 8.

---

## Analysis, plugins, and Python scripts

- **View → Analysis Panel** (**F7**): histogram, statistics, pixel inspector, and metadata for the current single image, plus any loaded analyzer plugins (PSNR, SSIM, MTF50, noise, entropy, dead-pixel, ColorChecker, and others — whatever the Plugin Manager has actually loaded).
- **Tools → Batch Analysis Export...** (**Ctrl+Alt+A**, or **Batch Analysis Export** on the gallery context menu): runs the active analyzer pipeline on the selected images and can write CSV / TSV.
- **Tools → Plugin Manager...**: scans plugin search paths and shows each file’s path and SHA-256. Loading a native plugin asks you to **Trust and load** first (the default is Cancel). You can enable or disable plugins, revoke trust, or add a search path. Plugins may provide analyzers, decoders, exporters, or importers.
- **Tools → Run Python Script...**: runs a user-supplied `.py` script on the current image. If no interpreter is found, set the `MVIEWER_PYTHON` environment variable.

---

## Export, reports, and session packages

- **File → Export Report...**: writes a report of the current analysis / comparison as HTML, Markdown, JSON, or CSV. An HTML report can include a preview, a difference heatmap, ROI statistics, and PSNR / SSIM. An image must be open first; if analysis is still running, wait for it to finish.
- **File → Export Images...**: batch-export images. The **image metadata list** modes (CSV / JSON / HTML) write each file’s name, size, and channel means — they are not the analysis report above. Those list modes and “copy to clipboard” hide format, quality, scale, and watermark options.
- **Export Adjusted Image...** on a compare pane writes the preview adjustments to a new PNG or TIFF and leaves the original alone.
- **Tools → Export Session Package...** / **Import Session Package...**: pack a compare review and the referenced images into a `*.mviewer-session` file so someone else can reopen the same session. Export requires an open compare session.
- **Tools → Export Settings...** / **Import Settings...**: back up or restore application settings.
- **Tools → Batch Rename...** (**Ctrl+Shift+B**): loads every image in the current browse folder (gallery order, including the active filter). Templates such as `{name}`, `{ext}`, `{n}`, `{total}`, and `{seq:3}` can be combined with find / replace (regular expressions allowed). **Rename** writes the new names to the original files. Swapping names inside the batch is safe; if a new name is already used by another file in the folder, confirming once sends that file to the Recycle Bin and replaces it.

---

## Workspaces, projects, and session recovery

- **File → Save Workspace** / **Open Workspace**: a `.mvws` file stores the open directory, the compare image set, ROI coordinates, and compare-session state such as zoom and pan, so you can restore the scene later or on another machine.
- **File → Save Project** / **Open Project**: a `.mvproj` file stores a fuller project (dataset roots, multiple workspaces, and evaluation configuration).
- If the app did not close normally, the next launch may show **Restore Last Session** (“The last session did not close normally. Restore the last viewed images and directory?”). Crash dumps are written to `crash-reports` under the application data directory (`%APPDATA%\MViewer\crash-reports` on Windows), and a **Crash Report** prompt may appear.

---

## Preferences, language, theme, and updates

**Tools → Preferences...** has these pages:

- **General**: interface theme (follow system / dark / light), UI language (follow system, English, or Simplified Chinese — takes effect immediately), default view and sort, thumbnail size, slideshow interval and loop, confirm before delete / copy or move / modifying the original, GPU rendering, color management, automatically check for updates on startup, RAW display, a translucent Windows 11 sidebar (Mica), plus decoded-image and thumbnail disk-cache limits and **Clear caches now**.
- **Compare**: defaults for the compare window (for example alignment).
- **Analyze**: default analysis overlay (none, zebra, false color, single channel) and the zebra threshold.
- **YUV**: extension-to-pixel-format mapping.
- **RAW** / **Gray**: default decode parameters for headerless `.raw` and `.gray` / `.grey` files.

**Help → Check for Updates...** can be used at any time, even if automatic checks are off. **Skip this version** hides that release until a newer one appears.

**Help → About** shows the current version. **Help → Diagnostics → Memory Timeline** is a diagnostic view of cache use, not an everyday feature.

---

## Actions that change the original file

These write to the file on disk. Confirm first if you are unsure. Preferences can require confirmation before the original is modified. Most file operations can be undone with **Ctrl+Z**.

| Action | How to open it | What happens |
| --- | --- | --- |
| Rotate 90° | **Edit → Rotate 90° Clockwise** / **Rotate 90° Counterclockwise** (**Ctrl+R** / **Ctrl+Shift+R**) | Overwrites the original in Browse or the viewer. For JPEG, MViewer prefers to rewrite only the EXIF orientation tag and leave pixels and other EXIF alone; if that is not possible, the file is re-encoded (JPEG quality 95). The same shortcuts in Compare are preview-only and do not write the file. |
| Flip | **Edit → Flip Horizontal** / **Flip Vertical** (**Ctrl+Shift+H** / **Ctrl+Alt+V**) | Same rule: overwrite in Browse / the viewer, preview only in Compare. With no image selected the items are disabled and the status bar explains why. `.raw` cannot be rotated or flipped in the ordinary viewer. |
| Delete | **Delete**, or **Move to Recycle Bin** | Files go to the system Recycle Bin when possible. Some locations (for example network drives) may use MViewer’s own trash folder instead. |
| Rename | **F2**, or **Tools → Batch Rename...** | Renames the original file, singly or in a batch. |
| Move | **Ctrl+M**, or **Move to Other Pane** | The file leaves its original directory. |
| Paste into the folder | **Ctrl+V** with gallery focus | Writes a new file into the current browse folder. |

By contrast, these **do not** overwrite the original: preview rotate / flip / adjust in Compare and USM, Display Adjust, and viewer annotations (unless you choose **Export Review Image** or **Export Adjusted Image...** and save a new file), or a copy to the clipboard.

---

## The same key in different windows

A few keys mean different things in Browse, the viewer, and Compare — this is the part that usually trips people up:

| Key | Browse (main window) | Viewer | Compare | USM |
| --- | --- | --- | --- | --- |
| **G** | Grid view | Display Adjust | Compare Adjust (both panes) | — |
| **D** | Details view | — | Sync pan | — |
| **S** | Slideshow | — | Split | — |
| **W** | — | Scopes | Swipe | — |
| **L** | — | Line profile | Pixel link | — |
| **R** | — | Marquee / ROI mode | Synced crosshair | — |
| **1** | — | 100% actual size | Hold to preview image 1 | 100% |
| **Ctrl+1** | Grid view | — (the viewer does not handle this shortcut, and it does not change the gallery) | 100% actual size | — |
| **Space** | Quick-compare with the next image | Quick-compare; play / pause an animation | Hold to show the other side | Hold to show the other side |
| **Ctrl+R** | Rotate and write the file | Rotate and write the file | Preview rotate (no write) | — |
| **Ctrl+C** | Copy the selected files | Copy image pixels | Copy the on-screen view (including ROI chips) | Copy the sharpened result |
| **I** | Image Info | Image Info | Compare sidebar | — |

The full tables are in the [User Guide](USER_GUIDE.md), sections 13 and 14, and in the in-app **F1** dialog.

---

## Where to get help

- This page: [Newcomer Guide](NEWCOMER_GUIDE.md) (Chinese: [NEWCOMER_GUIDE.zh_CN.md](NEWCOMER_GUIDE.zh_CN.md))
- The fuller user guide and shortcut tables: [USER_GUIDE.md](USER_GUIDE.md)
- In the app: **Help → User Guide** (a shorter everyday path, in the current UI language); **Help → Keyboard Shortcuts** or **F1** (the full key table)
- Version and updates: **Help → About**, **Help → Check for Updates...**
- Build, architecture, and contributing notes are in the repository [README](../README.md)

This guide has no screenshots: the tree does not currently ship a genuine UI capture that is suitable to publish with the docs, so the layout is described in text only, rather than with a generated mock interface.
