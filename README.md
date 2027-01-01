# razer-kvm-fix

Fixes Razer mouse buttons that stop working on a Mac after a KVM switch from a Windows PC running Razer Synapse.

If you share a Razer mouse and Mouse Dock Pro between a PC and a Mac, you may find that custom bindings such as play/pause or the scroll wheel mode toggle work on the PC but do nothing on the Mac. This small background helper makes them work again within a few seconds of switching.

## Why it happens

Synapse puts the dock and the mouse in *driver mode*. In that mode Synapse handles the buttons, and the bindings saved on the mouse are ignored. A KVM cuts the USB connection before Synapse can switch them back to *normal mode*, so the Mac gets a mouse that is waiting for Synapse.

The helper waits for the dock to connect to the Mac, then sets the dock and the mouse to normal mode. Synapse turns driver mode back on when you return to the PC, so nothing changes there.

After a switch, the dock may also light up on the Mac even though you turned its light off in Synapse. If the brightness saved on the dock is 0, the helper turns the light off again during the first minute after the dock connects. If you use the dock's light, the helper leaves it alone.

## Requirements

- A Mac and a Razer Mouse Dock Pro (USB ID `1532:00a4`)
- Your bindings saved to the mouse's onboard memory in Synapse
- Xcode or Apple's Command Line Tools (the installer offers to install the tools if they are missing)

Tested with a Basilisk V3 Pro 35K on macOS 27.2.1 (Apple silicon). Other mice paired with the same dock may work but have not been tested.

## Install

On the Mac, with the KVM switched to it:

```sh
git clone https://github.com/DervexDev/razer-kvm-fix.git
cd razer-kvm-fix
./install.sh
```

It does not need `sudo`. The installer prints the modes and the dock's light before and after. If you have this problem, you should see something like:

```
Before:
dock:  DRIVER mode (onboard bindings ignored)
mouse: DRIVER mode (onboard bindings ignored)
light: off

After:
dock:  normal mode (onboard bindings work)
mouse: normal mode (onboard bindings work)
light: off
```

You can delete the cloned folder afterwards, but keep it if you want `uninstall.sh` at hand.

## Troubleshooting

Show the current modes and the dock's light without changing anything:

```sh
~/Library/Application\ Support/razer-kvm-fix/razer-kvm-fix status
```

See what the helper has done:

```sh
cat ~/Library/Logs/razer-kvm-fix.log
```

- **Both are in normal mode, but the buttons do nothing.** The mouse may be on a different onboard profile. Press the profile button on the underside to cycle through them, and check in Synapse that the bindings are saved to that profile.
- **The mouse is "asleep or not connected".** Move it. The helper keeps trying until the mouse answers.
- **"Mouse Dock Pro not found".** The helper only supports the dock. It does nothing for a mouse connected by cable or through its own USB dongle.

## Uninstall

```sh
./uninstall.sh
```

This removes the helper, its login item and its log.

## Limitations

- Do not use it together with Synapse for Mac. Synapse needs driver mode, and this helper turns it off.
- It only sets the mode to normal and, if the dock's saved brightness is 0, turns the dock's light off. It does not change bindings, profiles, firmware or the lighting settings saved on the dock.

## Credits

The USB report format is documented by the [OpenRazer](https://github.com/openrazer/openrazer) project.

This project is not affiliated with or endorsed by Razer Inc. Razer, Basilisk and Synapse are trademarks of their owners. Use it at your own risk.

## License

[MIT](LICENSE)
