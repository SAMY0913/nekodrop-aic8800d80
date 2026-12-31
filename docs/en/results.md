[简体中文](../results.md) · **English** · [Home](../../README.en.md)

# Hardware test results and known limitations

Tests took place on 2026-12-23. The results below cover several development stages on the same Windows 10 PC with the same AIC8800D80 USB adapter. The Apple devices used the built-in AirDrop feature. This summary draws on the original test records. Received files, personal identifiers and raw system logs were kept private.

## Custom GPUI client

| Test | File | Result |
| --- | --- | --- |
| iPhone → PC, channel 149 | One Live Photo | The image and video totaled 6,181,954 bytes. The receive phase took about 2.6 seconds. |
| PC → iPhone, channel 149 | 45 bytes of plain text | The PC received a success acknowledgment and the text was checked manually on the phone. |
| iPad → PC, channel 6 | 14,269,006-byte PNG | Both saved copies had the same SHA-256 hash as the original received earlier. |
| PC → iPad, channel 6 | Still to be retested in the final GPUI client | This direction worked with the standalone backend, as documented below. |

The two transfers from the iPad took 94.3 and 103.9 seconds. The second test used the receive batching settings from the iPhone tests. This did not improve speed, so the change was reverted. The client now opens images in the default system viewer from a background thread to avoid UI reentrancy. The vendor Wi-Fi driver and Bluetooth were checked again after closing the session.

## Standalone backend during development

| Test | Result |
| --- | --- |
| iPad connected to home Wi-Fi throughout | The 14,269,006-byte PNG decoded fully and all 876 PNG chunks passed their CRC checks. |
| PC → iPad → PC | Two round trips of 109 bytes each. Both returned files matched the originals byte for byte. |
| iPhone → PC | A video of 80,268,800 bytes took 29.93, 30.28 and 29.04 seconds across three runs. |
| PC → iPhone | A video of 39,978,600 bytes took 103.04 seconds, about 0.39 MB/s. |
| iPhone sending the same synthetic sample back | After optimization, the transfer took 11.47 seconds and the SHA-256 hashes matched. |
| Local IPv6 loopback | The 2,158,799,560-byte MP4 had matching hashes in both directions. The test used neither a phone nor a wireless adapter. |

The three copies of the real-world video received from the iPhone had identical file sizes but different hashes. The differences were confined to one H.264 supplemental enhancement information (SEI) unit. All 749 decoded video frames and the compressed data in both audio tracks were identical. This result does not guarantee byte-for-byte preservation of every original file.

## Limits of the evidence

- Seeing AWDL broadcasts or firmware completion records alone does not establish that the peer discovered the PC.
- The 80 MHz mode involved more aggregated frames. Performance remained poor after support for splitting those frames was completed, so the UI does not offer this preset.
- A firmware query timed out after the first driver switch. Windows may take tens of seconds to recognize the vendor driver again. Avoid clicking the button repeatedly.
- The iPad briefly retained an old entry in its device list. To verify the transfer path, check the intended destination, confirm that a request appears on the PC and verify the received file.
- These results do not establish compatibility with every firmware version or every USB product sold under the same name. Sustained large-file transfers remain unverified. No 2 GiB wireless transfer was tested with a phone.

## Verification of the published source

The desktop patch was applied to the pinned upstream commit. The Rust GPUI client, C radio program and Rust controller were rebuilt on Windows. Verification included local staging checks for both modes, USB descriptor inspection, two Python descriptor tests, three device catalog tests, seven custom Rust tests and the radio program's offline self-test.

The public version adapts the vendor driver directory lookup and removes personal paths and unnecessary debugging branches. The driver switch requiring administrator privileges and the full phone transfer workflow were not repeated with this staged build.

## Local validation for 0.2.0

A simulated tray click 130 ms after closing the old window left it closed after 3.5 s. The new window took about 2.2 s to appear on the first attempt under heavy disk load, then 79, 93 and 77 ms on subsequent attempts. These measurements stop at window visibility.

The development PC received 1,598,905 bytes from an iPhone before an early build disconnected. After further controller changes, a separate idle session on channel 149 lasted 10 min 31 s. Firmware confirmed all 5,345 submissions. Manual release restored the stock driver. The idle run involved no additional file transfer or hardware reset. Offline replay does not prove recovery after a reboot.
