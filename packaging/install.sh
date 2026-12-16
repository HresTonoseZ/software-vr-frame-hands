#!/usr/bin/env bash
# FrameHands installer for the Steam Frame (no root). Run from the unpacked package:
#   bash install.sh                            install or update (settings and built models are kept)
#   bash install.sh --rollback                 go back to the version before the last update
#   bash install.sh --uninstall [--keep-settings]   remove FrameHands (uninstall.sh does the same)
#   add --restart to open the window afterwards (in-app update and rollback do)
#
# What FrameHands puts on the headset, and nothing else (--uninstall removes all of it):
#   ~/.local/share/framehands/app/             the program, replaced as a whole on update
#   ~/.local/share/framehands/app.previous/    the version before, for --rollback
#   ~/.local/share/framehands/user/            settings and UmeTrack's built models
#   ~/.local/share/framehands/logs/            the tracker's and the model build's logs
#   ~/.local/share/applications/framehands.desktop   launcher (Steam Frame "+" menu, app menu)
#   ~/Desktop/FrameHands.desktop               desktop shortcut
#   ~/.local/bin/framehands                    the API command (link into app/)
# and, only while hand tracking is on:
#   ~/.config/systemd/user/steamvr.service.d/framehands-camtap.conf   loads camtap into SteamVR's camera service
#   ~/.config/systemd/user/framehands-tracker.service                 the tracker (+ a link in steamvr.service.wants
#                                                                     with "Start with the headset")
#   ~/.config/openvr/openvrpaths.vrpath        one entry in external_drivers: app/driver/framehands
#   ~/.config/openvr/config/framehands/        an empty folder SteamVR makes when it loads the driver
#   /run/user/<uid>/framehands*                sockets and markers in RAM, gone after reboot
#   ~/.cache/framehands-modelbuild/            only while UmeTrack's models are being built
# Names: "FrameHands" where people read it (window, menu, desktop shortcut),
# "framehands" for files, folders, commands and services.
# No root, the read-only system partition is never touched.
#
# This file is the same in FrameAwake, FrameFX and FrameHands except for the
# part marked "FrameHands only" below.
set -euo pipefail

# ---------------------------------------------------------------- the app --
APP=framehands
NAME=FrameHands
EXE=framehands
PACKAGE_FILES="framehands framehands-tracker icon.png install.sh uninstall.sh update.sh pc_update.sh build_models.sh VERSION
  lib/libframehands_camtap.so driver/framehands/driver.vrdrivermanifest"
GENERIC_NAME="Hand tracking"
COMMENT="Hand tracking for the Steam Frame"
CATEGORIES="Utility;"

# ------------------------------------------------------------------ paths --
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
DATA="$DATA_HOME/$APP"
PROG="$DATA/app"
PREV="$DATA/app.previous"
USER_DIR="$DATA/user"
LOGS="$DATA/logs"
APP_LAUNCHER="$DATA_HOME/applications/$APP.desktop"
DESKTOP_DIR="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
DESKTOP_LAUNCHER="$DESKTOP_DIR/$NAME.desktop"
CLI_LINK="$HOME/.local/bin/$APP"
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
UNIT="$APP-autostart.service"
RUNTIME="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/$APP"
BUILD_LEFTOVERS="$HOME/.cache/$APP-build."  # deploy.ps1 -FromSource, if it was cut off

# ------------------------------------------------------ FrameHands only --
RUN_DIR="/run/user/$(id -u)"
MODELBUILD="$HOME/.cache/$APP-modelbuild"
DROPIN="$UNIT_DIR/steamvr.service.d/$APP-camtap.conf"
TRACKER_UNIT="$APP-tracker.service"
OPENVRPATHS="${XDG_CONFIG_HOME:-$HOME/.config}/openvr/openvrpaths.vrpath"

app_migrate() { :; }  # the first version

# camtap or the driver runs in SteamVR now.
loaded_in_steamvr() {
  local pid
  pid="$(head -n 1 "$RUN_DIR/$APP-camtap.loaded" 2>/dev/null | tr -dc 0-9)"
  [ -n "$pid" ] && grep -q "lib${APP}_camtap.so" "/proc/$pid/maps" 2>/dev/null && return 0
  for pid in $(pgrep -x vrserver 2>/dev/null); do
    grep -q "driver_$APP.so" "/proc/$pid/maps" 2>/dev/null && return 0
  done
  return 1
}

