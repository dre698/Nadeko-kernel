#!/bin/bash
set -eu

# Applies the embedded SUSFS v2.4.0 patch (susfs_patch_to_4.19.patch).
#
# The patch is generated against this repo's own tree, so it already:
#  - adds fs/susfs.c, include/linux/susfs.h, include/linux/susfs_def.h
#  - removes the old CONFIG_KSU / CONFIG_KSU_MANUAL_HOOK hooks in fs/open.c,
#    fs/exec.c, fs/stat.c and kernel/reboot.c, and replaces them with the
#    SUSFS-aware hooks (ksu_su_compat_enabled / ksu_handle_* ...)
#  - touches security/selinux/avc.c, fs/proc/cmdline.c, etc.
# No pre-cleanup or manual fixups are needed, and syscall_hook.sh must NOT
# be run in the same workflow (it would double-patch the same files).
#
# Needs a NadekoSU kernel driver that exports: ksu_su_compat_enabled,
# __ksu_is_allow_uid_for_current, ksu_handle_faccessat (struct filename **),
# ksu_handle_execveat, ksu_handle_execveat_sucompat, ksu_handle_vfs_fstat,
# ksu_handle_sys_reboot, ksu_handle_setresuid, ksu_handle_sys_read,
# ksu_handle_input_handle_event.

PATCH_FILE=".github/scripts/susfs_patch_to_4.19.patch"
REJECT_DIR="susfs-rejects"

if [ ! -f "$PATCH_FILE" ]; then
  echo "Missing $PATCH_FILE - was it committed to the repo?"
  exit 1
fi

echo "Applying $PATCH_FILE..."
set +e
PATCH_LOG=$(patch -p1 --no-backup-if-mismatch < "$PATCH_FILE" 2>&1)
PATCH_STATUS=$?
set -e
echo "$PATCH_LOG"

rm -rf "$REJECT_DIR"
mkdir -p "$REJECT_DIR"
for rej in $(find . -path "./$REJECT_DIR" -prune -o -name "*.rej" -print 2>/dev/null); do
  src="${rej#./}"
  src="${src%.rej}"
  mkdir -p "$REJECT_DIR/$(dirname "$src")"
  cp "$rej" "$REJECT_DIR/$src.rej"
  cp "$src" "$REJECT_DIR/$src.current" 2>/dev/null || true
done

if [ "$PATCH_STATUS" -ne 0 ] || [ -n "$(find "$REJECT_DIR" -name '*.rej' -print -quit)" ]; then
  echo ""
  echo "=== susfs patch did not apply cleanly ==="
  echo "Rejected hunks copied to $REJECT_DIR/ for upload:"
  find "$REJECT_DIR" -name '*.rej'
  exit 1
fi

rmdir "$REJECT_DIR" 2>/dev/null || rm -rf "$REJECT_DIR"
grep -n 'define SUSFS_VERSION' include/linux/susfs.h
echo "susfs patch applied cleanly."
