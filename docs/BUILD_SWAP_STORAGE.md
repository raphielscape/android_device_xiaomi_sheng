# WSL build swap and storage

These requirements apply to the [WSL wrapper](../BUILD.md#build-pixelos). Use Windows C: for swap and native staging. E: may hold finished artifacts but no swap files.

Set `[wsl2] swap=0` in `.wslconfig`. The wrapper validates the registered WSL distribution location, configuration, and `/proc/swaps`. It rejects unknown swap files, other backing drives, and unsafe links.

`SHENG_BUILD_SWAP_GIB` sets the allocation for a new `/root/sheng-build.swap` file; it defaults to 32 GiB. Use `0` to require an existing approved file. The helper checks free space, takes an exclusive lock, and preallocates the file before formatting and activating it. It does not resize existing swap.

Monitored build and packaging jobs stop below their host commit-space and C: free-space limits. The documented defaults are 3 GiB and 6 GiB. Keep staging on the distro filesystem. Copy finished artifacts only after checking their contents, file labels, and AVB chain.
