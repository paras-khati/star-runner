# Star Runner 🚀

A side-scrolling shoot-'em-up that runs entirely in your terminal — no graphics library, no game engine, just C++ and a library called ncurses that's normally used to build things like `vim` and `htop`.

You fly a little `>` around the left edge of the screen, shoot enemies coming at you from the right, dodge or tank hits, grab power-ups, and try to survive as long as possible while the difficulty ramps up. There's a boss fight every 5 levels, and your high score is saved to disk so you can try to beat it next time.

![gameplay is text-based, imagine colorful ASCII characters flying across your terminal]
<img width="800" height="166" alt="gameplay_star_racer-ezgif com-video-to-gif-converter" src="https://github.com/user-attachments/assets/f8304436-d085-4049-be18-514662f1b213" />

## Why I built this

I wanted a small, self-contained project to practice real-time program design in C++ — the kind of thinking that shows up in games, but also in embedded systems and simulations: a fixed game loop, managing state without a framework doing it for you, and keeping things running smoothly at a consistent frame rate. ncurses felt like a fun, low-dependency way to do that without needing to touch a graphics API.

## What it's built with

- **C++17** — the whole thing is a single `.cpp` file, using structs for game entities (bullets, enemies, power-ups) and lambdas for reusable logic like spawning enemies or resetting the game.
- **ncurses** — a terminal UI library that handles keyboard input, cursor positioning, colors, and screen redraws without flickering. It's what lets this run smoothly in a plain terminal window.
- **`<chrono>`** (C++ standard library) — used to time each frame precisely, so the game runs at a locked 60 FPS whether it's on a fast machine or a slow one.
- **`<fstream>`** — for the high score file, so your best score persists between runs.
- **Make** — a `Makefile` so building the project is just one command instead of remembering a long `g++` invocation.

## How to run it

You'll need `g++` and the ncurses development headers. Install those first:

```bash
# Debian / Ubuntu / WSL
sudo apt install libncurses-dev g++

# macOS (via Xcode command line tools)
xcode-select --install

# Fedora / RHEL
sudo dnf install ncurses-devel gcc-c++
```

Then clone the repo and build it:

```bash
git clone https://github.com/YOUR-USERNAME/star-runner.git
cd star-runner
make
./starrunner
```

That's it — no package managers, no dependencies to download at runtime.

## Controls

| Key | What it does |
|---|---|
| `↑` / `↓` | Move your ship up/down |
| `Space` | Fire |
| `p` | Pause |
| `q` | Quit / back to menu |
| `Enter` | Confirm menu selection |

## A few things worth pointing out in the code

- Bullets, enemies, and power-ups are all fixed-size arrays with an `active` flag, rather than objects created and destroyed on the fly. It avoids memory allocation happening every frame, which matters once you care about consistent performance.
- The game itself is a state machine (`MENU`, `INSTRUCTIONS`, `PLAYING`, `PAUSED`, `GAMEOVER`) — each frame just asks "what state am I in?" and acts accordingly, instead of one long tangle of if-statements.
- Timing is handled with `std::chrono::steady_clock`, measuring how long each frame took to process and sleeping off the difference so it always runs at the same speed.

## Ideas for extending it

I kept scope intentionally small, but a few natural next steps if you want to build on it:
- Enemies that shoot back
- Handling terminal resizes mid-game instead of only reading size once at startup
- More boss attack patterns
- A config file for key bindings/difficulty
- Splitting `main.cpp` into smaller files as it grows

## License

MIT — see [LICENSE](LICENSE). Do whatever you'd like with it.
