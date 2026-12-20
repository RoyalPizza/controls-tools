#pragma once

#include "probe.hpp"

#include <cstdint>
#include <vector>

// The Devices table's columns and how each one sorts. Kept out of the GUI so the tests can
// check every column.

// Devices-table columns, in order. The Connection Manager counters fill the run starting at
// COLUMN_COUNTERS.
enum DeviceColumn
{
    COLUMN_NAME,
    COLUMN_IP,
    COLUMN_RESULT,
    COLUMN_PRODUCT,
    COLUMN_REVISION,
    COLUMN_STATUS,
    COLUMN_RING,
    COLUMN_RING_STATUS,
    COLUMN_SUPERVISOR,
    COLUMN_COUNTERS,
    COLUMN_PORT_ERRORS = COLUMN_COUNTERS + CONNECTION_COUNTER_COUNT,
    COLUMN_BAD_MODULES,
    COLUMN_SERIAL,
    COLUMN_FIRST_ERROR,
    COLUMN_COUNTER_RESET,
    DEVICE_COLUMN_COUNT,
};

// Sorts rows by column, smallest first or (descending) largest first. Text ignores case, IPs
// sort by number (10.0.0.9 before 10.0.0.10). Devices without a value for the column go last
// either way; equal values keep their order. A column out of range leaves rows as they are.
void device_sort_rows(std::vector<const DeviceReport*>& rows, int column, bool descending);

// Errors summed over every port of the device.
uint64_t device_port_errors(const DeviceReport& report);

// Rack slots that didn't answer or report a fault.
int device_bad_modules(const DeviceReport& report);
