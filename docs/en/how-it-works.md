[简体中文](../how-it-works.md) · **English** · [Home](../../README.en.md)

# From a USB interface to native AirDrop

Adding a model to the installer changes which devices it recognizes. To make AirDrop work, the nekodrop AWDL engine needs to exchange data with the AIC radio. Once a transfer is over, Windows needs to regain control of the adapter.

## Implementation and checks

| Stage | Method | What to verify |
| --- | --- | --- |
| Identify the device | The [read-only inspection tool](../../aicradio/tools/inspect_usb.py) reads the USB descriptors. | The device reports `368B:8D81`, `REV_0100`, `MI_02`, configuration 1, alternate setting 0 and three bulk endpoints (01 / 81 / 02) with a maximum packet size of 512 bytes. |
| Take control | The [controller](../../aicradio/custom/control.ps1) checks the wired connection, the vendor driver and exclusive access to the device. | Only the Wi-Fi interface is temporarily bound to WinUSB. Bluetooth stays on BTHUSB. |
| Communicate with the device | [main.c](../../aicradio/main.c) and [wire.h](../../aicradio/wire.h) validate firmware responses and device information. | The firmware reports the expected version before the corresponding initialization sequence begins. |
| Configure the radio | [listen.h](../../aicradio/listen.h) sets and checks the channel. | The device confirms the active channel and receives AWDL discovery messages from the peer. |
| Discover peers | [bridge.h](../../aicradio/bridge.h) connects to the original `awdld` running on the PC. | The upstream engine receives discovery information and `awdl0` gets a usable link-local IPv6 address. |
| Start the service | The [desktop patch](../../patches/nekodrop-aic.patch) connects the AIC session to the upstream core. | Bluetooth discovery and Bonjour services start, the PC appears on the peer and a transfer request opens the confirmation dialog. |
| Verify a transfer | Manually check the destination, send a non-sensitive test text file and send it back unchanged. | The peer acknowledges the transfer, the received file exists and its contents match the original byte for byte. |
| Release the device | Release the adapter in the main window or quit the custom client. | Wi-Fi and Bluetooth are back in working order and the temporary driver package and certificates have been removed. |

## Why the iPad and iPhone presets use different channels

The adapter uses one channel at a time. In this setup, transfers worked in both directions with the iPhone on channel 149 and the iPad on channel 6. When an Apple device is connected to a router, it may listen for AWDL traffic only during certain intervals. An early implementation added a fixed delay and often missed those intervals.

[peer_time.h](../../aicradio/peer_time.h) analyzes the listening intervals advertised by the peer. The driver tracks recent activity for the current transfer separately so broadcasts from other devices do not count as evidence that the intended peer is still listening. Asynchronous USB reads let the backend keep handling requests from the local protocol engine while it waits for new radio traffic. In the final tests, the iPad stayed connected to the home Wi-Fi network throughout transfers in both directions.

## Why the PC can remain invisible after the firmware reports completion

A successful USB submission, a radio acknowledgment, a visible AirDrop service and a saved file each establish something different. In early discovery-only tests, the firmware acknowledged every submission, but that left open whether the phone received the broadcasts or established a connection. Check the following in order.

1. Verify that the controller is keeping the session alive and `awdl0` is ready.
2. Confirm that the engine has started listening and discovering peers. The `ready` state alone does not establish that the engine can receive files.
3. Check whether the peer's connection request reached the application and a receive prompt appeared. Service discovery and the connection handshake are separate steps.
4. Check the final `stored` status, the success acknowledgment on the sending side and the file contents. A progress bar at 100% alone is insufficient.

## How the client integrates with nekodrop

The original executable, installed LAN mode and user configuration can stay unchanged. The custom client keeps its own settings, history and instance identifiers. Buttons on the radar screen ask the local controller to acquire or release the device. The core starts the AirDrop engine only when the status file is current, the session owner matches the expected process and the session is ready. Channel switching is locked during transfers. A standard user process handles files and user interaction. A separate, controlled step uses administrator privileges to bind the device.

The [test results](results.md) list the transfer directions verified at each stage. Related upstream discussions cover [another adapter in the same family (#630)](https://github.com/zheznanohana/nekodrop/issues/630) and [channel selection (#590)](https://github.com/zheznanohana/nekodrop/issues/590). The adapter in #630 has vendor ID `A69C`. The adapter tested here has vendor ID `368B`.
