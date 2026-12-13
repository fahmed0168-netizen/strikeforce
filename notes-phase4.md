# Phase 4 — multiplayer rebuild

Status: **in progress**. The architecture and the wire are rebuilt and measured; two
items from the spec's test list are still open, so this is not a finished phase and
no release is cut from it.

## What the old build did wrong

- A connected client drove the **host's own body**: the server applied whatever the
  last remote input said to `m_player`.
- The server returned early from its input handling, so receiving remote input could
  stop the rest of the network work for that frame.
- One snapshot described one player, so a second client could not exist.
- Snapshots teleported bodies on the client instead of interpolating them.
- Shooting, reloading and weapon switching never left the machine that did them.

## What is there now

**Wire (`Game/NetProtocol.h`)**

- `InputMessage` carries sequence, yaw, pitch, move axes, jump, crouch, sprint, firing,
  reload, weapon switch (slot / next / previous), grenade and use.
- `SnapshotMessage` carries every body in the world, each with its own `id`, `isPlayer`,
  `ammo`, health and alive flag, plus `yourId` and `ackSequence` for the client it was
  written for.
- `Bye` closes a connection cleanly.

**Session (`Game/NetSession.h/.cpp`, part 1)**

- A player table with per-connection id, body, team, sequence and idle timer.
- Input is refused unless it is finite, in range and strictly newer than the last one
  that player sent; a fifth connection is refused.
- Silent clients are dropped after 5 s.
- `SnapshotBuffer` keeps eight samples and interpolates by **player id**, so a join or
  leave cannot slide one player's pose onto another.

**Server (`GameApp`)**

- Every connection owns a `RemotePlayer`: its own controller, character rig, arsenal,
  health, alive flag and input state. Nothing a client sends can touch another body.
- The host's body is moved only by the host's own input.
- Fire rate, magazine count, reloads and weapon switches for a remote player are
  decided on the server by that player's own `Arsenal`.
- Shots from the host and from a remote player resolve through the same `HitTarget`
  list and the same resolver the bots use, so a networked player deals and takes the
  damage a bot at the same range would.
- Snapshots go out at 20 Hz, one per client, each naming that client.
- A client that says goodbye loses its slot and its body; a silent one is dropped
  after the timeout and loses its body the same way.
- A connected attacker can pick up a dropped bomb, carry it to a site and plant it;
  a connected defender can defuse it. The client's use key drives the round's own
  plant/defuse state machine, and the plant goes down where that player stands. A
  carrier who dies drops the bomb where they fell.
- A connected player throws smoke and flash grenades from their own hand along their
  own view, with the server counting what they carry.

**Client**

- Sends its own input every frame and never advances its own simulation.
- Keeps a snapshot history, reconciles its own position against the server when it
  drifts more than 1.5 m, and takes its magazine count from the server.
- Draws other players interpolated at 100 ms behind the newest snapshot, found by id.

## Measured (v2.2.0 baseline → this work)

| check | before | now |
| --- | --- | --- |
| `sf_tests` | 1925 checks | 1966 checks, 0 failures |
| duel RECRUIT / REGULAR / VETERAN / ELITE | 122/9/7.4%, 102/16/15.7%, 108/30/27.8%, 148/80/54.1% | unchanged |
| `--combat-check`, `--pickup-flow`, `--grenade-flow`, `--bomb-site-check`, `--bomb-flow` | 0 failures | 0 failures |
| `--simulate-match 60` | round ends on a defuse | same |
| `--net-check` (new) | did not exist | 36 checks, 0 failures |

`--net-check` detail: two real client sockets against a real server on loopback,
driven through the same loop the match runs.

- both clients welcomed with different ids, two bodies built, two players in the table
- simultaneous movement: A 5.21 m along its own facing, B 3.17 m along its own right,
  the host's body 0.0000 m
- a NaN packet, a stale packet and an out-of-range packet each refused, body 0.000 m
- A's fire took B from 100 to 1 health on the server, and both clients' snapshots
  agree with the server
- the host's shot took A from 100 to 75
- B's death reached both clients
- with a client silent, snapshots kept coming (7 in 0.33 s) and the round clock kept
  running (113.3 s → 112.9 s)
- a late packet did not undo the newer one
- a goodbye removed that player's body from the other client's snapshot
- 5.8 s of silence dropped the remaining client
- a client's smoke grenade left its own hand (0 in the air → 1)
- a reconnecting client picked the bomb up, planted it 0.18 m from site A after
  3.5 s, and then, switched to the defending side, defused it after 5.0 s; the round
  ended on a bomb defuse

## Two defects this check found and fixed

1. Remote bodies were teleported back to their resolved position every frame, which
   zeroed the controller's velocity: a connected client could not actually walk
   (0.03 m in 0.75 s). The controller now resolves its own collisions.
2. Both connected clients were put on the defending team, so their shots were blocked
   as friendly fire. The check now puts them on opposite teams.

## Still open before this phase is done

- **Interpolation looked at on screen.** The buffer and the id lookup are covered by
  tests, but no frame has been captured of one client watching another walk. The
  client does render while connected (9 frames, 26 draws, net_received=52), so the
  frame is one command away.
- **Two-process run, partly done.** `./STRIKEFORCE --server 27557` and
  `./STRIKEFORCE --connect 127.0.0.1:27557` now find each other across two real
  processes: the server logs the join and the clean leave, the client logs "joined the
  server as player 1" and received 52 snapshots, and its body follows the server's
  position rather than its own. Neither side processes the socket while the main menu
  is up, so a networked match now starts in play; that is why this works. What has not
  been done is a scripted two-process check that asserts on those numbers, and looking
  at a captured frame from the client.

Do not describe multiplayer as complete until those four are done and measured.
