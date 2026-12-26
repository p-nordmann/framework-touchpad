# Framework Touchpad 1.0

An Ubuntu 26.04 amd64 utility for the Framework 13 Pro with the built-in PixArt 093A:1343 touchpad, GNOME 50 and Wayland. The interface and the GNOME 50 helper are compiled C. The local settings service uses Ubuntu's Python 3 and standard GNOME tools. The app works without a browser, network service or account.

## Build from source

On Ubuntu amd64, follow the build instructions below. The command `make package` creates the installable package and portable scripts in `dist/`. The source tree includes the Framework Gentle reference curve. Local snapshots and build output are excluded from Git by default.

## On the current laptop

From the folder containing the package, run

```sh
sudo apt install ./framework-touchpad_1.0.0_amd64.deb
framework-touchpad
```

You can launch **Framework Touchpad** from Applications. The app never edits shell startup files.

* If the previous fwcurve helper is active and WSF handles scrolling, use **Pointer → Load Framework Gentle → Apply to desktop** immediately. If the file already matches, the action reads **Reapply to desktop**. Check for confirmation. No rebuild or logout is needed for routine edits.
* For a fresh install, an inactive helper or the new built-in scroll control without WSF, use **Setup → Set up**. It installs or updates the per-user helper. Save work and sign out and back in once. Avoid running Set up on every launch. Run `framework-touchpad-ctl verify` after login.
* A pre-existing valid curve is kept during setup. Missing or invalid data defaults to Gentle. Any damaged file is backed up alongside the curve. If an old patched Mutter is still in use, the setup check stops. Use the distribution version of Mutter before enabling this helper.
* **Scrolling → Use 0.25× → Apply scrolling** sets a suggested vertical factor. This is a starting point. Try a short drag in the numbered test area, then repeat in Files and the browser. Adjust in 0.05 increments. 1.00 means unscaled. No change is made to horizontal scrolling, pinch, click force or natural scrolling.
* **Disable integration** removes the per-user helper configuration. Sign out and back in. It leaves Wayland Scroll Factor (WSF) settings alone.

## Tuning and recovery

Framework Gentle is the original gentler 34-point curve with step 0.30. The fourth output is 0.31392. Adjust a point vertically or use the input and output controls. The first point stays at zero. Turn off zoom to inspect the whole curve. **Discard edits** restores the saved file in the editor. **Undo last apply** switches to the preceding valid pointer curve even after a restart. It does not roll back scrolling. If you change the file outside the editor, click **Setup → Reload from disk** before continuing. Reload discards previews.

The app reads both [Motion] and [Curve] from `~/.config/framework-gnome50-curve/curve.ini` and uses [Motion] for new curves. XDG_CONFIG_HOME is respected. Applying replaces this single-purpose file with a normalized curve. Keep unrelated settings in separate files. The helper accepts 2 to 64 points. The built-in preset is separate from the editable file. A rejected apply restores the previous file and attempts to reapply it. If the old setting cannot be confirmed, check status.

## USB or a private Git repository

1. After applying your settings, choose **Setup → Export setup**. A new Framework-Setup folder appears in Downloads. The export contains the .deb with source inside, checksum, this guide, setup.sh, recipes and personal.ini. The profile contains only the saved points and any detected vertical factor. Inspect it before copying. The export excludes credentials, unrelated dotfiles, Trod itself, WSF, application packages and OS dependencies.
2. Copy the whole folder to a USB drive or commit it to your private setup repository. Run `bash setup.sh capture` inside that folder to update only personal.ini later. It replaces that snapshot. To refresh the .deb after a package upgrade, export a new folder. The checksum detects accidental package corruption and is not an authenticity signature.
3. On the next Framework, use a terminal in that folder inside GNOME Wayland and run `bash setup.sh install`. Only apt asks for sudo. The script works from a no-execute USB mount. Ubuntu may need network access for missing dependencies. If you want an entirely offline reinstall, test this on the target Ubuntu image with its dependencies already present.
4. Sign out and back in, then run `bash setup.sh restore` in the same folder and `bash setup.sh verify`. Restore applies the snapshot over your current curve and then sets its vertical factor if present. A scroll error is reported separately. **Load personal** subsequently previews the imported pointer curve. **Framework Gentle** remains available.
5. The folder is one touchpad module. Keep other machine settings or Trod recipes alongside it. The installer does not execute unrelated scripts on removable media.

## Trod

Use **Setup → Install Trod recipes** or `framework-touchpad-ctl recipes`. This copies recipes/framework.recipe to the user's Trod recipes directory, preserving differently edited copies. With Trod installed, run `trod check`, then Ctrl+G and search for Framework. Run the install and restore recipes from the portable folder. For a first installation through Trod, import the recipes folder first. Install and verify are separate steps across the logout boundary. The Gentle recipe lets you skip the optional scrolling step.

For a USB copy of Trod itself, use its **Put trod on a USB key** recipe. See [Trod](https://trod.sh/) for documentation. No API key or Jev setup is needed by these recipes.

## How it works

The package has no installation hooks that change the session. GNOME 50 activation uses a per-user systemd drop-in for GNOME Shell, a preflight check and a small LD_PRELOAD library at `~/.local/share/fwcurve/fwcurve.so`. This is a workaround. It leaves Ubuntu-managed Mutter binaries intact. It can require retesting after GNOME changes. The helper requests custom libinput motion for the matching touchpad. A live acceptance report matches the Shell PID and curve fingerprint, and does not prove a specific subjective feel. The GNOME 51+ native path is gated on available settings, applies pointer settings to all touchpads and has no built-in scroll fallback. That path has not been tested on a GNOME 51 desktop.

When libwsf_preload.so is mapped, the app uses [WSF](https://github.com/daniel-g-carrasco/wayland-scroll-factor) to set only the vertical factor. It does not run WSF enable, repair or disable. If WSF is absent, the new GNOME 50 helper can scale vertical axis values on this touchpad. Scaling preserves stop events. It does not synthesize momentum or change mouse wheels. A saved factor is not a measurement of actual scroll travel. [Libinput's explanation of kinetic scrolling](https://wayland.freedesktop.org/libinput/doc/latest/faqs.html#kinetic-scrolling-does-not-work) describes the role of individual applications.

## Troubleshooting and removal

```sh
framework-touchpad-ctl status
framework-touchpad-ctl verify
framework-touchpad-ctl gentle
framework-touchpad-ctl undo
```

If a session fails to start after activation, switch to a text console with Ctrl+Alt+F3 and sign in as the same user. Run `/usr/bin/framework-touchpad-ctl disable` and sign in to GNOME again. If the package has already been removed, use `/usr/bin/python3 -I ~/.local/share/fwcurve/fwcurve.py undo`. To uninstall normally, disable first, log out and back in, then run `sudo apt remove framework-touchpad`. User presets and manually installed Trod recipes are retained.

## Rebuild on Ubuntu amd64

Copy the installed source folder `/usr/lib/framework-touchpad` to a writable working directory or use the source archive. Install build-essential, pkg-config, libgtk-3-dev, libinput-dev, desktop-file-utils and the dependencies listed in control. Run `make clean && make package` from the writable copy. The output is in dist. To use the portable script, run it from dist. The package is for amd64. Use the native GTK and libinput development headers for local rebuilds. The included test suite uses a temporary home and simulated desktop responses.
