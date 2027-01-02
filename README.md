![MVP 27 College Baseball](docs/banner.jpg)

# MVP 27 College Baseball

College baseball on PC: MVP 07 NCAA Baseball, recompiled to run natively on Windows, Mac, Linux and Android, with **@ElChibo's College Baseball 27** mod built in. 2027 rosters, uniforms and ballparks, all three divisions, new menus, a new TV presentation, and up to 4K.

No emulator and nothing to set up. Bring your own PS2 disc image and play.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**MVP 27 College Baseball is still in development.** Expect a few rough edges, and [tell us](#something-broke) when you find one.

[Download](#download) · [How to Play](#how-to-play) · [College Baseball 27](#college-baseball-27-by-elchibo) · [Features](#features) · [Presentation](#two-ways-to-watch) · [Zone Hitting](#zone-hitting-beta) · [Controls](#controls) · [What's Tested](#whats-tested) · [What's Next](#whats-next) · [Credits](#credits)

## Source Code

The full source is in this repository: [`runtime`](runtime) is the game's engine on PC, [`tools`](tools) has the recompiler and the release tools, and [`docs`](docs) has the controls and credits. [BUILDING.md](BUILDING.md) shows how to build it, and [android/BUILDING.md](android/BUILDING.md) the Android app. You need your own disc for that, too, because the game's code is made from it on your PC. The mod, the artwork and the logos aren't in the source. They come with the release.

Our own code is under the [MIT License](LICENSE). Some files come, whole or in part, from alexsharkey32-cyber's MVP 2005 recomp; those parts are not covered by it and keep their own terms. [NOTICE](NOTICE) lists them, and everything else that has its own terms.

## Download

Everything is on the [Releases](https://github.com/elripalda/MVP27Baseball-Recomp/releases) page. Pick the file for your system:

| System | File |
| --- | --- |
| Windows | `MVP27-College-Baseball-v0.5-Windows-x64.zip` |
| Mac with an Apple chip | `MVP27-College-Baseball-v0.5-macOS-arm64.zip` |
| Steam Deck and Linux | `MVP27-College-Baseball-v0.5-Linux-x64.tar.gz` |
| Android | `MVP27-College-Baseball-v0.5-android-arm64.apk` |

**Windows is the one we've played the most.** Mac, Linux and Android are new in this version and have had much less testing. See [What's Tested](#whats-tested).

## What You Need

On every system:

- Your own MVP 07 NCAA Baseball disc image for PS2 (USA, SLUS-21582): `.iso`, `.chd`, `.cso` or `.zso`
- The **original** disc image, not the College Baseball 27 ISO. The mod is already in the download.

| | |
| --- | --- |
| Windows | Windows 10 or 11, 64-bit |
| Mac | An Apple chip, M1 or newer. It doesn't run on Intel Macs. Made for macOS 11 or newer. About 2.5 GB of free space besides the app and your disc image. |
| Steam Deck and Linux | 64-bit (x86-64), for example Ubuntu 20.04, Debian 11 or newer (glibc 2.30), and OpenGL 3.3. About 5 GB of free space. |
| Android | Android 10 or newer, a 64-bit ARM processor and Vulkan 1.1. 10 GB of free space. |

**For a Windows PC:**

| | Minimum | Recommended |
| --- | --- | --- |
| Plays at | Low, 720p to 1080p, 60 FPS | High, 1080p to 1440p, 60 FPS |
| Processor | 4 cores at 3.4 GHz, 2015 or newer (Core i5-6500, Ryzen 3 1300X) | 6 cores (Core i5-10400, Ryzen 5 3600) |
| Graphics card | GTX 1050 Ti or RX 560, 4 GB | RTX 2060 Super or RX 6600, 8 GB |
| Memory | 8 GB | 16 GB |
| Free space | 12 GB, SSD recommended | 15 GB on an SSD |

These are careful estimates. If it runs well on something older, let us know.

## How to Play

The first time, the game puts the mod together with your disc. Give it a few minutes. That happens once.

### Windows

1. Unzip the download into its own folder. Not into Program Files.
2. Open `MVP27.exe`. If Windows says it protected your PC, click **More info**, then **Run anyway**.
3. Choose your disc image and play ball.

You can also get it on [RecompLauncher](https://recomplauncher.com), with cloud saves, achievements and the game's settings in one place.

### Mac

Apple hasn't checked this app, so macOS stops it the first time.

1. Unzip the download and move **MVP 27 College Baseball** to your Applications folder.
2. Open it. macOS says it can't check the app. Click **Done**, not Move to Trash.
3. Open **System Settings > Privacy & Security** and scroll down to Security.
4. Click **Open Anyway** next to MVP 27 and confirm. Your Mac may ask for your password.
5. Choose your disc image and play ball. If your Mac asks whether MVP 27 may use the folder it's in, click **Allow**.

You do steps 2 to 4 once for each new version. If Open Anyway isn't there, open the app again first.

### Steam Deck and Linux

1. On a Steam Deck, switch to Desktop Mode.
2. Right-click the download and extract it.
3. Put your disc image into the new folder, next to `MVP27`.
4. Double-click `MVP27` and follow the setup.
5. On a Steam Deck, right-click `MVP27` and choose **Add to Steam**. From then on it starts from Game Mode, under Non-Steam. Leave Proton off.

If `MVP27` opens as a text file or not at all, right-click it, open **Properties > Permissions** and allow it to run as a program.

### Android

1. Download the `.apk` on your phone or tablet and open it.
2. Android asks whether your browser or file app may install apps. Allow it, go back and install.
3. Open the game and wait while it sets itself up.
4. Choose your disc image and play ball. The game keeps its own copy, so you can delete the `.apk` and your disc image from the phone afterwards. Keep the image somewhere else.

Android may warn you about an app it doesn't know.

Play with the buttons on the screen or with a controller. The buttons disappear while a controller is connected. The Android version has simpler graphics: no new lighting, shadows, grass or uniform material. It always runs at 60 FPS, if your phone can keep up. Your saves belong to the app: **if you uninstall it, they're gone.**

## College Baseball 27 by @ElChibo

College Baseball 27 is **@ElChibo's** mod for the PS2 game. He makes it, runs it and keeps it going, and he's on board with this version. It's the reason you can play the 2027 season here, so he gets first credit. This release has his **V1.9** built in.

| | Schools | Conferences |
| --- | --- | --- |
| Division I | 309, and 182 of them weren't in MVP 07 | 30 |
| Division II | 239 | 23 |
| Division III | 271 | 30 |

**What comes from the mod:** the schools and conferences, 2027 rosters, ratings and schedules, uniforms, bats, the rules, and more than 800 ballparks across the three divisions.

**What we built around it:** the versions for Windows, Mac, Linux and Android, the menus, the TV presentation, the graphics, Zone Hitting and everything in the settings.

**Talk about the mod:** [join @ElChibo's Discord](https://discord.gg/sGXHyPnSCp). That's the place for everything about College Baseball 27, including uniforms or anything else you'd like to see added.

**Support @ElChibo:** the up-to-date players, ballparks and uniforms are his work. If you enjoy them and want to give something back, you can [support him on Venmo](https://venmo.com/u/ElChibo).

Each division has its own exhibition games and Dynasty. Switch between them with **Division** in the launcher, or in the menu you get with F1.

## Features

**Game**
- Exhibition, Dynasty, Tournament, Coach Mode, the Scenario Editor and the Creation Zone
- Two control styles: the original MVP 07 buttons, or a layout that feels like MLB The Show
- Classic hitting, or [Zone Hitting (Beta)](#zone-hitting-beta)
- New cameras: Broadcast and Behind the Batter for pitching, two Strike Zone cameras for batting
- Swing feedback after every swing: early, late or perfect, with the exit speed
- Skip straight to the next pitch if you like a faster game

**Look**
- Every menu redone, from the main menu to Dynasty
- 720p to 4K in 16:9, with Low, Medium, High and Ultra presets. It picks the one that fits your card.
- New lighting in four styles: Realistic, Broadcast, Vivid and Cinematic
- Day, evening and night games, and afternoon games that end under the lights
- Clear skies, overcast, fog and rain, with cloud shadows moving over the field
- Real grass and dirt detail, softer shadows, rounder players, sharper uniforms
- A crowd in both schools' colors that follows the game
- Background blur, film looks, scanlines and a CRT screen if you want them

**Sound**
- Put your own songs in the `Soundtrack` folder and they play in the menus. Titles and artists come from the songs' own tags.
- School fight songs, and a broadcast theme before the game and between innings

**Extras**
- PlayStation, Xbox and keyboard buttons on screen. They change with what you're holding.
- DualSense support: rumble for the bat and glove, triggers that get heavier as your pitcher tires, and a light bar in your school's color
- Photo mode and screenshots
- Your last ten saves are backed up on their own, and you can bring any of them back
- 36 achievements (905 points) through RecompLauncher, from your first hit to a perfect game and back-to-back titles

## Two Ways to Watch

Pick your broadcast under **Settings > System > Broadcast Look**. It changes the score bug, player cards, lineups, pitch tags, transitions, home run graphics and final score.

- **Modern** is today's broadcast. This is the one you start with.
- **Classic Presentation** is how college baseball looked on TV from 2006 to 2010.

Both have a pitch card that tracks the at-bat. At the plate, a filled circle is a strike and a hollow ring is a ball.

Both have a ticker, too. It can stay on all game, come up between innings, or stay off. It follows a real calendar: in Exhibition it uses today's date, so you see the sports that are in season, with made-up scores. In Dynasty it shows your own season.

Choose the look before a game. It can't change while one is going on.

## Zone Hitting (Beta)

Zone Hitting is our take on the PCI from MLB The Show. You move a reticle to where the ball will cross the plate and swing on time. **Where** you aim and **when** you swing decide what comes off the bat.

It's an option, not the default. Turn it on under **Settings > Controls > Hitting Style**. The computer always bats the classic way.

**The reticle has three parts:**
- **Center:** the sweet spots. The top one is for fly balls, the middle one for line drives, the bottom one for ground balls.
- **Inner:** where your batter makes solid contact.
- **Outer:** as far as he can reach.

Better contact and vision make the reticle bigger, and tougher pitchers make it smaller. Get the spot and the timing right and it's a perfect ground ball, line drive or fly ball.

On the easier levels the reticle is bigger and helps you find the ball. The help fades as you move up, and on the hardest level you're on your own. Nobody gets help against another player.

**What you can change:**

| | |
| --- | --- |
| Presets | Classic, Minimal, Crosshair, Bat, Rings, Wings, Baseball, Diamond |
| Your own | Mix any center, inner and outer shape, each with its own color. School colors work too. |
| Movement | Standard springs back when you let go. Fixed stays where you leave it. |
| Feel | Sensitivity, dead zone, response curve and smoothing |
| Starting point | Nine spots to choose from, or press L3 in a game to set your own |
| Visibility | Size, opacity, line thickness, and a fade during the pitch |

**Why it's a beta:** the hit results are still being tuned. If something feels off, tell us your difficulty, your settings and what happened.

## Controls

Buttons are written the PlayStation way. On Xbox: Cross is A, Circle is B, Square is X, Triangle is Y. Everything can be changed under **Settings > Controls**.

Pick **MVP 07** or **The Show** under **Settings > Controls > Control Style**. The menus work the same in both.

### Batting

| | MVP 07 | The Show |
| --- | --- | --- |
| Swing | Cross | Cross |
| Power swing | Left stick up + Cross | Square |
| Contact swing | Left stick down + Cross | Circle |
| Check swing | Tap Cross | Tap the swing button |
| Bunt | R3 | Triangle |

### Batting with Zone Hitting

| | MVP 07 | The Show |
| --- | --- | --- |
| Move the reticle | Left stick | Left stick |
| Swing | Cross | Cross |
| Power swing | Hold R2 + Cross | Square |
| Contact swing | Hold L2 + Cross | Circle |
| Set your own starting point | L3 | L3 |

### Pitching

| | MVP 07 | The Show |
| --- | --- | --- |
| Choose a pitch | Cross, Circle, Square, Triangle, R1 | The same |
| Aim | Left stick | Left stick |
| Pickoff to 1st, 2nd, 3rd | L1 + Circle, Triangle, Square | L2 + Circle, Triangle, Square |
| Pitchout | L1 + Cross | L1 + Cross |
| Intentional walk | L1 + R3 | L1 + Circle |
| Manager's menus | Hold L2 | Hold Create / View |

### Fielding

| | MVP 07 | The Show |
| --- | --- | --- |
| Throw home, 1st, 2nd, 3rd | Cross, Circle, Triangle, Square | The same |
| Cutoff man | R2 | L1 |
| Switch fielder | L1 | L2 |
| Dive | Right stick left or right | R2 |
| Jump, climb the wall | Right stick up | R1 |
| Sprint | R1 | L3 |
| Fake throw | R1 with the ball | R1 with the ball |

### Baserunning

| | MVP 07 | The Show |
| --- | --- | --- |
| Steal with everyone | L1 | L2 |
| Longer lead, shorter lead | Right stick up, down | L1, R1 |
| One runner | Circle, Triangle or Square, then D-pad | Hold R2 + Circle, Triangle or Square, then D-pad |
| All advance, all go back | L1, R1 | L1, R1 |
| Slide | Right stick | Right stick |

### Keyboard

| | |
| --- | --- |
| K, L, J, I | Cross, Circle, Square, Triangle. On defense: throw home, 1st, 3rd, 2nd. |
| W A S D | Left stick |
| Arrow keys | D-pad |
| Number pad 8 2 4 6 | Right stick |
| Q, E / U, O / F, R | L1, R1 / L2, R2 / L3, R3 |
| P, Backspace | Start, Select |
| Enter, Esc | Confirm and go back in the menus. Esc pauses a game. |
| Tab | Fast forward |

### Shortcuts

| | |
| --- | --- |
| Settings, at any time | F1, Options + Touchpad (PlayStation) or Menu + D-pad right (Xbox) |
| Photo mode | F9 |
| Screenshot | F12 |

## What's Tested

Most of our testing so far was on Windows 11 with an RTX 4060 Ti and a DualSense. We need help with the rest.

| System | So far |
| --- | --- |
| Windows | Full games, Dynasty and all three divisions |
| Mac | New. Version 0.5 ran on an M6 Mac Mini with macOS 27.2.1 at about 60 fps, with simming in Dynasty and no crash. An earlier test version ran well on an M5. Other Apple chips and older macOS versions should work, but haven't been tried. Sound in 0.5 and the first start of a fresh download haven't been checked yet. |
| Android | New. Played on one phone, a Samsung Galaxy S24 Plus, with touch and with a DualSense. On tablets the touch buttons cover the edges of the menus and part of the pitch list. A controller avoids that. Phones with other graphics chips, such as Mali, may run slower and haven't been tried. |
| Steam Deck and Linux | New, and the least tested. It has been set up from the download and reached Select Teams on a PC with Ubuntu 24.04. No controller and no real Steam Deck yet. |

What we've tried on Windows:

| | |
| --- | --- |
| Exhibition, full games with extra innings | Works |
| Both broadcast looks, tickers and menus | Works |
| 60 FPS at 1440p on our test PC | Works |
| Dynasty: schedule, recruiting, stats, simulating and playing | Works. Long saves over several seasons need more testing. |
| ISO and CHD disc images | Works |
| Division II and III | Works, played less than Division I |
| Zone Hitting | Beta |
| The Show controls and the new cameras | Works |
| Tournament, Coach Mode, Scenario Editor, Creation Zone | Needs more testing |
| Two players on one PC | Needs more testing |
| Xbox controllers and playing on a keyboard | Needs more testing |
| AMD and Intel graphics cards, older PCs | Needs more testing |
| Achievements | Needs more testing |
| Frame rates over 60 | Experimental. Some animations and graphics may not look right. |
| Online play | Not available |

**Known issues**
- Some uniforms still have the lettering of the 2007 game.
- Broadcast Look only changes between games.

## What's Next

**In the next version**
- A cinematic camera
- More tuning for Zone Hitting
- Fixes for whatever you report

- Mac, Linux and Android: whatever you find on more computers and phones

**Maybe later**
- iOS. It's only an idea so far.

## Something Broke?

Press **Report a Bug** in the launcher or under **Extras** in the main menu, or come by the [Discord](https://discord.gg/FUzqGM2cvf). Attach the log. It usually tells us what happened.

| System | Where the log is |
| --- | --- |
| Windows | `mvp07.log` next to `MVP27.exe`. With RecompLauncher: `mvp27.log` in the game's `logs` folder. |
| Mac | `mvp27.log` in `logs`. In the launcher choose **About > Open Game Folder**, or in Finder **Go > Go to Folder** and enter `~/Library/Application Support/MVP 27 College Baseball` |
| Steam Deck and Linux | `mvp27.log` in the `logs` folder next to `MVP27`. With RecompLauncher: in the game's data folder. |
| Android | `MVP27-log.txt` in your Downloads. Open the game once more after the problem, then it's there. |

On Windows, Mac and Linux, if the game crashed and you've started it again since, send the one with `-1` in its name.

For rosters, uniforms, ballparks and ideas for the mod, go to [@ElChibo's Discord](https://discord.gg/sGXHyPnSCp).

## About the Files

None of the game's files are in the download or in this repository. The mod is stored as differences to your disc, which is why you need the original one. We can't help you find a disc image.

The program in the download is the game's own, recompiled for your system. That's what a recomp is.

## Credits

**[@ElChibo](#college-baseball-27-by-elchibo)**: College Baseball 27, the mod this is built around. Schools, rosters, uniforms, ballparks and rules. [Discord](https://discord.gg/sGXHyPnSCp) · [Venmo](https://venmo.com/u/ElChibo)

**[@ElRipalda](https://github.com/elripalda)**: MVP 27 for Windows, Mac, Linux and Android, design, art direction and presentation.

**Recompilation and research**
- [alexsharkey32-cyber](https://github.com/alexsharkey32-cyber/mvp-2005-recomp-source): MVP 2005 recomp
- [LtCheeseburger](https://github.com/LtCheeseburger/MVP-Workshop): MVP Workshop, for the file formats
- [ran-j](https://github.com/ran-j/PS2Recomp): PS2Recomp, a reference for PS2 recompilation

**Work by others in here**
- [Zacksly](https://zacksly.itch.io): PS5 and Xbox Series button icons and controllers (CC BY 3.0)
- [Delapouite](https://game-icons.net): baseball glove icon (CC BY 3.0)
- [SDL2](https://www.libsdl.org): Sam Lantinga and contributors
- [libchdr](https://github.com/rtissera/libchdr): Romain Tisserand and the MAME team
- [rcheevos](https://github.com/RetroAchievements/rcheevos): RetroAchievements.org, inside the Recomp Achievements library
- SMAA by Jorge Jimenez and others, FXAA by Timothy Lottes
- Ground texturing after Morten S. Mikkelsen's hex-tiling
- Real-ESRGAN by Xintao Wang and others, for uniform fabric and cleaning up old textures
- dr_libs by David Reid and stb by Sean Barrett
- Maps and places: US Census Bureau, us-atlas by Mike Bostock, GeoNames (CC BY 4.0)

The full list is in [CREDITS.txt](docs/CREDITS.txt), and [NOTICE](NOTICE) says which files come from whom. Missing someone? Tell us and we'll fix it.

**Original game:** MVP 07 NCAA Baseball © 2007 Electronic Arts Inc.

This is a fan project. It isn't made, approved or supported by Electronic Arts, the NCAA, ESPN or any school. All names and logos belong to their owners.
