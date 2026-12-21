# BASIC256

[![Build](https://img.shields.io/github/actions/workflow/status/uglymike17/basic256/build.yml?label=CI)](https://github.com/uglymike17/basic256/actions)
[![Latest release](https://img.shields.io/github/v/release/uglymike17/basic256?include_prereleases)](https://github.com/uglymike17/basic256/releases)
[![License: GPLv3](https://img.shields.io/badge/license-GPLv3-blue)](license.txt)

> **BASIC256 is a small, approachable language that lets a beginner gradually grow into graphics, simulation, games and systems programming.**

<p align="center">
  <img src="resources/icons/basic256_256.png" width="160" alt="BASIC256 logo">
  &nbsp;&nbsp;&nbsp;&nbsp;&nbsp;
  <img src="BitBot_Hello.png" height="160" alt="BitBot, the BASIC256 mascot">
</p>

BASIC256 is a free, open-source BASIC programming environment for beginners and hobbyists. It is the actively maintained continuation of the original BASIC256, modernized for **Windows, Linux, macOS and the Web** while retaining compatibility with existing BASIC256 programs.

- 🌐 [Homepage](https://basic256.org)
- 📚 [Documentation](https://doc.basic256.org)
- ▶️ [Run BASIC256 in your browser](https://run.basic256.org)
- 💾 [Download releases](https://github.com/uglymike17/basic256/releases)

## Why BASIC256?

- Designed specifically for beginners and hobbyists
- Simple BASIC syntax
- Immediate graphics and sound
- Cross-platform desktop and Web versions
- Free 600+ page ebook on Homepage - start as beginner and end as expert 
- Many example programs to learn from and experiment with
- Multilingual IDE and Documentation site
- Free and open source under GPLv3+

## Try it in your browser

No installation is needed. The WebAssembly version provides the full editor and interpreter directly in your browser.

**[▶ Run BASIC256](https://run.basic256.org)**

For example:

```basic
# bubbles.kbs — random transparent colorful circles
clg
fastgraphics

for i = 1 to 500
    color rgb(int(rand*256), int(rand*256), int(rand*256), 100+int(rand*150))
    circle rand*graphwidth, rand*graphheight, rand*40
    refresh
next i
```

![The bubbles program typed into the BASIC256 editor in a browser tab, with its result in the Graphics Output pane on the right: hundreds of overlapping translucent circles in random colours and sizes filling the canvas](Basic256_in_Browser.png)

The browser version supports several useful URL modes:

| URL parameter | Purpose |
|---|---|
| `?run=name` | Run a bundled Example |
| `?url=path/file.kbs` | Load a program from the site |
| `?src=...` | Load source encoded in the URL |
| `&mode=ide` | Full IDE, auto-run |
| `&mode=edit` | Full IDE, loaded but not run |
| `&mode=graph` | Graphics-only mode |
| `&mode=text` | Text-only mode |
| `&mode=app` | Text + graphics, without the editor |

For example:

- `https://run.basic256.org/?run=Mandelbrot-256&mode=graph`
- `https://run.basic256.org/?run=BubbleUniverse_variations`

This makes the Web version useful not only for learning, but also for sharing and embedding BASIC256 programs.

### Hosting it yourself

Copy the WASM build to any static host served over **HTTPS**, and send these two headers that the multithreaded build relies on:

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

With those in place the page loads in a single pass — no reload — and the bundled `coi-serviceworker` helper (only needed because GitHub Pages can't send those headers itself) is no longer required.

### Browser differences

The browser runs inside a sandbox, so some desktop features are unavailable:

- Files created by a running program exist only for the current browser session.
- Programs in the editor persist across refreshes.
- `SOUND`, `SAY` and related features use browser audio/speech support and could be unavailable.
- TCP networking, `SYSTEM`, serial ports, database/SQL and printer commands are unavailable.
- Projects are desktop-only: the browser cannot open a folder from your disk, so it has no project menu items and no Project window. `INCLUDE` of the bundled modules still works.
- Large fractals and simulations generally run slower than on the desktop.
- Media such as `SOUNDLOAD` and `IMGLOAD` can be loaded from paths relative to the Web page, subject to normal browser CORS rules.

## What's new

### BASIC256 2.4

#### 🧱 Records
- **`TYPE` … `END TYPE`:** Declares a record type and its fields; a field ending in `$` starts as `""`, any other as 0. `DIM p AS Particle` makes a record, `DIM swarm[100] AS Particle` an array of records, `REDIM` enlarges it with fresh records, and `Particle()` gives a new record in an expression.
- **Fields:** Read and written with a dot and every assignment operator — `p.x = 10`, `swarm[i].vy += 0.1`, `swarm[i].age++`, `m["hero"].x`. Records can hold records, and `w.player.x = 1` changes the field inside, however deep.
- **Whole Records:** Assigning a record copies it, and so does passing it to a function or subroutine unless the parameter is `ref()`. `PRINT` and `STRING()` show it as `Particle{x=10, y=0, name$="dot"}`, `TYPEOF` gives the new `TYPE_RECORD`, and `=` and `<>` compare two records field by field.
- **Checked Early:** An undeclared field, an unknown type after `AS` or a malformed `TYPE` stops the program from compiling; a missing field or a dot after something that is not a record at run time is an error `TRY`/`CATCH` can catch. `type` stays free as a variable name.
- **Example & Benchmark:** `Examples/Records/particles_records.kbs` keeps a particle fountain in an array of records, and `TestSuite/Benchmark` times the same update on parallel arrays and on records.

#### 🔀 ELSEIF
- **`ELSEIF condition THEN`:** Any number of `ELSEIF` branches can come between a block `IF … THEN` and its `ELSE`. Only the first branch whose condition is true runs, and a condition is only evaluated when every one above it was false. `ELSEIF` is one word: `ELSE` followed by `IF` on the same line is still an `ELSE`.
- **Checked Early:** `ELSEIF` without an `IF`, after the `ELSE` of its `IF`, or inside a one-line `IF … THEN` stops the program from compiling.

#### 📁 Projects
- **A Folder Is a Project:** A folder with a `project.json` in it holds a main program and the modules, pictures, sounds and data files it needs. Open it with *File/Open Project…*, *File/Recent Projects*, by dropping the folder on the window, or from the command line (`basic256 MyGame`, `basic256 -s MyGame/project.json`). Run always runs the main program, whichever file is in front; *Run/Run Current File* (Ctrl+Shift+F5) tries a module on its own.
- **Paths From the Project:** In a project `INCLUDE`, `IMGLOAD`, `SOUNDLOAD`, `OPEN` and the rest start at the project folder, from any of its files and wherever BASIC256 was started, and the program may use every file in the folder without being asked. `INCLUDE` looks in the project's `Modules` folder before the bundled modules and reads a file only once, and a name that differs from the file only in case gives a warning on Windows and macOS, as it would fail on Linux and in the browser.
- **New Project:** *File/New Project…* starts from a template — Empty, Multi-module, or Game with assets (a ball moved with the arrow keys, with its picture and sound in `Assets`) — in a *BASIC-256 Projects* folder in Documents by default.
- **Working as a Whole:** *Save Project* saves every changed file of the project, *Close Project* asks once about unsaved changes, and Run and Debug save the project first (a preference). A project reopens with the tabs it had; the main program's tab has a home icon, and a tab's tooltip says where its file is in the project.
- **Project Window:** *View/Project Window* (Ctrl+Shift+P) shows the project folder as a tree above Variable Watch, with the main program in bold and unsaved files marked. Double-click opens a program, previews a picture or plays a sound; the right-click menu makes modules and folders, adds existing files, renames (F2) and deletes to the trash; drag and drop copies files in, moves them between folders, or writes a file's path into the editor.
- **Guide:** `PROJECTS-USER.md` walks students through making and organising a project.

#### 🎞️ Animated GIFs
- **Animated Sprites:** `SPRITELOAD` reads every frame of an animated GIF, and `SPRITEPLAY n` plays it — a number of times or for ever, forward, ping-pong or in reverse — at the speed the file sets, even during `PAUSE`. `SPRITESTOP`, `SPRITEFRAME` and `SPRITESPEED` control it, and `SPRITEFRAME()`, `SPRITEFRAMES()` and `SPRITEPLAYING()` report on it. `SPRITECOLLIDE` uses the frame showing.
- **Recording GIFs:** `GIFBEGIN "file.gif"` starts recording the graphics window, each `GIFFRAME` adds what it shows as a frame, and `GIFEND` writes the file; the frame delay and loop count can be set for the whole file or per frame, and `GIFRECORDING()` says whether a recording is open. A recording left open when the program ends or stops is still written, and in the browser the finished GIF is offered as a download.
- **Still GIFs:** `IMGSAVE "picture.gif"` or `IMGSAVE file, IMAGETYPE_GIF` saves the graphics window as a GIF.
- **New Errors:** 146 for a picture format the installation cannot read, and 151–159 for GIF recording mistakes, all catchable with `TRY`/`CATCH`. GIFs are written with [msf_gif](https://github.com/notnullnotvoid/msf_gif) by Miles Fogle.
- **Examples:** `TestSuite/gif` has test GIFs and demonstration programs for playing and for recording.

#### 🔤 New Reserved Words
- **No Longer Variable Names:** `elseif`, `as`, `type_record`, `endtype` (END TYPE written as one word), `gifbegin`, `gifframe`, `gifend`, `gifrecording`, `imagetype_gif`, `spriteplay`, `spritestop`, `spriteframe`, `spriteframes`, `spriteplaying` and `spritespeed` are now keywords. A program from an older version that uses one of them as a variable name stops with a compile error until the variable is renamed. `type` on its own is still free.

#### ⚡ Faster Calls
- **Functions & Subroutines:** Calling your own functions and subroutines is faster, up to four times as fast in a long program: a call no longer costs more the more names the program uses, and the memory for its variables is recycled.
- **Call Benchmark:** `TestSuite/Benchmark/callbench.kbs` times only function and subroutine calls and prints a checksum after each, so two builds can be compared for speed and for giving the same answers.

#### ✍️ Editor Help
- **Completion List:** While you type, a list offers the words that fit where the cursor is — statements and templates at the start of a statement, functions, constants and your variables inside one, labels after `GOTO`/`GOSUB`, subroutines after `CALL`, a record's fields after a dot and record types after `AS`. It opens after two letters or with Ctrl+Space; templates write a whole `IF` (with or without `ELSEIF`), `FOR`, `WHILE`, `DO`, `FUNCTION`, `SUBROUTINE`, `BEGIN CASE`, `TRY` or `TYPE` block.
- **Hints:** Typing a call shows how the statement or function is written, with the value being typed in bold (Ctrl+Shift+Space at any time); your own functions and subroutines are described by the comment above them. Resting the mouse on a word says what it is. Descriptions are in the IDE's language where the help pages are translated.
- **Live Checking:** Errors are underlined in red and warnings in orange while you type — every compile error a Run would report, plus a `GOTO`, `GOSUB` or `CALL` to nothing, an unknown function, a module function whose module is not included, and the wrong number of values for your own functions and subroutines.
- **Colouring & F1:** Keywords are coloured from the same list F1 uses, so a variable such as `mid$` is no longer coloured as `MID`, and module functions are shown in italics. F1 finds the right page however a keyword is written (`colour`, `end case`, `input integer`, `error_divzero`, module functions). Three switches under *Preferences/User/Editor* turn completion, hints and checking off.
- **Beautify:** *Edit/Beautify* puts `ELSEIF` level with its `IF`, `ELSE` and `END IF`, and indents the fields between `TYPE` and `END TYPE`.
- **Variable Watch:** Shows a record as `R` with its type's name and a row for each field.

#### ⚙️ Fixes
- **`REDIM`:** Enlarging an array that holds maps no longer crashes BASIC256.

#### 📦 Platform
- **Linux x86_64:** The AppImage and tar.gz no longer carry a second, older copy of FFmpeg beside Qt's own, which makes them much smaller.
- **Qt 6.12.1:** Every build — Windows, Linux, Raspberry Pi, macOS (Apple Silicon and Intel) and the browser version — is made with Qt 6.12.1. The Intel Mac app still needs macOS 15 (Sequoia).

### BASIC256 2.3.3

#### 🐞 Debugger
- **Pause (F6):** *Run/Pause* stops a running program at its next line, so it can be looked at and then stepped, run on or stopped like a Debug run. The Variable Watch window fills in with every variable as the program pauses.
- **Step Over (F10) & Step Out (Shift+F11):** Step Over runs the current line, including any `GOSUB`, subroutine or function it calls, and stops at the next line. Step Out runs on until the current `GOSUB`, subroutine or function returns and stops back on the line that called it. Both still stop at a breakpoint on the way.
- **Stop on Error:** A Debug run that hits an error stops on the line with the error instead of ending, so the variables can still be inspected. A normal Run, and errors caught with `TRY`/`CATCH` or `ONERROR`, are unchanged.
- **Faster Run to:** With the debug speed in Preferences at *Fast*, *Run to* reaches the breakpoint at full speed. When the debugger stops, an Edit window hidden with `EDITVISIBLE 0` is shown again with the current line in view.
- **Variable Watch:** Shows the first 1000 elements of an array or map and the first 1000 characters of a string, so a huge value no longer holds up a Debug run. Map elements appear as they are assigned.

#### 🌐 Help
- **F1 in Your Language:** F1 opens the help page for the word under the cursor in the IDE's language — Dutch, French, German, Hindi, Italian, Portuguese, Russian or Spanish — now that [doc.basic256.org](https://doc.basic256.org) has every keyword page in each of them.

#### ⚙️ Fixes
- **Compiler:** Running a program many times in one IDE session no longer leads to false compile errors such as "CONTINUE DO without matching DO" (each `FOR`…`NEXT` used to leave an entry behind on the parser's stack).
- **BasicPaint:** The circle sizing outline no longer leaves traces on the canvas.

### BASIC256 2.3.2

#### 🌐 Languages
- **Hindi Added:** The whole IDE can now be shown in Hindi (`basic256 -l hi`, or automatically on a system set to Hindi) — menus, toolbars, output windows, Find/Replace, Preferences, the About box, permission prompts and every compile and run-time error message. Menu items keep their English Alt-key letter in brackets, so keyboard shortcuts are the same as in English.
- **Translations Completed:** The menus, the Preferences window, the persistent settings browser and the About box are now fully translated in Dutch, French, German, Italian, Portuguese, Russian and Spanish, including newer items such as *Save All*, *Zoom*, *Theme* and *Wrap Long Lines*. Each menu item has its own Alt-key letter, so shortcuts no longer clash. Choose a language with `-l` and its code: `de`, `en`, `es`, `fr`, `hi`, `it`, `nl`, `pt` or `ru`.

#### ⚡ Faster Graphics
- **Screen Updates:** Without `FASTGRAPHICS`, the graphics window is now updated at most once per screen frame (every 16 ms) instead of after every statement, so 5000 `RECT` statements run about as fast as with `FASTGRAPHICS`. A single drawing still appears at once, and the window is always brought up to date at `PAUSE`, `INPUT`, `FRAMERATE`, dialogs, debugger steps and program end; `REFRESH` still updates immediately.
- **Display Format:** The graphics window is kept in the format the screen uses, so it takes less work to show. A partly transparent colour may read back very slightly different with `GETPIXEL`/`GETSLICE`; solid colours read back exactly.

#### 🐞 Fixes found while writing *A Guide to BASIC256*
- **No More Crashes:** `DBINT`, `DBFLOAT`, `DBSTRING` and `DBNULL` on a record set that was never opened give error 34, and `READBYTE` on a file that is not open gives error 7, instead of closing BASIC256.
- **Maps:** `ASSIGNED(m[key])` and `key IN m` answer false for a missing key instead of stopping the program, so a program can check before reading.
- **`ISNUMERIC`:** True only for a number or a string written as one; strings such as `"1,5"` or `"1x5"` no longer count.
- **String Arrays:** `a$[i] += "y"` now adds the text to the end, as it does on a plain variable.
- **Sound:** `SOUNDWAVEFORM` keeps fractional amplitudes and durations, `SOUNDHARMONICS` uses every row of a two-column array, and a waveform of exactly `SOUNDSAMPLERATE` values plays at full volume.
- **Toolkit Module:** Captions use Tahoma on Windows and BASIC256's default font elsewhere, at normal weight; the new `tk_fontname$()` returns that font. Checkbox and radio labels stay clean when redrawn.

#### ⚙️ Core
- **Memory Safety:** Returning from a function or subroutine now frees its variables correctly.

### BASIC256 2.3.1

#### 🎨 Graphics & Examples
- **Toolkit Module:** New `Modules/toolkit.kbs` (`INCLUDE "toolkit.kbs"`) draws a classic-style interface on the graphics output: buttons, checkboxes, radio buttons, sliders, spin boxes, tabs, group boxes, drawing fields and editable text fields, each with a hit-test function for mouse clicks. `CALL tk_help()` lists them all.
- **New Examples:** `Examples/GUI-Demo` shows each toolkit element at work, and a series of Falling Sand programs builds up the final program step by step. `Examples/Fun` adds `balgame256.kbs`, a ball-catching game played with the mouse, and `FallingLetters.kbs`, a falling-letters rain effect.
- **Mouse Clicks:** `CLICKX`, `CLICKY` and double-clicks now work across a graphics window scaled up by `GRAPHSIZE` or zoomed from the View menu, reporting the graphics pixel under the pointer. A negative scale shows the whole picture turned round.

#### ⚙️ Language
- **`ARRAYADD` Added:** Appends to the end of an array — a value to a 1D array, a row to a 2D array (`ARRAYADD points, x, y`) — and turns an empty variable into an array, so tables can be built in a loop without `DIM`.
- **Module Prefixes (breaking):** Every routine in the bundled modules now carries its module's prefix — `ma_` for `math.kbs`, `tu_` for `turtle.kbs`, `tk_` for `toolkit.kbs` — and each module has a help routine (`ma_help`, `tu_help`, `tk_help`). Programs from 2.3.0 must use the new names (e.g. `ma_hypot`, `tu_forward`).
- **Number Range:** A whole-number literal too big for 64 bits is now reported as "Number too large" at compile time.

#### 🖥️ IDE & Files
- **Dark Theme:** *View/Theme/Follow System* turns the whole IDE dark when the OS is in dark mode — menus, toolbars, docks, dialogs and the Variable Watch window included. Windows 10 uses the Fusion style while dark.
- **Save As:** Opens in the program's own folder with its name filled in. Examples are never overwritten — saving one asks for a new name, and the Examples folder cannot be chosen as a save location.
- **Overwrite Warning:** New preference, *Warn when overwriting an existing file* (on by default). Untick it to let Save write straight back to the program's own file. The old *Automatically save program when it is successfully run* option has been removed.

#### 📦 Platform
- **Raspberry Pi:** The Pi archive now includes the `TestSuite` and the benchmark.
- **Windows Installer:** The installer and uninstaller detect a running BASIC256 and offer Retry/Cancel instead of failing on `basic256.exe`.

### BASIC256 2.3.0

#### 🔒 Security & Filesystem
- **File Access Prompts:** Accessing files/folders outside the program's root directory now triggers a user confirmation prompt (`OPEN`, `KILL`, `MKDIR`, `IMGSAVE`, `DBOPEN`, SQL targets, etc.).
- **Loopback Network Default:** `NETLISTEN` now listens exclusively on `127.0.0.1` by default. Network access can be enabled in *Preferences/Advanced*.
- **Directory Commands:** `MKDIR` restored (works without `SYSTEM`). `RMDIR` has been permanently removed for safety.

#### 💻 Text & Console Enhancements
- **`TEXTSCREEN` Added:** Convert the Text Output window into a true grid-based character screen with fixed dimensions and optional square cells (`TEXTSCREEN cols, rows [, square]`).
- **Console Controls:** `LOCATE` positions the cursor for in-place overwriting. Added `TEXTCOLOR`, `TEXTBACKGROUND`, `TEXTFONT`, and `TEXTCHAR()`.

#### 🎨 Graphics & Audio
- **Color & Sprites:** Added `HSV(h, s, v [, a])` color function, 3D Noise support via `NOISE(x, y, z)`, and `SPRITETEXT` to render text directly onto sprites.
- **Sprite Scaling:** `SPRITEW` and `SPRITEH` now accurately report transformed dimensions.
- **Coordinate Mapping:** `IMGLOAD`, `GETSLICE`, and `PUTSLICE` now respect custom `WINDOW` coordinates.

#### ⚙️ Language & Core Fixes
- **Array Sorting:** New built-in `SORT` statement for 1D and 2D arrays (`SORT array [, col] [, ASCENDING|DESCENDING] [, IGNORECASE]`).
- **Subroutine Pass-by-Reference Fix:** Subroutines declaring `ref()` parameters now correctly modify the caller's target variable passed without an explicit `ref()` wrapper.
- **Syntax Improvements:** Fixed an issue where statements without arguments followed by a colon (e.g., `NEXT:`, `CLS:`) were misidentified as labels.

#### 📦 Platform & Suite Updates
- **Raspberry Pi:** Fixed missing SQLite driver error for `DBOPEN`.
- **Benchmarking & Examples:** Added `TestSuite/Benchmark` utility and a new SQLite console demo (`Examples/DataBase/GamesDB.kbs`). 

#### 🌐 Homepage Enhancements
* **Gallery Page** There is now a Gallery page on basic256.org where you can run the examples directly in a pop-up Browser window.

### BASIC256 2.2.0

#### ⚡ Performance & Memory
- **Execution Speedup:** Overall execution is 20–25% faster due to optimized runtime value handling across arithmetic, drawing, and array operations.
- **Array Optimization:** Arrays use ~50% less memory. Whole-array operations (`DIM`, `REDIM`, array copying, `MAT` statements) run 3–5x faster.

#### 📐 New Features & Math Operators
- **Vector Operators:** Added `DOT`, `CROSS`, `NORM(v)`, and `UNIT(v)` for vector arithmetic on standard 1D/2D arrays.
- **Matrix Operators:** New `MAT` statement adds following matrix operations: `MUL`, `ADD`, `SUB`, `INV` and `TRN`.
- **Turtle Graphics Module:** Added `Modules/turtle.kbs` (`INCLUDE "turtle.kbs"`) for turtle-style relative drawing (`t_forward`, `t_left`, `t_goto`, etc.).
- **`FRAMERATE` Control:** New `FRAMERATE fps` statement locks drawing loops to a target frame rate (e.g., `FRAMERATE 60`), automatically adjusting for system speed differences.
- **OpenSimplex noise:** Added `NOISE` for smooth, repeatable OpenSimplex noise (ideal for terrain, clouds, and paths). Tied to `SEED` for deterministic output.

#### ⚙️ Core Enhancements & Fixes
- **Unlimited File Size:** Removed the ~5,000-line program length limit (including `INCLUDE` files).
- **Improved `PAUSE`:** Accurate millisecond-level precision across all platforms; instantly interruptible by clicking Stop.
- **Syntax Adjustments:** `MOD` is now a case-insensitive keyword (reserved word).

#### 🎨 Custom Coordinates & Rendering
* **`WINDOW` Statement:** Set custom coordinate systems and axis orientations (`WINDOW x1, y1, x2, y2`), with middle-point centering or graph paper orientation. `MOUSEX`, `MOUSEY`, `PIXEL`, etc. adapt automatically.
* **Subpixel Drawing:** Graphics statements (`PLOT`, `LINE`, `CIRCLE`, `RECT`, `TEXT`, etc.) now accept fractional coordinates for precision positioning.

#### ⚙️ Code Readability
* **Multi-line Literals:** Array and map literals (`{ ... }`) can now span multiple lines with inline comments (`#`), allowing clean table and matrix layouts.

### BASIC256 2.1.1

#### ⚡ Performance Improvements
* **Faster Execution:** Arithmetic-heavy loops run roughly 2x faster due to internal memory reuse for intermediate values and reduced interpreter step overhead. Gains are highest in the WASM/browser build.

#### 🌐 Browser (WASM) Enhancements
* **Session Persistence:** Editor state, open tabs, active selection, and file names now auto-persist in the browser across tab closes, page refreshes, or browser restarts.

#### 🪟 Windows & UI Fixes
* **Windows 11 Scaling:** Menu bar titles (`File`, `Edit`, `View`, etc.) now properly scale and adjust spacing based on system text size settings.
* **Streamlined Windows Installer:** Removed the redundant standalone Microsoft VC++ Redistributable installer file (still bundled within the main installer when needed).
* **Updated Links:** Updated *Help/About* to include the main site (`https://basic256.org`) alongside the documentation portal.

### BASIC256 2.1.0

> **Major Update:** BASIC-256 has migrated to **Qt 6**, enabling WebAssembly (WASM) browser execution, modern UI features, and relicensing to **GPL v3 or later**.

#### 🖥️ IDE & Modernization
* **Qt 6 & WASM Support:** Ported codebase to Qt 6 and CMake. You can now run BASIC-256 directly in a web browser!
* **UI Themes & Layout:** Added **Light**, **Dark**, and **Follow System** themes (*View/Theme*). Window maximizing and docking now preserve balanced pane proportions.
* **New `MAXIMIZE` Statement:** Programmatically maximize (`MAXIMIZE 1`) or restore (`MAXIMIZE 0`) the IDE window.
* **Mascot & Visuals:** Introduced new program logo, transparent app icons across all platforms, and the **BitBot** mascot.
* **Built-in Modules:** `INCLUDE` statements now directly access bundled libraries (e.g., `include "math.kbs"`) in the browser.

#### 🌐 WebAssembly (WASM) & Mobile
* **Mobile Audio & Touch:** Full audio/speech support on iPad/iPhone and touch-driven interaction for browser demos.

#### 💻 CLI & macOS
* **New CLI Flags:** `-f` (fullscreen run), `-s` (silent mode with suppressed screen output for background processing/testing), and `-g` (shows graphics pane only).
* **macOS Sequoia:** Added official Intel macOS support (requires macOS 15+).

#### 📚 Documentation & Help
* **New Documentation Portal:** Replaced legacy docs with a modern Docusaurus site at `doc.basic256.org` (accessible via `F1` or *Help/Online Help*).
* **Documented Features:** Added docs for `ELLIPSE`, `SETGRAPH`, `GETARRAYBASE`, optional `LET`, bit-shifts (`<<`, `>>`), and compound assignments (`&=`, `;=`).

## Desktop application

The desktop application provides the familiar BASIC256 three-pane environment:

- **Editor** — write and edit BASIC programs.
- **Text Output** — program output and console-style interaction.
- **Graphics Output** — immediate drawing and animation.

The same BASIC256 programs can therefore be developed on the desktop and shared through the Web version.

![The BASIC256 desktop IDE on Windows running the Bubble Universe demo, with the syntax-highlighted source on the left and the Text Output and Graphics Output panes on the right](Basic256-IDE.png)

## Download & install

Get the latest builds from the **[Releases](https://github.com/uglymike17/basic256/releases)** page.

| Platform | Status | Notes |
|---|:---:|---|
| Windows | ✅ | ZIP and installer builds available. SmartScreen will initially block the installer as it comes from an unknown source — "More info" → "Run anyway" fixes this. |
| Linux x86 | ✅ | Tarball and AppImage builds. A much smaller `.deb` comes from Debian itself: BASIC256 2.3.2 is in Debian 14 "Forky" (testing) main and in Debian Unstable "sid" main. |
| Raspberry Pi | ✅ | Tarball and AppImage builds. BASIC256 2.3.2 is in Raspbian Testing main. |
| macOS Apple Silicon | ⚠️ | Requires macOS 15 (Sequoia) or newer. |
| macOS Intel | ⚠️ | Requires macOS 15 (Sequoia) or newer. Separate x86_64 build. |
| WebAssembly | 🧪 | Usable, with the browser limitations described above. |

### macOS

The supplied macOS applications are ad-hoc signed rather than notarized. If Gatekeeper reports that the application is damaged, try:

```console
xattr -cr /Applications/basic256.app
```

For older macOS versions, the original Qt5-based BASIC-256 2.0.0.11 may be an alternative, or BASIC256 can be built from source against Qt 5.15.

### Raspberry Pi

The Raspberry Pi build is intended for modern Raspberry Pi Linux installations. Speech support may require `speech-dispatcher` to be installed separately.

## Command line

BASIC256 can also run programs from a terminal:

| Short | Long | Effect |
| :---: | :--- | :--- |
| -h (-? on Windows) | --help | Display command-line help. |
| | --help-all | Display command-line help including Qt-specific options. |
| -v | --version | Display the BASIC-256 version. |
| -r | --run | Load and run the specified .kbs program. Must precede the filename. |
| -a | --app --application | Load and run the specified .kbs without the Edit window. |
| -g | --graph | Load and run the specified .kbs with only the Graphics window. |
| -t | --text | Load and run the specified .kbs with only the Text window. |
| -f | --full | When used with -r/-a/-t/-g, the full screen area will be used. |
| -s | --silent | Run the specified .kbs with no GUI at all: PRINT goes to stdout, errors to stderr, and the exit code says whether it worked. Needs a filename, and cannot be combined with -r/-a/-g/-t. |
| -l | --lang --language | Start BASIC-256 using the specified language. |

For example:

```console
basic256 -g Mandelbrot-256.kbs
basic256 -f -t Zork256.kbs
basic256 -s TestProgram.kbs
```

## Examples

The repository contains a large collection of example programs covering graphics, games, mathematics, simulations, sound and other BASIC256 features.

The original minimal examples from BASIC256 2.0.0.11 are preserved under:

```text
Examples/Original_Examples/
```

Additional examples can be found at [Manuel Santos' BASIC256 blog](https://basic256.blogspot.com/).

## Standard library

BASIC256 includes 3 small standard libraries in the `Modules` folder. Every function and subroutine in a module starts with two letters and an underscore naming the module (`ma_`, `tu_`, `tk_`), which keeps its names apart from a program's own and from those of the other modules. Each module also has a help routine that prints what is in it.

1. Modules/math.kbs

Use it with:

```basic
include "math.kbs"
call ma_help()
```

It currently provides functions including:

`ma_minarr`, `ma_maxarr`, `ma_sumarr`, `ma_avgarr`, `ma_sign`, `ma_min`, `ma_max`, `ma_lerp`, `ma_hypot`, `ma_atan2`, `ma_clamp`, `ma_map`, `ma_wrap`, `ma_dist`, `ma_fmod`, `ma_cbrt`, `ma_randint` and `ma_gaussian`.

These are implemented as BASIC256 code rather than built-in language commands, keeping the language itself small while making common operations convenient.

2. Modules/turtle.kbs

Use it with:

```basic
include "turtle.kbs"
call tu_help()
```

This provides turtle logic with following subroutines:  

`tu_reset`, `tu_goto`, `tu_home`, `tu_forward`, `tu_backward`, `tu_right`, `tu_left`, `tu_setheading`, `tu_penup`, `tu_pendown`, `tu_x`, `tu_y`, `tu_getheading`, `tu_getpen`  
and short-codes `tu_fw`, `tu_bw`, `tu_pu`, `tu_pd`, `tu_r`, `tu_l`

3. Modules/toolkit.kbs

Use it with:

```basic
include "toolkit.kbs"
call tk_help()
```

This draws a classic-style interface on the graphics output. Each element has a subroutine that draws it and a function that tells whether a mouse click landed on it; the program keeps the state and redraws an element when it changes:

`tk_button` / `tk_buttonhit`, `tk_checkbox` / `tk_checkhit`, `tk_radio` / `tk_radiohit`, `tk_slider` / `tk_sliderhit` / `tk_sliderval`, `tk_spinner` / `tk_spinhit`, `tk_drawtabs` / `tk_tabhit`, `tk_grouper`, `tk_drawing` / `tk_drawhit`  
and the text field `tk_textfield` / `tk_texthit`, with `tk_textcaretat`, `tk_textedit$` and `tk_textcaret` for clicking, typing and moving the caret.

The programs in `Examples/GUI-Demo` show each element at work.

> **Upgrading from 2.3.0:** the module prefixes are new in 2.3.1. A program that still calls the old names (`sumarr`, `hypot`, `t_forward`, ...) stops with an error; rename the calls to `ma_sumarr`, `ma_hypot`, `tu_forward` and so on. Two names change by more than the prefix: `remap` is now `ma_map`, and `fround` has been removed.

## Build from source

Detailed build instructions are in:

- [COMPILING.txt](COMPILING.txt)
- [COMPILING_RaspberryPI.txt](COMPILING_RaspberryPI.txt)

The project uses **CMake, Qt6 and GitHub Actions**, with builds for Windows, Linux, Raspberry Pi, macOS and WebAssembly.

## Project history

BASIC256 began as **KidBasic** in 2006, created by Ian Paul Larsen and later maintained by James Reneau and other contributors through SourceForge. The original project eventually became BASIC256 and reached version 2.0.0.11.

This repository is a continuation of that project. It started from the 2.0.99.10.2 development branch with the goal of modernizing the codebase while preserving its educational character and compatibility.

The major development steps have been:

- **2.1.0** — modern build system, portability and new platforms.
- **2.1.1** — significant performance improvements and Web persistence.
- **2.2.0** — new language features, mathematics, graphics capabilities and further performance improvements.
- **2.3.0** — safer system access and enhanced text-console capabilities.
- **2.3.1** — the GUI toolkit module, prefixed module names, `ARRAYADD`, a dark IDE that follows the system theme, and safer saving.

The original copyright notices have been retained.

## Roadmap

Development continues with an emphasis on **education, portability, performance and compatibility**.

Current areas of interest include:

- More distribution packages
- More standard modules
- More and better examples
- Educational tutorials
- New language features where a module would be too slow
- Continued improvements to documentation and deployment

## Contributing

BASIC256 is a hobbyist/open-source project and contributions are welcome.

You can help by:

- Reporting bugs
- Improving documentation
- Writing examples
- Translating documentation
- Testing releases
- Improving tutorials
- Submitting pull requests

Use:

- [Issues](https://github.com/uglymike17/basic256/issues) for bugs and feature requests
- [Discussions](https://github.com/uglymike17/basic256/discussions) for questions, ideas and projects
- [Discord](https://discord.gg/8QaSGYAQ9R) to join the community

## License

BASIC256 is distributed under the **GNU General Public License version 3 or later (GPLv3+)**.

The original project used GPLv2 "or (at your option) any later version", allowing this continuation to move to GPLv3+. See [license.txt](license.txt) for the full license.

Two components retain their compatible original licenses:

- `src/core/md5.cpp` / `md5.h` — RSA Data Security code adapted by Frank Thilo
- `src/gui/LineNumberArea.cpp` / `.h` — BSD-licensed code from the Qt examples

## Maintainer

BASIC256 is maintained as a hobbyist/open-source project with the help of modern AI development tools. Contributions to the code, examples, documentation and translations are especially welcome.
