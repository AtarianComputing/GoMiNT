# GoMiNT

A taskbar for FreeMiNT and XaAES, modelled on
[ACTION GoMac](https://macintoshgarden.org/apps/action-gomac-211) for
classic Mac OS: a Start menu, quick launch icons, a button for every running
program, live tray utilities and a clock, plus a settings window that also
edits `mint.cnf` and `xaaes.cnf`.

The author is a big fan of GoMac, used it for years, and always wanted it
on the Atari. GoMiNT is that port, and it now does much more than the
original GoMac: a Task Manager, live tray panels, auto-hide, Kill and
Do not show for stuck or unwanted programs, and a settings window for
MiNT and XaAES as well.

![GoMiNT on a Raven 060: the Start menu, GoMiNT Settings, About GoMiNT and the Task Manager](docs/img/raven.png)

- [Installation](#installation)
- [The bar](#the-bar)
- [The Start menu](#the-start-menu) and [Documents](#documents)
- [The settings window](#the-settings-window): Start menu, GoMiNT, MiNT and
  XaAES tabs
- [Task icons](#task-icons)
- [Configuration](#configuration-gomintcnf)
- [Optional patches](#optional-patches),
  [Kernel patch](#kernel-patch-for-cpu-load-and-disk-activity),
  [Shut Down](#shut-down-and-restart), [Fonts](#fonts)
- [Building and testing](#building-and-testing), [Releases](#releases),
  [Licence](#licence)

## Installation

1. Unpack the release zip and copy its `GOMINT` folder anywhere, for
   example `C:\GOMINT`. It holds `GOMINT.APP`, a sample `GOMINT.CNF`, the
   icon set `GMICONS.RSC`, the two fonts and the settings catalogs (`CNF`).
2. Start `GOMINT.APP`. To start it with XaAES from then on, open
   **GoMiNT Settings**, tick **Start GoMiNT with XaAES** on the GoMiNT tab
   and save; that adds a `run` line for it to `xaaes.cnf` (or add
   `run C:\GOMINT\GOMINT.APP` yourself).
3. Change the Start menu, quick launch icons and everything else in
   **GoMiNT Settings**, or edit `GOMINT.CNF` (see
   [Configuration](#configuration-gomintcnf)).

GoMiNT runs on stock FreeMiNT and XaAES; the [optional
patches](#optional-patches) only add features.

## The bar

![The left end of the bar, 3x](docs/img/bar-left-3x.png)

![The tray and clock, 3x](docs/img/bar-right-3x.png)

- **Start button:** a 16x16 pixel-art mint leaf, in mint
  or sage green (`leaf =`), and the button text (`label =`):
  - `Go!` (the default) is drawn as bold italic pixel art with speed
    stripes;
  - `Start` is a bitmap in the classic style;
  - anything else (`GoMiNT`, `MiNT`, your own, up to 15 characters) is
    drawn in the bar's font. The button grows to fit.
- **Quick launch:** 16x16 icons, 18 px apart, from `quick =` lines. A click
  shows a short press, then launches.
- **Task buttons:** one per running GEM app, with bevelled edges, showing
  the name the app registered (`TosWin2` rather than `TOSWIN2`). The
  front app is pressed in and hidden apps are greyed. When the bar is
  crowded, buttons with short names stay as wide as their name and only the
  long names are cut.
  - Left click: bring the app to the front. Left-click the front app to
    hide it.
  - Right click: Bring to Front / Hide / Hide Others / Quit / Kill /
    Do not show.
    - **Kill** stops a program that no longer responds (SIGKILL, after you
      confirm). It can't save its work; use Quit for anything that still
      reacts.
    - **Do not show** takes the program off the bar for good (`noshow =`).
      Hidden programs on the GoMiNT tab gives it its button back.
- **Drag and drop:** drop files from the desktop on the bar.
  - On a program's quick launch icon: the program starts with the files, or
    gets them if it's already running.
  - On a task button: the files go to that program, which comes to the
    front. The program has to understand `VA_START`, as most GEM programs
    that open documents do.
  - Names with spaces work: a program that has to be started gets them
    through `ARGV`. Dropped documents are added to the Documents list. A
    drop anywhere else on the bar is refused.
  - Tested with Thing and TeraDesk. Any desktop that uses the GEM drag &
    drop protocol (`AP_DRAGDROP`) should work; `VA_START` and `VA_DRAGACCWIND` are understood too.
- **Memory protection:** GoMiNT runs in private memory. File names that
  other programs send by address (`VA_START`, `VA_DRAGACCWIND`, DHST) are
  read only if MiNT says they may be. If a drop can't be read, GoMiNT names
  the program that sent it; setting that program's Readable flag
  (`flags -R program.prg`) can help.
- **The bar's own menu:** right-click the Start button or an empty part of
  the bar for Hide automatically (ticked while it's on, saved at once),
  Task Manager..., GoMiNT Settings..., About GoMiNT... and Quit GoMiNT.

  ![The bar's right-click menu](docs/img/bar-menu.png)
- **Task Manager:** every process, as in Windows, with the share of the
  CPU it used over the last second, its process ID, its memory (KB, or MB
  from a megabyte on), and how much it read and wrote on drives (Disk) and
  over the network, through sockets or NFS (Network), per second. Disk and Network need the kernel
  patch below and show N/A without it. The list updates every second; the line under it has the number of
  processes, the total CPU usage (the same as the tray's) and free memory.
  - Click a column heading to sort by it, and again to reverse the order;
    an arrow in the heading shows which way. Numbers sort biggest first,
    names and PIDs from the top. The selection stays selected.
  - **Switch To** (or Return) brings a GEM program to the front; those
    have a window icon.
  - **End Task** (or Delete) asks a GEM program to quit, as Quit does; any
    other process gets SIGTERM after you confirm.
  - **Kill** stops it at once (SIGKILL, after you confirm).
  - MiNT, XaAES (and process 1, its loader or init) and GoMiNT itself
    can't be ended from here.

  ![Task Manager](docs/img/task-manager.png)
- **Tray:** a sunken well with four live utilities and the clock in a
  small bitmap font. They are sampled every 250 ms. Click one for a panel that
  keeps updating while it is open, and other programs keep running; click
  anywhere else to close it.
  - **Drive:** its light flashes green on disk reads and writes. The panel
    has the Drives submenu and the KB read and written since GoMiNT started.
  - **CPU:** the tag shows the CPU from the `_CPU` cookie. The panel shows
    the load as a figure and a bar, the 48-second history graph right under
    the bar and just as wide, user and system time, the load average,
    processes and uptime. With an Eiffel or a Raven (the `Temp` cookie) it
    also shows the temperature; on a Raven, the board and, where the board
    has the sensor, the CPU core.
  - **Memory:** a bar showing RAM in use (red from 90%). The panel shows
    used and free memory, the largest free block, and ST-RAM and Fast RAM
    separately.
  - **Network:** two computers. The left screen lights green while
    packets come in, the right one orange while they go out.

    ![Network icon: idle, receiving, sending, both (4x)](docs/img/tray-network-4x.png)

    The panel shows interfaces and packet and error counts. It needs a
    loaded `.xif` driver.
  - Click the clock for the date.

  | CPU panel | Memory panel |
  |---|---|
  | ![CPU panel](docs/img/tray-cpu.png) | ![Memory panel](docs/img/tray-memory.png) |
- **Task and quick launch icons from resource files:** see
  [Task icons](#task-icons) below.
- **Always on top:** on XaAES the bar uses `WF_TOPMOST`, so it floats above
  every window and never takes keyboard focus. Use `ontop = 0` to turn this
  off. The window is sized with `wind_calc`, so a theme's thin edge on
  frameless windows lands off-screen and doesn't cover the bar.
- **Room for the bar:** with the XaAES patch
  ([below](#xaaes-patch-the-desktop-work-area)) GoMiNT takes its strip out
  of the desktop work area, so fulled windows stop above the bar (below it
  with `position = top`).
- **Auto-hide** (`autohide = 1`, Hide automatically on the GoMiNT tab): the
  bar shrinks to a 2 px line at the screen edge two seconds after start and
  half a second after the mouse leaves it (`hidedelay =`, Hide after on the
  GoMiNT tab: a quarter of a second up to 5 seconds), and comes back when
  the mouse touches the line. It leaves the work area alone, so windows can use the
  whole screen; the meters stop drawing while it's hidden.

## The Start menu

A cascading menu with a vertical **GoMiNT** banner (the bar's font turned
90 degrees, on a MiNT green stripe), a small icon on each
entry (folders and groups get GoMac's folder in MiNT greens), ▸ arrows for
submenus and a #3366CC highlight. Point at an entry to
open its submenu, click to choose, and click outside or press Esc to close.

![The Start menu with Programs open](docs/img/start-menu-programs.png)

| Target              | What it does                                             |
|---------------------|----------------------------------------------------------|
| `C:\APP\FOO.PRG`    | Runs the program, from inside its own folder              |
| `C:\DOCS\X.TXT`     | Opens the document through the desktop (AV protocol)      |
| `C:\GAMES\`         | Shows the folder as a live submenu. Clicking the entry itself opens it in the desktop |
| `@Programs`         | A submenu built from the `[Programs]` section            |
| `#drives`           | A submenu listing every drive, each one browsable        |
| `#documents`        | Recently opened documents (see below)                    |
| `#apps`             | The last 12 programs started from GoMiNT (`#recent` still works) |
| `#settings`         | Opens the settings window                                |
| `#about`            | About GoMiNT: a window with the version, how to use the bar and which optional patches are installed |
| `#taskman`          | The Task Manager                                         |
| `#hideothers` `#showall` `#quit` | Built-in commands                    |
| `#shutdown`         | Shut Down or Restart: every app is asked to quit, then MiNT halts or reboots |

![About GoMiNT](docs/img/about.png)

### Documents

The Documents submenu lists the documents you opened recently, newest
first; 15 by default (`documents = 1`..`30`). GoMiNT learns about a
document in three ways:

1. **From GoMiNT:** a document entry in the Start menu or a folder submenu,
   or a program started with a document as its argument.
2. **From the desktop:** when TeraDesk, Thing or jinnee opens a document, it
   starts the program with the document's path. GoMiNT reads each new
   program's command line from `u:\kern\<pid>\cmdline` and keeps every
   argument that is an existing file but not a program.
3. **From the program (DHST):** programs that support the Document History
   protocol (QED, CAB, Papyrus, Texel, ST-Guide, HypView and others) report
   each document they open, including through File > Open. GoMiNT installs
   the `DHST` cookie and acts as the server, unless another server is
   already running. Setting the cookie needs root.

Choosing a document opens it with the program that opened it last; if that
program is running, it gets the document through VA_START. Documents
without a known program go to the desktop. **Clear Documents** at the end
of the list empties it. The list is kept in `gomint.doc`.

Not caught: a document the desktop hands to a program that is already
running (VA_START from the desktop), when the program doesn't support DHST.

![The Documents submenu](docs/img/documents.png)

## The settings window

**GoMiNT Settings...** (`#settings`, just above Shut Down in the default
menu) opens a window with a tab for each part of the setup:

- **Start Menu:** builds the Start menu.
- **GoMiNT:** every other GoMiNT setting.
- **MiNT** and **XaAES:** `mint.cnf` and `xaaes.cnf`, once you opt in.

Tab (the key) moves to the next tab. **Save** writes every tab that
changed; **Cancel** or the close box forgets the changes after asking.

### Start Menu tab

![The Start Menu tab](docs/img/settings-start-menu.png)

- The outline shows the Start menu. Sections (submenus) show a triangle:
  click it, or press → / ←, to show or hide what's inside.
- **Add Program...**, **Add Document...** and **Add Folder...** use the file
  selector, so the file can be on any drive. For a folder, open it in the
  file selector and click OK. A folder becomes a live submenu.
- **New Section** adds a submenu and asks for its name. **Add Built-in**
  offers Drives, Documents, Recent Apps and the commands. **Add Separator**
  adds a line.
- New entries go after the selected one, or into the selected section when
  it's open.
- **Rename...** (or double click, or Return) changes the name, and for a
  program its arguments.
- **Move Up** / **Move Down**, or dragging an entry, moves it past its
  neighbours, into an open section next to it, or out of the section it's
  in. **Remove** (or Delete) removes the entry; removing a section that
  holds entries asks first.
- **Save** writes the menu into `gomint.cnf` and uses it straight away.
  Only the `[Start]`/`[Name]` sections and `item =` lines are rewritten.
  Every other line, comments included, is kept, and the old file is saved
  as `gomint.bak`. Sections are named after their entries. Comments that
  were inside the menu sections end up above the new menu.

### GoMiNT tab

![The GoMiNT tab](docs/img/settings-gomint.png)

GoMiNT's own settings from `gomint.cnf`, grouped as Start button, Taskbar,
Text, Menus and System files: button text, leaf colour, menu banner,
position, always on top, auto-hide, hidden programs, accessories, the clock, fonts,
how many documents to remember, and which system files GoMiNT may edit.
**Hidden programs** lists the programs taken off the bar with Do not show;
Change gives one, or all of them, their buttons back. It works like the MiNT
and XaAES tabs below: **Change...** picks from a menu (the button text menu
ends in **Other...** for your own) or asks for a value, and **Use Default**
comments the line out. Quick launch and `appicon` lines are listed under
Other lines.

Saving restarts GoMiNT so that every setting, fonts and position included,
takes effect at once. Only the lines before the first `[section]` belong to
this tab; the Start menu after them is the Start Menu tab's.

![Choosing the button text](docs/img/settings-gomint-label.png)

### MiNT and XaAES tabs

| MiNT | XaAES |
|---|---|
| ![The MiNT tab](docs/img/settings-mint.png) | ![The XaAES tab](docs/img/settings-xaaes.png) |

The settings window has a tab for each catalog in GoMiNT's `CNF` folder:
**MiNT** (`mint.cnf`) and **XaAES** (`xaaes.cnf`) to start with. They are
**off by default**: a tab only explains itself until you tick **Edit with
GoMiNT** on it. Until then GoMiNT doesn't read or write that file. The
choice is saved in `gomint.cnf` as `manage = MiNT; XaAES`.

When it's on, the tab lists the options the catalog knows, by section, each
with a box:

- A yes/no option's box is its value. Setting it back to its default
  comments the line out with `#` instead of writing the default.
- For other options the box says whether the file sets it; the value is on
  the right. **Change...** (or a double click) picks from a menu or asks
  for a number or text, and checks numbers against their range.
- **Use Default** comments the option's line out.
- **Other lines** lists every other line that does something (`exec`,
  `sln`, `setenv`, `run`, `app_options`, options GoMiNT doesn't know), plus
  commented-out lines of the commands the catalog names, so a line switched
  off can be switched back on. Lines can be edited, added and removed.
- **Start GoMiNT with XaAES** (on the GoMiNT tab under System files, and on
  the XaAES tab under System) starts GoMiNT at boot from wherever this copy
  is. Ticking it writes `run <path to GOMINT.APP>` into `xaaes.cnf`, or
  switches an old `#run` line for GoMiNT back on with the current path;
  unticking comments the line out. Both boxes are the same line. On the
  GoMiNT tab it first asks to turn on Edit with GoMiNT for the XaAES tab if
  that is off. `mint.cnf` can't do this: it runs before the AES is up, and
  GoMiNT is a GEM program.

GoMiNT keeps the file as its lines and changes only those you change:
comments, blank lines, order and unknown lines stay as they were. New lines
go before `GEM=`/`INIT=` in `mint.cnf` and before the first `run` line in
`xaaes.cnf`, or after the selected line under Other lines. Saving writes
the old file as `MINT.BAK` / `XAAES.BAK` and offers to restart, since both
files are read only at boot.

![Changing a number](docs/img/settings-dialog.png)

A catalog (`CNF/GOMINT.CAT`, `CNF/MINT.CAT`, `CNF/XAAES.CAT`) is a text
file:

```
title  = MiNT                          tab name (also the manage = name)
file   = ${SYSDIR}mint.cnf;C:\MINT\...   where the file is; first one found
style  = KEY=value                     how new lines are written
insert = GEM;INIT;echo                 new lines go before these
other  = exec;sln;setenv;...           list their commented-out lines too
[Kernel]                               a section
KERN_SLICES = num 1 20 | 2 | Time slice | help text
```

Types: `bool ON OFF`, `num MIN MAX`, `choice v=Label;v=Label` (`*=Other...`
asks for any text), `text`, `path`, `drives`, and `self KEYWORD [TAB]`: a
box for a `KEYWORD path` line that starts GoMiNT itself, in this tab's file
or in the file of the tab named (`self run` in `XAAES.CAT`, `self run XaAES`
in `GOMINT.CAT`). `file = @self` is GoMiNT's own
`gomint.cnf`: always on, and only the lines before the first `[section]`.
Another config file gets a tab from one more `.CAT` (up to six).
`cnf/ref/` holds the FreeMiNT examples and parsers the catalogs were
written from.

### Task icons

GoMiNT reads 16x16 icons from GEM resource files (`appicons = FILE.RSC`,
default `GMICONS.RSC` next to `gomint.cnf`, then `C:\GEMSYS`). It parses
the file itself rather than calling `rsrc_load`, and takes colour icons
(`G_CICON`) and mono icons (`G_ICON`), each named by its icon text. It picks
the deepest version that fits the screen (256, 16 or 2 colours) and turns
its colour registers into VDI pens with the standard TOS/NVDI table.

A task button's icon is chosen in this order:

1. an `appicon =` line;
2. the icon of the quick launch item that started the program;
3. an icon named after the program (its AES name, or the file name without
   extension: `QED.APP` -> `QED`);
4. GoMiNT's built-in defaults (TosWin2, QED);
5. `*.ACC` for accessories or `*.APP`, then GoMiNT's own "app".

`quick =` and `appicon =` lines can name icons from the files too.

`GMICONS.RSC` is GoMiNT's standard icon set: 96 colour icons for common
Atari programs, plus a few for drives, folders and the like, each in 256
and 16 colours and mono. `icons/proof/gmicons.png` shows them all with
their names; `icons/rsc.py FILE.RSC` lists any resource file's icons.
Icons drawn for GoMiNT itself are PNGs in `icons/own/` (now Twenty20's
glasses); `icons/build_icons.py` adds them to the set.
`icons/nvdi-pal.txt` is the VDI palette read from XaAES with
`test/paldump.c`.

## Configuration (`gomint.cnf`)

GoMiNT looks for `gomint.cnf` in the current folder, the folder
`GOMINT.APP` is in, `$HOME/.gomint.cnf`, `$HOME/gomint.cnf` and `u:\etc\`,
in any case (`GOMINT.CNF` too, on case-sensitive drives). An older
`gomint.inf` in the same places is still read; the first save from the
settings window writes `gomint.cnf` and keeps the old file as `gomint.bak`.
Without any of them, GoMiNT starts with a default Start menu and the first
save creates `gomint.cnf` next to `GOMINT.APP`.

```
label       = Go! | Start | GoMiNT | MiNT | any text   (Start button)
banner      = GoMiNT                          (Start menu banner)
font        = JIBO09.FNT                      (see Fonts)
font_small  = JINN08.FNT
position    = bottom | top
accessories = 0 | 1
clock       = 12 | 24
ontop       = 1 | 0
autohide    = 0 | 1
hidedelay   = 0.5                             (seconds the bar stays after the mouse leaves; 0.25-30)
noshow      = THING; XAAESNAP                 (programs without a task button)
documents   = 15                              (recent documents, 1-30)
manage      = MiNT; XaAES                     (config tabs GoMiNT may edit; default none)
leaf        = mint | sage
quick       = icon | Label | target | arguments
appicon     = program | icon
appicons    = FILE.RSC                        (up to 4; default GMICONS.RSC)
item        = Label | target | arguments      (in [Start] or [Group] sections)
```

GoMiNT's own icon names are `app`, `terminal`, `editor`, `folder`,
`settings`, `drive`, `memory`, `network` and `leaf`; any icon name from the
icon files works too. `app` and `terminal` use the icon files' `*.APP` and
`VT52` when they have them; `app` is also the icon for programs with no
icon of their own.

## Pixel art

All of GoMiNT's own art is in `gomint_art.h` as 16x16 pixel grids, using
stock NVDI 256-colour pens (6x6x6 cube = `15 + 36r + 6g + b`).

## CPU load

The CPU load needs no patch. GoMiNT reads `u:\kern\uptime`, whose second
number is the time spent in pid 0, the kernel's idle loop: the load is the
share of each second that pid 0 didn't get. The split between user and
system time comes from the ratio of the two in `u:\kern\stat`.

## Kernel patches for disk activity

FreeMiNT's `u:\kern\stat` has no I/O counters.
`kernel/apply-kstat.py <freemint tree>` patches `sys/`, leaving the
existing `cpu` line of `stat` exactly as it is (zTask and procps read it):

- New `disk` line: reads and writes through the block cache (real disks).
- New `file` line: Fread/Fwrite on files of real drives, on any filesystem
  including hostfs.

`kernel/apply-procio.py <freemint tree>` (after `apply-kstat.py`) counts
the bytes each process reads and writes, for the Task Manager's Disk and
Network columns:

- Fread/Fwrite on files of real drives count as disk; on sockets, and
  Fsendto/Fsendmsg/Frecvfrom/Frecvmsg, as network. So do Fread/Fwrite on
  files of a network filesystem (NFS, such as a drive alias to
  `u:\nfs\...`): the kernel asks each filesystem once with `FS_INFO`.
- `u:\kern\<pid>\io` shows them as in Linux: `read_bytes`, `write_bytes`,
  `net_rx_bytes`, `net_tx_bytes`.
- The four counters go at the end of `struct proc`, after its kernel stack,
  so no field that modules use moves.

`kernel/build-kernel.sh` builds `mintara.prg` in the WSL workbench and
installs it into ARAnyM, keeping the original as `mintara.prg.orig`.

Without `apply-kstat.py`, the drive panel says activity is N/A. Without
`apply-procio.py`, the Task Manager's Disk and Network columns say N/A. The
CPU load, memory, the tray's network meter and the Task Manager's CPU
column work on a stock kernel.

## XaAES patch: the desktop work area

Stock XaAES gives programs no way to change the desktop work area, so
fulled windows cover a taskbar. `xaaes/apply-workarea.py <freemint tree>`
patches `xaaes/src.km/`:

- `wind_set(0, WF_WORKXYWH, x, y, w, h)` makes the desktop work area that
  rectangle (within the area below the menu bar); `-1, -1, -1, -1` gives it
  back, and so does the program quitting or crashing.
- `wind_get(0, WF_WORKXYWH)` returns it, new windows get it as their
  largest size, and the largest size of open windows is cut down to it, so
  fulled windows stop at the bar.
- Stock XaAES refuses the call, so a program can tell whether it worked.

GoMiNT reserves its bar at start (not with auto-hide) and gives the area
back when it quits. `xaaes/build-xaaes.sh` builds XaAES in the WSL
workbench and installs it into ARAnyM, keeping the original as
`xaaes.km.orig` (`build-xaaes.sh restore` puts it back).

## Shut Down and Restart

Start > Shut Down... asks Shut Down, Restart or Cancel (hold Shift on
Restart for a cold boot). Then:

1. GoMiNT asks the AES to send every application AP_TERM
   (`shel_write(SWM_SHUTDOWN)`), so each can save its work.
2. It waits until no applications are left. If none quits for 15 seconds,
   it names them and asks: Wait, go ahead, or Cancel.
3. It saves its own state and calls MiNT's `Shutdown()`. The kernel sends
   SIGTERM to the remaining processes, closes all files, syncs and
   unmounts the file systems, then powers off (or halts, on hardware that
   can't switch itself off) or restarts.

Only root may shut MiNT down; GoMiNT says so if the kernel refuses.
Accessories aren't waited for. `aranym-shutdown.sh h|r` tests it in
ARAnyM (`H`/`R` skip the "did not quit" question).

## Fonts

Bar, menu and panel text use GEM bitmap fonts (`.FNT`) that GoMiNT reads
itself, so no GDOS is needed. Set them in `gomint.cnf`:

    font       = JIBO09.FNT   # normal text (Jinnee Bold 9)
    font_small = JINN08.FNT   # panel details (Jinnee 8)

A bare file name is looked up next to `gomint.cnf`, then in `C:\GEMSYS`.
Both Atari and PC byte order load. If the small font is missing the normal
one is used for both; if neither loads, the system font is used.

## Builds

`gomac_copy.h` holds the bitmap "Start" and clock font, used by the default
build.

```
make                       # default build: -DGOMAC_COPY
make DEFS=                 # without them: "Start" and the clock in the font
```

## Building and testing

- **Cygwin, gcc 4.6:** `make`
- **WSL, the atari-workbench GCC 13:** `wsl-build.sh` builds the default
  build into `~/gomint/gomint.app`. `wsl-build.sh test` adds the test hooks
  the scripts below need, `wsl-build.sh release` builds the release build,
  and `wsl-build.sh raven` packages the default build with its config,
  catalogs, icons and fonts as `dist/gomint-raven.zip`.
- **README screenshots:** `aranym-readme.sh` (test build) retakes every
  image in `docs/img`.
- **Screenshots:** `aranym-shots.sh` boots ARAnyM headless with GoMiNT
  started from `xaaes.cnf`. It takes screenshots of the bar and menus, then
  restores `xaaes.cnf`. It uses `gomint-test.cnf` as the config.
  `aranym-tray.sh` does the same for the four tray panels, and
  `aranym-net.sh` for the network icon idle, receiving, sending and both
  (the test build forces the lights, since ARAnyM has no network here).
- **Feature tests** (need a test build, `make DEFS="-DGOMAC_COPY -DSHOTS"`):
  - `aranym-shutdown.sh h|r|H|R`: Shut Down / Restart.
  - `aranym-shell.sh`: the Shell quick launch icon.
  - `aranym-docs.sh`: the Documents list. It builds `test/dhsttest.c`, a
    stand-in for another program: it sends DHST_ADD, and starts a program
    with a document the way a desktop does.
  - `aranym-settings.sh`: edits and saves the Start menu in the settings
    window. `KEEP=1` boots with the saved file to check it reads back.
  - `aranym-gomint.sh`: the GoMiNT tab: button text, clock, saving,
    GoMiNT's restart, and opting in to the MiNT tab from there.
  - `aranym-cnf.sh`: the MiNT and XaAES tabs. It backs up ARAnyM's real
    `mint.cnf` and `xaaes.cnf`, edits and saves them, shows the changes,
    then restores them.

## Optional patches

GoMiNT runs on stock FreeMiNT and XaAES. The patches below only add
features; without one, GoMiNT says N/A where its numbers would be, and
**About GoMiNT** lists which patches are installed.

| Patch | Without it |
|-------|------------|
| Kernel disk counters (`kernel/apply-kstat.py`) | drive activity N/A |
| Kernel per-process I/O (`kernel/apply-procio.py`) | Task Manager Disk and Network N/A |
| XaAES work area (`xaaes/apply-workarea.py`) | full-size windows can cover the bar |

## Requirements

- FreeMiNT with XaAES.
- 256 colours. Fewer colours fall back to the 16 standard pens.
- 68020-68060.
- A desktop with AV support (TeraDesk, Thing, jinnee) for opening documents
  and folders.

## Known limitations

- After **Kill** under ARAnyM's EmuTOS VDI, the next program that closes a
  VDI workstation (GoMiNT itself when it quits or restarts) can die with a
  memory violation: the killed program's workstation was in its own memory,
  which the kernel freed without the VDI knowing. Quit is always the safer
  choice; Kill is for programs that are stuck anyway.
- The desktop work area is only reduced with the XaAES patch below; on a
  stock XaAES fulled windows still extend under the bar.
- Colours come from the stock NVDI palette, so #CCCCCC grey shows as
  #CFCFCF.
- Disk activity counts Fread/Fwrite and block-cache traffic. Program
  loading through Pexec isn't counted.

## Releases

Builds are published as GitHub releases of this repository: tag a version
(`git tag v0.9.2 && git push origin v0.9.2`), then attach the zip that
`wsl-build.sh raven` names after `GOMINT_VERSION`:
`gh release create v0.9.2 dist/gomint-0.9.2.zip`. `dist/` is not part of
the tree.

## Licence

GoMiNT is free software under the GNU General Public License, version 3 or
later. See [LICENSE](LICENSE).

The licence covers GoMiNT's own work. It does not cover these files, which
come from elsewhere and keep their own terms:

| Files | What they are |
|-------|---------------|
| `gomac_copy.h` | The "Start" bitmap and clock font, copied from ACTION GoMac (Power On Software). Used only by builds with `-DGOMAC_COPY`; `make DEFS=` leaves them out. |
| `test-fonts/JIBO09.FNT`, `test-fonts/JINN08.FNT` | GEM fonts from the jinnee desktop. |
| `icons/GMICONS.RSC` | Icons picked from other Atari icon collections (see `icons/build_icons.py`). |
| `cnf/ref/` | FreeMiNT and XaAES sources and examples, kept for reference: GPL-2 or later, by their authors. |

The kernel and XaAES patch scripts (`kernel/`, `xaaes/`) are GoMiNT's own,
but the changes they make to FreeMiNT come under FreeMiNT's licence.
