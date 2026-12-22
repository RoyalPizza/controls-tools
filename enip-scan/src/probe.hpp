#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Reads everything we want from one device, once: identity, every Ethernet port's link and
// error counters, the DLR (ring) object, the Connection Manager counters and, through the
// backplane, the identity of each module in the rack. Each value records whether the device
// answered for it, because not every device has every object.

constexpr int INTERFACE_COUNTER_COUNT = 11;
constexpr int MEDIA_COUNTER_COUNT = 12;
constexpr int CONNECTION_COUNTER_COUNT = 8;
constexpr int MAX_SLOTS = 63; // POINT I/O: adapter plus 63 modules (Rockwell 1734-UM017)
constexpr int MAC_SIZE = 6;

// A number read from the device; valid is false if the device didn't give it.
struct ReadValue
{
    bool valid = false;
    uint32_t value = 0;
};

// What a CIP Identity object says (an adapter or a module).
struct Identity
{
    bool valid = false;
    uint16_t vendor = 0;
    uint16_t device_type = 0;
    uint16_t product_code = 0;
    uint8_t revision_major = 0;
    uint8_t revision_minor = 0;
    uint16_t status = 0;
    uint32_t serial = 0;
    std::string product_name;
};

// Interface counters (Ethernet Link attribute 4), in the order the device sends them.
enum class InterfaceCounter
{
    IN_OCTETS,
    IN_UNICAST,
    IN_NON_UNICAST,
    IN_DISCARDS,
    IN_ERRORS,
    IN_UNKNOWN_PROTOCOLS,
    OUT_OCTETS,
    OUT_UNICAST,
    OUT_NON_UNICAST,
    OUT_DISCARDS,
    OUT_ERRORS,
};

// Media counters (Ethernet Link attribute 5), in the order the device sends them.
enum class MediaCounter
{
    ALIGNMENT_ERRORS,
    FCS_ERRORS,
    SINGLE_COLLISIONS,
    MULTIPLE_COLLISIONS,
    SQE_TEST_ERRORS,
    DEFERRED_TRANSMISSIONS,
    LATE_COLLISIONS,
    EXCESSIVE_COLLISIONS,
    MAC_TRANSMIT_ERRORS,
    CARRIER_SENSE_ERRORS,
    FRAME_TOO_LONG,
    MAC_RECEIVE_ERRORS,
};

// One Ethernet Link object instance: one physical port (or an internal one).
struct EthernetPort
{
    int instance = 0;
    std::string label;      // attribute 10, e.g. "Port 1"; may be empty
    ReadValue speed;        // Mbit/s
    ReadValue flags;        // bit 0 link up, bit 1 full duplex, bits 2-4 negotiation
    bool has_mac = false;
    std::array<uint8_t, MAC_SIZE> mac = {};
    bool has_interface_counters = false;
    std::array<uint32_t, INTERFACE_COUNTER_COUNT> interface_counters = {};
    bool has_media_counters = false;
    std::array<uint32_t, MEDIA_COUNTER_COUNT> media_counters = {};
    std::string error; // why something on this port couldn't be read
};

// The DLR object, as one ring node sees the ring.
struct DlrState
{
    ReadValue topology;          // 0 linear, 1 ring
    ReadValue network_status;    // 0 normal, 1 ring fault, 2 unexpected loop, 3 partial, 4 rapid
    ReadValue supervisor_status; // this node's role
    ReadValue ring_faults;       // only kept by supervisor-capable nodes
    bool has_supervisor = false;
    uint32_t supervisor_ip = 0;
    std::array<uint8_t, MAC_SIZE> supervisor_mac = {};
    bool has_last_active = false; // last node seen on each side of a fault (supervisors)
    uint32_t last_active_ip[2] = {};
    std::array<uint8_t, MAC_SIZE> last_active_mac[2] = {};
    ReadValue capability;
};

// Connection Manager attribute 9 (Connection Entry List): one entry per connection the device
// can hold, and which of them are open right now. Optional in CIP: not every device has it.
struct ConnectionUse
{
    bool valid = false;
    uint32_t open = 0;
    uint32_t max = 0;
};

