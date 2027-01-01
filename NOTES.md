# Project guide

The code has no comments. This file explains the project, every function, the
reasons behind the design, and likely interview questions.

1. [The project in simple words](#the-project-in-simple-words)
2. [One move, step by step](#one-move-step-by-step)
3. [How Stockfish behaves](#how-stockfish-behaves)
4. [Code walkthrough](#code-walkthrough)
5. [System calls used](#system-calls-used)
6. [Design decisions](#design-decisions)
7. [Interview questions](#interview-questions)
8. [Practice](#practice)

## The project in simple words

The arena runs chess games between programs. It knows nothing about chess. It
starts the programs, carries messages between them, and enforces the rules by
asking a referee.

Right now it plays one game, which needs four processes:

```
                 arena (our program)
               /         |          \
           pipes       pipes        pipes
             /           |            \
       White bot      Black bot     Referee
      (Stockfish)    (Stockfish)   (Stockfish)
```

Each child process is connected by two pipes. One carries commands from the
arena to the child, the other carries replies back. The child does not know
about the pipes: it reads its normal input and writes its normal output.

The programs speak UCI, a text protocol with one command per line:

| Arena sends | Bot replies | Meaning |
|---|---|---|
| `uci` | `uciok` | do you speak UCI? |
| `setoption name Skill Level value 5` | nothing | set the strength |
| `isready` | `readyok` | are you ready? |
| `position startpos moves e2e4 e7e5` | nothing | this is the game so far |
| `go movetime 100` | `bestmove g1f3` | think for 100 ms, then move |
| `quit` | nothing, it exits | stop |

Bots also print other lines, which the arena skips.

## One move, step by step

1. `play_moves` calls `referee_look` with all moves played so far.
2. The referee process replies with every legal move. They are stored in a
   `Position`.
3. If there are none, the game is over: checkmate or stalemate.
4. `ask_move` sends the position and `go movetime 100` to the bot whose turn
   it is, then waits for a line starting with `bestmove`.
5. `referee_is_legal` looks for that move in the list.
6. If it is there, it is added to the move list and the other side plays. If
   not, the bot loses.

## How Stockfish behaves

Checked by hand on Stockfish 16 (Ubuntu 24.04) before writing the parser.

| Position | `go perft 1` | `Checkers:` line from `d` | Meaning |
|---|---|---|---|
| Start | 20 moves, one per line, like `e2e4: 1` | empty | game continues |
| Fool's mate | no moves, `Nodes searched: 0` | `h4` | checkmate |
| Known stalemate | no moves, `Nodes searched: 0` | empty | stalemate |

**Finding:** when `go perft 1` and `d` were sent together, the board from `d`
was printed *before* the move list. The referee therefore sends `go perft 1`,
reads up to the `Nodes searched:` line, and only then sends `d`.

## Code walkthrough

Functions return 0 when they work and -1 when they fail, unless stated
otherwise. `static` functions are used only inside their own file.

### `src/bot.h` and `src/bot.c`: one child process

The `Bot` structure holds everything about one child:

| Field | Meaning |
|---|---|
| `name` | used in messages |
| `pid` | process ID, needed by `waitpid` |
| `write_fd` | the arena writes commands here |
| `read_fd` | the arena reads replies here |
| `buffer` | bytes already read from the pipe |
| `buffer_length` | how many bytes are in the buffer |
| `buffer_position` | the next byte to use |

**`bot_start`** creates the child process.
1. Creates two pipes. In each, index 0 is the read end and 1 is the write end.
2. Calls `fork`. From here two processes run the same code. `fork` returns 0 in
   the child and the child's process ID in the parent.
3. The child calls `run_child` and never comes back.
4. The parent closes the two ends that belong to the child and stores the
   other two in the `Bot`.

**`run_child`** runs in the child, between `fork` and `exec`.
1. `dup2` makes the pipes its standard input and output.
2. `SIGPIPE` goes back to its default behaviour.
3. `setrlimit` caps the memory.
4. `execv` replaces the program with the bot. It returns only if it failed.

**`child_fail`** prints an error with `write` and ends the child with `_exit`.
It does not use `printf` or `exit`, which are unsafe here (see the questions).

**`close_fd`** closes a descriptor and reports an error.

**`bot_setup`** does the UCI startup: `uci`, the options, then `isready`.

**`bot_send`** writes a command. `write` may accept only part of the data, so
it loops until everything is sent. If a signal interrupts the call (`EINTR`),
it tries again.

**`bot_send_position`** sends the moves played so far. The word `moves` is left
out when there are none.

**`bot_read_line`** returns one line. It takes one letter at a time from the
buffer and calls `read` only when the buffer is empty. It stops at a newline.
This handles half lines and several lines in one `read`. If `read` returns 0,
the bot has exited.

**`bot_wait_for`** reads and drops lines until one begins with the given text.

**`bot_stop`** sends `quit`, closes both pipes, then waits for the child with
`waitpid`. It waits even if `quit` could not be sent, because a dead child must
still be reaped.

### `src/referee.h` and `src/referee.c`: the rules

The referee is a `Bot` too. It is `static`, so only this file can use it. Its
skill is set to 20, but that has no effect, because it never picks a move.

**`referee_start`** and **`referee_stop`** start and stop it.

**`is_square`** checks for a column from `a` to `h` and a row from 1 to 8.

**`read_move`** decides whether a line is a move such as `e2e4: 1` and copies
the part before the colon. A promotion such as `e7e8q` has five letters.
Returns true or false.

**`read_legal_moves`** reads lines until `Nodes searched: N` and stores every
move. It then checks that N equals the number of moves stored. If not, the
output format is not what we expect, and continuing would be unsafe.

**`read_check`** sends `d` and reads the `Checkers:` line. If a square follows,
the king is in check.

**`referee_look`** sends the position and uses the two functions above. It asks
about check only when there are no legal moves.

**`referee_is_legal`** searches the list for a move. Returns true or false.

### `src/game.h` and `src/game.c`: one game

`Player` describes a player. `GameResult` holds the winner (`WHITE`, `BLACK` or
`DRAW`), the reason and the number of half-moves. A half-move is one move by
one side.

**`other_side`** returns the opponent.

**`ask_move`** asks a bot for a move. Returns -1 if the bot has died.

**`play_moves`** is the main loop described in "One move, step by step". It
returns -1 only if the referee failed, because then no result can be trusted.
The `moves` array is big enough for 200 moves of up to 7 letters and a space.

**`game_play`** starts both bots, sets them up, plays, and always stops both.
A bot that fails during setup loses.

### `src/main.c`: the program

**`print_usage`** prints the help text.

**`read_number`** converts an option to a number and rejects bad input.

**`find_program`** looks for a program in the folders listed in `PATH`. It
copies `PATH` first, because `strtok_r` changes the text it splits.

**`print_result`** prints the winner and the reason.

**`check_no_children`** proves nothing was left behind. `waitpid(-1, ...)` asks
about any child. The error `ECHILD` means there are none.

**`main`** reads the options, finds Stockfish, ignores `SIGPIPE`, starts the
referee, plays the game, prints the result and stops the referee.

### `Makefile`

`make` builds the arena. `make asan` builds a version that finds memory errors
and `make tsan` one that finds data races. `make clean` deletes all three.

## System calls used

| Call | Why |
|---|---|
| `pipe2` with `O_CLOEXEC` | two pipes per bot, one in each direction |
| `fork`, `execv` | create the process, then replace it with the bot |
| `dup2` | make the pipes the bot's input and output |
| `setrlimit` with `RLIMIT_AS` | cap the bot's address space |
| `read`, `write`, `close` | talk to the bot |
| `waitpid` | reap the bot so that it does not stay a zombie |
| `signal` | ignore `SIGPIPE` in the arena, restore it in the child |

## Design decisions

- **Two pipes per bot:** a pipe carries data in one direction only.
- **The path is found before `fork`:** `execvp` searches `PATH` itself but is
  not async-signal-safe, so the arena does the search first and uses `execv`.
- **`setrlimit` after `fork`:** it is not on the official POSIX list of
  async-signal-safe functions. On Linux it is a thin system call wrapper, so it
  works in practice.
- **1 GB memory cap:** Stockfish 16 crashed with a 64 MB cap, gave no move with
  128 MB, and played normally with 200 MB. The default leaves room for other
  versions.

**Current limitation:** a bot that never answers would hang the arena. Move
time limits are the next step.

## Interview questions

**Why use Stockfish as the referee instead of writing the rules?**
The project is about operating systems. Castling, en passant, promotion and
pins are easy to get wrong, and Stockfish already handles them.

**How do you tell checkmate from stalemate?**
In both, the side to move has no legal moves. If its king is in check it is
checkmate, otherwise stalemate.

**Why not send both referee commands at once?**
The replies came back in a different order than the commands. Waiting for one
reply before sending the next command removes the problem.

**Why does the parent close the pipe ends it does not use?**
`read` reports end-of-file only when every copy of the write end is closed. If
the parent kept its copy, it would wait forever after a bot died.

**What does close-on-exec prevent?**
A child gets copies of all open descriptors, including other bots' pipes. A
leaked write end would hide end-of-file from the arena. `O_CLOEXEC` closes them
at `exec`. Copies made by `dup2` do not have the flag, so the bot's input and
output stay open. Checked in `/proc/<pid>/fd`: each bot has only 0, 1 and 2.

**What is a zombie, and how do you avoid one?**
A process that has exited but whose parent has not collected its exit status.
It still uses a slot in the process table. Every bot is reaped with `waitpid`.

**Why only async-signal-safe functions between `fork` and `exec`?**
Only the thread that called `fork` exists in the child. If another thread held
a lock at that moment, such as the one inside `malloc`, nobody releases it in
the child, and using it would hang. This starts to matter once worker threads
call `fork`.

**Why ignore `SIGPIPE`, and why restore it in the child?**
Writing to a pipe with no reader sends `SIGPIPE`, which kills the process by
default. The arena ignores it, so `write` fails with `EPIPE` and the bot simply
loses. Ignored signals stay ignored after `exec`, so the child restores it.

**Why not call `read` once per line?**
A pipe is a stream of bytes and knows nothing about lines. One `read` can
return half a line or several lines.

## Practice

Explain in your own words:

1. What happens to one move between `go movetime` and "legal"?
2. What would go wrong without `close_fd(output_pipe[1])` in the parent?
3. Why does `bot_send` need a loop around `write`?

Change to make yourself: print how long the game took, using
`clock_gettime(CLOCK_MONOTONIC)` in `main.c`.
