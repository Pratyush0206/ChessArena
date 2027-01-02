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

## Topics in detail

1. [Processes, fork and exec](#processes-fork-and-exec)
2. [Zombies and orphans](#zombies-and-orphans)
3. [File descriptors and pipes](#file-descriptors-and-pipes)
4. [Signals](#signals)
5. [Virtual memory and limits](#virtual-memory-and-limits)
6. [Threads](#threads)
7. [Race conditions and mutexes](#race-conditions-and-mutexes)
8. [Condition variables](#condition-variables)
9. [Producer-consumer and thread pools](#producer-consumer-and-thread-pools)

### Processes, fork and exec

**What it is.** A program is a file on disk. A process is a program that is
running. Each process has its own memory, its own open files and a process ID.

**Why it is needed.** Processes are isolated. If a bot crashes or uses too much
memory, the arena is not harmed. Threads cannot give this protection.

**How it works.** Linux creates a process in two steps:

```
arena --fork--> arena            continues, fork returned the child's ID
          \---> copy of arena    fork returned 0
                     |
                   execv
                     |
                 stockfish       same process ID, new program
```

`fork` copies the calling process. Copying all memory would be slow, so both
processes share the same pages until one of them writes. Only then is that page
copied. This is called copy-on-write. `exec` throws away the copy and loads a
new program, but keeps the process ID and the open file descriptors.

The gap between the two calls is useful: the child can change its own input,
output, limits and signals before the new program starts.

A process is running, ready (waiting for a CPU), sleeping (waiting for an
event), stopped, or a zombie.

**In this project.** `bot_start` and `run_child` in `src/bot.c`.

**Common mistakes**
- Forgetting that code after `fork` runs in both processes.
- Forgetting that `exec` returns when it fails. The child would then continue as
  a second arena. `child_fail` prevents this.

**Questions**
- *What does `fork` return?* 0 in the child, the child's ID in the parent, -1 on
  failure.
- *What survives `exec`?* The process ID, open descriptors without
  close-on-exec, ignored signals and the signal mask. Memory and signal handlers
  do not.

### Zombies and orphans

**What they are.** A zombie has exited, but its parent has not read its exit
status. An orphan is still running, but its parent has exited.

**Why zombies exist.** The parent may want to know how the child ended, so the
kernel keeps a small record until the parent calls `waitpid`.

**Why they matter.** A zombie uses no memory or CPU, but it keeps a process ID.
Too many of them and no new process can start.

| | Zombie | Orphan |
|---|---|---|
| Running? | no | yes |
| Parent | alive, did not wait | gone |
| Solved by | `waitpid` in the parent | adopted by process 1, which waits for it |

**In this project.** `bot_stop` always reaps. `check_no_children` proves it. If
the arena itself is killed, the bots become orphans. Their input then reaches
end-of-file, and they exit.

**Questions**
- *Can you kill a zombie?* No, it is already dead. Its parent must wait for it,
  or the parent must exit.
- *What does `WNOHANG` do?* `waitpid` returns at once if the child still runs.

### File descriptors and pipes

**What they are.** A file descriptor is a small number that stands for an open
file, pipe or socket. 0 is input, 1 is output and 2 is errors. A pipe is a small
buffer in the kernel with a read end and a write end.

**Why they are needed.** Processes do not share memory, so they need the kernel
to pass data between them. This is called inter-process communication (IPC).

**How it works**

```
arena  write_fd --> [ pipe ] --> 0 (input)   bot
arena  read_fd  <-- [ pipe ] <-- 1 (output)  bot
```

- Reading an empty pipe sleeps until data comes.
- Writing to a full pipe sleeps until there is room (64 KB on Linux by default).
- Reading returns 0 when the pipe is empty and every write end is closed.
- Writing when every read end is closed fails with `EPIPE` and sends `SIGPIPE`.

`dup2(a, b)` makes `b` refer to the same open file as `a`.

**Compared with other IPC**

| Method | Good for | Weak point |
|---|---|---|
| Pipe | a stream between parent and child | one direction, related processes |
| Named pipe (FIFO) | unrelated processes | one direction |
| Shared memory | fast access to the same data | needs locks |
| Message queue | separate messages | size limits |
| Socket | other computers | more work to set up |

**In this project.** Pipes fit because the bots already read input and write
output, and need no changes.

**Common mistakes**
- Leaving unused ends open, so end-of-file never arrives.
- Thinking that one `write` matches one `read`. A pipe has no message limits.
- Two processes that each wait for the other to read first: both hang.

**Questions**
- *How does a shell run `a | b`?* One pipe, two forks, and `dup2` in each child.

### Signals

**What they are.** A signal is a short notice from the kernel to a process, such
as "the user pressed Ctrl+C". It carries little more than a number.

| Signal | Cause | Default |
|---|---|---|
| `SIGINT` | Ctrl+C | ends the process |
| `SIGTERM` | polite request to stop | ends the process |
| `SIGKILL` | forced stop | ends it, cannot be caught |
| `SIGPIPE` | write to a closed pipe | ends the process |
| `SIGSEGV` | bad memory access | ends the process |

**How they work.** A process can use the default action, ignore the signal, or
run a handler. It can also block a signal, which then waits (is *pending*) until
it is unblocked. Ignored signals are lost. Blocked ones are only delayed.

**The problem with handlers.** A handler can interrupt the program anywhere,
even inside `malloc`. Calling `malloc` or `printf` in the handler may then hang.
Only async-signal-safe functions are allowed.

**In this project.** `SIGINT` and `SIGTERM` are blocked in every thread. One
thread collects them with `sigwait` in `src/stop.c`, where any function is safe.

**Common mistakes**
- Blocking signals after creating threads. The new mask must be set first, so
  that threads inherit it.
- Forgetting that a child inherits the mask.
- Treating `EINTR` as a real failure. It only means "interrupted, try again".

**Questions**
- *Which thread receives a signal sent to the process?* Any one that does not
  block it. That is why all threads block it here.

### Virtual memory and limits

**What it is.** Every process sees its own private range of addresses. The
kernel and the CPU translate them to real memory in pages, usually 4 KB.

**Why it is needed.** Two processes can use the same address for different data,
and neither can touch the other's memory. A process can also reserve more than
it uses, because real memory is given only when a page is first touched.

- *Virtual size:* all addresses reserved.
- *Resident size:* real memory in use now.

**In this project.** `setrlimit(RLIMIT_AS)` in `run_child` limits the virtual
size. Above the limit, `malloc` and `mmap` fail. Limits survive `exec` and apply
to each process separately.

**Common mistakes**
- Thinking `RLIMIT_AS` limits real memory. It limits reserved addresses, so the
  cap must be well above real use.

**Questions**
- *Soft and hard limits?* The soft limit is enforced. A process may raise it up
  to the hard limit. Both are set here, so a bot cannot raise its own.

### Threads

**What they are.** A thread is one line of execution inside a process. All
threads of a process share its memory and open files. Each has its own stack and
registers.

| | Process | Thread |
|---|---|---|
| Memory | separate | shared |
| Cost to create | higher | lower |
| Communication | needs IPC | plain variables, with locks |
| A crash | affects only itself | ends the whole process |

**Why they are needed.** A worker spends most of its time waiting for a bot.
With several workers, other games move on during that time.

**How they work.** `pthread_create` starts a function in a new thread.
`pthread_join` waits for it to end and frees what it used. In Linux, threads and
processes are both *tasks* to the scheduler. Threads are tasks that share memory.

**In this project.** Workers run `run_worker`. All share one `Tournament`, but
`game`, `result` and the bots are local variables, so each worker has its own on
its stack and needs no lock for them.

**Threads and processes together.** Bots are processes because they are separate
programs and may misbehave. Workers are threads because they trust each other
and share a queue.

**Common mistakes**
- Passing the address of a loop variable to several threads.
- Returning from a function while a thread still uses its local variables.
  `tournament_run` joins all workers before `tournament` disappears.

**Questions**
- *Concurrency or parallelism?* Concurrency is several tasks in progress.
  Parallelism is several running at the same instant, which needs several cores.

### Race conditions and mutexes

**What they are.** A race condition is a result that depends on timing. It
happens when threads share data, at least one changes it, and nothing controls
the order. The code that touches the shared data is the critical section. A
mutex lets only one thread in at a time.

**Example.** `taken = taken + 1` is three steps: read, add, write.

```
worker A reads taken = 3
worker B reads taken = 3
worker A writes 4
worker B writes 4        both play game 3, and one count is lost
```

With a mutex, B cannot read until A has written.

**How it works.** On Linux, locking a free mutex is one atomic CPU instruction
and does not enter the kernel. If the mutex is taken, the thread sleeps in the
kernel (a *futex*) until it is released.

**In this project**

| Mutex | Protects |
|---|---|
| `queue->mutex` | the list of games and its counters |
| `referee_mutex` | one full question and answer with the referee |

The second shows that a mutex can protect a conversation, not only a variable.

**Common mistakes**
- Leaving a function without unlocking. Every `return` in `queue_add` and
  `queue_take` unlocks first.
- Holding a lock during slow work that does not need it.
- Locking in one place but not in another that uses the same data.

**Questions**
- *Mutex or spinlock?* A mutex sleeps while it waits. A spinlock keeps the CPU
  busy, which is good only for very short waits.
- *How do you find races?* ThreadSanitizer (`make tsan`) records memory accesses
  and reports two that are not ordered by a lock.

### Condition variables

**What it is.** A way for a thread to sleep until another thread says that
something has changed.

**Why it is needed.** A mutex gives exclusive access but cannot wait for an
event. Without a condition variable, a worker would check the empty queue again
and again and waste the CPU. This is called busy waiting.

**How it works**

```
worker                              main thread
lock
queue empty: wait
  (unlocks and sleeps)
                                    lock, add game, signal, unlock
  (wakes and locks again)
queue not empty: take game
unlock
```

`signal` wakes one waiting thread, `broadcast` wakes all. Adding one game gives
work to one worker, so `queue_add` uses `signal`. Closing concerns everybody, so
`queue_close` uses `broadcast`.

A condition variable remembers nothing. If nobody is waiting, the signal is
lost. This is why the real state is kept in `added`, `taken` and `closed`, and
checked with the mutex held.

**Common mistakes**
- Using `if` instead of `while`.
- Changing the state without holding the mutex.
- Using `signal` where several threads must wake. The others sleep forever.

**Questions**
- *What is a lost wakeup?* The signal is sent after a thread has checked the
  condition but before it sleeps. Holding the mutex for both prevents it.

### Producer-consumer and thread pools

**What they are.** Producers put work in a queue and consumers take it out. A
thread pool is a fixed number of consumers that live for the whole run.

**Why they are needed.** The queue separates creating work from doing it. A
fixed pool avoids the cost of a new thread per task and limits how much runs at
once.

**In this project.** The main thread is the producer and the workers are the
consumers:

```
main --queue_add--> [ 1 | 2 | 3 | ... | 15 ] --queue_take--> worker 1
                                                        +--> worker 2
                                                        +--> worker 3
                                                        +--> worker 4
```

A classic queue has two conditions, "not empty" and "not full". Ours needs only
the first, because there is room for all the games.

**Sharing the work.** Each worker takes a new game when it is free. Giving every
worker a fixed list would be worse: one could get all the long games while the
others finish early and do nothing.

**Common mistakes**
- No way to end: consumers sleep forever on an empty queue. `queue_close` solves
  this.

**Questions**
- *How many threads should a pool have?* For work on the CPU, about one per core.
  For work that mostly waits, more can help. Here the bots use the CPU, so more
  workers than cores would only make them compete.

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
