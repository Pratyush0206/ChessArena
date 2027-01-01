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
