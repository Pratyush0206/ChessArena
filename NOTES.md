# Project guide

The code has no comments. This file explains the project, every function, the
reasons behind the design, and likely interview questions.

1. [The project in simple words](#the-project-in-simple-words)
2. [One move, step by step](#one-move-step-by-step)
3. [How Stockfish behaves](#how-stockfish-behaves)
4. [Code walkthrough](#code-walkthrough)
5. [System calls used](#system-calls-used)
6. [Design decisions](#design-decisions)
7. [Topics in detail](#topics-in-detail)
8. [Interview questions](#interview-questions)
9. [Practice](#practice)

## The project in simple words

The arena runs chess games between programs. It knows nothing about chess. It
starts the programs, carries messages between them, and enforces the rules by
asking a referee.

Six players meet once each, which makes 15 games. Worker threads take games
from a queue, so several games run at the same time. This is what one game
looks like:

```
                 arena (our program)
               /         |          \
           pipes       pipes        pipes
             /           |            \
       White bot      Black bot     Referee
      (Stockfish)    (Stockfish)   (Stockfish)
```

The referee is shared by all games. With 4 workers there are up to 9 child
processes: 8 players and the referee.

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
| `deadline_ms` | when the current reply must be complete |
| `timed_out` | true if the bot missed its deadline |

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
3. `setpgid` puts the bot in its own process group, so Ctrl+C in the terminal
   reaches only the arena.
4. `sigprocmask` unblocks all signals, because the child inherits the arena's
   blocked ones.
5. `setrlimit` caps the memory.
6. `execv` replaces the program with the bot. It returns only if it failed.

**`child_fail`** prints an error with `write` and ends the child with `_exit`.
It does not use `printf` or `exit`, which are unsafe here (see the questions).

**`close_fd`** closes a descriptor and reports an error.

**`current_time_ms`** reads the monotonic clock in milliseconds. This clock never
jumps when somebody changes the date.

**`bot_set_deadline`** sets the time by which the next reply must be complete.

**`bot_setup`** does the UCI startup: `uci`, the options, then `isready`.

**`bot_send`** writes a command. `write` may accept only part of the data, so
it loops until everything is sent. If a signal interrupts the call (`EINTR`),
it tries again.

**`bot_send_position`** sends the moves played so far. The word `moves` is left
out when there are none.

**`wait_for_data`** sleeps in `poll` until the bot has sent something, the time
is up, or the arena is stopping. The remaining time is worked out again on each
pass, so a bot that keeps sending useless lines still runs out of time.

**`fill_buffer`** waits for data and reads it into the buffer.

**`bot_read_line`** returns one line. It takes one letter at a time from the
buffer and calls `fill_buffer` only when the buffer is empty. It stops at a newline.
This handles half lines and several lines in one `read`. If `read` returns 0,
the bot has exited.

**`bot_wait_for`** reads and drops lines until one begins with the given text.

**`wait_for_exit`** gives the bot one second to exit. It calls `waitpid` with
`WNOHANG`, which returns at once, and sleeps 5 ms between tries.

**`kill_bot`** sends `SIGKILL`, which a process cannot catch or ignore, then
reaps the child.

**`bot_stop`** ends a bot. If it missed a deadline, it is killed straight away.
Otherwise it gets `quit` and one second to exit, and is killed if it does not.
It is always reaped.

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

**`look_at_position`** sends the position and uses the two functions above. It
asks about check only when there are no legal moves.

**`referee_look`** locks the referee, calls `look_at_position`, and unlocks it.
All workers share one referee process. Without the lock, two workers could mix
their commands and read each other's answers.

**`referee_is_legal`** searches the list for a move. Returns true or false.

### `src/game.h` and `src/game.c`: one game

`Player` describes a player. `GameResult` holds the winner (`WHITE`, `BLACK` or
`DRAW`), the reason and the number of half-moves. A half-move is one move by
one side.

**`other_side`** returns the opponent.

**`failure_reason`** returns "timeout" or "crash".

**`ask_move`** asks a bot for a move. The limit is the thinking time plus 500 ms
of grace for starting up and passing messages. Returns -1 if the bot has died.

**`play_moves`** is the main loop described in "One move, step by step". It
returns -1 if the referee failed, because then no result can be trusted, or if
the arena is stopping.
The `moves` array is big enough for 200 moves of up to 7 letters and a space.

**`game_play`** starts both bots, sets them up, plays, and always stops both.
A bot that fails during setup loses.

### `src/stop.h` and `src/stop.c`: clean shutdown

**`stop_start`** creates a pipe, blocks `SIGINT` and `SIGTERM`, and starts the
signal thread. Threads inherit blocked signals, so the signals stay blocked in
every thread created later.

**`stop_now`** sets the stop flag and writes one byte to the pipe. Any thread
may call it.

**`wait_for_signal`** is the signal thread. `sigwait` sleeps until one of the
blocked signals arrives. The thread then calls `stop_now`.

**`stop_requested`** tells whether the arena should stop. The flag is atomic,
because one thread writes it while others read it.

**`stop_fd`** returns the read end of the pipe. `wait_for_data` watches it
together with the bot's pipe. Nobody reads the byte, so the pipe stays readable
and wakes every thread, not just one.

**`stop_finish`** ends the signal thread when no signal came, and closes the
pipe.

### `src/sync.h` and `src/sync.c`: checked thread calls

pthread functions return an error number. These helpers check it, so the rest
of the code stays short. An error here means a bug in our program, so `check`
prints it and aborts.

**`check`** prints the error and aborts if there is one.

**`sync_lock`** and **`sync_unlock`** lock and unlock a mutex.

**`sync_wait`** sleeps on a condition variable.

**`sync_wake_one`** and **`sync_wake_all`** wake one or all sleeping threads.

### `src/queue.h` and `src/queue.c`: the game queue

`added` counts games put in and `taken` counts games taken out. If they are
equal, the queue is empty.

**`queue_init`** and **`queue_destroy`** set it up and clean it up.

**`queue_add`** adds a game and wakes one sleeping worker.

**`queue_take`** returns the next game. It sleeps while the queue is empty but
still open. It returns false once the queue is empty and closed.

**`queue_close`** says that no more games will come and wakes every worker.

### `src/tournament.h` and `src/tournament.c`: all 15 games

`schedule` lists the games in rounds of three that share no players. A simple
nested loop would give 0-1, 0-2, 0-3 and so on, where every game needs player 0.

**`print_result`** prints one result with a single `printf` call, so that lines
from different threads do not mix.

**`run_worker`** is the code of each worker thread. It takes games and plays
them until the queue is finished. If a game cannot be refereed, it marks the
tournament as failed and stops everybody.

**`add_games`** puts the schedule into the queue.

**`start_workers`** creates the threads and returns how many it started.

**`join_workers`** waits for them to end.

**`tournament_run`** starts the workers, adds the games, closes the queue, and
waits. The workers start first, so they really do sleep on the empty queue.

### `bots/slow_bot.c` and `bots/cheater_bot.c`

Both complete the UCI startup. The slow bot then ignores `go`. The cheater
always answers `bestmove a1a1`. Both call `fflush` after each line, because
output to a pipe is otherwise held back until the buffer is full.

### `src/main.c`: the program

**`print_usage`** prints the help text.

**`read_number`** converts an option to a number and rejects bad input.

**`find_program`** looks for a program in the folders listed in `PATH`. It
copies `PATH` first, because `strtok_r` changes the text it splits.

**`set_player`** and **`create_players`** fill the table of six players.

**`check_players`** makes sure every bot program exists before starting.

**`check_no_children`** proves nothing was left behind. `waitpid(-1, ...)` asks
about any child. The error `ECHILD` means there are none.

**`main`** reads the options, finds Stockfish, ignores `SIGPIPE`, starts the
signal thread and the referee, runs the tournament, and shuts everything down.

### `Makefile`

`make` builds the arena and both small bots. `make asan` builds a version that finds memory errors
and `make tsan` one that finds data races. `make clean` deletes everything
that was built.

## System calls used

| Call | Why |
|---|---|
| `pipe2` with `O_CLOEXEC` | two pipes per bot, one in each direction |
| `fork`, `execv` | create the process, then replace it with the bot |
| `dup2` | make the pipes the bot's input and output |
| `setrlimit` with `RLIMIT_AS` | cap the bot's address space |
| `read`, `write`, `close` | talk to the bot |
| `waitpid` | reap the bot so that it does not stay a zombie |
| `pthread_create`, `pthread_join` | start workers and wait for them |
| `pthread_mutex_*` | protect the queue and the referee |
| `pthread_cond_*` | let workers sleep until a game is queued |
| `poll` | wait for a bot with a time limit |
| `clock_gettime` | measure the deadline |
| `kill` with `SIGKILL` | end a stuck bot |
| `setpgid` | keep Ctrl+C away from the bots |
| `pthread_sigmask`, `sigwait`, `sigprocmask` | handle signals in one thread |
| `nanosleep` | pause between checks for an exited bot |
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
- **`poll` and not `alarm`:** an alarm belongs to the whole process. Several
  games will run at once, and each needs its own timer.
- **One signal thread:** almost nothing is safe inside a signal handler. After
  `sigwait`, the code runs in a normal thread and may call anything.

- **One shared referee:** checking a move takes very little time, so one process
  is enough. One per worker would use more memory for little gain.
- **The queue is locked only to copy a game:** the game itself is played without
  the lock. Otherwise only one game could run at a time.

**Current limitation:** a player can be in two games at once. Player locks are
the next step.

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

**How is the time limit measured?**
One deadline covers the whole reply. Before each `poll`, the remaining time is
worked out from the monotonic clock. A limit per line would let a bot stay
alive forever by sending lines.

**Why `SIGKILL` and not `SIGTERM`?**
A bot can ignore `SIGTERM`. It cannot ignore `SIGKILL`.

**Why does Ctrl+C not kill the bots directly?**
The terminal sends `SIGINT` to the whole foreground process group. The bots
would die first and the arena could record it as a crash. `setpgid` gives each
bot its own group, so only the arena gets the signal.

**How does a sleeping thread notice Ctrl+C?**
It sleeps in `poll` on two descriptors: the bot's pipe and the stop pipe. The
signal thread writes to the stop pipe, which wakes it. Checking only the flag
would not work, because a sleeping thread cannot check anything.

**Why does the child reset its signal mask?**
Blocked signals are inherited through `fork` and stay blocked after `exec`.
Without the reset, `SIGTERM` would have no effect on the bots.

**Why is the condition checked in a `while` loop and not an `if`?**
A thread can wake up without a signal (a spurious wakeup), and another worker
may take the game first. After waking, the condition must be checked again.

**Why does `pthread_cond_wait` need the mutex?**
It unlocks the mutex and goes to sleep as one step. If these were two steps, a
game could be added in between, and the worker would sleep through the signal.

**Why close the queue instead of only checking that it is empty?**
Empty can mean "nothing yet" or "nothing ever again". Closing tells them apart.

**Does the referee mutex slow the games down?**
A little, because only one move is checked at a time. Bots think in parallel
and that takes most of the time.

**How did you test the queue?**
8 threads took 32 games in each of 100 rounds, under ThreadSanitizer. Every
game was taken exactly once.

## Practice

Explain in your own words:

1. What happens to one move between `go movetime` and "legal"?
2. What would go wrong without `close_fd(output_pipe[1])` in the parent?
3. Why does `bot_send` need a loop around `write`?
4. Why does one byte in the stop pipe wake every thread?
5. What happens if a bot ignores `quit`?
6. Why does the worker not hold the queue lock while it plays?
7. What would happen if `queue_close` woke only one worker?

Change to make yourself: print how long each game took, using
`clock_gettime(CLOCK_MONOTONIC)` in `run_worker`.
