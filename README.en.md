[![Switch to Simplified Chinese](assets/zh.svg)](README.md) &nbsp; **English** · [Build](docs/en/build.md) · [Results](docs/en/results.md) · [Releases](https://github.com/SAMY0913/nekodrop-aic8800d80/releases)

![nekodrop × AIC8800D80 · AirDrop on Windows](assets/header.svg)

# AirDrop on Windows with an AIC8800D80 USB adapter

This project adds an AIC radio backend to [nekodrop](https://github.com/zheznanohana/nekodrop). iPhone and iPad users send and receive files through the built-in AirDrop share sheet. The Windows client uses nekodrop's native GPUI radar. Transfers succeeded in all four directions across the prototype and desktop builds on one Windows 10 PC.


**[v0.2.0](CHANGELOG.md)** · Click the tray icon once to bring the window forward. Choose **Save folder** beside **All history** to change where files are received. On specific USB failures, the controller can restart the Wi-Fi interface and retry once. [Recovery limits](docs/en/recovery.md)
[Hardware](#check-the-hardware-id) · [How it works](docs/en/how-it-works.md) · [Build](docs/en/build.md) · [Test results](docs/en/results.md) · [Recovery](docs/en/recovery.md)

> [!IMPORTANT]
> Independent experimental port. The release contains source and a desktop patch. Only **USB 368B:8D81, REV_0100, Wi-Fi interface MI_02** was tested. Adapters sold under the same chipset name can have different IDs, firmware or interfaces. Upstream nekodrop does not bundle this port.

> [!WARNING]
> Running the radio temporarily switches the Wi-Fi driver and requires administrator approval. Keep wired Internet access, back up the vendor driver and read the [recovery guide](docs/en/recovery.md) first. The channel presets were developed for tests in mainland China. Follow local radio rules. Leave Secure Boot and driver signature enforcement enabled. Do not force a match on other devices.

## Check the hardware ID

In Device Manager, select the wireless adapter and open **Properties → Details → Hardware Ids**.

| Component | Tested configuration |
| --- | --- |
| Windows | Windows 10 x64, build 19045 |
| Wi-Fi | `USB\VID_368B&PID_8D81&REV_0100&MI_02` |
| Bluetooth | `MI_00` on the same composite device, managed by Windows BTHUSB |
| Driver | AIC 6.40.60.312, service `aicusbwifi` |
| Firmware | LMAC `06090101`. The backend also checks the MAC and PHY versions |
| Network | Wired Internet on the PC and disconnected AIC Wi-Fi at startup |
| Apple devices | Built-in AirDrop. No companion app required |

Run these read-only checks as a standard Windows user. The USB utility reads descriptors without changing drivers or saving device serial numbers.

```powershell
python -B .\aicradio\tools\inspect_usb.py
python -B -m unittest discover -s .\aicradio\tools
```

Stop if the IDs, interfaces or endpoints differ. Matching descriptors only establish the physical layout. Verify actual transfers on both ends.

## Why a separate radio backend?

Ordinary Wi-Fi and Bluetooth support does not establish that the adapter can handle Apple Wireless Direct Link (AWDL). On the test PC, the stock Windows networking interfaces did not provide the full set of operations nekodrop needed.

1. The AIC backend temporarily uses WinUSB on the Wi-Fi function. Bluetooth and the composite parent keep their original bindings. The backend checks the device, selects the channel and manages queues and cleanup.
2. The radio_link v3 interface connects the backend to the original `awdld.exe`. Existing components handle Bluetooth discovery, IPv6, Bonjour, transfer prompts and files. The GPUI patch adds controls to start a session, change channels and release the adapter.

```mermaid
flowchart LR
    A["iPhone / iPad"] <-->|AWDL| B["AIC8800D80 · MI_02"]
    B <-->|WinUSB| C["AIC radio"]
    C <-->|radio_link v3| D["awdld"]
    D <-->|awdl0 / IPv6| E["nekodrop AirDrop engine"]
    E <--> F["GPUI radar and prompts"]
    F --> G["Session controller"]
    G --> C
```

See the [implementation notes](docs/en/how-it-works.md) or follow the [build guide](docs/en/build.md) for the pinned upstream revision.

## Using the desktop client

1. Build a separate local installation and start `nekodrop-aic.exe` as a standard user. Keep manual approval enabled.
2. Choose **iPhone · 149** or **iPad · 6** above the radar. These are channel presets from the test setup. Check the local program and script paths before approving elevation. Wait for the adapter to become ready.
3. On an Apple device, use Share → AirDrop, choose the name displayed on the PC and accept the request on Windows. To send from Windows, enable Everyone for 10 Minutes on the receiving device, select the correct peer and choose a file.
4. After the transfer finishes, select **释放网卡** (release adapter). Closing the panel may leave the app in the tray. Wait until the vendor driver is back.

The desktop controls in this build use Chinese labels. This English guide covers the project documentation.

## Verified results

| Direction | Result | Evidence |
| --- | --- | --- |
| iPhone → PC | Passed | Live Photo received in GPUI and an approximately 80 MB video tested on the standalone backend |
| PC → iPhone | Passed | Text file received from GPUI and a playable 40 MB video from the standalone build |
| iPad → PC | Passed | Two 14,269,006-byte PNG transfers with matching hashes |
| PC → iPad | Passed on standalone backend | Text round trips matched byte for byte. This direction still needs a retest in the final GPUI build |

**Throughput varies by direction.** The standalone build received an approximately 80 MB video from iPhone in 29–30 seconds. Sending about 40 MB to iPhone took roughly 103 seconds. The 2 GiB test ran on local loopback only. See [measurements and limitations](docs/en/results.md).

## License and participation

[GPL-2.0-only](LICENSE) with the upstream GPUI exception for the applicable desktop code. See [attribution](NOTICE.md), [contributing](CONTRIBUTING.md), [security](SECURITY.md) and the [changelog](CHANGELOG.md). No vendor drivers, firmware, signing credentials, personal media or stock installer are bundled. This is independent of Apple, AIC and upstream nekodrop.

Include the OS build, redacted USB hardware ID, driver version, channel, direction and failing step in reports. Remove serial numbers, device names, personal files and account information first.
