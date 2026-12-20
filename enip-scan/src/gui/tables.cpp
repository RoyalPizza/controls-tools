#include "gui/tables.hpp"

#include "enip.hpp"
#include "gui/theme.hpp"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

constexpr ImGuiTableFlags TABLE_FLAGS =
    ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
    ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_BordersOuter |
    ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable;
constexpr int FROZEN_COLUMNS = 2; // name and IP stay put when scrolling sideways
constexpr int FROZEN_ROWS = 1;

enum class CounterSource
{
    INTERFACE,
    MEDIA,
};

// A ports-table counter column. Error counters come first and are red when not zero.
struct CounterColumn
{
    const char* title;
    CounterSource source;
    int index;
    bool is_error;
};

constexpr CounterColumn PORT_COUNTERS[] = {
    { "FCS err", CounterSource::MEDIA, (int)MediaCounter::FCS_ERRORS, true },
    { "Align err", CounterSource::MEDIA, (int)MediaCounter::ALIGNMENT_ERRORS, true },
    { "In err", CounterSource::INTERFACE, (int)InterfaceCounter::IN_ERRORS, true },
    { "In discard", CounterSource::INTERFACE, (int)InterfaceCounter::IN_DISCARDS, true },
    { "Out err", CounterSource::INTERFACE, (int)InterfaceCounter::OUT_ERRORS, true },
    { "Out discard", CounterSource::INTERFACE, (int)InterfaceCounter::OUT_DISCARDS, true },
    { "Late coll", CounterSource::MEDIA, (int)MediaCounter::LATE_COLLISIONS, true },
    { "Excess coll", CounterSource::MEDIA, (int)MediaCounter::EXCESSIVE_COLLISIONS, true },
    { "Single coll", CounterSource::MEDIA, (int)MediaCounter::SINGLE_COLLISIONS, true },
    { "Multi coll", CounterSource::MEDIA, (int)MediaCounter::MULTIPLE_COLLISIONS, true },
    { "MAC tx err", CounterSource::MEDIA, (int)MediaCounter::MAC_TRANSMIT_ERRORS, true },
    { "MAC rx err", CounterSource::MEDIA, (int)MediaCounter::MAC_RECEIVE_ERRORS, true },
    { "Carrier err", CounterSource::MEDIA, (int)MediaCounter::CARRIER_SENSE_ERRORS, true },
    { "Too long", CounterSource::MEDIA, (int)MediaCounter::FRAME_TOO_LONG, true },
    { "SQE err", CounterSource::MEDIA, (int)MediaCounter::SQE_TEST_ERRORS, true },
    { "Deferred", CounterSource::MEDIA, (int)MediaCounter::DEFERRED_TRANSMISSIONS, false },
    { "In unicast", CounterSource::INTERFACE, (int)InterfaceCounter::IN_UNICAST, false },
    { "In non-uni", CounterSource::INTERFACE, (int)InterfaceCounter::IN_NON_UNICAST, false },
    { "In unknown", CounterSource::INTERFACE, (int)InterfaceCounter::IN_UNKNOWN_PROTOCOLS, false },
    { "In octets", CounterSource::INTERFACE, (int)InterfaceCounter::IN_OCTETS, false },
    { "Out unicast", CounterSource::INTERFACE, (int)InterfaceCounter::OUT_UNICAST, false },
    { "Out non-uni", CounterSource::INTERFACE, (int)InterfaceCounter::OUT_NON_UNICAST, false },
    { "Out octets", CounterSource::INTERFACE, (int)InterfaceCounter::OUT_OCTETS, false },
};

// Connection Manager counters that count failures (see probe.cpp).
constexpr bool CONNECTION_COUNTER_IS_ERROR[CONNECTION_COUNTER_COUNT] = {
    false, true, true, true, false, false, false, true,
};
constexpr const char* CONNECTION_COUNTER_TITLES[CONNECTION_COUNTER_COUNT] = {
    "Conn opens", "Format rej", "Resource rej", "Other rej",
    "Closes",     "Close fmt",  "Close other",  "Conn timeouts",
};

// Devices-table columns, in order. The counters fill the run starting at COLUMN_COUNTERS.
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
    DEVICE_COLUMN_COUNT,
};

// Click a header to sort, again to reverse, a third time for devices.ini order.
constexpr ImGuiTableFlags DEVICE_SORT_FLAGS =
    ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate;

// One column's value for sorting: a number or text. Missing values sort last either way.
struct SortKey
{
    bool valid = false;
    bool is_text = false;
    double number = 0.0;
    std::string text;
};

// The devices table's sort, kept here because the table gets a new ID after each refresh (so
// its columns fit the new data) and ImGui's own sort state would reset with it.
static int device_sort_column = -1;
static bool device_sort_descending = false;

