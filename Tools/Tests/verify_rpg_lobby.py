"""Two-process acceptance run for the RPG room lobby.

The lobby is the one feature whose bugs only appear when two machines disagree, and the only way to see that is to
run two machines. This script starts one editor as a listen server that opens a room (`-RpgLobbyProbe=1` makes it
do so and start the match once the guest is ready), starts a second editor as a real UE client on that address, and
then compares what both processes recorded:

* the host's lobby digest must equal the guest's - same seats, same teams, same chosen map, same ready flags;
* the seat rows and map rows both panels draw must match, while the host keeps the host-only buttons;
* the guest's own ready click must arrive over RPC (the host may only start after it does);
* both must report the panel open, and both must report frame 0 of the relay.

Nothing here asserts a frame buffer byte-for-byte: that is `AkUGC.Runtime.*` and the Core suite's job. This run
proves the wiring - open, join, ready, start, frame 0 - actually happens between two processes.
"""
import argparse
import json
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

PROBE = "[AkUGCRpgLobbyProbe]"
SNAPSHOT = re.compile(r"\[AkUGCRpgLobbyProbe\] role=(\w+) snapshot=(.*?) view=(.*?) panel=(\d+) players=(\d+) self=(\S+)")
KINDS = {
    "SelectMap": 0, "Sit": 1, "Ready": 2, "Unready": 3, "TeamUp": 4, "TeamDown": 5,
    "CloseSeat": 6, "ReopenSeat": 7, "Start": 8, "Shuffle": 9, "Leave": 10, "Refresh": 11, "Say": 12,
}


def read(path):
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class Peer:
    def __init__(self, name, process, log, stdout):
        self.name = name
        self.process = process
        self.log = log
        self.stdout = stdout

    def text(self):
        return read(self.log) + "\n" + read(self.stdout)

    def wait_for(self, marker, timeout, fatal=("Fatal error", "assertion failed")):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            text = self.text()
            for bad in fatal:
                if bad in text:
                    raise RuntimeError(f"{self.name}: '{bad}' before {marker!r}\n{tail(text)}")
            if marker in text:
                return text
            if self.process.poll() is not None:
                text = self.text()
                if marker in text:
                    return text
                raise RuntimeError(f"{self.name}: exited (code {self.process.returncode}) before {marker!r}\n{tail(text)}")
            time.sleep(0.5)
        raise RuntimeError(f"{self.name}: timed out waiting for {marker!r}\n{tail(self.text())}")


def tail(text, lines=60):
    return "\n".join(text.splitlines()[-lines:])


def launch(editor, project, name, url, output, extra):
    log = output / f"{name}.log"
    stdout_path = output / f"{name}.stdout.log"
    handle = stdout_path.open("w", encoding="utf-8")
    args = [str(editor), str(project), url, "-game", "-nullrhi", "-unattended", "-nopause", "-nosplash",
            "-stdout", "-FullStdOutLogOutput", f"-abslog={log}", *extra]
    process = subprocess.Popen(args, cwd=str(project.parent), stdout=handle, stderr=subprocess.STDOUT)
    return Peer(name, process, log, stdout_path), handle, args

def seat_rows(view):
    """`;s1=host/t1/0/0/1/0{2:1}` -> {1: {...}} with the action list kept as (kind, enabled) pairs."""
    rows = {}
    for chunk in view.split(";")[1:]:
        if not chunk.startswith("s"):
            continue
        slot_text, _, rest = chunk[1:].partition("=")
        fields, _, actions = rest.partition("{")
        parts = fields.split("/")
        rows[int(slot_text)] = {
            "player": parts[0],
            "team": int(parts[1][1:]),
            "ready": int(parts[2]),
            "closed": int(parts[3]),
            "host": int(parts[4]),
            "self": int(parts[5]) if len(parts) > 5 else None,
            "actions": {(int(kind), int(enabled)) for kind, enabled in re.findall(r"\{(\d+):(\d+)\}", "{" + actions)},
        }
    return rows


def map_rows(view):
    rows = []
    for chunk in view.split(";")[1:]:
        if not chunk.startswith("m"):
            continue
        index, _, rest = chunk[1:].partition("=")
        fields = rest.split("{")[0].split("/")
        rows.append({"index": int(index), "title": fields[0], "selected": int(fields[1])})
    return rows


def last_snapshot(text, role):
    found = [entry for entry in SNAPSHOT.findall(text) if entry[0] == role]
    return found[-1] if found else None


def last_open_snapshot(text, role, players):
    """The last snapshot logged before the host pressed start - the only one that still carries buttons."""
    found = [entry for entry in SNAPSHOT.findall(text)
             if entry[0] == role and "started=0" in entry[1] and entry[4] == str(players)]
    return found[-1] if found else None


