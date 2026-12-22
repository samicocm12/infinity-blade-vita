# Infinity Blade – PS Vita

*[Version française](README.fr.md)*

![The castle, at the start of the game](docs/images/castle.jpg)

A port of the first **Infinity Blade** to the PS Vita. The engine of the Android version runs directly on the console: a loader puts it in memory, gives it the Android functions it expects, and translates its graphics with [vitaGL](https://github.com/Rinnegatamante/vitaGL).

> **The game files are not included.** You need your own copy of the Android version. Requests for links will not be answered.

| | |
|---|---|
| ![A fight](docs/images/fight.jpg) | ![Lightning spell](docs/images/magic.jpg) |
| ![Fighting a giant](docs/images/giant.jpg) | ![Character screen](docs/images/character.jpg) |

*These four pictures and the one at the top come from a test on a PC, with the same program and the same files. Those taken on a real Vita are further down.*

## What it offers

- The whole game: castle, God King, dungeon, later generations, "Survival" arena mode, magic, equipment, treasures.
- **Touch screen and buttons**, together or as you prefer.
- A **CONTROLS** menu added to the game: give any button the action you want.
- Frame limit of your choice: **30, 60, 90 or 120 fps**.
- The game follows the console's language, or the one chosen in its options (menus and texts, the CONTROLS menu too; voices are in English).
- Music and sound effects.

## Installation

### 1. Prepare the console

You need a modified Vita or PS TV (HENkaku / Ensō, see [vita.hacks.guide](https://vita.hacks.guide)), with about **1.5 GB free** on the memory card.

#### A. Install kubridge

Download `kubridge.skprx` from [its page](https://github.com/bythos14/kubridge/releases) and copy it to `ur0:tai/`.

Then add this line under `*KERNEL` in `ur0:tai/config.txt`:

```
ur0:tai/kubridge.skprx
```

#### B. Extract libshacccg.suprx

Install and run [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases), which extracts it from your console.

The file must end up in `ur0:data/`.

#### C. Restart the console

*Optional:* [PSVshell](https://github.com/Electry/PSVshell) can raise the CPU to 500 MHz. The game runs more smoothly that way.

---

### 2. Get the game files

You need the Android **"Dev Build" 1.0.12** APK, and only that one:

| | |
|---|---|
| Application id | `com.chair.infinityblade.dev` |
| Size | 1,160,273,125 bytes |
| SHA-256 | `D0B2334720319C8F90F0A4B8F5A600853B01E78C9FE5C3E6603FD705AB38F5D7` |

The other Android 1.0.12 version ("Release"), the PC version and the iPhone `.ipa` will not do. The program of step 3 checks the file before it starts.

**Is the game installed on your phone?** Turn on USB debugging, plug the phone into the PC, then, with [adb](https://developer.android.com/tools/adb):

```
adb shell pm path com.chair.infinityblade.dev
adb pull /the/path/shown/base.apk InfinityBlade.apk
```

(Copy the path shown, without the word `package:`.)

You do not have to check the file yourself: the next step does it.

---

### 3. Prepare the files for the Vita (Windows PC)

The Vita cannot read the textures of the phone version. A small program converts them and puts everything in the right place.

It does not change your APK and downloads nothing. You need **5 GB free** on the PC.

#### A. Download this repository

Green **Code** button at the top of the page, then **Download ZIP**.

#### B. Unzip it

Right-click the ZIP, then **Extract All**.

Choose a short place, for example `C:\Games\ib1`.

#### C. Put your APK in the `apk` folder

Open the unzipped folder until you see this:

```
infinity-blade-vita-main/
├── apk/         <- your APK goes here
├── tools/
├── README.md
└── ...
```

The name of the APK does not matter.

#### D. Open PowerShell in that folder

PowerShell is the command window that comes with Windows.

1. Go back to `infinity-blade-vita-main`, the folder that contains `apk`.

2. Click in the **address bar**, at the top of the window.

3. Type only the word `powershell`, then press **Enter**.

A blue or black window opens. Its last line ends with `infinity-blade-vita-main>`.

#### E. Paste the command

Copy this line, paste it **in that window** (right-click, or Ctrl + V), then press **Enter**. There is nothing to change in it:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\prepare.ps1
```

- `prepare.ps1` is the program that does the work.

- `-ExecutionPolicy Bypass` lets Windows run it this one time, without changing any setting of your PC.

#### F. Let it run

Allow about **15 minutes** on a 2017 laptop (Core i7-7700HQ).

The window goes through four steps, from `1/4` to `4/4`. The second one is the longest; a line shows its progress every 15 seconds.

If you close the window, do D and E again: the program goes on from there.

#### G. It is over

When you see `Done`, the folder `for-the-vita` opens by itself.

In it is the **`ib1`** folder: that is the one to copy to the Vita.

#### If it does not work

| What you see | What to do |
|---|---|
| `there is no APK in the folder` | Put the APK in `apk`, then run the command again. |
| `This is not the version this port was made for` | Wrong APK, see step 2. |
| `Not enough free space` | Free 5 GB on that drive. |
| The file `prepare.ps1` does not exist | PowerShell is not open in the right folder: do D again. |
| The window closes at once | Do not double-click `prepare.ps1`. Open PowerShell first (D), then paste the command in it (E). |

*To choose the folders yourself*, add this at the end of the command:

```
-Apk "C:\Games\InfinityBlade.apk" -Out "C:\Games\ib1-vita"
```

---

### 4. Copy to the Vita

#### A. Copy the game files

With VitaShell (USB or FTP), copy the folder `ib1` (from `for-the-vita`) to `ux0:data/`.

You must have:

```
ux0:data/ib1/
├── libIB1.so
└── files/UnrealEngine3/
    ├── textures.bin
    ├── textures.tbl
    ├── Engine/
    ├── SwordGame/
    └── music/
```

#### B. Install the port

Copy `InfinityBlade.vpk` (from this repository's **Releases** page) to the console and install it with VitaShell.

#### C. Start the game

Starting takes **about a minute**: the vitaGL logo turns, then the screen stays black for a while. This is normal.

![The launch page on the Vita](docs/images/launch-vita.jpg)

## Controls

The touch screen always works, exactly as on a phone. Default buttons:

| Button | In a fight | Exploring |
|---|---|---|
| △ ○ ✕ □ | strike up, right, down, left | ○: speed up the scene (hold) |
| Sticks | strike in one of 12 directions | right stick: camera |
| L / R | dodge left / right | speed up the scene (hold) |
| ↓ | shield (hold) | – |
| ← | super attack | – |
| → | magic | – |
| SELECT | enemy details | – |
| START | pause | pause / speed up |

**Casting a spell:** press →, then draw the sign with a finger or a stick. Being hit while drawing cancels the spell.

**Sword clash:** press △ ○ ✕ □ quickly, several times.

**End of a fight:** ✕, or a button that speeds up, ends the count of the rewards, then goes on.

### Changing the buttons

In the game: the icon at the top (or START), **OPTIONS**, then **CONTROLS**.

![The CONTROLS menu on a real Vita](docs/images/controls-vita.jpg)

*On a real Vita. Here the player has also put Magic on ↑; by default that button does nothing.*

1. Choose the **IN A FIGHT** or **EXPLORING** tab.
2. Touch a button in the list, or move to it with the arrows and press ✕.
3. Choose its action: straight or diagonal strikes, dodges, shield, super, magic, details, pause, or nothing; when exploring, speed up a scene or look around.

**DEFAULTS** brings the first settings back, **BUTTONS: ON / OFF** turns all the buttons off. Your choices are kept in `ux0:data/ib1/controls.cfg`.

In the game's own menus, and to walk to a marker, you have to touch the screen: there is no cursor for the buttons.

## Performance

![The game on a real Vita, at 60 fps](docs/images/game-vita.jpg)

*On a real Vita, set to 60 fps. The counter at the top left is PSVshell's, not the game's.*

Measured while playing on a real Vita, CPU at 500 MHz with PSVshell, in slices of 5 seconds:

| Setting | Result |
|---|---|
| 60 fps | 352 slices out of 365 at 58 fps or more |
| 120 fps | near 120 most of the time, 63 at the lowest over a 6-minute game |

The Vita's screen shows 60 pictures per second. So the 120 setting does not show more pictures, but **the game answers your finger faster**. 90 is a compromise. Dips mostly happen right after loading.

These measures come from a slightly older version than 1.00, which also draws more magic effects. At 444 MHz, the port's normal setting, the game is less smooth.

## Known limits

- No multiplayer and no online leaderboards.
- Recompressed textures: slightly different from the original, mostly on gradients.
- Not checked yet: standby and resume, coming back after the PS button, very long sessions, PS TV.

## Troubleshooting

| What you see | What to check |
|---|---|
| The game closes at once | `kubridge.skprx` is under `*KERNEL` and the console was restarted; `ux0:data/ib1/libIB1.so` exists |
| It closes or stays black after the logo | `libshacccg.suprx` is in `ur0:data/`; wait a full minute |
| Missing pictures, or a crash while loading | the copy was incomplete: copy the `ib1` folder again |
| "This is not the version this port was made for" | wrong APK, see step 2 |

If the game stops on an error, it writes it to `ux0:data/ib1/error.txt`.

**Save file:** `ux0:data/ib1/files/UnrealEngine3/SwordSave.bin`. Copy it before an update. Deleting the game from the home screen does not erase it.

## Building

You need the **[softfp](https://github.com/vitasdk-softfp)** build of [VitaSDK](https://vitasdk.org) with its packages (vitaShaRK, SceShaccCgExt, taihen, kubridge, mathneon, opensles, libsndfile, lame, mpg123, opus, libvorbis, libogg, flac, zlib), plus git, make and cmake. Tried on Windows with MSYS2.

```bash
export VITASDK=/path/to/vitasdk
./build.sh          # the version to play
./build.sh dev      # with a log file, measures and an automatic test player
```

`build.sh` downloads the so-loader base at the exact version used, applies the changes in `patches/`, builds vitaGL, then the port. Result: `build/InfinityBlade.vpk`.

| Folder | Contents |
|---|---|
| `source/` | the loader: start-up, textures, sound, buttons, CONTROLS menu |
| `tools/` | preparation of the game files |
| `apk/` | empty: the place for your APK |
| `patches/` | our changes to vitaGL and FalsoNDK |
| `assets/` | the menu's pictures and letters, the launch page |

## Credits

- **Chair Entertainment** and **Epic Games**, for the game.
- **Andy "TheFloW" Nguyen**, for the so-loader method.
- **Volodymyr Atamanenko**, for [soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate) and [FalsoJNI](https://github.com/v-atamanenko/FalsoJNI).
- **Rinnegatamante**, for [vitaGL](https://github.com/Rinnegatamante/vitaGL), vitaShaRK, [so_util](https://github.com/Rinnegatamante/so_util) and ShaRKBR33D.
- **elliencode**, for [FalsoNDK](https://github.com/elliencode/FalsoNDK).
- **bythos14**, for [kubridge](https://github.com/bythos14/kubridge).
- The **VitaSDK** team.
- **Tokyoship**, for the [drawing of the Vita](https://commons.wikimedia.org/wiki/File:PlayStation_Vita_illustration.svg) in the menu, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/), resized.

## License

The code in this repository is under the MIT license, see [LICENSE](LICENSE). The libraries keep their own (vitaGL: LGPL 3).

Infinity Blade, its name, logo and pictures belong to Epic Games. This is a fan project, not linked to Epic Games, Chair Entertainment or Sony, and not commercial.