static void setup_device_column(const char* title, int& column);
static SortKey device_sort_key(const DeviceReport& report, int column);
static bool device_less(const DeviceReport* a, const DeviceReport* b);
static uint64_t device_port_errors(const DeviceReport& report);
static int device_bad_modules(const DeviceReport& report);
static SortKey number_key(bool valid, double number);
static SortKey text_key(const std::string& text);
static void setup_frozen();
static void name_cells(const DeviceReport& report, bool problem);
static void text_cell(const char* text, ImU32 color);
static void number_cell(bool valid, uint64_t value, bool is_error);
static bool contains_ignoring_case(const std::string& text, const std::string& part);
static bool port_has_problem(const EthernetPort& port);

void tables_draw_devices(const std::vector<const DeviceReport*>& reports,
                         const TableFilter& filter)
{
    const ThemeColors& colors = theme_colors();
    if (!ImGui::BeginTable("devices", DEVICE_COLUMN_COUNT, TABLE_FLAGS | DEVICE_SORT_FLAGS))
    {
        return;
    }
    setup_frozen();
    int column = 0;
    setup_device_column("Name", column);
    setup_device_column("IP", column);
    setup_device_column("Result", column);
    setup_device_column("Product", column);
    setup_device_column("Rev", column);
    setup_device_column("Status", column);
    setup_device_column("Ring", column);
    setup_device_column("Ring status", column);
    setup_device_column("Supervisor", column);
    for (const char* title : CONNECTION_COUNTER_TITLES)
    {
        setup_device_column(title, column);
    }
    setup_device_column("Port errors", column);
    setup_device_column("Bad modules", column);
    setup_device_column("Serial", column);
    setup_device_column("First error", column);
    ImGui::TableHeadersRow();

    ImGuiTableSortSpecs* sort = ImGui::TableGetSortSpecs();
    if (sort != nullptr)
    {
        device_sort_column = sort->SpecsCount > 0 ? sort->Specs[0].ColumnIndex : -1;
        device_sort_descending =
            sort->SpecsCount > 0 && sort->Specs[0].SortDirection == ImGuiSortDirection_Descending;
        sort->SpecsDirty = false;
    }

    std::vector<const DeviceReport*> rows;
    for (const DeviceReport* report : reports)
    {
        bool problem = probe_has_problem(*report);
        if ((filter.only_problems && !problem) || !tables_text_matches(*report, filter))
        {
            continue;
        }
        rows.push_back(report);
    }
    if (device_sort_column >= 0)
    {
        std::stable_sort(rows.begin(), rows.end(), device_less);
    }

    for (const DeviceReport* report : rows)
    {
        ImGui::TableNextRow();
        name_cells(*report, probe_has_problem(*report));

        ImGui::TableNextColumn();
        text_cell(probe_result_text(report->result),
                  report->result == ProbeResult::OK ? colors.ok : colors.fault);

        const Identity& identity = report->identity;
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(identity.valid ? identity.product_name.c_str() : "");
        ImGui::TableNextColumn();
        if (identity.valid)
        {
            ImGui::Text("%u.%03u", identity.revision_major, identity.revision_minor);
        }
        ImGui::TableNextColumn();
        if (identity.valid)
        {
            std::string status = probe_identity_status_text(identity.status);
            text_cell(status.c_str(),
                      probe_identity_faulted(identity.status) ? colors.fault : colors.text);
        }

        const DlrState& dlr = report->dlr;
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(dlr.topology.valid ? probe_dlr_topology_text(dlr.topology.value)
                                                  : "");
        ImGui::TableNextColumn();
        if (dlr.network_status.valid)
        {
            text_cell(probe_dlr_status_text(dlr.network_status.value),
                      dlr.network_status.value == 0 ? colors.ok : colors.fault);
        }
        ImGui::TableNextColumn();
        if (dlr.has_supervisor)
        {
            std::string supervisor =
                enip_ip_text(dlr.supervisor_ip) + "  " + probe_mac_text(dlr.supervisor_mac);
            ImGui::TextUnformatted(supervisor.c_str());
        }

        for (int i = 0; i < CONNECTION_COUNTER_COUNT; i++)
        {
            ImGui::TableNextColumn();
            number_cell(report->connections[i].valid, report->connections[i].value,
                        CONNECTION_COUNTER_IS_ERROR[i]);
        }

        ImGui::TableNextColumn();
        number_cell(!report->ports.empty(), device_port_errors(*report), true);
        ImGui::TableNextColumn();
        number_cell(!report->modules.empty(), (uint64_t)device_bad_modules(*report), true);
        ImGui::TableNextColumn();
        if (identity.valid)
        {
            ImGui::Text("%08X", identity.serial);
        }
        ImGui::TableNextColumn();
        text_cell(report->error.c_str(), colors.warning);
    }
    ImGui::EndTable();
}