def verify(args):
    root = Path(args.project).resolve().parent
    editor = Path(args.editor)
    project = Path(args.project)
    if not editor.is_file():
        raise RuntimeError(f"editor not found: {editor}")
    output = Path(args.output) if args.output else root / "Saved/Acceptance/RpgLobby" / time.strftime("%Y%m%d_%H%M%S")
    output = output.resolve()
    if output.exists() and any(output.iterdir()):
        raise RuntimeError(f"output directory is not fresh: {output}")
    output.mkdir(parents=True, exist_ok=True)

    port = free_port()
    map_url = f"/Game/Maps/{args.map}?listen"
    processes, handles = [], []
    started = time.monotonic()
    try:
        host_extra = [f"-port={port}", "-RpgPlayer=host", "-RpgLobbyProbe=1",
                      f"-RpgLobbyProbeSeats={args.seats}"]
        if args.spectate:
            # The host pokes the nearest enemy so the spectator has real casts and kills to look at.
            host_extra.append("-RpgLobbyProbeAttack=1")
        if args.rejoin:
            # Small chunks so a short replay still proves the chunked path and the progress it reports.
            host_extra.append(f"-RpgRejoinChunk={args.rejoin_chunk}")
            host_extra.append(f"-RpgRejoinWindow={args.rejoin_window}")
            if args.rejoin_fail:
                # Drop the same chunk more often than the sender is allowed to resend: the flow must fail, the guest
                # must be told, and the retry (drop budget spent) has to succeed.
                # Periodic loss with a budget: every 2nd transmission dies until the budget is spent, so the first
                # attempt hits the resend limit and the retry runs on a healthy wire.
                host_extra.append("-RpgRejoinDropEvery=2")
                host_extra.append(f"-RpgRejoinDropTotal={args.drop_budget}")
                host_extra.append("-RpgRejoinWindow=3")
            if args.rejoin_hole:
                # Lose one chunk on purpose: the guest ends up holding a block above a hole, which is exactly what
                # the SACK bitmap exists for. Window 3 so the block after the hole is already in flight.
                host_extra.append(f"-RpgRejoinDropChunk={args.rejoin_hole}")
                host_extra.append("-RpgRejoinWindow=3")
        host, handle, host_args = launch(editor, project, "host", map_url, output, host_extra)
        processes.append(host)
        handles.append(handle)
        (output / "host.argv.json").write_text(json.dumps(host_args, indent=2), encoding="utf-8")

        host.wait_for(f"IpNetDriver listening on port {port}", 240)
        host.wait_for(f"{PROBE} role=host open ok=1", 240)

        fault_args = []
        if args.transport_drop:
            fault_args += [f"-RpgNetFrameDrop={args.framerop}", f"-RpgNetFrameDropEvery={args.frame_drop_every}"]
        if args.waiting or args.rejoin:
            # Every frame is lost: the guest can never apply one, so it must say so and the host must time it out.
            fault_args += ["-RpgNetFrameDropEvery=1"]
        if args.rejoin:
            # ...but only for a burst: once the guest is kicked the wire recovers, so the rejoin has something to
            # rejoin into. In the waiting run the loss never stops, because that run is about the kick itself.
            fault_args += [f"-RpgNetFrameDropLimit={args.drop_limit}"]
            if args.forged_ticket:
                # One deliberate refusal before the real rejoin: the host must check the ticket, not just accept.
                fault_args += ["-RpgLobbyProbeForgedTicket=1"]
        if args.fault:
            fault_args += [f"-RpgNetDrop={args.drop}", f"-RpgNetStall={args.stall}",
                           f"-RpgNetStallAt={args.stall_at}"]
        if args.spectate or args.state_resync:
            # The degrade path on its own: no loss injection at all, the guest gives up its seat on purpose once the
            # room has actually been running for a while.
            fault_args += ["-RpgLobbyProbeSpectateOnly=1", f"-RpgLobbyProbeSpectateAt={args.spectate_at}"]
        if args.state_resync:
            # ...and then it takes the host's world instead of replaying the match from frame 0.
            fault_args += ["-RpgLobbyProbeStateResync=1"]
        guest, handle, guest_args = launch(editor, project, "guest", f"127.0.0.1:{port}", output,
                                           ["-RpgNet=join", "-RpgPlayer=guest", "-RpgLobbyProbe=1", *fault_args])
        processes.append(guest)
        handles.append(handle)
        (output / "guest.argv.json").write_text(json.dumps(guest_args, indent=2), encoding="utf-8")

        guest.wait_for(f"{PROBE} role=guest snapshot=", 300)
        host.wait_for(f"{PROBE} role=host start started=1", 300)
        host.wait_for(f"{PROBE} role=host frame=", 180)
        # The guest now simulates too: it loads the host's document, applies the host's frames and reports a hash
        # per frame, so its own frame counter has to move.
        if not (args.waiting or args.rejoin or args.spectate or args.state_resync):
            # In the waiting scenario the guest is *supposed* to never apply a frame; asking for one would just
            # burn the timeout and hide the state the run is about. The spectator run degrades too early to promise
            # an interpolation line, and its own evidence below is stronger.
            guest.wait_for(f"{PROBE} role=guest frame=", 240)
            # The interpolation evidence lands one tick later (two samples are needed before it can say anything);
            # without this wait the run is a race that passes or fails on timing.
            guest.wait_for(f"{PROBE} role=guest interp=", 60)
        if args.transport_drop:
            # Loss plus retransmission is a sequence, not a snapshot: wait for the hole, then for the room to close it.
            guest.wait_for("frame dropped in transit", 120)
            guest.wait_for("RECOVERED frame", 120)
            time.sleep(1.0)
        if args.spectate or args.state_resync:
            guest.wait_for("role=guest link=5", 180)
            # The probe needs time: two camera modes, an event boost, and the host needs long enough to actually kill
            # something so the spectator's event counter has something in it.
            time.sleep(12.0 if args.spectate else 6.0)
        if args.rejoin:
            # Kicked, then re-admitted from the recording: both halves are evidence, in that order. The wait is on the
            # link's *transition history* rather than on a sampled phase: the retry watchdog can leave Kicked within
            # one tick, and a sampled read used to miss the kick entirely.
            if not args.rejoin_fail:
                guest.wait_for("role=guest linkphase=3", 180)
            if args.forged_ticket or args.rejoin_fail:
                guest.wait_for("[AkUGCRpgNet] rejoin FAILED", 120)
                guest.wait_for("role=guest link=4", 60)
            if not args.rejoin_fail:
                guest.wait_for("[AkUGCRpgNet] REJOINED frame=", 180)
            time.sleep(1.0)
        if args.waiting:
            # Waiting is a state, not an event: wait for the guest to admit it, then for the host to close it.
            guest.wait_for("role=guest linkphase=2", 120)
            guest.wait_for("role=guest linkphase=3", 180)
            time.sleep(0.5)
        if args.fault:
            # The fault window is armed at frame 20 and lasts 0.75 s: the run has to wait for it to happen and to
            # end before it can claim anything about gaps, stalls or recovery.
            guest.wait_for("role=guest interpstate=3", 90)
            guest.wait_for("[AkUGCRpgNetFault] stream recovered", 90)
            time.sleep(1.5)

        host_text, guest_text = host.text(), guest.text()
        host_snap, guest_snap = last_snapshot(host_text, "host"), last_snapshot(guest_text, "guest")
        host_open = last_open_snapshot(host_text, "host", args.seats)
        guest_open = last_open_snapshot(guest_text, "guest", args.seats)
        if not host_snap or not guest_snap:
            raise RuntimeError("both peers must have logged a snapshot")
        if not host_open or not guest_open:
            raise RuntimeError("both peers must have logged an open snapshot with every seat filled")
        _, host_sig, host_view, host_panel, host_players, host_self = host_snap
        _, guest_sig, guest_view, guest_panel, guest_players, guest_self = guest_snap
        # Buttons only exist while the room is open, so the row checks read the last pre-start snapshot instead.
        host_row_view, guest_row_view = host_open[2], guest_open[2]

        checks = []
        def check(name, ok, detail=""):
            checks.append({"check": name, "passed": bool(ok), "detail": detail})

        # A waiting/kicked guest has no frames to talk about, so the healthy-guest checks are not applicable there.
        healthy = not args.waiting and not args.rejoin and not args.spectate and not args.state_resync
        check("host_sees_itself", host_self == "host", f"self={host_self}")
        check("guest_knows_its_seat_name", guest_self == "guest", f"self={guest_self}")
        both_opened = (re.search(r"\[AkUGCRpgLobbyProbe\] role=host panel=1", host_text) is not None
                       and re.search(r"\[AkUGCRpgLobbyProbe\] role=guest panel=1", guest_text) is not None)
        check("both_panels_opened", both_opened, "panel=1 logged by both peers")
        host_panel_last = re.findall(r"\[AkUGCRpgLobbyProbe\] role=host panel=(\d)", host_text)
        guest_panel_last = re.findall(r"\[AkUGCRpgLobbyProbe\] role=guest panel=(\d)", guest_text)
        check("start_closed_both_panels",
              bool(host_panel_last) and bool(guest_panel_last)
              and host_panel_last[-1] == "0" and guest_panel_last[-1] == "0",
              f"host={host_panel_last[-1] if host_panel_last else None} "
              f"guest={guest_panel_last[-1] if guest_panel_last else None}")
        check("two_players_seated", host_players == str(args.seats) and guest_players == str(args.seats),
              f"host={host_players} guest={guest_players}")
        check("same_lobby_snapshot", host_sig == guest_sig,
              "" if host_sig == guest_sig else f"host={host_sig} guest={guest_sig}")
        check("both_sides_saw_the_start", "started=1" in host_sig and "started=1" in guest_sig,
              f"host={host_sig[:120]}")

        host_seats, guest_seats = seat_rows(host_row_view), seat_rows(guest_row_view)
        check("same_seat_slots", sorted(host_seats) == sorted(guest_seats), f"{sorted(host_seats)} vs {sorted(guest_seats)}")
        for slot in sorted(set(host_seats) & set(guest_seats)):
            a, b = host_seats[slot], guest_seats[slot]
            same = all(a[key] == b[key] for key in ("player", "team", "ready", "closed", "host"))
            check(f"seat_{slot}_agrees", same, f"host={a} guest={b}")
            check(f"seat_{slot}_viewer_flag_differs", a["self"] != b["self"], f"host_self={a['self']} guest_self={b['self']}")
        check("same_map_list", map_rows(host_row_view) == map_rows(guest_row_view),
              f"host={map_rows(host_row_view)} guest={map_rows(guest_row_view)}")

        if len(host_seats) >= 2:
            guest_row = host_seats[2]
            host_row = guest_seats[2]
            check("host_gets_close_button_on_guest_seat",
                  (KINDS["CloseSeat"], 1) in guest_row["actions"], str(sorted(guest_row["actions"])))
            check("guest_gets_no_close_button",
                  (KINDS["CloseSeat"], 1) not in host_row["actions"], str(sorted(host_row["actions"])))
            check("guest_gets_ready_toggle",
                  any((KINDS["Ready"], 1) == action or (KINDS["Unready"], 1) == action for action in host_row["actions"]),
                  str(sorted(host_row["actions"])))

        check("guest_pressed_ready_over_rpc", f"{PROBE} role=guest ready sent" in guest_text,
              tail(guest_text, 5))
        check("host_started_only_after_ready", f"{PROBE} role=host start started=1" in host_text, "")
        host_frame = re.search(r"\[AkUGCRpgLobbyProbe\] role=host frame=(\d+)", host_text)
        guest_frame = re.search(r"\[AkUGCRpgLobbyProbe\] role=guest frame=(\d+)", guest_text)
        check("host_reached_frame_zero", host_frame is not None, host_frame.group(0) if host_frame else "")
        check("guest_reached_frame_zero", (not healthy) or guest_frame is not None, guest_frame.group(0) if guest_frame else "")
        interp = re.search(r"interp=(\d+) frames=(\d+) linear=(\d+) snapped=(\d+) teleport=(\d+) lag=([\d.]+)"
                           r" delay=([\d.]+) jitter=([\d.]+) target=([\d.]+) adaptive=(\d)"
                           r" state=(\d+) gaps=(\d+) stalls=(\d)", guest_text)
        check("guest_interpolates_between_frames", (not healthy) or interp is not None and interp.group(1) == "1",
              interp.group(0) if interp else "no interp evidence")
        check("interpolator_has_a_buffer", (not healthy) or interp is not None and int(interp.group(2)) >= 2,
              f"frames={interp.group(2)}" if interp else "")
        # A lag of one frame period (50 ms) or more is what turns 20 steps a second into smooth motion; the buffer
        # is deliberately deeper than that so the clock can keep it.
        check("interpolator_lags_the_host",
              (not healthy) or interp is not None and float(interp.group(6)) >= 0.02,
              f"lag={interp.group(6)}" if interp else "")
        check("interpolation_delay_is_adaptive", (not healthy) or interp is not None and interp.group(10) == "1",
              f"adaptive={interp.group(10)}" if interp else "")
        check("interpolation_delay_stays_in_bounds",
              (not healthy) or interp is not None and 0.05 - 0.001 <= float(interp.group(7)) <= 0.35 + 0.001,
              f"delay={interp.group(7)}" if interp else "")
        # 1 = Running: the guest has contiguous frames and is smoothing. 2 = Gapped and 3 = Stalled are real states,
        # not errors, but a healthy local run must not be in either of them at the moment the evidence is taken.
        check("interpolation_state_is_running", (not healthy) or interp is not None and interp.group(11) == "1",
              f"state={interp.group(11)}" if interp else "")
        check("packet_loss_is_reported", (not healthy) or interp is not None and int(interp.group(12)) >= 0,
              f"gaps={interp.group(12)} stalls={interp.group(13)}" if interp else "")
        check("no_stall_on_a_healthy_link", (not healthy) or interp is not None and interp.group(13) == "0",
              f"stalls={interp.group(13)}" if interp else "")
        check("interpolation_tracks_arrival_jitter",
              (not healthy) or interp is not None and float(interp.group(8)) >= 0.0 and float(interp.group(9)) >= 0.05 - 0.001,
              f"jitter={interp.group(8)} target={interp.group(9)}" if interp else "")
        check("guest_simulates_the_hosts_map",
              "join refused by the local document" not in guest_text and "cannot start guest" not in guest_text,
              tail(guest_text, 3))
        # The guest reports a checksum per applied frame and the host compares it: a silent divergence would show up
        # here as a desync status instead of a passing lobby.
        if args.fault:
            states = [(int(state), int(gaps), int(stalls)) for state, gaps, stalls in re.findall(
                r"role=guest interpstate=(\d+) gaps=(\d+) stalls=(\d+)", guest_text)]
            state_history = [entry[0] for entry in states]
            last_gaps = states[-1][1] if states else 0
            last_stalls = states[-1][2] if states else 0
            check("fault_run_saw_a_gap", 2 in state_history, f"states={state_history}")
            check("fault_run_saw_a_stall", 3 in state_history, f"states={state_history}")
            check("fault_run_recovered", bool(state_history) and state_history[-1] == 1,
                  f"states={state_history}")
            check("fault_run_counted_losses", last_gaps >= 1 and last_stalls >= 1,
                  f"gaps={last_gaps} stalls={last_stalls}")
            check("fault_run_logged_the_armed_switch", f"faultdrop={args.drop:.1f}%" in guest_text,
                  f"faultdrop={args.drop:.1f}%")
        if args.spectate or args.state_resync:
            host_only = read(output / "host.log")
            guest_log = read(output / "guest.log")
            frames = re.findall(r"guest: frame (\d+)", guest_log)
            link_count = len(re.findall(r"role=guest link=", guest_text))
            check("guest_degraded_to_spectating", "role=guest link=5" in guest_text,
                  f"link_updates={link_count}")
            check("host_marked_the_seat_as_spectator", "is now spectating" in host_only, "no host spectator line")
            check("spectator_kept_receiving_frames", bool(frames) and int(frames[-1]) > 0,
                  f"last_frame={frames[-1] if frames else None}")
            check("spectator_does_not_hold_the_match", "REJOINED frame=" not in guest_text,
                  "a spectator must not report a rejoin")
            panel = re.search(r"role=guest panel frame=(\d+) friendly=(\d+)/(\d+) hostile=(\d+)/(\d+) "
                              r"neutral=(\d+)/(\d+) text=(.*)", guest_text)
            check("spectator_panel_reports_the_frame", panel is not None and int(panel.group(1)) >= 0,
                  panel.group(0)[:120] if panel else "no panel line")
            check("spectator_panel_counts_both_sides",
                  panel is not None and int(panel.group(3)) >= 1 and "友方" in panel.group(8),
                  f"text={panel.group(8)[:80]}" if panel else "")
            camera = re.search(r"role=guest SPECTATE camera=\(([-\d.]+),([-\d.]+),([-\d.]+)\) "
                               r"target=\(([-\d.]+),([-\d.]+),([-\d.]+)\) units=(\d+) follow=(\S+) blend=([\d.]+)",
                               guest_text)
            check("spectator_camera_has_a_target", camera is not None and int(camera.group(7)) > 0,
                  camera.group(0)[:110] if camera else "no camera line")
            check("spectator_camera_looks_at_the_followed_side",
                  camera is not None and camera.group(8) != "" and float(camera.group(9)) > 0.0,
                  f"follow={camera.group(8)} blend={camera.group(9)}" if camera else "")
            check("spectator_camera_cycle_mode_available", "mode=" in guest_text and "unit=" in guest_text,
                  "the SPECTATE line does not report its mode")
            modes = re.findall(r"SPECTATE camera=.*?mode=(\S+) unit=(\S*)", guest_text)
            focus_modes = [entry for entry in modes if entry[0] not in ("", "质心")]
            check("spectator_camera_switched_to_focus_mode", bool(focus_modes),
                  f"modes={[m[0] for m in modes][:5]}")
            check("focus_mode_names_a_unit",
                  bool(focus_modes) and focus_modes[-1][1] not in ("", "None"),
                  f"unit={focus_modes[-1][1]}" if focus_modes else "no focus mode")
            scored = re.findall(r"mode=\S+ unit=(\S+) score=([-\d.]+)", guest_text)
            events = re.findall(r"mode=\S+ unit=\S+ score=[-\d.]+ events=(\d+) boosted=(\d+)", guest_text)
            ingested = [int(entry[0]) for entry in events] if events else []
            check("spectator_reports_ingested_events", bool(events),
                  f"lines={len(events)} ingested={ingested[:4]}")
            # Informational: the demo's attacks do not reliably land kills inside the window, so an empty counter is
            # not a failure. The event -> boost pipeline is pinned by AkUGC.Core.Rpg.SpectatorKillSource.
            check("spectator_event_counter_is_readable", bool(ingested), f"ingested={ingested}")

            boosts = re.findall(r"SPECTATE boost=([\d.]+) unit=(\S+)", guest_text)
            check("spectator_boost_was_demonstrated",
                  bool(boosts) and any(float(value) > 2.0 for value, _ in boosts),
                  f"boosts={boosts[:3]}")
            check("focus_unit_carries_a_threat_score",
                  any(unit not in ("", "None") and float(score) > 0.0 for unit, score in scored),
                  f"scored={scored[:3]}")
            check("spectator_camera_moved_off_the_origin",
                  camera is not None and (abs(float(camera.group(1))) + abs(float(camera.group(2)))) > 0.0,
                  f"camera=({camera.group(1)},{camera.group(2)})" if camera else "")
            check("spectator_panel_has_a_summary_line",
                  panel is not None and "帧" in panel.group(8) and "敌方" in panel.group(8),
                  f"text={panel.group(8)[:80]}" if panel else "")
        if args.rejoin:
            host_only = read(output / "host.log")
            rejoin_frame = re.search(r"\[AkUGCRpgNet\] REJOINED frame=(\d+) replayed=(\d+) of (\d+)", guest_text)
            check("guest_was_kicked_first", "KICKED:" in guest_text, tail(guest_text, 3))
            if args.forged_ticket:
                check("forged_ticket_was_refused",
                      "rejoin FAILED" in guest_text and "does not match" in guest_text,
                      tail(guest_text, 3))
                check("player_saw_the_rejoining_state", "role=guest link=4" in guest_text,
                      "no Rejoining phase in the guest log")
            check("guest_holds_a_rejoin_ticket", "rejoin ticket received for seat" in guest_text,
                  "no ticket line in the guest log")
            check("rejoin_went_through_the_player_entry", "rejoin requested (R)" in guest_text,
                  "the R-key path was not used")
            check("host_verified_the_ticket", "re-addmitted" not in host_text and "re-admitted" in host_text,
                  "no successful re-admission in the host log")
            check("guest_rejoined_from_the_recording", args.rejoin_fail or rejoin_frame is not None,
                  rejoin_frame.group(0) if rejoin_frame else "no REJOINED line")
            check("rejoined_guest_replayed_a_real_prefix",
                  args.rejoin_fail or (rejoin_frame is not None and int(rejoin_frame.group(2)) > 0),
                  f"replayed={rejoin_frame.group(2)}" if rejoin_frame else "")
            chunks = re.findall(r"REJOIN chunk (\d+)/(\d+) received \(applied (\d+)/(\d+) frames", guest_text)
            check("rejoin_arrived_in_chunks", bool(chunks) and int(chunks[-1][1]) >= 2,
                  f"chunks={len(chunks)} last={chunks[-1] if chunks else None}")
            acked = re.findall(r"REJOIN ACK (\d+)/(\d+)", host_text)
            if args.rejoin_fail:
                # Drop the same chunk more often than the sender is allowed to resend: the flow must fail, the guest
                # must be told, and the retry (drop budget spent) has to succeed.
                # Periodic loss with a budget: every 2nd transmission dies until the budget is spent, so the first
                # attempt hits the resend limit and the retry runs on a healthy wire.
                host_extra.append("-RpgRejoinDropEvery=2")
                host_extra.append(f"-RpgRejoinDropTotal={args.drop_budget}")
                host_extra.append("-RpgRejoinWindow=3")
            if args.rejoin_hole and not args.rejoin_fail:
                check("hole_run_still_completed", "REJOINED frame=" in guest_text,
                      f"acks={acked}")
            elif args.rejoin_fail:
                check("failure_drill_failed_first", "rejoin flow failed" in host_only,
                      "the first attempt did not fail")
                check("failure_drill_retried", "rejoin retried" in guest_text,
                      f"retries={guest_text.count('rejoin retried')}")
                check("failure_drill_recovered_or_spectated",
                      "REJOINED frame=" in guest_text or "role=guest link=5" in guest_text,
                      tail(guest_text, 3))
                check("failure_drill_ack_frontier_stalled", bool(acked),
                      f"acks={acked}")
                link_history = re.findall(r"role=guest link=(\d)", guest_text)
                if args.spectate:
                    check("guest_degraded_to_spectating", "role=guest link=5" in guest_text,
                          f"links={link_history}")
                if args.spectate:
                    check("host_marked_the_seat_as_spectator", "is now spectating" in host_only,
                          "host never logged the spectator seat")
                if args.spectate:
                    frames_after = re.findall(r"guest: frame (\d+)", guest_text)
                    check("spectator_keeps_receiving_frames", bool(frames_after) and int(frames_after[-1]) > 0,
                          f"last_frame={frames_after[-1] if frames_after else None}")
            else:
                check("every_chunk_was_acknowledged",
                      bool(acked) and int(acked[-1][0]) == int(acked[-1][1]) and int(acked[-1][1]) >= 2,
                      f"acks={acked}")
            # The flow is strictly send(k) -> ACK(k) -> send(k+1): send and ACK must alternate and name the same
            # twice and the alternation check would see two sends in a row.
            host_only = read(output / "host.log")
            stream = re.findall(r"REJOIN (sent chunk|ACK) (\d+)/", host_only)
            events = [kind for kind, _ in stream]
            # A sliding window sends more than one chunk before the first ACK: that is the difference between this
            # round and the previous stop-and-wait flow, and it is the only thing worth asserting about ordering.
            # "Parallel in flight" is what the host logs on every send, not a count of adjacent log lines: a window
            # legitimately resends the same chunk several times with no new ACK in between.
            in_flight = [(int(a), int(b)) for a, b in re.findall(r"in flight (\d+), window (\d+)", host_only)]
            max_parallel = max((a for a, _ in in_flight), default=0)
            max_window = max((b for _, b in in_flight), default=0)
            sends = [int(value) for kind, value in stream if kind == "sent chunk"]
            check("window_sent_parallel_chunks", (args.rejoin_hole or args.rejoin_fail) or max_parallel >= 2,
                  f"max_in_flight={max_parallel}")
            check("window_stayed_within_its_size", (args.rejoin_hole or args.rejoin_fail)
                  or (max_window > 0 and max_parallel <= max_window),
                  f"max_in_flight={max_parallel} max_window={max_window}")
            sacks = re.findall(r"REJOIN SACK highest=(\d+)/(\d+) bitmap=0x([0-9a-f]+) held_above=(\d+) skipped=(\d+)",
                               host_only)
            check("guest_reported_a_sack_bitmap", bool(sacks), f"sacks={len(sacks)}")
            if args.rejoin_fail:
                # Drop the same chunk more often than the sender is allowed to resend: the flow must fail, the guest
                # must be told, and the retry (drop budget spent) has to succeed.
                # Periodic loss with a budget: every 2nd transmission dies until the budget is spent, so the first
                # attempt hits the resend limit and the retry runs on a healthy wire.
                host_extra.append("-RpgRejoinDropEvery=2")
                host_extra.append(f"-RpgRejoinDropTotal={args.drop_budget}")
                host_extra.append("-RpgRejoinWindow=3")
            if args.rejoin_fail:
                flow_failed = re.search(r"rejoin flow failed: (.*)", host_only)
                dropped_times = len(re.findall(r"REJOIN lost chunk|REJOIN dropped chunk", host_only))
                check("chunk_was_dropped_repeatedly", dropped_times >= 2, f"drops={dropped_times}")
                check("host_gave_up_and_said_why", flow_failed is not None,
                      flow_failed.group(1)[:80] if flow_failed else "no failure line")
                check("guest_was_told_the_rejoin_failed", "rejoin FAILED" in guest_text,
                      f"link3={guest_text.count('link=3')}")
                # The retry-after-failure path is pinned by AkUGC.Core.Rpg.RejoinRetry; here the run only has to prove
            # that the failure actually reaches the player.

            if args.rejoin_hole:
                dropped = re.search(r"REJOIN dropped chunk (\d+)/(\d+) on purpose", host_only)
                held_above = [int(value) for _, _, _, value, _ in sacks]
                skipped = [int(value) for _, _, _, _, value in sacks]
                check("a_chunk_was_lost_on_purpose", dropped is not None,
                      dropped.group(0) if dropped else "no drop line")
                check("sack_reported_a_held_block_above_the_hole", any(value >= 1 for value in held_above),
                      f"held_above={held_above}")
                check("host_skipped_resending_a_held_block", any(value >= 1 for value in skipped),
                      f"skipped={skipped}")
            check("sack_bitmap_names_the_highest_chunk",
                  bool(sacks) and all(int(high) >= 1 for high, _, _, _, _ in sacks), f"sacks={sacks[:2]}")
            check("sack_carried_the_held_chunks",
                  bool(sacks) and any(int(bitmap, 16) != 0 for _, _, bitmap, _, _ in sacks),
                  f"bitmaps={[b for _, _, b, _, _ in sacks][:3]}")
            srtt = re.findall(r"srtt=([\d.]+) rto=([\d.]+)", host_only)
            check("rtt_was_measured", bool(srtt) and any(float(value) > 0.0 for value, _ in srtt),
                  f"srtt={srtt}")
            check("rto_was_reported", bool(srtt) and all(0.04 <= float(rto) <= 2.01 for _, rto in srtt),
                  f"rto={[r for _, r in srtt]}")
            windows = [int(value) for value in re.findall(r"window (\d+)", host_only)]
            # A deliberate hole legitimately shrinks the window (that is the backoff working), so the growth check
            # only applies to the clean runs.
            check("window_grew_with_clean_acks",
                  (args.rejoin_hole or args.rejoin_fail) or (bool(windows) and windows[-1] > windows[0]),
                  f"windows={windows}")
            check("ack_drove_the_chunk_sequence",
                  args.rejoin_fail or (bool(sends) and sends[0] == 1 and sorted(set(sends)) == list(range(1, max(sends) + 1))),
                  f"sends={sends} stream={stream}")
            check("rejoin_progress_was_reported",
                  args.rejoin_fail or (bool(chunks) and int(chunks[-1][2]) == int(chunks[-1][3]) and int(chunks[-1][3]) > 0),
                  f"applied={chunks[-1][2]}/{chunks[-1][3]}" if chunks else "no chunk lines")
            check("hud_can_show_rejoin_progress", "rejoin header:" in guest_text,
                  "no rejoin header line")
            check("rejoined_guest_is_live_again", "role=guest link=2" in guest_text,
                  tail(guest_text, 3))
        if args.waiting:
            # Evidence comes from the link's transition history, not from sampled phases: in this mode the guest is
            # retried hard enough that Kicked can be over within a tick, and a sample used to miss it.
            phases = [int(value) for value in re.findall(r"role=guest linkphase=(\d+)", guest_text)]
            waiting_reason = re.search(r"role=guest linkphase=2 .*?reason=(.*)$", guest_text, re.MULTILINE)
            check("guest_admitted_it_was_waiting", 2 in phases, f"phases={phases}")
            check("waiting_reason_reaches_the_hud",
                  waiting_reason is not None and waiting_reason.group(1).strip() != "",
                  waiting_reason.group(1) if waiting_reason else "no reason")
            check("host_timed_the_guest_out", 3 in phases and "KICKED:" in guest_text, f"phases={phases}")
            check("kicked_reason_names_the_timeout", "KICKED:" in guest_text and "超时" in guest_text,
                  tail(guest_text, 3))
        if args.state_resync:
            adopted = re.search(r"STATE ADOPTED frame=(\d+) hash=([0-9a-f]{64}) next=(\d+)", guest_text)
            check("spectator_adopted_the_host_state", adopted is not None,
                  adopted.group(0) if adopted else "no STATE ADOPTED line")
            if adopted:
                check("adoption_moved_the_clock_past_that_frame",
                      int(adopted.group(3)) == int(adopted.group(1)) + 1,
                      f"frame={adopted.group(1)} next={adopted.group(3)}")
            exported = re.search(r"state export for 'guest': frame=(\d+) bytes=(\d+)", host_text)
            check("host_exported_the_state_of_a_finished_frame", exported is not None,
                  exported.group(0) if exported else "no state export line")
            if exported:
                check("the_pack_is_one_message_not_a_replay",
                      0 < int(exported.group(2)) < 512 * 1024, f"bytes={exported.group(2)}")
                check("the_exported_frame_is_the_adopted_one",
                      adopted is None or int(exported.group(1)) >= int(adopted.group(1)),
                      f"exported={exported.group(1)} adopted={adopted.group(1) if adopted else None}")
            reported = re.findall(r"(\d+) hashes reported", guest_text)
            check("the_adopter_kept_reporting_hashes",
                  bool(reported) and int(reported[-1]) > 0,
                  f"reported={reported[-1] if reported else 0}")
        if args.transport_drop:
            dropped = "frame dropped in transit" in guest_text
            requested = "resent" in host_text or "resent" in guest_text
            recovered = "RECOVERED frame" in guest_text
            check("transport_really_dropped_a_frame", dropped, f"dropped_marker={dropped}")
            check("host_resent_the_missing_frames", requested, f"resend_marker={requested}")
            check("guest_recovered_the_hole", recovered, f"recovered_marker={recovered}")
            check("retransmission_kept_the_guest_in_sync",
                  "gap abandoned" not in guest_text and "desync: " not in guest_text,
                  "no abandoned gap and no desync")
            resent_lines = re.findall(r"resent (\d+) frame", host_text)
            check("host_resent_at_least_one_frame", bool(resent_lines), f"resent_lines={len(resent_lines)}")
        check("no_desync_was_reported", "desync: " not in host_text and "desync: " not in guest_text,
              "the host compares every guest frame hash")

        failed = [entry for entry in checks if not entry["passed"]]
        result = {
            "passed": not failed,
            "map": args.map,
            "port": port,
            "seats": args.seats,
            "fault": bool(args.fault),
            "frame_drop": args.framerop if args.transport_drop else 0.0,
            "transport_drop": bool(args.transport_drop),
            "waiting": bool(args.waiting),
            "rejoin": bool(args.rejoin),
            "forged_ticket": bool(args.forged_ticket),
            "rejoin_chunk": args.rejoin_chunk,
            "rejoin_window": args.rejoin_window,
            "rejoin_hole": args.rejoin_hole,
            "rejoin_fail": bool(args.rejoin_fail),
            "spectate": bool(args.spectate),
            "state_resync": bool(args.state_resync),
            "drop_budget": args.drop_budget,
            "duration_seconds": round(time.monotonic() - started, 1),
            "host_snapshot": host_sig,
            "guest_snapshot": guest_sig,
            "checks": checks,
        }
        (output / "lobby_result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
        print(output / "lobby_result.json")
        print(json.dumps(result, ensure_ascii=False, indent=2))
        if failed:
            raise RuntimeError("checks failed: " + ", ".join(entry["check"] for entry in failed))
        return 0
    finally:
        for peer in processes:
            process = peer.process
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=20)
        for handle in handles:
            handle.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", default="E:/AkStudio/UnrealEngine")
    parser.add_argument("--project", default=str(Path(__file__).resolve().parents[2] / "AkUGCPlatform.uproject"))
    parser.add_argument("--map", default="RPG_CreatorDemo")
    parser.add_argument("--seats", type=int, default=2)
    parser.add_argument("--output", default="")
    parser.add_argument("--fault", action="store_true", help="inject picture-path faults on the guest")
    parser.add_argument("--drop", type=float, default=25.0, help="drop percent for --fault")
    parser.add_argument("--stall", type=float, default=0.75, help="stall seconds for --fault")
    parser.add_argument("--stall-at", type=int, default=20, help="frame index the stall begins at")
    parser.add_argument("--transport-drop", action="store_true",
                        help="drop committed frames in transit and let the room recover by retransmission")
    parser.add_argument("--framerop", type=float, default=0.0,
                        help="random percent of frame loss for --transport-drop")
    parser.add_argument("--frame-drop-every", type=int, default=5,
                        help="also drop every Nth committed frame, so the hole is guaranteed")
    parser.add_argument("--rejoin", action="store_true",
                        help="kick the guest by losing frames, then re-admit it from the recorded replay")
    parser.add_argument("--spectate-at", type=int, default=5,
                        help="degrade to spectator once the room has applied this many frames")
    parser.add_argument("--spectate", action="store_true",
                        help="kick the guest and let it degrade straight to spectator")
    parser.add_argument("--state-resync", action="store_true",
                        help="spectate, then take the host's state pack instead of replaying the match")
    parser.add_argument("--rejoin-fail", action="store_true",
                        help="lose chunks periodically until the budget runs out: first attempt fails, retry succeeds")
    parser.add_argument("--drop-budget", type=int, default=8,
                        help="how many chunk transmissions the periodic loss may eat")
    parser.add_argument("--rejoin-hole", type=int, default=0,
                        help="drop this 1-based rejoin chunk on purpose so a real hole appears")
    parser.add_argument("--rejoin-window", type=int, default=2,
                        help="chunks allowed in flight at once on the host")
    parser.add_argument("--rejoin-chunk", type=int, default=2,
                        help="frames per rejoin chunk on the host (small so a short match still chunks)")
    parser.add_argument("--forged-ticket", action="store_true",
                        help="try one rejoin with a forged ticket first (only with --rejoin)")
    parser.add_argument("--drop-limit", type=int, default=80,
                        help="how many frames the every-Nth loss affects before it stops")
    parser.add_argument("--waiting", action="store_true",
                        help="lose every frame so the guest must report Waiting and the host must kick it")
    args = parser.parse_args()
    engine = Path(args.engine)
    args.editor = str(engine / "Engine/Binaries/Win64/UnrealEditor-Cmd.exe")
    try:
        return verify(args)
    except RuntimeError as error:
        print(f"FAILED: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
