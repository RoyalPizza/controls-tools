#include "gui/tables.hpp"

#include "enip.hpp"
#include "gui/theme.hpp"

#include "imgui.h"

#include <cctype>
#include <cstdio>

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
    int columns = 13 + CONNECTION_COUNTER_COUNT;
    if (!ImGui::BeginTable("devices", columns, TABLE_FLAGS))
    {
        return;
    }
    setup_frozen();
    ImGui::TableSetupColumn("Name");
    ImGui::TableSetupColumn("IP");
    ImGui::TableSetupColumn("Result");
    ImGui::TableSetupColumn("Product");
    ImGui::TableSetupColumn("Rev");
    ImGui::TableSetupColumn("Status");
    ImGui::TableSetupColumn("Ring");
    ImGui::TableSetupColumn("Ring status");
    ImGui::TableSetupColumn("Supervisor");
    for (const char* title : CONNECTION_COUNTER_TITLES)
    {
        ImGui::TableSetupColumn(title);
    }
    ImGui::TableSetupColumn("Port errors");
    ImGui::TableSetupColumn("Bad modules");
    ImGui::TableSetupColumn("Serial");
    ImGui::TableSetupColumn("First error");
    ImGui::TableHeadersRow();

    for (const DeviceReport* report : reports)
    {
        bool problem = probe_has_problem(*report);
        if ((filter.only_problems && !problem) || !tables_text_matches(*report, filter))
        {
            continue;
        }
        ImGui::TableNextRow();
        name_cells(*report, problem);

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

        uint64_t port_errors = 0;
        for (const EthernetPort& port : report->ports)
        {
            port_errors += probe_port_error_total(port);
        }
        int bad_modules = 0;
        for (const ModuleSlot& module : report->modules)
        {
            if (!module.identity.valid || probe_identity_faulted(module.identity.status))
            {
                bad_modules++;
            }
        }
        ImGui::TableNextColumn();
        number_cell(!report->ports.empty(), port_errors, true);
        ImGui::TableNextColumn();
        number_cell(!report->modules.empty(), (uint64_t)bad_modules, true);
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