# After the program is in place: default settings, and with tracking on, the
# tracker unit, camtap and the driver set up again for the new version.
app_after_install() {
  mkdir -p "$USER_DIR"
  cp -n "$PROG/config/handtracking.conf" "$PROG/config/driver.txt" "$USER_DIR/" 2>/dev/null || true
  if grep -q '"enabled": *true' "$USER_DIR/config.json" 2>/dev/null; then
    "$PROG/$EXE" enable >/dev/null 2>&1 || echo "Could not set hand tracking up again; open $NAME to see why." >&2
    systemctl --user try-restart "$TRACKER_UNIT" 2>/dev/null || true
    INSTALL_NOTE="Hand tracking is on. camtap and the driver are updated when SteamVR restarts."
  fi
}

# Before anything is removed: the tracker, camtap and the driver come out of
# SteamVR first, and SteamVR restarts if it has them loaded.
app_before_uninstall() {
  local was_loaded=0
  loaded_in_steamvr && was_loaded=1
  if [ -x "$PROG/$EXE" ]; then
    if ! "$PROG/$EXE" remove >/dev/null 2>&1; then
      echo "Could not remove $NAME's SteamVR driver entry; $NAME was not removed." >&2
      exit 1
    fi
  fi
  # Also when the program is already gone.
  systemctl --user stop "$TRACKER_UNIT" 2>/dev/null || true
  rm -f "${UNIT_DIR:?}/steamvr.service.wants/$TRACKER_UNIT" "${UNIT_DIR:?}/$TRACKER_UNIT" "${DROPIN:?}"
  rmdir "$UNIT_DIR/steamvr.service.d" 2>/dev/null || true
  systemctl --user daemon-reload 2>/dev/null || true
  if [ -f "$OPENVRPATHS" ] && grep -q "$PROG/driver/$APP" "$OPENVRPATHS"; then
    python3 - "$OPENVRPATHS" "$PROG/driver/$APP" <<'PY'
import json, os, sys
path, driver = sys.argv[1:]
with open(path) as f:
    d = json.load(f)
ext = [p for p in d.get("external_drivers") or [] if p != driver]
d["external_drivers"] = ext or None
# Next to it first, then one rename: cut off half-way, SteamVR still has its whole file.
tmp = path + ".tmp-framehands"
with open(tmp, "w") as f:
    json.dump(d, f, indent="\t")
    f.write("\n")
    f.flush()
    os.fsync(f.fileno())
os.chmod(tmp, os.stat(path).st_mode & 0o777)
os.replace(tmp, path)
PY
  fi
  if [ "$was_loaded" = 1 ] && systemctl --user is-active --quiet steamvr.service 2>/dev/null; then
    echo "Restarting SteamVR to unload camtap and the driver..."
    systemctl --user restart steamvr.service 2>/dev/null || echo "Restart SteamVR yourself to unload them." >&2
    UNINSTALL_NOTE="Hand tracking removed from SteamVR (restarted)."
  fi
}

app_uninstall_extra() {
  rm -f "${RUN_DIR:?}/${APP:?}-camtap.sock" "${RUN_DIR:?}/${APP:?}-camtap.loaded" \
        "${RUN_DIR:?}/${APP:?}-tracker.model" "${RUN_DIR:?}/${APP:?}-tracker.model.tmp"
  rm -rf "${MODELBUILD:?}"
  # SteamVR makes an empty settings folder for every driver it loads.
  rmdir "${XDG_CONFIG_HOME:-$HOME/.config}/openvr/config/$APP" 2>/dev/null || true
}

app_option() { return 1; }  # no options of its own

UNINSTALL_NOTE="Hand tracking removed from SteamVR."
INSTALL_NOTE="Turn hand tracking on in the window, or: $HOME/.local/bin/$APP enable --restart-steamvr"
# --------------------------------------------------- end of FrameHands only --

