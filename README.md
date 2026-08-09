![status](https://github.com/krjakbrjak/gpio-sysfs-simulator/actions/workflows/build-tests.yml/badge.svg)

# GPIO Sysfs Simulator with libfuse

## Overview

This project provides a GPIO Sysfs simulator implemented in C++ using the libfuse library. It creates a user-space filesystem that emulates the Linux GPIO sysfs interface, allowing you to simulate GPIO pin operations on a desktop or development machine. This is especially useful for development, testing, and experimentation when you do not have access to actual embedded hardware.

## Features

- **Filesystem Operations:** Implements the key filesystem operations required for GPIO sysfs simulation:
  - `getattr`: Retrieve file and directory attributes.
  - `readdir`: List the contents of directories.
  - `read`: Read data from files.
  - `write`: Write data to files.
  - `poll`: Notify the kernel when files are modified, enabling event-driven monitoring.

- **Asynchronous Monitoring:** Changes to `value` and `direction` are signalled as `POLLPRI | POLLERR`, exactly like the real sysfs interface, so clients written for actual hardware work unmodified. `POLLIN`-based clients using `poll` or `epoll` are supported as well.

- **Dynamic Pin Management:** Writing a pin number to `/export` creates new entries in the simulated filesystem, mimicking the behavior of the Linux kernel. Writing a pin number to `/unexport` removes those entries.

- **Sysfs Error Semantics:** Invalid operations fail with the same errors as the real interface: exporting an exported pin returns `EBUSY`, unexporting an unknown pin or writing malformed input returns `EINVAL`, and writing the value of an input pin returns `EPERM`.

## Getting Started

### Prerequisites

- C++23 compiler (GCC 14 or newer)
- CMake
- Meson and Ninja (required for building libfuse)
- pkg-config
- fuse3 (provides the setuid `fusermount3` helper needed to mount as an unprivileged user)

Install the dependencies (example for Debian-based systems):

```sh
sudo apt install ninja-build meson pkg-config fuse3
```

### Build the Project

```sh
cmake -B build -S . -DCMAKE_INSTALL_PREFIX=$(pwd)/build/INSTALLDIR
cmake --build build --parallel
```

### Run the Simulator

```sh
export LD_LIBRARY_PATH=$(pwd)/build/INSTALLDIR/lib
$(pwd)/build/INSTALLDIR/bin/gpio-sysfs-simulator <mount-point>
```

This command mounts the simulated GPIO sysfs filesystem at `<mount-point>`. You can then use standard sysfs operations to export/unexport pins and manipulate their state.

The simulator logs pin operations via spdlog. Run it in the foreground with `-f` to see the output, and set the `SPDLOG_LEVEL` environment variable to adjust verbosity:

```sh
SPDLOG_LEVEL=debug $(pwd)/build/INSTALLDIR/bin/gpio-sysfs-simulator -f <mount-point>
```

## Examples

**Asynchronous Monitoring:**  
Use the provided [client.py](./examples/client.py) script to monitor pin changes. It polls for `POLLPRI | POLLERR` and re-reads the polled descriptor, the same pattern used with the real `/sys/class/gpio` interface, so it works against actual hardware too:

```sh
python3 examples/client.py --pins 1 2 3 4 -m <mount-point>
```