// One slot of the rack, read through the backplane.
struct ModuleSlot
{
    int slot = 0;
    Identity identity;
    std::string error; // CIP status when the slot didn't answer
};

enum class ProbeResult
{
    NOT_READ,
    OK,          // everything the device has was read
    PARTIAL,     // it answered, but some reads failed for reasons other than "not supported"
    NO_ANSWER,   // no TCP session
};

struct DeviceReport
{
    std::string name;
    std::string ip;
    ProbeResult result = ProbeResult::NOT_READ;
    std::string error;
    uint64_t read_time = 0; // FILETIME of the read
    int read_ms = 0;
    int requests = 0;
    int failed_requests = 0; // no reply or a transport error, not "not supported"

    Identity identity;
    std::vector<EthernetPort> ports;
    DlrState dlr;
    std::array<ReadValue, CONNECTION_COUNTER_COUNT> connections = {};
    ReadValue cpu; // Connection Manager attribute 11 (vendor's CPU utilization), raw
    ConnectionUse connection_use;
    std::vector<ModuleSlot> modules;
    std::string counter_reset; // this refresh's port counter reset: "", "Cleared 2 ports", why not
};

struct ProbeSettings
{
    int timeout_ms = 1500;
    int slot_timeout_ms = 1000;
    int slots = 0;        // read slots 1..slots; 0 reads until 3 empty slots in a row
    bool read_modules = true;
    bool trace = false;
};

// Reads one device. Never fails outright: what went wrong is in the report.
void probe_device(const std::string& name, const std::string& ip, const ProbeSettings& settings,
                  DeviceReport& report);

// Opens a session to ip, trying a second time if the first try gets no answer (the first
// contact with an address can be slow). Returns false (reason in session.error) if neither
// worked.
struct EnipSession;
bool probe_open_session(EnipSession& session, const std::string& ip,
                        const ProbeSettings& settings);

// Zeroes the interface and media counters of every Ethernet port (CIP Get_And_Clear, the one
// thing this program changes on a device: statistics only, no setting or configuration). The counts from just before are logged. Returns
// true if every port's counters were cleared; result says what happened either way.
bool probe_clear_port_counters(const std::string& ip, const ProbeSettings& settings,
                               std::string& result);

// True for the devices whose port counters may be reset: 1734-AENTR adapters and 843ES safety
// encoders, by vendor and product code, or other adapter series by a Rockwell catalog name
// starting 1734-AENT. Only statistics are cleared; nothing about how a device runs changes.
bool probe_can_reset_counters(const Identity& identity);

// Column names for the counters, for tables and CSV.
const char* probe_interface_counter_name(InterfaceCounter counter);
const char* probe_media_counter_name(MediaCounter counter);
const char* probe_connection_counter_name(int index);

// Text for enum values the device reports.
const char* probe_dlr_topology_text(uint32_t value);
const char* probe_dlr_status_text(uint32_t value);
const char* probe_dlr_role_text(uint32_t value);
const char* probe_result_text(ProbeResult result);

// "Owned, configured, minor recoverable fault" style text for an Identity status word.
std::string probe_identity_status_text(uint16_t status);

// True if the identity status word has any fault bit set.
bool probe_identity_faulted(uint16_t status);

// "AA:BB:CC:DD:EE:FF".
std::string probe_mac_text(const std::array<uint8_t, MAC_SIZE>& mac);

// "100M full", "link down", ... from the speed and flags.
std::string probe_link_text(const EthernetPort& port);

// Sum of the error counters on a port (in/out errors, discards, all media errors).
uint64_t probe_port_error_total(const EthernetPort& port);

// True if anything in the report deserves a look: no answer, faults, ring not normal, port
// errors, connection errors.
bool probe_has_problem(const DeviceReport& report);

// Parses a Connection Entry List reply (a UINT entry count, then one bit per entry, set when that
// connection is open). Returns false, and out not valid, if it is short or has no entries.
bool probe_parse_connection_entries(const std::vector<uint8_t>& data, ConnectionUse& out);

// True if every connection entry is in use: the device can't take another connection.
bool probe_connections_full(const ConnectionUse& use);

// "7 / 32", or "" when the device didn't give it.
std::string probe_connection_use_text(const ConnectionUse& use);
