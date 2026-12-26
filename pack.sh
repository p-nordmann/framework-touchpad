#!/bin/bash
set -euo pipefail
umask 022
out=$(realpath -m -- "${1:-dist}")
mkdir -p -- "$out"
cd -- "$(dirname -- "$0")"
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
lib=$stage/usr/lib/framework-touchpad
mkdir -p "$stage/DEBIAN" "$lib/recipes" "$stage/usr/bin" "$stage/usr/share/applications" "$stage/usr/share/icons/hicolor/scalable/apps"
chmod 755 "$stage"
install -m 644 control "$stage/DEBIAN/control"
install -m 644 control control.py fwcurve.py bridge.so gentle.ini framework-touchpad.desktop framework-touchpad.svg README.md pack.sh setup.sh framework-touchpad-ctl app.c bridge.c Makefile tests.py "$lib/"
install -m 644 recipes/framework.recipe "$lib/recipes/"
install -m 755 framework-touchpad "$lib/"
install -m 755 framework-touchpad-ctl "$stage/usr/bin/"
ln -s ../lib/framework-touchpad/framework-touchpad "$stage/usr/bin/framework-touchpad"
ln -s framework-touchpad "$stage/usr/bin/touchpad-curve"
install -m 644 framework-touchpad.desktop "$stage/usr/share/applications/"
install -m 644 framework-touchpad.svg "$stage/usr/share/icons/hicolor/scalable/apps/"
dpkg-deb --root-owner-group -Zxz -z6 --build "$stage" "$out/framework-touchpad_1.0.0_amd64.deb"
for f in README.md setup.sh recipes/framework.recipe; do
    mkdir -p "$out/$(dirname "$f")"
    if ! [[ "$f" -ef "$out/$f" ]]; then install -m 644 "$f" "$out/$f"; fi
done
(cd "$out" && sha256sum framework-touchpad_1.0.0_amd64.deb > SHA256SUMS)
