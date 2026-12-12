#!/usr/bin/env bash
# pc_update.sh VERSION: before the headset installs FrameHands VERSION, the PC's driver gets it first (one update
# button for both; update.sh runs this with --before-install, after the headset's package is downloaded and checked).
#
# Through the tracker, which talks to the PC's driver (engine/src/common/pc_link.h): VERSION goes into
# /run/user/<uid>/framehands-pc.target, the tracker asks the PC for it, and the PC's answers come back in
# framehands-tracker.pc. While the PC downloads, $UPDATE_PROGRESS (the window's progress bar) says
# "pc downloading PERCENT", then "pc installing", then "pc restarting" while the PC restarts its SteamVR (the
# stream drops meanwhile) until its driver runs the new version, then, if the Frame was streaming to it, "pc
# reconnect" until you have connected to it again (Steam Link doesn't by itself; up to 5 minutes), then "pc done".
# Only then does the headset install (and close and reopen this window), so the window stays up and says what to do.
#
# Never stops the headset's update: no PC heard from (not streaming, or its driver too old to update itself), a
# failure or no answer in time just goes on; the tracker keeps asking the PC afterwards.
set -uo pipefail
want="${1:-}"
[[ "$want" =~ ^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}$ ]] || exit 0
RUNU="/run/user/$(id -u)"
STATE="$RUNU/framehands-tracker.pc"
TARGET="$RUNU/framehands-pc.target"
progress() {
  [ -n "${UPDATE_PROGRESS:-}" ] || return 0
  printf '%s\n' "$*" >"$UPDATE_PROGRESS.tmp" && mv -f "$UPDATE_PROGRESS.tmp" "$UPDATE_PROGRESS"
}
get() { sed -n "s/^$1=//p" "$STATE" 2>/dev/null | head -n 1; }

[ -f "$STATE" ] || { echo "pc: no PC with FrameHands' driver heard from; skipped"; exit 0; }
[ "$(get installed)" = "$want" ] && { echo "pc: already $want"; exit 0; }

was_streaming="$(get streaming)"
printf '%s\n' "$want" >"$TARGET.tmp" && mv -f "$TARGET.tmp" "$TARGET"
progress "pc asking"
first="$(get update)" begin=$SECONDS last="" changed=$SECONDS
while [ $((SECONDS - changed)) -lt 45 ]; do
  sleep 0.5
  [ -f "$STATE" ] || { echo "pc: the PC stopped answering"; exit 0; }
  [ "$(get installed)" = "$want" ] && break
  upd="$(get update)"
  [ "$upd" != "$last" ] && { last="$upd"; changed=$SECONDS; }
  read -r word ver rest <<<"$upd"
  [ "$ver" = "$want" ] || continue
  case "$word" in
    downloading) progress "pc downloading ${rest:-0}" ;;
    installing) progress "pc installing" ;;
    failed)  # an old failure until the PC has had time to answer the new ask
      [ "$upd" = "$first" ] && [ $((SECONDS - begin)) -lt 8 ] && continue
      echo "pc: failed: $rest"; exit 0 ;;
  esac
done
[ "$(get installed)" = "$want" ] || { echo "pc: no progress for 45 s; going on"; exit 0; }
echo "pc: $want installed"
# The PC's SteamVR restarts itself to load it (update.ps1). Its driver is silent meanwhile (no state file for a
# few seconds); wait until it says it runs the new version.
progress "pc restarting"
begin=$SECONDS
until [ "$(get running)" = "$want" ]; do
  if [ $((SECONDS - begin)) -ge 90 ]; then
    progress "pc done"
    echo "pc: SteamVR on the PC did not come back with $want in 90 s; going on"
    exit 0
  fi
  sleep 0.5
done
echo "pc: running $want"
if [ "$was_streaming" = "1" ]; then
  progress "pc reconnect"
  begin=$SECONDS
  until [ "$(get streaming)" = "1" ]; do
    if [ $((SECONDS - begin)) -ge 300 ]; then echo "pc: not streaming again after 5 minutes; going on"; break; fi
    sleep 0.5
  done
  [ "$(get streaming)" = "1" ] && echo "pc: streaming again"
fi
progress "pc done"
exit 0
