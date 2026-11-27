# InputLine Linux Client

Experimental native Linux client for InputLine, enabling Steam
Controller 2026 BLE passthrough to a Windows InputLine host.

## Features

- Native Steam Controller BLE input forwarding
- Physical haptic output forwarding
- Automatic hidraw device detection
- Optional manual device selection
- Secure pairing file permissions (0600)
- Atomic pairing file updates
- Connection watchdog
- SIGINT and SIGTERM handling
- Unlimited streaming mode
- ARM64 support

## Tested environment

- Raspberry Pi 5
- Debian 13 (Trixie), ARM64
- BlueZ 5.82
- Steam Controller 2026 connected via Bluetooth
- InputLine Windows host v0.3.0-beta.10

## Build

Install the build dependencies:

    sudo apt install build-essential cmake pkg-config libssl-dev

From the repository root:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --target inputline-linux -j4

The executable is located at:

    build/clients/inputline-linux/inputline-linux

## Usage

Check host connectivity:

    inputline-linux --host HOST_IP probe

Pair with the Windows host:

    inputline-linux --host HOST_IP --state "$HOME/.inputline.pairing" pair

Start unlimited streaming:

    inputline-linux --host HOST_IP --state "$HOME/.inputline.pairing" run 0

Optionally select a specific HID device:

    inputline-linux --host HOST_IP --device /dev/hidraw0 run 30

The client requires read/write access to the controller's hidraw device.

## Controller detection

The client currently supports the following Bluetooth device:

- Vendor ID: 28DE (Valve)
- Product ID: 1303
- Bus: Bluetooth

## Known limitations

- Experimental implementation.
- Single controller support.
- Feature reports are not fully implemented.
- Lizard mode management currently requires an external solution.
- Intermittent session timeouts have been observed.
- Automatic reconnection requires an external process supervisor.
- Multiple matching devices require manual selection if the
  automatically selected device is not the intended controller.

## Observed performance

On a local wired network with the tested Raspberry Pi setup:

- Approximately 133-134 controller reports per second
- Approximately 0.23-0.35 ms protocol round-trip time

These values are observations, not end-to-end latency guarantees.

## Connection recovery

The client exits with a non-zero status when a HID read error or
connection watchdog timeout occurs.

A process supervisor such as systemd can restart the client.

## Development

This client reuses the existing InputLine core and link protocol.
No Windows host or wire protocol modifications are required by
this implementation.

Developed as part of the StreamPi project, an experimental
Raspberry Pi gaming streaming setup using Moonlight, Apollo,
native controller forwarding and Home Assistant integration.

## Linux device permissions

The client requires read/write access to the Steam Controller
hidraw device.

If access is denied, install the provided udev rule:

```bash
sudo install -m 0644 \
    clients/inputline-linux/udev/70-inputline-linux.rules \
    /etc/udev/rules.d/70-inputline-linux.rules

sudo udevadm control --reload-rules
```

Disconnect and reconnect the controller.

The rule grants access to the active local desktop session
using uaccess.

For headless systems or background services, additional
device-specific group permissions may be required.

Do not run the client as root or grant unrestricted access
to all hidraw devices.
