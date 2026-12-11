#!/usr/bin/env bash
# Builds UmeTrack's hand tracking models on the headset (run by `framehands models build`).
#
# UmeTrack is Meta's public research release (CC BY-NC 4.0: non-commercial use only). FrameHands never
# ships its weights: they are downloaded from Meta's GitHub here and turned into the tracker's models:
#   uv (a standalone Python manager) -> Python 3.12 -> the exact packages in tracking/umetrack/requirements.txt
#   build_umetrack.py (ONNX export, 8-bit models, hand skeleton) -> split_backbone.py -> ncnn2int8
# The toolchain and downloads (~1 GB, PyTorch is most of it) go to ~/.cache/framehands-modelbuild and are
# deleted afterwards, whether the build worked or not. The models go to ~/.local/share/framehands/user/models/umetrack.
# The steps are UmeFrame's build_models_here (frame_install.sh), with the same pinned versions.
set -euo pipefail

APP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/framehands"
OUT="$DATA/user/models/umetrack"
LOG="$DATA/logs/models.log"
WORK="$HOME/.cache/framehands-modelbuild"
RUNTIME="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/framehands"
UV_VERSION=0.11.32

mkdir -p "$DATA/logs" "$RUNTIME"
# One build at a time; `framehands status` sees the lock.
exec 9>"$RUNTIME/models.lock"
flock -n 9 || { echo "The models are already being built." >&2; exit 1; }
exec > >(tee "$LOG") 2>&1

say() { echo "[framehands] $*"; }
die() { say "$*"; exit 1; }
trap 'rm -rf "$WORK"' EXIT

command -v curl >/dev/null || die "curl is needed to build the models"
rm -rf "$WORK"
mkdir -p "$WORK/bin"

arch="$(uname -m)"
name="uv-$arch-unknown-linux-gnu.tar.gz"
url="https://github.com/astral-sh/uv/releases/download/$UV_VERSION"
say "Getting uv $UV_VERSION (sets up Python for the model build)"
curl -fsSL -o "$WORK/$name" "$url/$name" && curl -fsSL -o "$WORK/$name.sha256" "$url/$name.sha256" ||
  die "Could not download uv from GitHub"
(cd "$WORK" && sha256sum -c "$name.sha256" >/dev/null) || die "The uv download did not match its checksum"
tar -xzf "$WORK/$name" -C "$WORK/bin" --strip-components=1 || die "Could not unpack uv"
export UV_CACHE_DIR="$WORK/uv-cache" UV_PYTHON_INSTALL_DIR="$WORK/python"
uv="$WORK/bin/uv"

say "Setting up Python 3.12"
"$uv" venv --quiet --python 3.12 "$WORK/venv" || die "Could not set up Python (uv venv failed)"
PY="$WORK/venv/bin/python"
say "Installing the model-build packages: PyTorch (CPU), onnx, onnxruntime and a few more (~1 GB)"
"$uv" pip install --quiet --python "$PY" --torch-backend cpu -r "$APP_DIR/tracking/umetrack/requirements.txt" ||
  die "Installing the Python packages failed"

say "Building UmeTrack's models from Meta's public release (~105 MB download; a few minutes)"
"$PY" "$APP_DIR/tracking/umetrack/build_umetrack.py" --work "$WORK/build" --stage "$WORK/stage" &&
  [ -f "$WORK/stage/umetrack_1view_int8.onnx" ] || die "Building UmeTrack's models failed"
"$PY" "$APP_DIR/tracking/umetrack/split_backbone.py" "$WORK/stage" ||
  say "Could not split off the image backbone: the tracker will run the whole network in ONNX Runtime (slower)"
rm -f "$WORK/stage/BUILT"

# The 8-bit image backbone for ncnn, from the float one and the int8 model's scales (.table).
for t in "$WORK"/stage/*_backbone.table; do
  [ -f "$t" ] || continue
  b="${t%.table}"
  if "$APP_DIR/tools/ncnn2int8" "$b.ncnn.param" "$b.ncnn.bin" "${b}_int8.ncnn.param" "${b}_int8.ncnn.bin" "$t" >/dev/null; then
    say "8-bit image backbone: $(basename "$b")_int8"
  else
    say "Could not make $(basename "$b")_int8: the tracker will run that network in ONNX Runtime"
  fi
done

# Swapped in whole, so a failed build never leaves half a model folder.
rm -rf "$OUT.new"
mkdir -p "$(dirname "$OUT")"
cp -a "$WORK/stage" "$OUT.new"
rm -rf "$OUT"
mv "$OUT.new" "$OUT"
say "UmeTrack's models are in $OUT"

# A running tracker picks its models when it starts.
if systemctl --user is-active --quiet framehands-tracker.service 2>/dev/null; then
  systemctl --user restart framehands-tracker.service && say "Restarted the tracker: it uses UmeTrack now"
fi
say "Done. The temporary build folder is deleted."
