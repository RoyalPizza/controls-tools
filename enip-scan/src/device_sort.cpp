#include "device_sort.hpp"

#include "enip.hpp"

#include <algorithm>
#include <cstring>
#include <string>

constexpr double FAULTED_FIRST = 65536.0; // above any status word, so faulted devices group
constexpr double REVISION_MINOR_SCALE = 1000.0;

// One column's value for sorting: a number or text.
struct SortKey
{
    bool valid = false;
    bool is_text = false;
    double number = 0.0;
    std::string text;
};

struct SortRow
{
    SortKey key;
    const DeviceReport* report = nullptr;
};

static SortKey sort_key(const DeviceReport& report, int column);
static SortKey number_key(bool valid, double number);
static SortKey text_key(const std::string& text);
static int compare_keys(const SortKey& a, const SortKey& b);
static bool row_ascending(const SortRow& a, const SortRow& b);
static bool row_descending(const SortRow& a, const SortRow& b);

void device_sort_rows(std::vector<const DeviceReport*>& rows, int column, bool descending)
{
    if (column < 0 || column >= DEVICE_COLUMN_COUNT)
    {
        return;
    }

    // Each key worked out once, not once per comparison.
    std::vector<SortRow> keyed(rows.size());
    for (size_t i = 0; i < rows.size(); i++)
    {
        keyed[i].key = sort_key(*rows[i], column);
        keyed[i].report = rows[i];
    }
    std::stable_sort(keyed.begin(), keyed.end(), descending ? row_descending : row_ascending);
    for (size_t i = 0; i < rows.size(); i++)
    {
        rows[i] = keyed[i].report;
    }
}

uint64_t device_port_errors(const DeviceReport& report)
{
    uint64_t total = 0;
    for (const EthernetPort& port : report.ports)
    {
        total += probe_port_error_total(port);
    }
    return total;
}

int device_bad_modules(const DeviceReport& report)
{
    int count = 0;
    for (const ModuleSlot& module : report.modules)
    {
        if (!module.identity.valid || probe_identity_faulted(module.identity.status))
        {
            count++;
        }
    }
    return count;
}

static SortKey sort_key(const DeviceReport& report, int column)
{
    const Identity& identity = report.identity;
    const DlrState& dlr = report.dlr;
    if (column >= COLUMN_COUNTERS && column < COLUMN_PORT_ERRORS)
    {
        const ReadValue& counter = report.connections[column - COLUMN_COUNTERS];
        return number_key(counter.valid, (double)counter.value);
    }

    switch ((DeviceColumn)column)
    {
        case COLUMN_NAME:
            return text_key(report.name);
        case COLUMN_IP:
        {
            // Parsed before the key is built: as two arguments of one call, the order the
            // parse and the read of address happen in is up to the compiler.
            uint32_t address = 0;
            bool valid = enip_parse_ip(report.ip, address);
            return number_key(valid, (double)address);
        }
        case COLUMN_RESULT:
            return number_key(true, (double)report.result);
        case COLUMN_PRODUCT:
            return identity.valid ? text_key(identity.product_name) : SortKey();
        case COLUMN_REVISION:
            return number_key(identity.valid, identity.revision_major * REVISION_MINOR_SCALE +
                                                  identity.revision_minor);
        case COLUMN_STATUS:
            return number_key(identity.valid,
                              (probe_identity_faulted(identity.status) ? FAULTED_FIRST : 0.0) +
                                  identity.status);
        case COLUMN_RING:
            return number_key(dlr.topology.valid, (double)dlr.topology.value);
        case COLUMN_RING_STATUS:
            return number_key(dlr.network_status.valid, (double)dlr.network_status.value);
        case COLUMN_SUPERVISOR:
            return number_key(dlr.has_supervisor, (double)dlr.supervisor_ip);
        case COLUMN_PORT_ERRORS:
            return number_key(!report.ports.empty(), (double)device_port_errors(report));
        case COLUMN_BAD_MODULES:
            return number_key(!report.modules.empty(), (double)device_bad_modules(report));
        case COLUMN_SERIAL:
            return number_key(identity.valid, (double)identity.serial);
        case COLUMN_FIRST_ERROR:
            return text_key(report.error);
        case COLUMN_COUNTER_RESET:
            return text_key(report.counter_reset);
        case COLUMN_COUNTERS:
        case DEVICE_COLUMN_COUNT:
            break;
    }
    return SortKey();
}

static SortKey number_key(bool valid, double number)
{
    SortKey key;
    key.valid = valid;
    key.number = number;
    return key;
}

// Empty text counts as no value.
static SortKey text_key(const std::string& text)
{
    SortKey key;
    key.valid = !text.empty();
    key.is_text = true;
    key.text = text;
    return key;
}

static int compare_keys(const SortKey& a, const SortKey& b)
{
    if (a.is_text)
    {
        return _stricmp(a.text.c_str(), b.text.c_str());
    }
    return a.number < b.number ? -1 : (a.number > b.number ? 1 : 0);
}

static bool row_ascending(const SortRow& a, const SortRow& b)
{
    if (a.key.valid != b.key.valid)
    {
        return a.key.valid;
    }
    return a.key.valid && compare_keys(a.key, b.key) < 0;
}

static bool row_descending(const SortRow& a, const SortRow& b)
{
    if (a.key.valid != b.key.valid)
    {
        return a.key.valid;
    }
    return a.key.valid && compare_keys(a.key, b.key) > 0;
}
