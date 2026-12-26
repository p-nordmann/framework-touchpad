#!/bin/bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
if [[ -f dist/SHA256SUMS && ! -f SHA256SUMS ]]; then cd dist; fi
if (( EUID == 0 )); then echo 'Run as your desktop user. Only apt needs sudo.' >&2; exit 1; fi
case "${1:-install}" in
  install)
    sha256sum -c SHA256SUMS
    sudo apt install ./framework-touchpad_1.0.0_amd64.deb
    if [[ -f personal.ini ]]; then
        echo 'A portable profile is available. Run bash setup.sh restore after login to apply it.'
    fi
    /usr/bin/framework-touchpad-ctl setup
    echo 'Open Framework Touchpad in Applications. On GNOME 50 sign out and back in first.'
    ;;
  restore)
    [[ -f personal.ini ]] || { echo 'Missing personal.ini. Export a setup from the app first.' >&2; exit 1; }
    /usr/bin/framework-touchpad-ctl restore "$PWD/personal.ini"
    ;;
  capture)
    /usr/bin/framework-touchpad-ctl capture "$PWD"
    ;;
  recipes)
    /usr/bin/framework-touchpad-ctl recipes
    ;;
  verify)
    /usr/bin/framework-touchpad-ctl verify
    ;;
  *) echo 'Usage: bash setup.sh [install|restore|capture|recipes|verify]' >&2; exit 2 ;;
esac
