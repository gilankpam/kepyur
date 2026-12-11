# Windows: turn off USB power saving for the adapter

On Windows the adapter (TP-Link Archer T4U v3, RTL8812BU) kept **disconnecting and reconnecting**: the
Windows "device unplugged / plugged in" sound every 10–20 seconds, while watching and after closing kepyur.
The cause is Windows' USB power saving, not kepyur. Turning two power-plan settings off stops it.

## What was found (2026-12-11)

- Windows device events (`Win32_DeviceChangeEvent`) and the adapter's own last-arrival time
  (`DEVPKEY_Device_LastArrivalDate`) showed the adapter re-enumerating every 10–20 s **with no program using
  it at all**: 7 times in 2 minutes. During watching, each drop also broke the stream (kp_live then reopens it).
- Ruled out: a browser tab holding the adapter (kp_live could always open it), libusb's reset at open (on WinUSB it
  only resets the pipes), the driver (WinUSB, one device entry), and WinUSB's own idle suspend (not enabled).
- The power plan (Balanced) had **USB 3 Link Power Management: Moderate power savings** and **USB selective
  suspend: Enabled** (hub suspend timeout 50 ms). When the link goes quiet, Windows puts USB 3 into its low-power
  link states (U1/U2) or suspends the port, and this Realtek chip loses the link and re-enumerates.
  It can also come back at USB 2, where it streams 5 MS/s at most.
- After turning both off: **0 disconnects in 90 s idle and 0 in 125 s of scanning and streaming** (before: one
  every 10–20 s).

## The settings

Both are in the power plan, under **USB settings**, each with a value for plugged in and on battery:

| Setting | Was | Now | GUID |
|---|---|---|---|
| USB 3 Link Power Management | Moderate power savings | **Off** | `d4e98f31-5ffe-4ce1-be31-1b38b384c009` |
| USB selective suspend setting | Enabled | **Disabled** | `48e6b7a6-50f5-4782-a5d4-53bb8f07e226` |

USB settings subgroup: `2a737441-1930-4402-8d77-b2bebba308a3`.

### Where to find them by hand

The Windows 11 Settings app does not show them. Use the old Control Panel:

1. Press `Win + R`, type `control powercfg.cpl`, Enter.
2. Next to the plan in use (e.g. Balanced): **Change plan settings** → **Change advanced power settings**.
3. Open **USB settings**:
   - **USB selective suspend setting** → *On battery*: Disabled, *Plugged in*: Disabled.
   - **USB 3 Link Power Management** → *On battery*: Off, *Plugged in*: Off.
4. **OK**.

Many laptops hide these: USB 3 Link Power Management nearly always, and on some (this one) the whole
**USB settings** group is missing from the list. To make them show, run once in PowerShell **as administrator**
(Start → type PowerShell → *Run as administrator*), then close and reopen Power Options:

```powershell
powercfg /attributes 2a737441-1930-4402-8d77-b2bebba308a3 d4e98f31-5ffe-4ce1-be31-1b38b384c009 -ATTRIB_HIDE
powercfg /attributes 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 -ATTRIB_HIDE
```

This only changes what the dialog lists, not the values. Without administrator rights it says "You do not have
the permissions required"; the `powercfg /set...` commands below need no administrator rights and work either way.

### Or with commands (what was run here)

```powershell
powercfg /setacvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 d4e98f31-5ffe-4ce1-be31-1b38b384c009 0
powercfg /setdcvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 d4e98f31-5ffe-4ce1-be31-1b38b384c009 0
powercfg /setacvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
powercfg /setdcvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
powercfg /setactive SCHEME_CURRENT
```

Check them (hidden settings included):

```powershell
powercfg /qh SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3
```

### Undo

The same commands with the old values: `2` (Moderate) for Link Power Management, `1` (Enabled) for selective
suspend.

## Notes

- The settings belong to **one power plan**. Switching to another plan (e.g. High performance) needs them set
  there too. The Windows 11 *Power mode* slider (Settings → System → Power) does not change them.
- Cost: USB devices use slightly more power when idle, so a little less battery life unplugged.
- Still dropping after this? Next suspects: power (the adapter draws a lot at USB 3: try another port, or a
  powered hub) and the cable or extension. Device Manager → *Universal Serial Bus controllers* → each
  *USB Root Hub* → *Power Management* → untick *Allow the computer to turn off this device to save power* is a
  further step, not needed here.
- Every machine that runs kepyur with adapters on Windows needs this, so it matters doubly with several
  adapters (docs/WINDOWS-MULTI-ADAPTER.md).
