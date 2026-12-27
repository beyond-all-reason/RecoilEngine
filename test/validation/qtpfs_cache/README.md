# Initial QTPFS cache

## Two-client regression

Use Python 3, a headless engine with its base archives, a Beyond All Reason
checkout and the All That Glitters v2.2.3 archive. The test needs symlink
support and loopback UDP. Pick a new output directory.

```sh
python3 test/validation/qtpfs_cache/run.py \
  build-amd64-linux/spring-headless /path/to/Beyond-All-Reason \
  /path/to/maps/all_that_glitters_v2.2.3.sd7 /tmp/qtpfs-check
```

The two processes use separate write directories. Both start cold. The
test then truncates the guest snapshot and repeats with a warm host.
Finally it truncates the host snapshot and repeats with a warm guest.
Both clients must log the expected hit or rebuild, agree on the PFS
checksum and reproduce the cold run's movement samples through frame 360.
The scout moves past a building that is removed during the run, then
receives a return order. Logs and caches stay in the output directory.

## Additional checks

Use a disposable write directory, the same engine build and two QTPFS
replays on different supported maps. Keep the game and map archives fixed.

1. With `QTPFSCache=0` in `springsettings.cfg`, play each replay. Record
   the PFS checksums. No QTPFS snapshots should be read or written.
2. Set `QTPFSCache=1` and play each replay twice. Expect
   `[QTPFS] Initial cache miss, saved` and then `[QTPFS] Restored`.
   Both entries should remain in `cache/paths/`. Check the first map
   again. Each checksum should match its original run.
3. Overwrite one test snapshot with the other map's file. The next
   start for that map should rebuild the layers. Repeat with a damaged
   gzip trailer. The other map should still hit.
4. For timings, measure from `InitRootSize: root node size` to
   `[QTPFS] pfs-checksum`. Report the first write separately from hits.
5. In a test replay with a different nonzero path checksum from a peer,
   expect a desync warning and `[QTPFS] Removed initial cache`. Check
   that only the active entry disappears. The next start rebuilds it.

Each file stores native records for one map and game archive pair.
The engine validates the full input key and gzip CRC before restoring.
Use trusted local files. The uncompressed size limit is 512 MiB per
snapshot. There is no aggregate disk limit. Maps above 4,194,304 squares,
nonstandard root sizes and unsupported blockers bypass the cache.
