#!/bin/sh
# 从零重建 Fallout 2 Handheld 的 Switch NSP 前端（forwarder）。
# 依赖：DEVKITPRO（devkitA64 + libnx + switch-tools）、本机 gcc、hacBrewPack（repos/hacBrewPack 已 make）、
#       用户自己的 prod.keys（第一个参数；只在本机使用，不会被复制或打印）。
# 用法：sh build_forwarder_nsp.sh /path/to/prod.keys [输出目录]
set -eu
KEYS="${1:-}"
if [ -z "$KEYS" ] || [ ! -f "$KEYS" ]; then
    echo "用法: sh $0 /path/to/prod.keys [输出目录]  (需要你自己主机导出的 prod.keys)" >&2
    exit 2
fi
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${2:-$HERE/nsp-work/out/nsp}"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export PATH="$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"
HBP="${HACBREWPACK:-hacBrewPack}"

# 1) 编译前端跳板（nx-hbloader 衍生：默认拉起 sdmc:/switch/fallout2-ce.nro，游戏退出后回 HOME）
( cd "$HERE/forwarder" && make clean && make -j"$(nproc 2>/dev/null || echo 2)" RELEASE=1 )

# 2) 组装 hacBrewPack 输入（exefs/main + main.npdm，control.nacp + 图标）
W="$HERE/nsp-work/in"; rm -rf "$W"; mkdir -p "$W/exefs" "$W/control" "$OUT"
cp "$HERE/forwarder/hbl.nso" "$W/exefs/main"
cp "$HERE/forwarder/hbl.npdm" "$W/exefs/main.npdm"
cp "$HERE/../engine/os/switch/icon.jpg" "$W/control/icon_AmericanEnglish.dat"
nacptool --create "Fallout 2 Handheld" "haha2345 / fallout2-ce" "1.4.0" "$W/control/control.nacp" --titleid=01F2A11CE7F2A100

# 3) 打包（keygeneration 8 = 固件 7.0.0+，19.1.0 向下兼容）
"$HBP" -k "$KEYS" --exefsdir "$W/exefs" --controldir "$W/control" --noromfs --nologo \
  --keygeneration "${KEYGENERATION:-8}" --nspdir "$OUT" --ncadir "$HERE/nsp-work/out/nca" \
  --tempdir "$HERE/nsp-work/out/tmp" --backupdir "$HERE/nsp-work/out/backup" > "$HERE/nsp-work/hbp.log" 2>&1 || {
    grep -viE 'key|^[0-9a-fA-F]{32,}' "$HERE/nsp-work/hbp.log" | tail -n 20 >&2 || true
    rm -f "$HERE/nsp-work/hbp.log"
    echo "hacBrewPack 打包失败（临时日志已清理）" >&2
    exit 1
  }
rm -f "$HERE/nsp-work/hbp.log"
NSP="$OUT/01f2a11ce7f2a100.nsp"
if [ ! -s "$NSP" ]; then
    echo "未找到预期 NSP 输出: $NSP" >&2
    exit 1
fi
echo "NSP: $NSP"
