#!/system/bin/sh
# 恢复 99/95 两个 uid 隐藏脚本到设备（误删或重装后用）
# 用法：su -c 'sh restore.sh'
set -e
HERE="${0%/*}"
B1=/data/adb/boot-completed.d/99-uidhide.sh
B2=/data/adb/service.d/95-uid-refresh.sh

mkdir -p /data/adb/boot-completed.d /data/adb/service.d /data/adb/kpm-tool

cp -f "$HERE/99-uidhide.sh"  "$B1"
cp -f "$HERE/95-uid-refresh.sh" "$B2"
chmod 755 "$B1" "$B2"
echo "已恢复："
echo "  $B1 ($(stat -c %s "$B1") B)"
echo "  $B2 ($(stat -c %s "$B2") B)"

echo "立即执行一次下发："
sh "$B1" >/dev/null 2>&1 || true
tail -4 /data/adb/kpm-tool/uidhide.log 2>/dev/null | sed 's/^/  /'
