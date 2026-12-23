[简体中文](../recovery.md) · **English** · [Home](../../README.en.md)

# Preflight checks and recovery

## Check that the PC is suitable for testing

- Use a local Windows session with a working wired adapter and a default IPv4 route. Avoid testing on a remote PC if the target Wi-Fi adapter is your only connection to it.
- Save your work and make sure you can restore the vendor driver locally. Obtain a matching driver from the hardware vendor in advance and keep an offline copy. You can also export the current driver by following [Microsoft's PnPUtil documentation](https://learn.microsoft.com/windows-hardware/drivers/devtest/pnputil-command-syntax).
- Connect only one matching adapter. Check its hardware ID, revision, interfaces on the composite device, device status and driver backup. Run the desktop client as a standard user. Keep the deployment directory out of shared, writable locations and avoid builds from unknown sources.
- The local `files.json` checks file consistency. It provides no independent publisher signature. Repeat the checks when the device, driver or installation directory changes. Never edit hashes or device IDs to make the checks pass.

## What changes on the PC

Clicking a channel button triggers a Windows elevation prompt. The controller asks Windows to bind `MI_02` temporarily to the built-in WinUSB driver. The script creates a short-lived code-signing certificate on this PC to sign the locally generated driver binding catalog. During installation, it temporarily adds the certificate to the machine's `Root` and `TrustedPublisher` stores. It uses the thumbprint recorded for this session to remove the temporary certificate and its private key. Keep system signature verification and Secure Boot enabled.

The binding excludes the `MI_00` Bluetooth interface and the composite parent device. The vendor package stays in the Windows driver store. The AWDL daemon creates a temporary `awdl0` interface. The interface should disappear on exit, though Windows may retain the Wintun driver package. Check the device and file manually before accepting a transfer. Leave automatic acceptance disabled for unfamiliar requests.

## End a session normally

1. Wait for the transfer to show as complete, then click **释放网卡** (Release adapter). Minimizing or closing the panel may leave the client running in the system tray.
2. Wait for the status to return to standby before unplugging the adapter or starting another version. In Device Manager, check that Wi-Fi is back on `aicusbwifi`, Bluetooth is still on `BTHUSB` and there are no yellow warning icons.
3. If something goes wrong, check the recovery status at the end of the local `aic\build\last-session.txt` file first. Keep the full log out of public repositories.

## Recover after an interruption

First confirm that the original process has stopped sending and receiving and that the normal recovery procedure has ended. Run only one recovery task at a time. If the device is still bound to this project's temporary WinUSB package, review the [restore.ps1](../../aicradio/tools/restore.ps1) file from your own build. Run that copy only from the original deployment directory. The script targets the temporary INF by its exact hash and rechecks the vendor driver binding. Use an elevated PowerShell 7 session if the temporary package needs to be removed.

~~~powershell
# Run from the local custom deployment directory. Keep the adjacent build and vendor directories in place.
.\aic\tools\restore.ps1
~~~

If a version or checksum does not match, stop the automated procedure. Use Device Manager to identify the Wi-Fi interface and select the signed vendor driver from your local backup. Do not delete unrelated OEM drivers, uninstall the composite parent device or disable Bluetooth. Contact the hardware vendor for help if needed.
