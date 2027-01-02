# Chess Engine Arena

A C program for Linux that runs a chess tournament between bot programs.
Each bot is a separate process, several games run in parallel, and people can
watch live over the network.

Chess is only the theme. The purpose is to use core operating system concepts
(processes, pipes, signals, threads, locks, shared memory, scheduling and
sockets) where they are actually needed. Stockfish picks and checks the moves,
so the project contains no chess logic of its own.

## Status

Six players meet once each, and the 15 games run in parallel on worker threads.
A player can still be in two games at once; player locks come next.

| Phase | Goal | Done |
|---|---|---|
| 1 | One full game with every move checked | yes |
| 2 | Time limits, bad bots, clean Ctrl+C | yes |
| 3 | Parallel tournament | no |
| 4 | Shared-memory leaderboard and demos | no |
| 5 | Scheduling, game files, TCP and UDP | no |
| 6 | Measurements and final documentation | no |

## Requirements

Ubuntu / Debian:

```bash
sudo apt update && sudo apt install -y build-essential gdb stockfish netcat-openbsd
```

Fedora:

```bash
sudo dnf install -y gcc make gdb stockfish nmap-ncat libasan libtsan
```

## Build and run

```bash
make
./arena
```

Run it from the project folder, because it starts `./slow_bot` and
`./cheater_bot`. Press Ctrl+C to stop early.

To see only the results:

```bash
./arena | grep result
```

| Option | Default | Meaning |
|---|---|---|
| `--stockfish PATH` | `stockfish` from `PATH` | Stockfish program |
| `--workers N` | 4 | number of worker threads (at most 16) |
| `--movetime MS` | 100 | thinking time per move |
| `--memory MB` | 1024 | memory cap for each bot |

`make asan` and `make tsan` build debug versions that find memory errors and
data races.
