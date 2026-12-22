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
- **Adapter web page: not doing it** (owner, 2026-12-21). It is the only source of connections
  in use (current / limit / max observed, I/O and messaging), CPU %, uptime and unicast or
  multicast per connection, but the AENTR's diagnostics sit behind a web login that can also
  ask for a password change. Over CIP the AENTR refuses Connection Manager attribute 9
  (0x14 Attribute not supported), which is why 0.7.1 took the Conns column out again.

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
