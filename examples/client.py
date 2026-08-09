#!/usr/bin/env python3
"""Watch GPIO pins for value changes.

Uses the same poll(POLLPRI | POLLERR) pattern as clients written for the
real /sys/class/gpio interface, so it works against both the simulator
and actual hardware.
"""

import argparse
import contextlib
import os
import select
from pathlib import Path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-p", "--pins", nargs="+", type=int, required=True, help="Pins to watch")
    parser.add_argument("-m", "--mount", type=Path, required=True, help="Mount point")
    args = parser.parse_args()

    poller = select.poll()
    watchers: dict[int, Path] = {}
    exported: list[int] = []
    try:
        for pin in args.pins:
            if not (args.mount / f"gpio{pin}").exists():
                (args.mount / "export").write_text(f"{pin}\n")
                exported.append(pin)
            (args.mount / f"gpio{pin}" / "direction").write_text("out\n")

            path = args.mount / f"gpio{pin}" / "value"
            fd = os.open(path, os.O_RDONLY)
            os.read(fd, 16)  # sysfs requires a read before polling for edges
            poller.register(fd, select.POLLPRI | select.POLLERR)
            watchers[fd] = path

        print(f"Listening for events on pins: {args.pins}")
        while True:
            for fd, _ in poller.poll():
                value = os.pread(fd, 16, 0).decode().strip()
                print(f"{watchers[fd]}: {value}")
    except KeyboardInterrupt:
        pass
    finally:
        for fd in watchers:
            os.close(fd)
        # Unexport only the pins this run exported, leave the rest as found
        for pin in exported:
            with contextlib.suppress(OSError):
                (args.mount / "unexport").write_text(f"{pin}\n")


if __name__ == "__main__":
    main()
