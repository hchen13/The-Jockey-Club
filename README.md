# The Jockey Club

The Jockey Club 1.18.4 is a horse-racing mod for Red Dead Redemption 2 Story Mode on Windows. Ride out to challenge other riders, meet strangers on the trail, enter breed-restricted races, or watch the field as a spectator with a wager on the result. Clubhouse is the companion app for reviewing rides, comparing racing lines and managing settings.

## Player downloads and installation

This update fixes two problems that could stop a race before it began. Bill could be missing at his marker with modified horse stats, and Javier's New Austin duel could be cancelled by a false course warning. Core recognizes more save folders and reduces the risk of a crash on Continue when race records are missing.

By default, Core records races and keeps up to six files totaling 256 MB or less, including the race in progress. When space runs low, the recorder removes the oldest eligible replays first. Copy favorites outside `TheJockeyClub/recordings/` to keep them.

**Saving race progress**

- **Race (local, no wager)** saves new wins on this PC separately for Arthur and John. After reloading, use **F11 → Race Progress Control → Resume local progress**. These wins unlock rivals for that character but do not count toward horse sales or membership.
- **Race (session only, no wager)** lasts until you reload or the saved campaign becomes available again. An update cannot restore previously lost results.
- For a custom save location, see **Custom game save location** in `TheJockeyClub/README.txt` in the new Core ZIP. Leave `Profile` blank and set `SaveDirectory` under `[HorseLedger]` in `TheJockeyClub/config/TheJockeyClub.ini` to the full path of the folder holding the active SRDR3 files. Restart and load the save through **Story → Load Game**.

[Nexus Mods files](https://www.nexusmods.com/reddeadredemption2/mods/11746?tab=files) · [GitHub releases](https://github.com/hchen13/The-Jockey-Club/releases)

**Updating to 1.18.4 from a complete 1.18.0 manual, 1.18.2 Core or 1.18.3 Core installation**

Exit RDR2 and quit Clubhouse from the system tray. Back up your existing `TheJockeyClub/` folder outside the game directory. Extract the new Core ZIP to a temporary folder and replace only `TheJockeyClub.asi` and `lml/TheJockeyClub Text/install.xml` in the game directory. This preserves your settings, courses, learned speeds, recordings and race progress. Keep your existing Clubhouse installation. For older or incomplete installations, read `TheJockeyClub/README.txt` inside the Core ZIP before copying files.

**First installation**

Install ScriptHookRDR2, one compatible ASI loader, Lenny's Mod Loader (including its ModLoader files) and the Microsoft Visual C++ v14 x64 Redistributable. Close RDR2.

- **Main Files · Core** (`TheJockeyClub-1.18.4-Core.zip`) includes all in-game racing and records your races. Extract the ZIP, then copy `TheJockeyClub.asi`, `TheJockeyClub/` and `lml/` into the folder containing `RDR2.exe`. Merge existing folders. Check that `TheJockeyClub.asi` is next to `RDR2.exe`.
- **Optional Files · Clubhouse** ([`TheJockeyClub-1.18.3-Clubhouse.zip`](https://github.com/hchen13/The-Jockey-Club/releases/tag/v1.18.3)) adds the browser-based race viewer. Clubhouse 1.18.3 works with Core 1.18.4. After installing Core, extract the optional ZIP and merge its `TheJockeyClub/` folder into the same game directory. Open `TheJockeyClub/Clubhouse.exe` to replay a recording. The optional ZIP includes the Python runtime.

Older archives also use version 1.18.0 for *HorseSpeedLab*, the project's earlier horse-speed plugin. The racing mod uses the filename `TheJockeyClub.asi`. The name `HorseSpeedLab.motion.v2` still appears in recordings so existing tools can read them.

## Source and player builds

This repository contains the project's racing and betting systems, route configurations, horse records, source for the Clubhouse launchers and dashboard, installer, selected offline tests, and the promotional trailer's editable timeline and bilingual scripts. See [the trailer project](branding/trailer/README.md).

The public build produces the Clubhouse launchers, analysis and settings tools, horse archive utilities, installer executable and standalone gameplay tests. A complete installable ASI and an assembled player installer require additional components. The omitted native adapters handle version-specific speed and physics integration, save observation and binding, literal HUD text, shop integration, and compatibility with an optional third-party mod. The source build also omits game-derived artwork, original game resources and the embedded Python distribution. The installer executable alone has no install payload. Re-rendering the trailer requires the editor’s game footage, approved opening sound and narration tracks.

## Building on Windows

Use Visual Studio 2022 with Desktop development with C++, a Windows SDK, and CMake 3.25 or later. Supply the separately obtained ScriptHookRDR2 SDK for the game types used by the course tools and offline tests. Its root contains the `inc` directory.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DSCRIPHOOK_SDK_ROOT=C:/SDK/ScriptHookRDR2"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The C++ outputs are under `build/Release`. For dashboard development, use Python 3.11 or newer and run `python tools/race_analysis/dashboard_server.py --help` for the development server options. The default artwork in this source version uses system typography and the bundled Rye font. The [license scope](LICENSE-SCOPE.md) describes third-party dependencies and assets.
