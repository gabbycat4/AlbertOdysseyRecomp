# Albert Odyssey Recompiled: Easy on the Eyes

A native PC port of **Albert Odyssey: Legend of Eldean** (Sega Saturn, USA), a game that
came out on the Saturn only and was never re-released. The game's own SH-2 code is
recompiled to C++ and runs natively, with additions made for comfortable play on modern
screens:

- **240 pictures a second.** The ground, the characters and the world map glide between the
  game's own steps. The game itself still runs at its original speed.
- **Still softening.** The flash you see on an LED monitor every time the screen starts or
  stops scrolling is calmed. [How it works](#still-softening-easy-on-the-eyes)
- **Soft camera.** It speeds up and slows down gently instead of going from standing to full
  speed at once.
- **Save states with dates.** Five slots, each showing the day and time it was made, plus an
  *undo* slot. Save anywhere, even in the middle of a battle. [More](#save-states)
- **Faster battles, normal music.** Battles run at 2x or 3x while the music, the sounds and the
  voices keep their own speed and pitch. [More](#faster-battles)
- **Random battles: Normal, Half, A third or None.** [How it works](#fewer-random-battles)
- **Calm battle hits.** Whoever is hit sways gently instead of shaking so fast that they blur.
  [More](#calm-battle-hits)
- **The world map at your screen's resolution**, with evened-out movement.
- **An in-game Comfort menu** for all of it. Green means the usual setting, yellow means you
  changed it.

The story, the battles and the numbers are the original game's. Battle speed and random
battles change how it plays, and each has a switch. One thing to know: **battles start at 2x
by default**. Set *Battle speed* to *Normal* for the original pace.

> **If you are sensitive to flashing lights:** battles still have their original flashes and
> bursts of colour. Only the fast shaking of whoever is hit is calmed.

**You need your own disc.** This repository contains no game data: no disc image, no files from
it, no BIOS. You need a disc image (`.cue` with its `.bin` files) of *Albert Odyssey: Legend of
Eldean (USA)*, product number **T-12705H, version 1.100**. Disc lists often mark this
later printing "(RE)". Version 1.010 has not been tested with these changes.

## How far it has been played

From a new game through Harpy Forest, Gigarl, Chestoria and the dungeon after it, with no bug
that stops the game. Two late saves (Gadel and Fargasta) load and walk around. **It has not been
played from start to finish yet.** Save at the crystals as well as with save states, and please
report anything odd on the Issues page.

## The Comfort menu

Press **Share** on the controller or **Ctrl+M** on the keyboard. The game waits while it is open.
Up/Down picks a row, Left/Right changes it, and Circle, Share or Ctrl+M closes. Every change
works at once and is remembered.

| Row | Choices (**default**) | |
|---|---|---|
| Screen | **Monitor** / TV 60 Hz | |
| Pictures a second | 60 / 120 / **240** | monitor only |
| Camera | Instant / **Soft** | |
| Still softening | Off / 30 % / **40 %** / 50 % | monitor only |
| Smooth motion | Off / **On** | motion between the game's steps |
| Battle speed | Normal / **2x** / 3x | battles only |
| Battle hits | **Calm** / Original | |
| Random battles | **Normal** / Half / A third / None | never story battles |
| State | **1** ... 5 / undo | with the date and time of each |
| Save state, Load state | press Cross | |

## Save states

The original game only lets you save at its crystals. Here you can save anywhere: in a town, in a
dungeon, in front of a boss or in the middle of a fight.

- **Every slot shows when it was made**, for example `1 Dec 18 05:57`. No guessing which one
  is newest.
- **F5 saves at once**, into the slot chosen in the menu, without opening it.
- **Undo.** Before a state is loaded, the game as it was is kept in the *undo* slot. Loaded the wrong
  one? Choose *undo* and load that.
- **Your crystal saves stay yours.** Loading an old state never turns them back.
- **They are made to survive updates.** This is the unusual part, so here is how.

**How it works.** An emulator can freeze its pretend Saturn at any moment. A recompiled game is an
ordinary PC program: "where it is right now" is a pile of C++ function calls inside your processor,
which can't simply be written to a file, and which changes with every build. So the recompiler notes
at every call which place in the *original* game it will return to. A state holds the Saturn's memory,
its chips and that list of places. Loading walks back in through the same functions, outermost first,
until the game stands exactly where it stood. Because the list uses the game's own addresses, a state
made with one build can be loaded by the next, as long as the format stays the same.

**Checked:** after loading a state, the game was compared with a run that had never stopped: 40 seconds
in a town, and three places in one battle for up to 55 seconds. Sound and pictures were identical.

## 240 pictures a second

A Saturn game moves things in whole-pixel steps, 60 times a second at best, and sometimes unevenly
(2 pixels, 1 pixel, 2, 1). On an LED monitor your eyes follow smoothly while each picture stands still
until the next one, so everything that moves smears. The smear is as long as each picture is held:
17 milliseconds at 60 pictures a second, 4 at 240. The same walk leaves a quarter of the blur.

- **Everything gets its own path.** For every step of the game, each layer of the ground and each figure
  has a place where it was and a place where it is now. The graphics card draws the pictures in between.
- **Uneven steps are evened out**, so a walk of 2, 1, 2, 1 becomes one steady glide.
- **What stands on the ground stays on it.** Figures are tied to the ground under their feet, so
  doors, barrels and townspeople don't tremble as the screen scrolls.
- **The world map is drawn for your screen.** The Saturn tilts a flat map to make its horizon. The
  port works out that view for every pixel of *your* screen, from the game's own map.

**Still the real game underneath.** For every step the port also builds the Saturn's own picture on the
processor and compares it, pixel for pixel, with the one from the graphics card. If
anything differs, the processor's picture is shown instead and the difference is counted. So far the count has been 0 in every session, including the latest
one of 169,213 pictures.

## Still softening (easy on the eyes)

If an LED or LCD monitor gives you a flash, a shimmer or eye strain every time the screen starts or stops
scrolling, this is for you.

**Why it happens.** A CRT or a plasma lights each picture for a moment, then goes dark, so your eye sees
a sharp picture whether the screen is moving or not. An LED or LCD monitor *holds* each picture until the
next. While the map scrolls, moving pixel art therefore looks slightly soft. The moment the camera
stops, the picture snaps to razor sharp. Your eyes switch between soft and sharp at every step you take,
and many people feel that as a flash, or as strain after a long session.

**The usual fixes work on the moving side:** more pictures a second, or black frames in between. They
help, but the jump between moving and still remains.

**Still softening works from the other side.** It makes the still picture look the way motion already
does:

- **While nothing moves**, each screen pixel is blended very slightly with its neighbours, 40 % strong by
  default. It is one pixel of your *screen*, not of the game, so the art stays crisp and text easy to read.
- **As the camera speeds up, the softening fades out**, and the monitor's own motion softness takes over.
  As it slows down, the softening fades back in, on the same gentle curve as the soft camera.

Walking, stopping, talking to someone and walking on all look the same. It works best with
*Camera: Soft* at 240 pictures a second. TV mode leaves it off, because a plasma or CRT doesn't need it.
It was first built for the
[Final Fantasy Mystic Quest recomp](https://github.com/gabbycat4/FinalFantasyMysticQuestRecomp).

## Faster battles

Simply running everything faster would make the music race and the voices squeak. Here the game has two
clocks: in a battle the game's clock runs 2 or 3 times as fast, while the sound chip keeps real time. The
fight hurries, the music doesn't. One measured battle took 64 seconds at normal speed and about 21 at 3x.
Towns, dungeons and the world map always run at normal speed.

## Fewer random battles

**What the original does.** While you walk, the game counts. At every 16th count it throws a die, and a
battle starts if your count is higher than the throw. Each area has its own *danger* number:

| | A battle starts when the count is more than |
|---|---|
| Towns and dungeons | 11 + a random number up to danger x 6/5 |
| World map | danger / 2 + a random number up to danger |

So a battle can't come right after the last one, and it gets more likely the further you walk.

**What this port does.** It doesn't just cancel battles. With *Half* the game's dice see only half of your
walk, and only every second throw is made. With *A third* it is a third, and every third throw. Battles keep
the game's own rhythm, stretched over two or three times the distance.

**Measured**, as the average time until a battle, walking from the same place many times:

| | Normal | Half | A third | None |
|---|---|---|---|---|
| Dungeon | 11 s | 16 s | 24 s | no battle |
| World map | 9 s | 17 s | 29 s | not measured |

(The dungeon times include 3 to 4 seconds before the walk starts. 12 to 26 walks for each number, so
they are good estimates, not exact values.)

Story battles never use these dice, so they are not affected. Fewer battles also means less experience and
gold. If the next boss is too strong, switch back to *Normal* for a while.

## Calm battle hits

When somebody is hit, the original throws them 8 pixels to one side and back again, 60 times a second, for half
a second. On a modern monitor that looks like a smear, or like two of them at once. *Calm* shows them in the
middle with a soft sway instead. In one measured battle the sharp turns of the hero who was hit went from 93 to 3.
*Original* brings the shake back.

## A 240 Hz monitor or a plasma TV?

| | **Monitor** (LCD / LED / OLED) | **TV 60 Hz** (plasma / CRT) |
|---|---|---|
| How it shows a picture | holds it until the next one | a short burst of light, then dark |
| So it needs | many pictures: 120 or 240 a second | one picture per refresh |
| Still softening | yes | not needed |

TV mode is **new and not tested on a TV yet**. It shows the game's own 60 pictures, timed by the PC's
clock and not yet by the TV's, so a picture may now and then be shown twice or skipped. On an ordinary 60 Hz
monitor, choose *Monitor* and set *Pictures a second* to 60.

On XFCE, turn off the desktop's own compositor for smooth motion: *Settings -> Window Manager Tweaks ->
Compositor*, untick *Enable display compositing*.

## Controls

| Saturn | Keyboard | PS4 controller |
|---|---|---|
| D-pad | arrows | D-pad or left stick |
| START | Enter | Options |
| A, B, C | Z, X, C | Cross, Circle, R1 |
| X, Y, Z | A, S, D | Square, Triangle, L1 |
| L, R | Q, W | L2, R2 |

| | |
|---|---|
| Ctrl+M / Share | Comfort menu |
| F5 | Save state at once |
| F11 / Alt+Enter | Fullscreen |
| F12 | Screenshot, into the saves folder |
| F6 ... F10 | To compare while playing, not remembered: calmer far ground on the world map, soft camera, softening, the old picture, smooth motion |

## Building it yourself

There is no ready-made download yet. On Linux you need Python 3.8 or newer, CMake, Ninja, clang and SDL 3,
and a graphics card with **OpenGL 4.5**. On Arch or CachyOS:

```sh
sudo pacman -S --needed git python cmake ninja clang sdl3
git clone https://github.com/gabbycat4/AlbertOdysseyRecomp.git
cd AlbertOdysseyRecomp
mkdir -p iso
```

Copy your disc image into `iso/`: the `.cue` with all its `.bin` files, and only that one `.cue`. Then:

```sh
python -m saturnkit.disc iso/*.cue --extract build/extract
python tools/recomp.py --build
python tools/run.py --play -- --fullscreen
```

Building takes a few minutes. Saves, states and settings are kept in `saves/`, and so is a recording of
your controller for each session, which helps to find bugs: the game replays it exactly. Leave out
`-- --fullscreen` for a window.

`bash tools/release/make_appimage.sh` packs the game you built into one AppImage. It asks for your disc on the
first start and keeps its saves in `~/.local/share/AlbertOdysseyEyeComfort`.

**Windows:** this version has only been built and played on Linux (CachyOS). The project it started from was
made on Windows with MSYS2, so it may well work, but nobody has tried it with these changes.

## Troubleshooting

- **Stutter at 240:** turn on your monitor's FreeSync/G-Sync (KDE: *Adaptive sync: Always*), close busy
  programs, or try 120.
- **The flash at starts and stops is still there:** check that *Camera* is Soft and *Still softening* is 40 %, then
  try 50 %.
- **The sound comes out of the PS4 controller:** a wired PS4 controller is also a sound card. Choose your speakers
  in your system's sound settings.
- **START on the title does nothing:** press it twice quickly.

## Credits

- **Samuele Voltan** ([vs-sr-dev](https://github.com/vs-sr-dev)) did the groundwork this stands on:
  [pc-albertodyssey](https://github.com/vs-sr-dev/pc-albertodyssey), which recompiled the game and documented its
  disc and code, and [saturnkit](https://github.com/vs-sr-dev/saturnkit), the Saturn toolkit under it. This project
  starts from 45d25d6 and 1b345ef of the two and goes its own way from there. His original README is kept
  [here](docs/README-upstream.md), and his notes on the game are in [docs/](docs/).
- **Musashi** by Karl Stenerud (the sound processor), **SoftFloat** by John R. Hauser, and the sound chip after
  **MAME**: see [saturnkit/THIRD_PARTY.md](saturnkit/THIRD_PARTY.md).
- **font8x8_basic** by Daniel Hepper (public domain), the Comfort menu's letters. **SDL 3** for window, sound and
  controllers.
- The "Easy on the Eyes" version is by **gabbycat4**.

## Licence

MIT: see [LICENSE](LICENSE). Albert Odyssey: Legend of Eldean is © 1996 Sun Corporation / Sunsoft, English
translation © 1997 Working Designs. This is a fan project. It is not connected to or endorsed by them, and this
repository contains none of the game.
