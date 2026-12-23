#!/usr/bin/env bash
# Host side: trim and encode the raw recordings from clips.sh.
#   usage: branding/clips/encode.sh RAW_DIR [CLIP...]     (default: every clip in RAW_DIR)
# Encodes on an NVIDIA GPU (NVENC); needs an ffmpeg with h264_nvenc and libwebp.
# Writes website/media/<clip>.mp4 (H.264 High, yuv420p, faststart) and
# <clip>.webp (poster = first frame of the trimmed clip), both 2560x1280, the
# video at 60 fps constant frame rate. There is no VP9 or AV1 version: the GPU
# cannot encode them.
#
# Each video gets the best quality (NVENC constant quality, -cq) that fits the
# per-file budget (LIMIT). JOBS encodes run in parallel (default 3).
set -euo pipefail
RAW=$(cd "${1:?raw dir}" && pwd)
shift
cd "$(dirname "$0")/../.."
OUT=$PWD/website/media
mkdir -p "$OUT"
export RAW OUT
export LIMIT=$((2000 * 1024))   # per-file budget in bytes
JOBS=${JOBS:-3}

# Trim: clips.sh (GPU session) writes RAW/<clip>.trim, "START DUR" in seconds
# from the recorder's marks (record.py --trim): the recording minus its
# start-up and stop, so every clip starts and ends in the same resting state
# (seamless loop). The Xvfb-session clips have no marks; theirs were found
# from frame differences (first/last motion, 0.5 s before, 0.8 s after).
export TRIM_middle="0.4 8.9" TRIM_pin="0.4 8.0"

job() {   # job CLIP mp4|webp
    local clip=$1 kind=$2 src="$RAW/$1.mkv" trim start dur
    trim=$(cat "$RAW/$clip.trim" 2>/dev/null || eval echo "\${TRIM_$clip:-}")
    [ -n "$trim" ] || { echo "$clip: no trim points" >&2; return 1; }
    read -r start dur <<<"$trim"
    local in=(-hide_banner -loglevel error -y -ss "$start" -t "$dur" -i "$src")
    local vf="fps=60,scale=2560:1280:flags=lanczos:out_color_matrix=bt709:out_range=tv,format=yuv420p"
    local color=(-colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv)
    case $kind in
    mp4)
        # Best quality that fits the budget.
        local cq
        for cq in $(seq 22 2 44); do
            ffmpeg "${in[@]}" -vf "$vf" -an -c:v h264_nvenc -profile:v high -preset p7 -tune hq \
                -rc vbr -cq "$cq" -b:v 0 -rc-lookahead 32 -spatial-aq 1 -temporal-aq 1 \
                -bf 3 -b_ref_mode middle -g 300 "${color[@]}" -movflags +faststart "$OUT/$clip.mp4"
            [ "$(wc -c <"$OUT/$clip.mp4")" -le "$LIMIT" ] && break
        done ;;
    webp)
        ffmpeg -hide_banner -loglevel error -y -ss "$start" -i "$src" -frames:v 1 \
            -vf "scale=2560:1280:flags=lanczos" -c:v libwebp -quality 80 -compression_level 6 "$OUT/$clip.webp" ;;
    esac
}
export -f job

clips=("$@")
if [ ${#clips[@]} -eq 0 ]; then
    for f in "$RAW"/*.mkv; do clips+=("$(basename "$f" .mkv)"); done
fi
todo=()
for c in "${clips[@]}"; do
    [ -f "$RAW/$c.mkv" ] && todo+=("$c") || echo "skip $c (no $RAW/$c.mkv)" >&2
done
for kind in mp4 webp; do
    for c in "${todo[@]}"; do echo "$c $kind"; done
done | xargs -P "$JOBS" -L 1 bash -c 'job "$0" "$1"'

size() { wc -c <"$1"; }
status=0
for c in "${todo[@]}"; do
    printf '%-10s mp4 %5d KB  webp %4d KB\n' "$c" \
        $(( $(size "$OUT/$c.mp4") / 1024 )) $(( $(size "$OUT/$c.webp") / 1024 ))
    [ "$(size "$OUT/$c.mp4")" -le "$LIMIT" ] || { echo "over budget: $c.mp4" >&2; status=1; }
done
exit $status
