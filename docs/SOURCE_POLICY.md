# Sheng source policy

- Put board-specific fixes in `device/xiaomi/sheng`. Keep shared dependencies at their ROM manifest revisions, and use device-specific Soong module names. Record the identity and source of new vendor inputs.
- Fix the failing hardware path. Disabling the feature, swapping it for a software approximation, or skipping authentication does not close the issue. The current OpenCV/YuNet/SFace implementation and system `IFace` interface are the documented face-unlock exception.
- Check ABI and board differences before reusing another project's code. Retain its license and attribution. Keep stock vendor components intact unless an explicit compatibility change requires otherwise.
- Use `product` for device apps and their privilege files. Keep each native service's Binder identity and a single install owner for each path.
- Use the full product target for a fresh ROM build or a ROM switch. For a fix, rebuild just the affected apps, services, policy, or images against the known baseline; make a full package after the fixes pass. Audit the shared inputs before and after building.
- Base incremental images on the installed parent. Retain untouched partitions, file metadata, labels, and the AVB chain. Follow the [WSL storage policy](BUILD_SWAP_STORAGE.md) when using the WSL build wrapper.
- Keep durable instructions in Markdown. Record build output, runtime logs, and artifact identity in reports. Do not commit or publish without a request.