void tables_draw_ports(const std::vector<const DeviceReport*>& reports, const TableFilter& filter)
{
    const ThemeColors& colors = theme_colors();
    int counter_count = (int)(sizeof(PORT_COUNTERS) / sizeof(PORT_COUNTERS[0]));
    int columns = 6 + counter_count;
    if (!ImGui::BeginTable("ports", columns, TABLE_FLAGS))
    {
        return;
    }
    setup_frozen();
    ImGui::TableSetupColumn("Name");
    ImGui::TableSetupColumn("IP");
    ImGui::TableSetupColumn("Port");
    ImGui::TableSetupColumn("Link");
    ImGui::TableSetupColumn("Errors");
    for (const CounterColumn& column : PORT_COUNTERS)
    {
        ImGui::TableSetupColumn(column.title);
    }
    ImGui::TableSetupColumn("MAC");
    ImGui::TableHeadersRow();

    for (const DeviceReport* report : reports)
    {
        if (!tables_text_matches(*report, filter))
        {
            continue;
        }
        for (const EthernetPort& port : report->ports)
        {
            bool problem = port_has_problem(port);
            if (filter.only_problems && !problem)
            {
                continue;
            }
            ImGui::TableNextRow();
            name_cells(*report, problem);

            ImGui::TableNextColumn();
            if (port.label.empty())
            {
                ImGui::Text("%d", port.instance);
            }
            else
            {
                ImGui::Text("%d %s", port.instance, port.label.c_str());
            }
            ImGui::TableNextColumn();
            std::string link = probe_link_text(port);
            bool link_ok = link.find("full") != std::string::npos;
            text_cell(link.c_str(), link_ok ? colors.ok : colors.warning);
            ImGui::TableNextColumn();
            number_cell(port.has_interface_counters || port.has_media_counters,
                        probe_port_error_total(port), true);

            for (const CounterColumn& column : PORT_COUNTERS)
            {
                ImGui::TableNextColumn();
                bool media = column.source == CounterSource::MEDIA;
                bool valid = media ? port.has_media_counters : port.has_interface_counters;
                uint32_t value = media ? port.media_counters[column.index]
                                       : port.interface_counters[column.index];
                number_cell(valid, value, column.is_error);
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(port.has_mac ? probe_mac_text(port.mac).c_str() : "");
        }
    }
    ImGui::EndTable();
}

void tables_draw_modules(const std::vector<const DeviceReport*>& reports,
                         const TableFilter& filter)
{
    const ThemeColors& colors = theme_colors();
    int columns = 8;
    if (!ImGui::BeginTable("modules", columns, TABLE_FLAGS))
    {
        return;
    }
    setup_frozen();
    ImGui::TableSetupColumn("Name");
    ImGui::TableSetupColumn("IP");
    ImGui::TableSetupColumn("Slot");
    ImGui::TableSetupColumn("Product");
    ImGui::TableSetupColumn("Rev");
    ImGui::TableSetupColumn("Status");
    ImGui::TableSetupColumn("Serial");
    ImGui::TableSetupColumn("Error");
    ImGui::TableHeadersRow();

    for (const DeviceReport* report : reports)
    {
        if (!tables_text_matches(*report, filter))
        {
            continue;
        }
        for (const ModuleSlot& module : report->modules)
        {
            const Identity& identity = module.identity;
            bool problem = !identity.valid || probe_identity_faulted(identity.status);
            if (filter.only_problems && !problem)
            {
                continue;
            }
            ImGui::TableNextRow();
            name_cells(*report, problem);
            ImGui::TableNextColumn();
            ImGui::Text("%d", module.slot);
            ImGui::TableNextColumn();
            if (!identity.valid)
            {
                text_cell("no answer", colors.fault);
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
            }
            else
            {
                ImGui::TextUnformatted(identity.product_name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%u.%03u", identity.revision_major, identity.revision_minor);
                ImGui::TableNextColumn();
                std::string status = probe_identity_status_text(identity.status);
                text_cell(status.c_str(),
                          probe_identity_faulted(identity.status) ? colors.fault : colors.text);
                ImGui::TableNextColumn();
                ImGui::Text("%08X", identity.serial);
            }
            ImGui::TableNextColumn();
            text_cell(module.error.c_str(), colors.warning);
        }
    }
    ImGui::EndTable();
}

void tables_set_device_sort(int column, bool descending)
{
    device_sort_column = column >= 0 && column < DEVICE_COLUMN_COUNT ? column : -1;
    device_sort_descending = descending;
}

bool tables_text_matches(const DeviceReport& report, const TableFilter& filter)
{
    if (filter.text.empty())
    {
        return true;
    }
    return contains_ignoring_case(report.name, filter.text) ||
           contains_ignoring_case(report.ip, filter.text) ||
           contains_ignoring_case(report.identity.product_name, filter.text);
}

// Restores the remembered sort on a freshly created table.
static void setup_device_column(const char* title, int& column)
{
    ImGuiTableColumnFlags flags = 0;
    if (column == device_sort_column)
    {
        flags |= ImGuiTableColumnFlags_DefaultSort;
        if (device_sort_descending)
        {
            flags |= ImGuiTableColumnFlags_PreferSortDescending;
        }
    }
    ImGui::TableSetupColumn(title, flags);
    column++;
}

static SortKey device_sort_key(const DeviceReport& report, int column)
{
    const Identity& identity = report.identity;
    const DlrState& dlr = report.dlr;
    if (column >= COLUMN_COUNTERS && column < COLUMN_PORT_ERRORS)
    {
        const ReadValue& counter = report.connections[column - COLUMN_COUNTERS];
        return number_key(counter.valid, (double)counter.value);
    }

    uint32_t ip = 0;
    switch ((DeviceColumn)column)
    {
        case COLUMN_NAME:
            return text_key(report.name);
        case COLUMN_IP:
            return number_key(enip_parse_ip(report.ip, ip), (double)ip);
        case COLUMN_RESULT:
            return number_key(true, (double)report.result);
        case COLUMN_PRODUCT:
            return identity.valid ? text_key(identity.product_name) : SortKey();
        case COLUMN_REVISION:
            return number_key(identity.valid,
                              identity.revision_major * 1000.0 + identity.revision_minor);
        case COLUMN_STATUS:
            // Faulted first when descending: fault bits are the high bits of the status word.
            return number_key(identity.valid,
                              (probe_identity_faulted(identity.status) ? 65536.0 : 0.0) +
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
            return report.error.empty() ? SortKey() : text_key(report.error);
        case COLUMN_COUNTERS:
        case DEVICE_COLUMN_COUNT:
            break;
    }
    return SortKey();
}

static bool device_less(const DeviceReport* a, const DeviceReport* b)
{
    SortKey key_a = device_sort_key(*a, device_sort_column);
    SortKey key_b = device_sort_key(*b, device_sort_column);
    if (key_a.valid != key_b.valid)
    {
        return key_a.valid; // missing values last, whichever way the column sorts
    }
    if (!key_a.valid)
    {
        return false;
    }

    int order = 0;
    if (key_a.is_text)
    {
        order = _stricmp(key_a.text.c_str(), key_b.text.c_str());
    }
    else
    {
        order = key_a.number < key_b.number ? -1 : (key_a.number > key_b.number ? 1 : 0);
    }
    return device_sort_descending ? order > 0 : order < 0;
}

static uint64_t device_port_errors(const DeviceReport& report)
{
    uint64_t total = 0;
    for (const EthernetPort& port : report.ports)
    {
        total += probe_port_error_total(port);
    }
    return total;
}

static int device_bad_modules(const DeviceReport& report)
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

static SortKey number_key(bool valid, double number)
{
    SortKey key;
    key.valid = valid;
    key.number = number;
    return key;
}

static SortKey text_key(const std::string& text)
{
    SortKey key;
    key.valid = !text.empty();
    key.is_text = true;
    key.text = text;
    return key;
}

static void setup_frozen()
{
    ImGui::TableSetupScrollFreeze(FROZEN_COLUMNS, FROZEN_ROWS);
}

// Name and IP, on a tinted row when something is wrong.
static void name_cells(const DeviceReport& report, bool problem)
{
    if (problem)
    {
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, theme_colors().fault_row);
    }
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(report.name.empty() ? "-" : report.name.c_str());
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(report.ip.c_str());
}

static void text_cell(const char* text, ImU32 color)
{
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

// Blank when not read; red when an error counter isn't zero.
static void number_cell(bool valid, uint64_t value, bool is_error)
{
    if (!valid)
    {
        ImGui::TextDisabled("-");
        return;
    }
    char text[24];
    snprintf(text, sizeof(text), "%llu", (unsigned long long)value);
    const ThemeColors& colors = theme_colors();
    text_cell(text, is_error && value > 0 ? colors.fault : colors.text);
}

static bool contains_ignoring_case(const std::string& text, const std::string& part)
{
    if (part.size() > text.size())
    {
        return false;
    }
    for (size_t start = 0; start + part.size() <= text.size(); start++)
    {
        bool same = true;
        for (size_t i = 0; i < part.size() && same; i++)
        {
            same = tolower((unsigned char)text[start + i]) == tolower((unsigned char)part[i]);
        }
        if (same)
        {
            return true;
        }
    }
    return false;
}

static bool port_has_problem(const EthernetPort& port)
{
    if (probe_port_error_total(port) > 0)
    {
        return true;
    }
    return probe_link_text(port).find("HALF") != std::string::npos;
}
