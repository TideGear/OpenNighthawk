#!/usr/bin/env python3
"""Destroy a parked jet through normal controls, with D105 on or off (docs/bugs.md D105).

The jets the game parks at a field's runway end are air units at height 0, marked busy, with zero endurance. They are
placed again every frame beside the field nearest the player, so the attack stays near the home field (waypoints relative
to the jet). D105 moves the listed ones a few cells. No missile can acquire a parked jet: the class-7 sweep (VGAME 68C0)
needs non-zero endurance. The cannon can: a tracer hit (9FCC) calls airunit_kill (72D8), which masks a zero-endurance
unit's flags to 01C1h, so the kill shows as flags bit 1 clearing. This takes off from the Central Europe air-to-air
route, flies the waypoints, strafes the nearer parked jet at 200 above ground, and records the kill, the event list and
the state hash. Run it twice (--fix D105 and without) and compare: same kill, same event list. With --land it then flies
home with the landing pilot's controls, lands, plays the debriefing with the career tests' END inputs and reads the
mission score from the saved roster, so the two runs can also show the same score.
Observations never write RAM. Example:
    py tools/d105_kill_pilot.py --data INSTALL_COPY --out OUT_DIR --fix D105
"""
import argparse
import json
import math
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from airair_pilot import airair_state, air_weapon_station, selected_air  # noqa: E402
from landing_pilot import signed, clamp, observe, control  # noqa: E402
from career_check import career  # noqa: E402
from machine_api import Machine, RouteInputs  # noqa: E402
from run_route import route_args  # noqa: E402


def parked(state):
    """The parked jets: air units on the ground (height 0) marked busy (+18h bit 1)."""
    return [u for u in state["air_units"] if u["z"] == 0 and u["flags"] & 2]


BANK = [6000]
GAIN = [1.5]