say() { echo "$*"; }
notify() { command -v notify-send >/dev/null && notify-send -i dialog-information "$NAME" "$1" 2>/dev/null || true; }
autostart_enabled() { [ -e "$UNIT_DIR/steamvr.service.wants/$UNIT" ]; }

# SIGTERM: the window closes cleanly (and the autostart service with it).
stop_app() {
  pkill -TERM -x "$EXE" 2>/dev/null || true
  for _ in $(seq 1 50); do pgrep -x "$EXE" >/dev/null || break; sleep 0.1; done
}

# Opens the window again. With "Start with the headset" the autostart service
# (started again by finish) opens it itself; a second window would close the first.
restart_app() {
  if autostart_enabled && systemctl --user is-active --quiet steamvr.service 2>/dev/null; then return 0; fi
  [ -x "$PROG/$EXE" ] && { setsid "$PROG/$EXE" >/dev/null 2>&1 < /dev/null & }
  return 0
}

# Launchers: the app menu entry (the Steam Frame "+" menu lists it) and a desktop shortcut.
write_launchers() {
  mkdir -p "$(dirname "$APP_LAUNCHER")"
  cat > "$APP_LAUNCHER" <<EOF
[Desktop Entry]
Type=Application
Name=$NAME
GenericName=$GENERIC_NAME
Comment=$COMMENT
Exec=$PROG/$EXE
Icon=$PROG/icon.png
StartupWMClass=$NAME
Terminal=false
Categories=$CATEGORIES
StartupNotify=false
EOF
  chmod 644 "$APP_LAUNCHER"
  rm -f "$DESKTOP_DIR/$APP.desktop"  # the lower-case name some versions used
  if [ -d "$DESKTOP_DIR" ]; then
    cp "$APP_LAUNCHER" "$DESKTOP_LAUNCHER"
    chmod 755 "$DESKTOP_LAUNCHER"  # KDE only runs executable desktop files
    command -v gio >/dev/null && gio set "$DESKTOP_LAUNCHER" metadata::trusted true 2>/dev/null || true
  fi
  mkdir -p "$(dirname "$CLI_LINK")"
  ln -sfn "$PROG/$EXE" "$CLI_LINK"
}

# Everything in the data folder that is not app/, app.previous/, user/ or logs/
# is a program file of the layout before app/ existed.
remove_old_layout() {
  find "$DATA" -mindepth 1 -maxdepth 1 ! -name app ! -name app.previous ! -name user ! -name logs \
    -exec rm -rf {} +
}

# After the program changed: launchers, the app's own steps, and the autostart
# unit rewritten for the program now in app/.
finish() {
  write_launchers
  app_after_install
  if autostart_enabled; then
    "$PROG/$EXE" autostart on >/dev/null 2>&1 || true
    # stop_app ended the autostart service too (same program), and "autostart on" leaves an enabled one alone:
    # start it again while SteamVR runs, or the window (and with it tracking) stays closed until SteamVR restarts.
    if systemctl --user is-active --quiet steamvr.service 2>/dev/null; then
      systemctl --user start --no-block "$UNIT" 2>/dev/null || true
    fi
  fi
}

