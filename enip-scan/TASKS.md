# enip-scan tasks

## Ask the owner later (not to build until they say so)

- **Set Baseline** (raised 2026-12-20, owner: "mark it as a future thing to consider and ask me
  later"). A button that remembers every counter as it is now; from then on each counter also
  shows how much it grew since (+42). Works for every counter on every device, including the
  Connection Manager counters (Open Other Rejects and so on) that can't be reset remotely, and
  changes nothing on the devices.

## Waiting on the owner

- **CPU units.** devices.csv has "CPU (Raw Value)" (Connection Manager attribute 11). Compare
  one adapter's value with its web page (30.5% there; 305 here would mean tenths of a percent),
  then add a CPU % column to Devices and Details.
- **Read Web Pages on a real adapter.** Declined 2026-12-21, asked for again 2026-12-23: a separate
  button, never part of Refresh. Built and tested against `tools/fake_web.py` only. Needed from a
  real AENTR: the `snapshots\<date_time>_web` folder (it holds the pages' source), or photos of
  its files, to confirm the page addresses, labels and kind of login. HTTP Basic and Digest logins
  work; a login form or https would still have to be built.

## Ideas offered, not yet asked for

- Details for other products: ACS880 active fault and warning codes, 843ES status, GuardLogix
  diagnostics.

## From the stress test (2026-12-20)

- **A device that answers every request slowly** (each reply just under timeout_ms) is read to
  the end: about 45 x timeout per adapter, so one such device can make a refresh take ~30 s
  or more. A per-device time limit would cap it; ask before building.
- **Big tables redraw every row each frame** (about 4 ms a frame with ~2,900 module rows,
  only while the mouse moves). Drawing only the visible rows would cut it; not needed at
  site sizes.