def fly(machine, state, tick, goal, altitude, at):
    """Steer toward goal (x, y) at altitude (AGL) with the arrow keys, as airair_pilot does."""
    dx, dy = signed(goal[0] - state["x"]), signed(goal[1] - state["y"])
    heading_error = signed(int(math.atan2(dx, -dy) * 32768 / math.pi) - state["heading"])
    bank = clamp(heading_error * GAIN[0], -BANK[0], BANK[0])
    roll_error = bank - state["roll"]
    want_pitch = clamp((altitude - state["agl"]) * 2, -1000, 1800) + state["trim"]
    pitch_error = want_pitch - state["pitch"]
    if abs(pitch_error) > 220:
        machine.type(at, r"\D" if pitch_error > 0 else r"\U", hold_ms=50)
    if abs(roll_error) > 350:
        machine.type(at + machine.ips // 10, r"\R" if roll_error > 0 else r"\L", hold_ms=50)
    return heading_error, math.hypot(dx, dy)


def debrief_inputs():
    """The career tests' debriefing inputs (routes/career_promotion.args); debrief_step adds Enter every two seconds."""
    return RouteInputs([a for pair in zip(["--type"] * 9 + ["--click"], [
        "END.EXE+150000000:\\r", "END.EXE+300000000:\\r", "END.EXE+520000000:\\r", "END.EXE+640000000:\\r",
        "END.EXE+780000000:\\r", "END.EXE+920000000:\\r", "END.EXE+1100000000:\\r", "END.EXE+1300000000:\\r",
        "END.EXE+1500000000:\\r", "END.EXE+400000000:271,64"]) for a in pair])


def debrief_step(machine, inputs, end_seen, out):
    """One slice of END: queue its inputs, picture every screen half a second apart, Enter every two seconds after the
    scripted ones. False once END has run two minutes (give up)."""
    inputs.poll(machine)
    if machine.program == "END.EXE":
        since = machine.clock - end_seen
        if since % (machine.ips // 2) < 90_000:   # every debriefing screen, half-second apart
            machine.screen(out / f"end-{since // (machine.ips // 2):03d}.ppm")
        if since > 1_700_000_000 and since % (2 * machine.ips) < 90_000:
            machine.type(machine.clock + 1, r"\r")
        if since > 120 * machine.ips:
            return False
    return True


class Strafer:
    """The attack on the nearer parked jet, shared with airair_pilot.py --strafe-parked: out round the jet by waypoints,
    then a pass at it, gun (or missile) on the way in, round again if overflown or badly lined up. Call observe every
    sample once airborne, attack while it returns True. phase: out, attack, then done after the kill; report gets
    target_start, cannon/fired, killed_clock, killed_at, killed_at_home."""

    def __init__(self, waypoints, altitude, cruise, pass_close, weapon="cannon", out=None, report=None):
        self.waypoints, self.altitude, self.cruise, self.pass_close = waypoints, altitude, cruise, pass_close
        self.weapon, self.out = weapon, out
        self.report = {} if report is None else report
        self.phase, self.goal, self.legs, self.index, self.station, self.last_fire = "takeoff", None, [], None, None, -10**30

    def observe(self, s):
        """Pick the nearest parked jet the first time any is seen; return its current record (None before)."""
        jets = parked(s)
        if self.station is None:
            self.station = air_weapon_station(s)
            print("stations", s["stations"], "parked", jets, flush=True)
        if self.index is None and jets:
            near = min(jets, key=lambda u: math.hypot(signed(u["x"] - s["x"]), signed(u["y"] - s["y"])))
            self.index = near["index"]
            self.report["target_start"] = near
        return next((u for u in s["air_units"] if u["index"] == self.index), None)

    def attack(self, machine, s, tick, target, air_lock, at):
        """One sample of the attack; True while it goes on, False once the jet is killed."""
        report = self.report
        if self.goal is None:   # out round the home field by waypoints, then back to the jet
            home = report["target_start"]
            legs = [tuple(int(v) for v in leg.split(",")) for leg in self.waypoints.split(";")]
            self.legs = [((home["x"] + dx) & 0xFFFF, (home["y"] + dy) & 0xFFFF) for dx, dy in legs]
            self.goal = self.legs.pop(0)
        if self.phase == "takeoff":
            self.phase = "out"
        if self.phase == "out":
            _, dist = fly(machine, s, tick, self.goal, self.cruise, at)
            if dist < 800:
                if self.legs:
                    self.goal = self.legs.pop(0)
                else:
                    self.phase = "attack"
        elif self.phase == "attack":
            station = self.station
            err, dist = fly(machine, s, tick, (target["x"], target["y"]), self.altitude, at)
            if self.weapon == "cannon":   # parked jets have endurance 0: no missile acquires them (VGAME 68C0)
                if dist < 1200 and abs(err) < 0x300:
                    machine.type(at, r"\b", hold_ms=150)
                    report.setdefault("cannon", []).append(dict(clock=machine.clock, range=int(dist), err=err))
            elif tick % 10 == 5:   # the original's air mode, cockpit view, the AAM station, the bay open
                command = (r"\2" if s["mode"] != 1 else r"\1" if s["view"] != 0 else
                           r"\s" if station is not None and s["station"] != station else
                           "8" if not s["bay_switch"] else None)
                if command:
                    machine.type(at + machine.ips * 17 // 100, command, hold_ms=20)
            ready = (station is not None and s["station"] == station and s["bay_switch"]
                     and s["stations"][station]["stores"] > 0 and abs(s["roll"]) < 0x3000)
            if (self.weapon == "missile" and ready and air_lock == self.index and dist <= 3000 and tick % 5 == 0
                    and machine.clock - self.last_fire > machine.ips * 2):
                machine.type(at + machine.ips * 17 // 100, r"\r", hold_ms=20)
                self.last_fire = machine.clock
                report.setdefault("fired", []).append(dict(clock=machine.clock, range=dist, seeker=s["seeker_target"]))
            # a kill: airunit_kill (VGAME 72D8) masks a zero-endurance unit's flags to 01C1h, so bit 1 goes
            if (target["flags"] & 0x20 or not target["flags"] & 2) and "killed_clock" not in report:
                self.phase = "done"
                report["killed_clock"] = machine.clock
                report["killed_at"] = target
                report["killed_at_home"] = (target["x"], target["y"]) == (report["target_start"]["x"],
                                                                          report["target_start"]["y"])
                if self.out is not None:
                    machine.screen(self.out / "kill.ppm")
                return False
            elif dist < self.pass_close or (dist < 1000 and abs(err) > 0x800):   # overflown or badly lined up: go round
                self.goal = None
                self.phase = "takeoff"
        return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--front-route", default=str(Path(__file__).resolve().parent / "routes" / "central_europe_airair.front"))
    parser.add_argument("--fix", action="append", default=[], help="fixes to run with, e.g. D105")
    parser.add_argument("--seconds", type=int, default=600, help="flight-time limit")
    parser.add_argument("--waypoints", default="-1500,-500;-2700,300;-2300,1300",
                        help="turn-back legs relative to the target jet, 'dx,dy;dx,dy' in map units (east, south)")
    parser.add_argument("--altitude", type=int, default=200, help="attack altitude above ground")
    parser.add_argument("--bank", type=int, default=11000, help="steepest bank the steering asks for")
    parser.add_argument("--gain", type=float, default=5.0, help="bank asked per unit of heading error")
    parser.add_argument("--weapon", choices=("cannon", "missile"), default="cannon")
    parser.add_argument("--pass-close", type=int, default=120, help="go round once this close (map units)")
    parser.add_argument("--cruise", type=int, default=3000, help="altitude above ground out and back")
    parser.add_argument("--time-us", type=int, default=700_000_000_000_000)
    parser.add_argument("--land", action="store_true", help="after the kill, land at home and play the debriefing")
    parser.add_argument("--land-at", choices=("departure", "home"), default="departure",
                        help="field to land at: the take-off field (beside the kill) or the mission's home")
    parser.add_argument("--land-cruise", type=int, default=3000, help="altitude held on the way home (landing pilot's cruise)")
    args = parser.parse_args()
    BANK[0] = args.bank
    GAIN[0] = args.gain
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=False)
    inputs = RouteInputs(route_args(args.front_route))
    debrief = debrief_inputs()
    save = tempfile.mkdtemp(prefix="save-", dir=out)
    approach, west_done, end_seen, start_seen, last_events = False, False, None, None, None
    rows, tick, last, flight_start = [], 0, "", None
    takeoff_done, phase, report, target_index = False, "strafe", {}, None
    strafer = Strafer(args.waypoints, args.altitude, args.cruise, args.pass_close, args.weapon, out, report)
    with Machine(args.data, save, log=out / "run.log", time_us=args.time_us,
                 ips=9_000_000, sim_hz=8, fixes=tuple(args.fix)) as machine:
        machine.record(out / "input.log")
        while True:
            inputs.poll(machine)
            if machine.program != last:
                last = machine.program
                print(machine.clock, last, flush=True)
                if last == "VGAME.EXE":
                    flight_start = machine.start
                elif last == "END.EXE":
                    end_seen = machine.clock
                elif last == "START.EXE" and end_seen is not None:
                    start_seen = machine.clock
            if start_seen is not None and machine.clock - start_seen > 20 * machine.ips:   # START saves the sortie first
                machine.screen(out / "start.ppm")
                break
            if end_seen is not None and start_seen is None and not debrief_step(machine, debrief, end_seen, out):
                break
            step = 90_000
            if last == "VGAME.EXE" and flight_start is not None:
                elapsed = machine.clock - flight_start
                if not takeoff_done and elapsed > 40_000_000:
                    s = airair_state(machine)
                    if s["agl"] <= s["ground"] and s["flags"] & 8:
                        machine.type(flight_start + 80_000_000, "0")
                    machine.type(flight_start + 100_000_000, "+")
                    machine.type(flight_start + 170_000_000, r"\D", hold_ms=1500)
                    machine.type(flight_start + 260_000_000, r"\U", hold_ms=500)
                    machine.type(flight_start + 350_000_000, r"\U", hold_ms=300)
                    machine.type(flight_start + 400_000_000, "6")
                    takeoff_done = True
                if elapsed > 190_000_000:
                    s = airair_state(machine)
                    target = strafer.observe(s)
                    target_index = strafer.index
                    ds = (machine.psp + 0x10 + 0x1E42) << 4
                    air_lock = machine.read16(ds + 0x3D92)   # AIR_TARGET: the game's own air lock, -1 none
                    at = machine.clock + 1
                    if elapsed > 500_000_000 and target is not None:
                        if phase == "strafe":
                            if not strafer.attack(machine, s, tick, target, air_lock, at):
                                phase = "after"
                        elif phase == "after":
                            fly(machine, s, tick, strafer.goal or (s["x"], s["y"]), args.altitude + 1000, at)
                            if machine.clock - report["killed_clock"] > 10 * machine.ips:
                                if not args.land:
                                    break
                                phase = "land"
                        elif phase == "land":   # the landing pilot's approach: 4,000 south of the runway, then in
                            ls = observe(machine)
                            if args.land_at == "departure":   # the take-off field beside the kill, not the mission's home
                                dep = (machine.psp + 0x10 + 0x1E42 << 4) + 0xB2CE + ls["departure"] * 16
                                ls = {**ls, "home": ls["departure"], "home_x": machine.read16(dep + 2),
                                      "home_y": machine.read16(dep + 4), "surface": 128 if machine.read8(dep + 9) & 2 else 0}
                                ls["range"] = math.hypot(signed(ls["home_x"] - ls["x"]), signed(ls["home_y"] - ls["y"]))
                            if math.hypot(signed(ls["home_x"] - ls["x"]), signed(ls["home_y"] + 4000 - ls["y"])) < 150:
                                approach = True
                            if not west_done:   # a right turn from the kill to the approach point crosses the hill east of the
                                west = ((ls["home_x"] - 2500) & 0xFFFF, (ls["home_y"] + 2000) & 0xFFFF)   # field: go round west
                                west_done = fly(machine, s, tick, west, args.land_cruise, at)[1] < 600
                            # as airair_pilot does: until the final approach the field counts as at least 2,500 away, or the
                            # landing pilot's approach throttle slows the jet to a stall while it is still circling nearby
                            if west_done: control(machine, ls if approach else {**ls, "range": max(ls["range"], 2500)}, tick, approach,
                                    cruise=args.land_cruise)
                            ds_ = (machine.psp + 0x10 + 0x1E42) << 4
                            last_events = [(machine.read8(ds_ + 0xBA5A + i * 6), machine.read8(ds_ + 0xBA5B + i * 6))
                                           for i in range(min(machine.read16(ds_ + 0x951A), 255))]
                            if tick % 25 == 0:
                                print({k: round(ls[k]) for k in ("range", "altitude", "agl", "speed", "throttle", "fuel", "ejection",
                                                                 "flags", "home", "nearest", "exit", "x", "y", "home_x", "home_y",
                                                                 "heading", "roll", "pitch")}, approach, flush=True)
                                machine.screen(out / f"land-{tick:05d}.ppm")
                        if phase != "land" and s["throttle"] < 95 and tick % 10 == 0:
                            machine.type(at + machine.ips * 30 // 100, "+", hold_ms=20)
                    if tick % 5 == 0:
                        rows.append(dict(clock=machine.clock, phase=strafer.phase if phase == "strafe" else phase, x=s["x"], y=s["y"], agl=s["agl"],
                                         heading=s["heading"], target=target, seeker=s["seeker_target"],
                                         launch_events=s["launch_events"], air_lock=air_lock))
                    tick += 1
                    step = machine.ips // 5
                    if elapsed > args.seconds * machine.ips:
                        break
            elif flight_start is not None and end_seen is None and machine.program != "VGAME.EXE":
                if not args.land:
                    break
            if machine.run_until(machine.clock + step) != Machine.SLICE:
                break
        s = airair_state(machine) if machine.program == "VGAME.EXE" else None
        ds = (machine.psp + 0x10 + 0x1E42) << 4
        events = [(machine.read8(ds + 0xBA5A + i * 6), machine.read8(ds + 0xBA5B + i * 6))
                  for i in range(min(machine.read16(ds + 0x951A), 255))] if s else []
        if events == [] and last_events is not None:
            events = last_events
        roster = Path(save) / "Roster.Fil"
        if args.land:
            report["landed_events"] = last_events
            report["career"] = career(roster.read_bytes()) if roster.exists() else None
        report.update(fixes=args.fix, clock=machine.clock, hash=f"{machine.hash:016x}", program=machine.program,
                      target_end=next((u for u in s["air_units"] if u["index"] == target_index), None) if s else None,
                      parked_end=parked(s) if s else None, events=events)
        machine.screen(out / "final.ppm")
    (out / "result.json").write_text(json.dumps(report, indent=2) + "\n")
    with (out / "flight.jsonl").open("w") as stream:
        for row in rows:
            stream.write(json.dumps(row, separators=(",", ":")) + "\n")
    print(json.dumps({k: report.get(k) for k in ("fixes", "target_start", "killed_clock", "killed_at", "killed_at_home", "events", "career", "program", "hash")}), flush=True)
    return 0 if report.get("killed_clock") else 1


if __name__ == "__main__":
    raise SystemExit(main())
