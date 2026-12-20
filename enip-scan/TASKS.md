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
- **Adapter web page** (uptime, CPU and peak, current / limit / max observed I/O and messaging
  connections, LEDs). Needs the page's address and its HTML source from a real AENTR.

## Ideas offered, not yet asked for

- Connection Manager attribute 9 (connection entry list): connections in use of the total,
  standard CIP; shows "-" where unsupported.
- Details for other products: ACS880 active fault and warning codes, 843ES status, GuardLogix
  diagnostics.
