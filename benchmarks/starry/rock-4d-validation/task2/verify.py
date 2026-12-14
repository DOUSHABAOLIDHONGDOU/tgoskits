"""Audit the published observations offline. This script never talks to a board."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def check(condition, name):
    if not condition:
        raise ValueError(name)


def abi():
    records = dict(s.split("\n", 1) for s in read("receipts.txt").strip().split("\n\n"))
    check("errno=92" in records["before-probes"], "SO_LINGER regression")
    check("accepted socket inherits zero linger" in records["final-probes"], "inheritance")
    for tag in ("final-daemon", "final-repeat"):
        log = records[tag]
        check(log.count("\n/rock4d_check\n") == 2 and log.count("The daemon has been stopped") == 2
              and "R4_DAEMON_TWO_ROUNDS_PASSED" in log, tag)
    check("closing a listener resets its unaccepted probe" in records["final-probes"], "queue")
    print("PASS task 2: checked archived results")


if __name__ == "__main__":
    abi()
