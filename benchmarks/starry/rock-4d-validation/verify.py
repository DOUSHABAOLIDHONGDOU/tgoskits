"""Audit the published observations offline. This script never talks to a board."""
import csv
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parent


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def table(path):
    return list(csv.DictReader(read(path).splitlines()))


def check(condition, name):
    if not condition:
        raise ValueError(name)


def abi():
    records = dict(s.split("\n", 1) for s in read("abi/receipts.txt").strip().split("\n\n"))
    check("rc=2\n700 outer" in records["before-tar"], "tar regression")
    check("rc=0\n750 outer\n700 outer/inner" in records["final-tar"], "tar result")
    check("errno=92" in records["before-probes"], "SO_LINGER regression")
    check("accepted socket inherits zero linger" in records["final-probes"], "inheritance")
    check("file owner can unlink its own sticky entry" in records["final-probes"], "sticky")
    for tag in ("final-daemon", "final-repeat"):
        log = records[tag]
        check(log.count("\n/rock4d_check\n") == 2 and log.count("The daemon has been stopped") == 2
              and "R4_DAEMON_TWO_ROUNDS_PASSED" in log, tag)
    for tag, delta in (("final-shm", 0), ("final-udp", 1908388)):
        log = records[tag]
        check("1777 /dev/shm" in log and "image-rc=0" in log, tag)
        for role in ("listener", "talker"):
            check(f"role={role} uid=65534" in log, tag)
        check(re.findall(r"RX verified frame=(\d+) bytes=230400", log) == list("12345678"), tag)
        counters = [list(map(int, line.split()[1:])) for line in log.splitlines()
                    if line.strip().startswith("lo:")]
        check(len(counters) == 2 and all(counters[1][k] - counters[0][k] == delta
                                          for k in (0, 8)), f"{tag} loopback")
    print("1, 2, 4   tar 750/700, 4 daemon cycles, SHM and UDP 8/8 each")


def discovery():
    calls = table("task3/calls.csv")
    check(len(calls) == len({r["request_id"] for r in calls}) == 24, "unique RPCs")
    check(all(float(row["rtt_ms"]) > 0 for row in calls), "round trip")
    matrix = {(r["container"], r["profile"]) for r in calls}
    check(matrix == {(a, b) for a in ("host", "macvlan")
                     for b in ("auto", "bound", "peers", "autopeer")}, "matrix")
    summary = read("task3/verify.txt")
    for case in "ABCDEFGH":
        group = [r for r in calls if r["case"] == case]
        check(len(group) == 3, f"calls in {case}")
        for r in group:
            key = f"{case} {r['container']} {r['profile']} "
            check(any(line.startswith(key) and "success 3 calls 3" in line
                      for line in summary.splitlines()), key)
    check("cold1 " in summary and "cold2 " in summary and
          "RECOVERED 3 28 next_response_s 0.843" in summary, "recovery")
    print("3         24 matched RPCs, 28 replies after link recovery")


def frames(tag, n):
    data = read(tag + ".txt")
    records = [list(map(int, l.split()[1:])) for l in data.splitlines() if l.startswith("R ")]
    rows = [r for r in records if r[0] >= 0]
    check([r[0] for r in rows] == list(range(n)), f"frame order {tag}")
    check(all(r[6] == 1 and r[1] <= r[2] < r[3] <= r[4] for r in rows), tag)
    check("END fail=0 mismatch=0" in data and "retry=0" in data, tag)
    return rows


def concurrent():
    for tag in ("newsa", "newtb", "duala", "dualb", "confirma", "confirmb"):
        count, submissions = (40, 2000) if tag.endswith("a") else (800, 1600)
        rows = frames("task7/" + tag, count)
        check(all(r[5] == (3588000 if count == 40 else 2002) for r in rows), tag)
        logs = [r for r in table(f"task7/{tag}.csv") if int(r["iter"]) >= 0]
        check(all(r["rc"] == r["err"] == "0" for r in logs), f"ioctl {tag}")
        check(sum(r["cmd"] == "c0686441" for r in logs) == submissions, tag)
    for tag in ("dual", "confirm"):
        a = frames(f"task7/{tag}a", 40)
        b = frames(f"task7/{tag}b", 800)
        overlap = sum(max(0, min(i[3], j[3]) - max(i[2], j[2])) for i in a for j in b)
        check(overlap > 0, f"userspace overlap {tag}")
        captured = table(f"task7/{tag}-kernel.csv")
        check(captured and all(int(x["end_ns"]) <= int(y["enter_ns"])
                               for x, y in zip(captured, captured[1:])), f"kernel {tag}")
        print(f"7         {tag}: 840/840, rknn_run overlap {overlap / 1e6:.3f} ms")


def dvfs():
    frames("task8/base", 30)
    check(read("task8/base-state.txt").count("ret=0 after=800000000,800000") == 3,
          "fixed OPP readbacks")
    frames("task8/mixa", 40)
    frames("task8/mixb", 800)
    trace = read("task8/transitions.txt")
    invalid = "op=invalid before=700000000,775000 ret=-22 after=700000000,775000"
    check(trace.count(invalid) == 2, "invalid OPP")
    order = ["write rail uv=800000 selector=48", "readback hz=700000000 uv=800000",
             "write clock hz=800000000", "readback hz=800000000 uv=800000",
             "write clock hz=700000000", "readback hz=700000000 uv=800000",
             "write rail uv=775000 selector=44", "readback hz=700000000 uv=775000"]
    sections = trace.split("RUN ")[1:]
    expected = [f"{group} {task}" for group in ("initial", "repeat")
                for task in ("loop1", "loop2", "loop3", "recovery")]
    check([s.splitlines()[0] for s in sections] == expected, "OPP run order")
    for run in sections:
        title = run.splitlines()[0]
        check(re.findall(r"rknpu opp (.*)", run) == order, title)
        check(re.findall(r"op=get .*ret=0 after=([\d,]+)", run) ==
              ["700000000,775000", "800000000,800000", "700000000,775000"], title)
        frames("task8/" + title.replace(" ", "/"), 30)
    print("8         8 transitions, 240/240 equal frames, 2 rejected invalid settings, 840 regression frames")


def peripherals():
    samples = table("task6/first-frames.csv")
    check([r["usb"] for r in samples] == ["002", "002", "002", "003", "004"], "USB order")
    for key in ("pid", "sha256"):
        check(len({r[key] for r in samples}) == 5, key)
    check(all(float(r["changed_percent"]) > 10 for r in samples[1:]), "reported scene changes")
    checks = read("task11/verify.txt")
    check(checks.count("640x480") == 3 and "TASK11_ARTIFACTS_OK" in checks, "UVC")
    link = read("task10/receipts.txt")
    check(link.index("link down") < link.index("link up (1000 Mbps, full)"), "link order")
    for side in ("BOARD", "PC"):
        check(f"{side} rx=256 tx=256 missing=0 dup=0 bad=0" in link, side)
    print("6, 10, 11 UVC scene changes and hotplug, bidirectional UDP 256/256 each")


if __name__ == "__main__":
    abi()
    discovery()
    concurrent()
    dvfs()
    peripherals()
