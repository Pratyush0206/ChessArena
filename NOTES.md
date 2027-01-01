# Interview guide

One section is added per phase: what was built, which system calls were used,
why it was done that way, and likely interview questions with answers.

## Setup: how Stockfish behaves

Checked by hand on Stockfish 16 (Ubuntu 24.04) before writing any parser.

| Position | `go perft 1` | `Checkers:` line from `d` | Meaning |
|---|---|---|---|
| Start | 20 moves, one per line, like `e2e4: 1` | empty | game continues |
| Fool's mate | no moves, `Nodes searched: 0` | `h4` | checkmate |
| Known stalemate | no moves, `Nodes searched: 0` | empty | stalemate |

**Finding:** when `go perft 1` and `d` were sent together, the board from `d`
was printed *before* the move list. Replies cannot be assumed to arrive in the
order the commands were sent. The referee must send `go perft 1`, read up to
the `Nodes searched:` line, and only then send `d`.

### Likely questions

**Why use Stockfish as the referee instead of writing the rules?**
The project is about operating systems. Castling, en passant, promotion and
pins are easy to get wrong, and Stockfish already handles them correctly.

**How do you tell checkmate from stalemate?**
In both, the side to move has no legal moves. If its king is in check it is
checkmate, otherwise stalemate. The `Checkers:` line lists the pieces giving
check, so an empty line means stalemate.

**Why not send both referee commands at once?**
The replies came back in a different order than the commands. Waiting for the
end of one reply before sending the next command removes that ambiguity.

## Phase 1: one full game

**What was built.** The arena starts three child processes: two players and a
referee. It passes moves between them through pipes, checks every move, and
reaps all three at the end.

| File | Job |
|---|---|
| `src/bot.c` | start, talk to, and stop one child process |
| `src/referee.c` | get the legal moves and detect the end of the game |
| `src/game.c` | the game loop |
| `src/main.c` | options, setup and the final result |

**System calls used**

| Call | Why |
|---|---|
| `pipe2(O_CLOEXEC)` | two pipes per bot, one in each direction |
| `fork`, `execv` | create the process, then replace it with the bot |
| `dup2` | make the pipes the bot's stdin and stdout |
| `setrlimit(RLIMIT_AS)` | cap the bot's address space |
| `read`, `write`, `close` | talk to the bot |
| `waitpid` | reap the bot so that it does not stay a zombie |
| `signal` | ignore `SIGPIPE` in the arena, restore it in the child |

**Why it was done this way**

- *Two pipes:* a pipe carries data one way only.
- *Buffered line reader:* a pipe is a stream of bytes and knows nothing about
  lines. One `read` can return half a line or several lines.
- *Path found before `fork`:* `execvp` searches `PATH` itself and is not
  async-signal-safe, so the arena finds the path first and uses `execv`.
- *`setrlimit` after `fork`:* it is not on the official POSIX list of
  async-signal-safe functions. On Linux it is a thin system call wrapper that
  takes no locks, so it works in practice.
- *1 GB cap:* Stockfish 16 crashed with a 64 MB cap, gave no move with 128 MB,
  and played normally with 200 MB. The default leaves room for other versions.

**Limitation:** a bot that stays silent forever would hang the arena. Phase 2
adds the time limit.

### Likely questions

**Why does the parent close the pipe ends it does not use?**
`read` reports end-of-file only when every copy of the write end is closed. If
the parent kept its copy, it would wait forever after a bot died.

**What does close-on-exec prevent?**
A forked child gets copies of all open descriptors, including other bots'
pipes. A leaked write end would hide end-of-file from the arena. `O_CLOEXEC`
closes them at `exec`. The copies made by `dup2` do not have the flag, so the
bot's stdin and stdout stay open. Checked in `/proc/<pid>/fd`: each bot has
only descriptors 0, 1 and 2.

**What is a zombie, and how do you avoid one?**
A process that has exited but whose parent has not collected its exit status.
It still uses a slot in the process table. Every bot that is started is reaped
with `waitpid`. At the end, `waitpid(-1, ...)` must fail with `ECHILD`, which
proves that no children are left.

**Why only async-signal-safe functions between `fork` and `exec`?**
Only the thread that called `fork` exists in the child. If another thread held
a lock at that moment, such as the one inside `malloc`, it is never released
in the child, and using it would deadlock. This starts to matter in Phase 3,
when worker threads call `fork`.

**Why ignore `SIGPIPE`, and why restore it in the child?**
Writing to a pipe with no reader sends `SIGPIPE`, which kills the process by
default. The arena ignores it, so `write` returns `EPIPE` and the bot simply
loses. Ignored signals stay ignored after `exec`, so the child restores the
default.

### Explain it back

1. Follow one move from `go movetime` to "legal" through the code.
2. What would happen without `close(out[1])` in the parent?
3. Why does `bot_send` need a loop around `write`?

**Change to try yourself:** also print the total time the game took, using
`clock_gettime(CLOCK_MONOTONIC)` in `main.c`.
