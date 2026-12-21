# Projects

A **project** is a folder that holds everything one program needs: the
main program, the modules it includes, and its pictures, sounds and data
files. You open, run, save and close the whole folder at once, and you can
copy it to another computer, zip it or put it on a USB stick, and it still
works.

Projects are new in BASIC-256 2.4. They work in the BASIC-256 you install
on Windows, macOS, Linux and the Raspberry Pi, not in the browser version.

## What a project looks like

A project is an ordinary folder with a file called `project.json` in it.
A typical project looks like this:

```
Ball Game/
    project.json          the project file: its name and its main program
    main.kbs              the main program -- Run starts here
    Modules/
        edges.kbs         modules: functions and subroutines main.kbs uses
    Assets/
        ball.png          pictures, sounds and data files
        bounce.wav
    Documentation/
        README.md         notes about the project
```

Only `project.json` and the main program are required. The `Modules`,
`Assets` and `Documentation` folders are there to keep things tidy; make
them when you need them.

You never have to edit `project.json` yourself: BASIC-256 writes it when you
make a project, and changes it when you choose a new main program.

## Every path starts at the project folder

This is the one rule to remember. In a project, every file name in your
program is looked up **from the project folder**, whichever file the line is
in and wherever BASIC-256 was started from:

```
include "Modules/edges.kbs"
spriteload 0, "Assets/ball.png"
open 1, "Assets/levels.txt"
```

These lines work the same in `main.kbs` and in `Modules/edges.kbs`, and
they keep working when you copy the whole folder somewhere else.

`include` also looks in the `Modules` folder by itself, so you can simply
write:

```
include "edges.kbs"
```

### Include each module once

In a project, a file is only included the first time. If `main.kbs` and two
of your modules all include `Modules/tools.kbs`, its functions are read
once and there is no "already defined" error. A module may even include a
module that includes it back.

### Your module comes first

BASIC-256 comes with modules of its own, such as `math.kbs` and
`toolkit.kbs`. If your project has a module with the same name in its
`Modules` folder, `include "math.kbs"` uses **yours**. The order `include`
looks in is:

1. the project folder,
2. the project's `Modules` folder,
3. the modules that come with BASIC-256.

### Upper and lower case

Windows and macOS do not care whether a file is called `Ball.png` or
`ball.png`, but Linux, the Raspberry Pi and the browser do. On Windows and
macOS, if an `include` uses different capital letters from the file on
disk, BASIC-256 warns you, so you can fix it before your project breaks on
someone else's computer.
Write file names exactly as they are on disk.

## Making a project

Choose **File > New Project...** (Ctrl+Shift+N) and fill in:

- **Project name**: letters, digits, spaces, `-` and `_`. The name becomes
  the folder's name. If a name cannot be used, the dialog says why.
- **Location**: the folder the project goes in. The first time this is a
  folder called *BASIC-256 Projects* in your Documents.
- **Template**: what the new project starts with:
  - **Empty**: a main program that says hello.
  - **Multi-module**: a main program that uses a function from a module.
  - **Game with assets**: a ball you move with the arrow keys, which
    bounces off the edges with a sound.

The dialog shows the folder it will make. Press **OK** and the project
opens with its main program. Every template runs straight away: press
**Run** to try it.

## Opening, saving and closing

- **File > Open Project...** opens a project: pick its `project.json`. You
  can also drag the project folder (or its `project.json`) onto the
  BASIC-256 window.
- **File > Recent Projects** lists the last ten projects you opened. A
  project that has been moved or deleted is shown greyed out; **Clear
  list** empties the list.
- **File > Save Project** saves every changed file of the project, and
  nothing else.
- **File > Close Project** closes the project's tabs. If some of them have
  unsaved changes, BASIC-256 asks once whether to save them. Tabs that are
  not part of the project stay open.

Only one project is open at a time: opening another one closes the first.
You can still open single `.kbs` files next to a project; they work exactly
as they always have.

When you open a project again, the same files open in the same tabs, with
the same tab in front.

A new program that you save for the first time is saved in the project's
`Modules` folder, because a new file in a project is usually a new module.
You can of course choose another folder.

## Run and Run Current File

- **Run** (F5) always runs the project's **main program**, whichever of the
  project's files is in front. So you can be editing a module and press
  **Run** to see the whole program work.
- **Run > Run Current File** (Ctrl+Shift+F5) runs the file in front
  instead, still with the project's paths. Use it to try a module or a test
  program on its own.