install_app() {
  local f
  for f in $PACKAGE_FILES; do
    [ -e "$SRC/$f" ] || { echo "The package is missing $f" >&2; exit 1; }
  done
  if [ "$(uname -m)" != "aarch64" ]; then
    echo "Warning: this is not aarch64 ($(uname -m)). The package is built for the Steam Frame." >&2
  fi
  stop_app
  # Leftovers of a cut-off build from source; the one this runs from is deleted by deploy.ps1.
  for f in "$BUILD_LEFTOVERS"*; do
    case "$SRC/" in "$f"/*) ;; *) rm -rf "$f" ;; esac
  done
  mkdir -p "$DATA" "$USER_DIR" "$LOGS"
  app_migrate

  # The new version is copied next to the old one and then swapped in with one
  # rename, so an interrupted update leaves the old version working.
  rm -rf "$DATA/app.new"
  cp -a "$SRC/." "$DATA/app.new"
  if [ -d "$PROG" ]; then
    if mv --exchange "$DATA/app.new" "$PROG" 2>/dev/null; then
      rm -rf "$PREV"
      mv "$DATA/app.new" "$PREV"
    else
      rm -rf "$PREV"
      mv "$PROG" "$PREV"
      mv "$DATA/app.new" "$PROG"
    fi
  else
    mv "$DATA/app.new" "$PROG"
  fi
  # Updating from a version before the app/ layout: its updater reopens the
  # window from the old path, which remove_old_layout deletes, so open it here.
  local from_old_updater=0
  if [ -e "$DATA/$EXE" ] && ps -o args= -p "$PPID" 2>/dev/null | grep -q 'update\.sh.*--restart'; then
    from_old_updater=1
  fi
  remove_old_layout
  finish
  [ "$from_old_updater" = 1 ] && restart_app
  say "$NAME $(cat "$PROG/VERSION") installed: $PROG"
  [ -d "$PREV" ] && say "Previous version kept for rollback: $(cat "$PREV/VERSION" 2>/dev/null || echo '?')"
  say "Open $NAME from the + menu. API: $CLI_LINK help"
  [ -n "$INSTALL_NOTE" ] && say "$INSTALL_NOTE"
  return 0
}

rollback() {
  [ -d "$PREV" ] || { echo "There is no previous version to go back to." >&2; exit 1; }
  stop_app
  if ! mv --exchange "$PREV" "$PROG" 2>/dev/null; then
    mv "$PROG" "$DATA/app.swap" && mv "$PREV" "$PROG" && mv "$DATA/app.swap" "$PREV"
  fi
  finish
  say "$NAME is back at version $(cat "$PROG/VERSION" 2>/dev/null || echo '?')."
  notify "Back at version $(cat "$PROG/VERSION" 2>/dev/null || echo '?')"
}

uninstall() {
  local keep_settings="$1"
  [ -x "$PROG/$EXE" ] && "$PROG/$EXE" autostart off >/dev/null 2>&1 || true
  stop_app
  app_before_uninstall
  # The autostart unit, also when the program was already gone.
  if [ -e "$UNIT_DIR/$UNIT" ] || [ -L "$UNIT_DIR/steamvr.service.wants/$UNIT" ]; then
    systemctl --user stop "$UNIT" 2>/dev/null || true
    rm -f "$UNIT_DIR/steamvr.service.wants/$UNIT" "$UNIT_DIR/$UNIT"
    systemctl --user daemon-reload 2>/dev/null || true
  fi
  rm -f "$APP_LAUNCHER" "$DESKTOP_LAUNCHER" "$DESKTOP_DIR/$APP.desktop"
  if [ -L "$CLI_LINK" ]; then
    case "$(readlink "$CLI_LINK")" in "$DATA"/*) rm -f "$CLI_LINK" ;; esac
  fi
  app_uninstall_extra
  rm -rf "$RUNTIME" "/tmp/$APP-$(id -u)" "$BUILD_LEFTOVERS"*
  if [ "$keep_settings" = 1 ] && [ -d "$USER_DIR" ]; then
    find "$DATA" -mindepth 1 -maxdepth 1 ! -name user -exec rm -rf {} +
    say "$NAME removed. Settings kept in $USER_DIR."
  else
    rm -rf "$DATA"
    say "$NAME removed completely."
  fi
  # Folders the app may have been the first to create: removed only when empty.
  rmdir "$UNIT_DIR/steamvr.service.wants" "$(dirname "$CLI_LINK")" 2>/dev/null || true
  [ -n "$UNINSTALL_NOTE" ] && say "$UNINSTALL_NOTE"
  notify "$NAME removed. $UNINSTALL_NOTE"
}

restart=0 action=install keep=0
for arg in "$@"; do
  case "$arg" in
    --restart) restart=1 ;;
    --rollback) action=rollback ;;
    --uninstall) action=uninstall ;;
    --keep-settings) keep=1 ;;
    *) app_option "$arg" && exit 0
       echo "usage: $0 [--rollback|--uninstall [--keep-settings]] [--restart]" >&2
       exit 2 ;;
  esac
done
case "$action" in
  install) install_app ;;
  rollback) rollback ;;
  uninstall) uninstall "$keep"; exit 0 ;;
esac
if [ "$restart" = 1 ]; then restart_app; fi
exit 0
