# controls-tools

Small Windows tools for industrial controls work: EtherNet/IP, Rockwell (Allen-Bradley)
hardware, drives. Each tool is its own folder with its own build and README. Downloads are on the
[Releases](https://github.com/RoyalPizza/controls-tools/releases) page.

![enip-scan after a refresh of seven fake test devices](enip-scan/docs/screenshots/devices.png)

| Tool | What it does |
| --- | --- |
| [enip-scan](enip-scan/README.md) | Reads every EtherNet/IP device in a list once: identity, Ethernet port error counters, DLR ring state, connection counters, POINT I/O rack modules. Shows them and saves CSV. Read-only, except resetting port counters when asked. |

## Building

Windows, Visual Studio with the C++ workload. Clone with submodules:

```
git clone --recurse-submodules https://github.com/RoyalPizza/controls-tools.git
```

Then run `build.bat release` in a tool's folder. The exe lands in that folder's `bin\`.

These tools only read from devices. Still, they talk to live plant equipment: use them where you
are allowed to.
