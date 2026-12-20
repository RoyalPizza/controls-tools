#pragma once

#include "probe.hpp"

#include <string>
#include <vector>

// The three result tables. Each draws into the space left in the current window.

struct TableFilter
{
    bool only_problems = false;
    std::string text; // matched against name and IP, case ignored
};

// One row per device: identity, ring, connection counters, totals.
void tables_draw_devices(const std::vector<const DeviceReport*>& reports,
                         const TableFilter& filter);

// One row per Ethernet port, with every counter.
void tables_draw_ports(const std::vector<const DeviceReport*>& reports, const TableFilter& filter);

// One row per rack slot.
void tables_draw_modules(const std::vector<const DeviceReport*>& reports,
                         const TableFilter& filter);

// True if the device passes the filter's text.
bool tables_text_matches(const DeviceReport& report, const TableFilter& filter);
