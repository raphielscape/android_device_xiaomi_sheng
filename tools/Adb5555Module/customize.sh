#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0

ui_print "Sheng ADB 5555: Uses a fixed port at boot and keeps ADB authentication enabled"
set_perm_recursive "$MODPATH" 0 0 0755 0644
for script in service.sh worker.sh restore.sh uninstall.sh; do
  set_perm "$MODPATH/$script" 0 0 0755
done