Before a run, BASIC-256 saves the project's changed files, because the run
reads your modules from disk. You can turn this off in **Edit > Preferences
> User > Save project files automatically before Run**; then the Text Output
window tells you which unsaved files the run does not see.

### Choosing the main program

The main program's tab has a little house on it; the project's other files
have a blue page. Rest the mouse on a tab to see where its file is in the
project, such as `Modules/edges.kbs`.

To make another program the main one, open it and choose **File > Set as
Project Main File**. If the main program has been renamed or deleted,
**Run** asks you to choose a new one.

## The Project window

When a project opens, the **Project** window opens with it, on the left
above Variable Watch. It shows the project's folder as a tree, and it
closes again when you close the project. **View > Project Window**
(Ctrl+Shift+P) shows or hides it. Like the other windows, you can move it,
float it, or put it in a tab with another window, and BASIC-256 remembers
where you put it.

With no project open, the window offers **New Project...** and **Open
Project...**, and you can drop a project folder on it to open it.

### What it shows

Folders come first, then files, each from A to Z (`level2` comes before
`level10`). The main program is in **bold** with a little house, and a file
with unsaved changes in a tab has a `●` after its name. Files that are not
really part of the project, such as backup files ending in `~` or `.bak`,
files whose names start with a dot, and the files Windows and macOS leave
in folders, are not shown.

Rest the mouse on an item to see its path in the project and its size. For
a picture, you also see a small copy of it and its size in pixels.

### Opening and previewing

Double-click an item (or select it and press Enter):

- a program or a text file opens in a tab. `project.json` opens as text
  too, and if you change it and save it, BASIC-256 reads it again. If it
  has a mistake, the old settings stay in use until you fix it.
- a picture opens in a small preview window, which also has **Copy Path**
  and **Insert Path at Cursor**.
- a sound plays. Double-click it again to stop it.
- any other file opens in the program your computer uses for it.

Right-click an item for more: **Open with System Application**, **Show in
Explorer** (Finder on a Mac, the file manager on Linux), **Set as Main
File** for a program, and more.

### Putting a path in your program

To use a file in your program, drag it from the Project window into the
editor. Its path is written where you drop it, with the quotes:

```
spriteload 0, "Assets/ball.png"
```

You can also select a file and choose **Insert Path at Cursor**, which
does the same. **Copy Relative Path** (Ctrl+C) copies the path without the
quotes.

### New modules, folders and files

Right-click a folder, or the empty space under the tree:

- **New Module...** makes a new `.kbs` file and opens it. On the empty
  space it goes in the `Modules` folder. The first lines of the new module
  show the `include` line to use it.
- **New Folder...** makes a folder.
- **Add Existing Files...** copies files from elsewhere on your computer
  into the project. The files you picked stay where they were. On the
  empty space, each file goes where it belongs: pictures and sounds to
  `Assets`, programs to `Modules`, `.md` notes to `Documentation`, and the
  rest to the project folder.

You can also drag files from Explorer (or Finder) onto the tree. They are
**copied** into the folder you drop them on, or sorted like **Add Existing
Files** if you drop them on the empty space.

When a file with the same name is already there, BASIC-256 asks whether to
**Replace** it, **Keep Both** (the new one gets a name like
`ball (2).png`), **Skip** it, or **Cancel**. Tick **Apply to all** to give
the same answer for the rest of the files.

### Renaming, moving and deleting

- **Rename** (F2): type the new name. BASIC-256 tells you as you type if a
  name cannot be used. If you rename the main program, the new name
  becomes the main program.
- **Move**: drag files or folders onto another folder, or onto the empty
  space to move them to the project folder.
- **Delete** (Del): the files go to the trash (the Recycle Bin on
  Windows), so you can get them back. If your computer has no trash,
  BASIC-256 asks a second time before deleting them for good.

Tabs follow their files: a renamed or moved file keeps its tab, and a
deleted file's tab closes. If one of the files has unsaved changes,
BASIC-256 first asks whether to save them.

`project.json` cannot be renamed, moved or deleted from the Project window.

Remember that renaming or moving a file does not change your program: if
`main.kbs` says `spriteload 0, "Assets/ball.png"` and you rename
`ball.png`, change that line too.

While a program runs, you can look around the Project window and preview
pictures, but nothing that changes files or opens tabs works until the
program stops.

## From the command line

You can start a project the same way as a single program, by giving its
folder (or its `project.json`):

```
basic256 "Ball Game"
basic256 -a "Ball Game"
basic256 -s "Ball Game/project.json"
```
