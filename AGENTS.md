# Sheng workflow

- Development builds only. Leave the current AVB signing configuration unchanged; do not propose alternate bootloader keys for this Xiaomi device.

- Start with the reported failure and relevant tracked files. Batch related reads. Skip extracted firmware, artifacts, and archived logs unless the task needs them. Read only the relevant parts of logs.
- Do small fixes directly. Plan changes that span interfaces or partitions in verifiable steps. Reproduce first, fix the root cause, and leave unrelated files alone.
- When a command fails twice for the same reason, stop repeating it. Address the first error, change approach, or report the blocker.
- Run the narrowest check that exercises the change. For docs, run `python3 tools/check_sheng_docs.py`. For the GATT actor, run `python3 tools/test_sheng_stylus_actor.py` with a host JDK. Use full ROM builds for image or cross-partition changes. Flash only when asked.
- Read code and run focused tests. Do not add provenance or receipt inventories to guides. Keep build and flash verification inputs and license notices intact. Report the change, check result, and any blocker once.
