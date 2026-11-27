# InputLine-Linux

[![Linux Build](https://github.com/BlackEntrance/InputLine-Linux/actions/workflows/linux-build.yml/badge.svg)](https://github.com/BlackEntrance/InputLine-Linux/actions/workflows/linux-build.yml)

**Native controller passthrough from Linux to Windows.**

![Status](https://img.shields.io/badge/status-experimental-orange)
![Linux](https://img.shields.io/badge/platform-Linux-FCC624?logo=linux&logoColor=black)
![Windows](https://img.shields.io/badge/host-Windows-0078D4)
![ARM64](https://img.shields.io/badge/architecture-ARM64-blue)
![License](https://img.shields.io/badge/license-GPLv3%2B-blue)
![Steam Input](https://img.shields.io/badge/Steam-Input-171A21?logo=steam)

InputLine-Linux is an independently maintained fork of
[InputLine](https://github.com/Evimore/InputLine), focused on
native controller forwarding from Linux clients to Windows hosts.

Originally developed as part of the StreamPi project, its goal
is to preserve native Steam Controller functionality when
gaming remotely from Linux-based devices.

> This project is currently experimental and under active
> development.

## Why InputLine-Linux?

Traditional game streaming solutions often expose controllers
as generic Xbox-compatible gamepads. While this works for many
games, controller-specific functionality may be lost.

InputLine-Linux aims to preserve native controller functionality,
including Steam Input and physical haptic feedback, by forwarding
controller reports through the existing InputLine protocol.

The controller transport operates independently of the video
streaming solution.

## Architecture

```mermaid
flowchart TD
    A["Steam Controller 2026"]
    B["Linux Client"]
    C["InputLine Protocol"]
    D["Windows InputLine Host"]
    E["USB/IP Virtual Controller"]
    F["Steam Input / Games"]

    A <-->|Bluetooth LE| B
    B <--> C
    C <--> D
    D <--> E
    E <--> F
```

Input reports travel towards the Windows host, while supported
output reports travel back to the physical controller.

## Features

- Native Steam Controller 2026 BLE input forwarding
- Physical haptic output forwarding
- Automatic hidraw device detection
- Optional manual device selection
- ARM64 support
- Pairing with restricted file permissions
- Atomic pairing file updates
- Connection watchdog
- Graceful signal handling
- Unlimited streaming mode
- Independent of the video streaming solution
- Compatible with external process supervision

## Compatibility

| Platform or device | Status |
|---|---|
| Raspberry Pi 5 | Tested |
| Debian 13 ARM64 | Tested |
| Steam Controller 2026 BLE | Tested |
| Windows InputLine Host v0.3.0-beta.10 | Tested |
| Moonlight + Apollo | Tested in StreamPi |
| Linux x86_64 | Planned / not tested |
| Steam Deck | Not tested |
| Other controllers | Not supported yet |

## Getting started

### Requirements

Linux client:

- Linux with Bluetooth and hidraw support
- Steam Controller 2026
- Read/write access to the controller's hidraw device
- C++ compiler, CMake and OpenSSL development libraries

Windows host:

- Compatible InputLine Windows host
- usbip-win2 driver
- Steam for native Steam Input functionality

The Windows host is available from the
[original InputLine project](https://github.com/Evimore/InputLine).

### Build the Linux client

On Debian-based systems:

```bash
sudo apt install git build-essential cmake pkg-config libssl-dev

git clone https://github.com/BlackEntrance/InputLine-Linux.git
cd InputLine-Linux

cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DINPUTLINE_BUILD_LINUX_CLIENT=ON

cmake --build build --target inputline-linux -j4
```

### Pair with the Windows host

Start InputLine on Windows and enable pairing.

```bash
./build/clients/inputline-linux/inputline-linux \
    --host HOST_IP \
    --state "$HOME/.inputline.pairing" \
    pair
```

Enter the pairing code displayed by the Windows host.

### Start controller forwarding

```bash
./build/clients/inputline-linux/inputline-linux \
    --host HOST_IP \
    --state "$HOME/.inputline.pairing" \
    run 0
```

Replace `HOST_IP` with the IP address of the Windows host.

Use Ctrl+C to stop the client.

For additional options, see the
[Linux client documentation](clients/inputline-linux/README.md).

## Observed performance

The following results were observed on a Raspberry Pi 5
connected to a local network:

| Metric | Observed value |
|---|---|
| Controller report rate | 133-134 reports/s |
| Protocol round-trip time | 0.23-0.35 ms |

These measurements describe the tested setup and do not
represent guaranteed end-to-end input latency.

## Known limitations

- Intermittent session timeouts may occur shortly after
  connecting. The underlying cause is under investigation.
- The watchdog exits on connection loss, allowing an external
  supervisor to restart the client.
- Feature report forwarding is incomplete.
- Standalone Lizard Mode management is not implemented.
  The current StreamPi setup uses an external bridge.
- Physical haptics were verified with the initial prototype.
  Full regression testing of the current revision is pending.
- Only a single Steam Controller is supported.
- x86_64 and other Linux distributions require further testing.

## Roadmap

- [x] Native Linux client
- [x] Raspberry Pi ARM64 support
- [x] BLE input forwarding
- [x] Haptic output forwarding
- [x] Automatic controller detection
- [x] Pairing storage improvements
- [x] Connection watchdog
- [ ] Resolve intermittent session timeouts
- [ ] Standalone Lizard Mode management
- [ ] Complete feature report support
- [ ] Linux device permission documentation
- [ ] x86_64 testing
- [ ] Automated GitHub builds
- [ ] Precompiled Linux releases
- [ ] Multiple controller support
- [ ] Additional controller support

## StreamPi

StreamPi is a separate project focused on creating a complete
Linux-based couch gaming experience by combining:

- Moonlight
- Apollo
- InputLine-Linux
- Steam Controller integration
- systemd automation
- Home Assistant integration

InputLine-Linux is designed to remain usable independently
of StreamPi.

## Credits

InputLine-Linux is based on the original
[InputLine](https://github.com/Evimore/InputLine) project
by Evimore and the InputLine contributors.

The original project provides the core protocol, Windows host,
virtual controller implementation and foundational architecture.

The Linux client and Linux-specific integration are maintained
by [BlackEntrance](https://github.com/BlackEntrance).

Additional acknowledgments:

- HIDMaestro
- OpenPuck
- Simple DirectMedia Layer (SDL)
- usbip-win2

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
for the original third-party acknowledgments and notices.

The original project documentation is preserved in
[README.upstream.md](README.upstream.md).

## License

This repository preserves the original InputLine licensing
structure.

| Component | License |
|---|---|
| Core | MIT |
| Apple Shared | MIT |
| iOS Client | MIT |
| Windows Host | GPL-3.0-or-later |
| Windows Installer | GPL-3.0-or-later |
| Linux Client additions | GPL-3.0-or-later |

See [LICENSE](LICENSE), [core/LICENSE](core/LICENSE) and
the respective component licenses.

InputLine-Linux is an independent community project and is
not affiliated with or endorsed by Valve Corporation,
Moonlight, Apollo or the original InputLine maintainers.

Steam and Steam Controller are trademarks of Valve Corporation.
