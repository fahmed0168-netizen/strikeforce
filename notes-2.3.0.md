STRIKEFORCE v2.3.0

MULTIPLAYER REBUILT: EACH PLAYER HAS THEIR OWN BODY NOW

Phase 4 of the spec. The old networking was not something to patch. A client
could move the host's body, the server could stop simulating because a packet
arrived, only one client could exist, and nothing timed out. All of that is
gone.

WHAT WAS WRONG

- A connected client's input was written straight into the host's own player.
- Receiving that input returned early out of the network update.
- One remote slot, so a second client overwrote the first.
- Sequence numbers were carried on the wire and never checked.
- Snapshots teleported remote bodies instead of interpolating them.
- Shooting, reloading and weapon switching never left the machine that did them.
- Hosting and joining could never work at all: the main menu froze the loop
  before the socket was read, so `--server` and `--connect` were dead ends.

WHAT IT DOES NOW

- Every connection owns its own player: its own id, body, controller, weapon,
  health and input. Nothing a client sends can move another body, and the host's
  body is moved only by the host.
- The server decides everything that matters: hit registration, damage, death,
  ammunition, fire rate, reloads, weapon switches, grenades, the bomb, the round.
- A player's input is refused unless it is finite, in range, strictly newer than
  the last one they sent and from a player the server knows. A silent client is
  dropped after five seconds and its body leaves the world.
- Snapshots carry every body with its own id, health, alive flag and magazine,
  sent once per client with that client's id and the last input the server
  applied. A client that drifts more than 1.5 m from the server's position is
  put back.
- Other players are drawn 100 ms behind the newest snapshot, interpolated between
  the two samples that bracket that time and found by player id, so a join or a
  leave cannot slide one player's pose onto another.
- A connected attacker can pick up a dropped bomb, carry it to a site and plant
  it, and a connected defender can defuse it. Smoke and flash leave the throwing
  player's own hand along their own view.

HOW IT IS CHECKED

`--net-check` runs two real client sockets against a real server on loopback,
through the same loop the match runs. 36 checks, 0 failures:

- both clients welcomed with different ids, two bodies built
- A walked 5.21 m along its own facing while B walked 3.17 m along its own right,
  at the same time, and the host's body moved 0.0000 m
- a NaN packet, a stale packet and an out-of-range packet each moved nothing
- A's fire took B from 100 to 1 health on the server and in both clients'
  snapshots; the host's shot took A from 100 to 75
- B's death reached both clients
- with a client silent, snapshots kept coming and the round clock kept running
- a late packet did not undo a newer one
- a goodbye removed that player's body; 5.8 s of silence dropped the other
- a reconnecting client picked the bomb up, planted it 0.18 m from site A after
  3.5 s, then defused it as a defender after 5.0 s and ended the round

`Scripts/net_two_process_check.sh` runs two real executables: one hosts, one
joins, and the joining client saves frames of the other player. 7 checks, 0
failures. The watched body travelled 3.15 m across a camera that did not move,
and was drawn up to 0.66 m behind the newest snapshot, which is the
interpolation delay working rather than a body teleporting.

Everything from the previous build is unchanged: the duel table, the bomb-site
plants, the combat, pickup, grenade and bomb-flow checks all report the same
numbers as v2.2.0.

STILL NOT DONE IN THIS PHASE

- One process with two sockets is the scripted check; two processes are checked
  by that script rather than from inside the game.
- No password, lobby or NAT traversal: this is still a LAN game between two
  machines that can reach each other.
- The client does not predict its own movement; it follows the server and is
  put back when it drifts.

CLIENT-SIDE PREDICTION AND SERVER RECONCILIATION

The client used to follow the server and nothing else, so every input waited a
round trip and the view was put back whenever it drifted 1.5 m. It now moves its
own body by its own input immediately, remembers what it sent, and on each
snapshot drops everything the server has acknowledged, starts from the server's
position and replays what it has not. The view stays the client's own: the
server's yaw and pitch are only what the client sent it.

Measured across two real processes (`--net-predict 4`, walking forward):
predicted_move 9.45 m moved on the client's own authority, replay_error 0.350 m
between the prediction and the replayed result, snaps 0 (the server never had to
put the body back), server_gap 0.03 m between the client's body and the newest
snapshot. The first snapshot moves the body to the server's spawn, which is a
placement rather than a drift and is reported on its own: first_placement 43.60 m.
