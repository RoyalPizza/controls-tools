// enip-scan.exe: reads every EtherNet/IP device in devices.ini once when you press Refresh
// (identity, port counters, ring state, connection counters, rack modules), shows the results
// and saves them as CSV under snapshots\ next to the exe.
//
//   enip-scan.exe [--devices <file>] [--refresh]
//   --devices    the device list (default: devices.ini next to the exe)
//   --refresh    start a refresh straight away
//   --sort <column> [--descending]
//                sort the --page table by that column (0 = Name), as a header click would
//   --test-click <x> <y> <left|right|hover> <ms>
//                a mouse click (or, for hover, only a move) at window pixel x, y, ms after the
//                first results show (repeatable; for checking menus, buttons and tooltips)
//   --screenshot <out.bmp> [--page devices|ports|modules] [--delay <ms>]
//                save the window after the delay and quit (for checking the UI)
#include "enip.hpp"
#include "file.hpp"
#include "gui/tables.hpp"
#include "gui/theme.hpp"
#include "log.hpp"
#include "probe.hpp"
#include "report.hpp"
#include "scan.hpp"
#include "utf8.hpp"
#include "version.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <winsock2.h>
#include <windows.h>
#include <d3d11.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

constexpr int WINDOW_WIDTH = 1400;
constexpr int WINDOW_HEIGHT = 820;
constexpr float UI_FONT_SIZE = 17.0f;
constexpr const wchar_t* WINDOW_CLASS = L"RoyalPizza.EnipScan";
constexpr const wchar_t* APP_NAME = L"enip-scan";
constexpr const char* DEVICES_FILE_NAME = "devices.ini";
constexpr const char* LOG_FILE_NAME = "enip-scan.log";
constexpr const char* PREVIOUS_LOG_FILE_NAME = "enip-scan.previous.log";
constexpr const char* SNAPSHOTS_FOLDER_NAME = "snapshots\\";
constexpr UINT SCAN_PROGRESS_MESSAGE = WM_APP + 1;
constexpr int IDLE_FRAMES_BEFORE_WAIT = 3;
constexpr UINT SWAP_CHAIN_BUFFERS = 2;
constexpr DWORD OCCLUDED_SLEEP_MS = 50;
constexpr int DEFAULT_SCREENSHOT_DELAY_MS = 3000;
constexpr int FIND_WAIT_MS = 2500;
constexpr size_t RANGE_BUFFER_SIZE = 128;
constexpr size_t FILTER_BUFFER_SIZE = 128;
constexpr const char* SEGOE_FONT = "segoeui.ttf";
constexpr const char* JAPANESE_FONT = "YuGothR.ttc";

enum class Page
{
    DEVICES,
    PORTS,
    MODULES,
};

// A scripted click (--test-click).
struct TestClick
{
    float x = 0.0f;
    float y = 0.0f;
    int button = 0; // ImGuiMouseButton
    bool hover_only = false;
    ULONGLONG after_ms = 0;
    bool pressed = false;
    bool done = false;
};

// One Find devices result.
struct FoundDevice
{
    EnipIdentity identity;
    bool in_list = false;
    bool selected = false;
};

// The window, the GPU, the device list, the refresh and the UI state. One window per process.
struct Gui
{
    HWND hwnd = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGISwapChain* swap_chain = nullptr;
    ID3D11RenderTargetView* render_target = nullptr;
    bool occluded = false;
    UINT resize_width = 0;
    UINT resize_height = 0;
    float dpi_scale = 1.0f;
    float new_dpi_scale = 0.0f;
    int idle_frames = 0;
    bool quit = false;

    std::string app_folder; // the exe's folder: devices.ini, the log and snapshots live here
    std::string devices_path;
    DeviceList list;
    std::vector<std::string> list_errors;
    bool list_found = false;

    Scan scan;
    bool have_results = false;
    // The last finished refresh. It stays on screen while the next one reads, and the tables
    // keep their sort, scroll and column widths, so a refresh only changes the numbers.
    std::vector<DeviceReport> results;
    std::vector<const DeviceReport*> shown; // into results, in device-list order
    bool open_reset_all = false;
    std::string saved_folder;
    std::string status;
    bool status_is_error = false;

    Page page = Page::DEVICES;
    bool select_page = true;
    TableFilter filter;
    char filter_text[FILTER_BUFFER_SIZE] = {};

    bool open_find = false;
    char find_range[RANGE_BUFFER_SIZE] = {};
    std::vector<FoundDevice> found;
    std::string find_status;

    bool refresh_at_start = false;
    std::vector<TestClick> test_clicks;
    ULONGLONG results_at = 0; // when the first results showed, for test clicks
    std::string screenshot_path;
    ULONGLONG screenshot_at = 0;
};

static Gui gui;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wparam,
                                                             LPARAM lparam);

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
static bool read_command_line();
static bool create_device();
static void destroy_device();
static void create_render_target();
static void destroy_render_target();
static void setup_imgui();
static ImFont* add_font_file(const char* name, bool merge, const ImWchar* ranges);
static void load_devices();
static void start_refresh(const std::vector<std::string>& reset_ips);
static void adapter_ips(std::vector<std::string>& out);
static void draw_reset_all_window();
static void on_scan_progress();
static void collect_shown();
static void run_frame();
static void draw_toolbar();
static void draw_page_tabs();
static void draw_page();
static void draw_status_bar();
static void draw_find_window();
static void find_devices();
static void add_found_devices();
static void open_path(const std::string& path);
static void save_screenshot();
static bool write_bmp(const std::string& path, const uint8_t* pixels, int width, int height,
                      int pitch);
static std::wstring wide(const std::string& text);

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    gui.app_folder = file_executable_folder();
    log_open_file(gui.app_folder + LOG_FILE_NAME, gui.app_folder + PREVIOUS_LOG_FILE_NAME);
    log_info("enip-scan %s starting", VERSION_TEXT);
    gui.devices_path = gui.app_folder + DEVICES_FILE_NAME;
    if (!read_command_line())
    {
        return 1;
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        log_error("can't start Winsock");
        return 1;
    }

    float dpi_scale = ImGui_ImplWin32_GetDpiScaleForMonitor(
        MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));
    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    window_class.lpszClassName = WINDOW_CLASS;
    RegisterClassExW(&window_class);
    gui.hwnd =
        CreateWindowW(WINDOW_CLASS, APP_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                      (int)(WINDOW_WIDTH * dpi_scale), (int)(WINDOW_HEIGHT * dpi_scale), nullptr,
                      nullptr, instance, nullptr);
    if (gui.hwnd == nullptr || !create_device())
    {
        log_error("can't create the window or the Direct3D 11 device");
        destroy_device();
        UnregisterClassW(WINDOW_CLASS, instance);
        WSACleanup();
        return 1;
    }
    ShowWindow(gui.hwnd, show);
    UpdateWindow(gui.hwnd);

    gui.dpi_scale = (float)GetDpiForWindow(gui.hwnd) / (float)USER_DEFAULT_SCREEN_DPI;
    setup_imgui();
    load_devices();
    if (gui.refresh_at_start)
    {
        start_refresh({});
    }

    // Main loop: messages, then a frame. Sleeps when nothing changes.
    while (!gui.quit)
    {
        bool screenshot_waiting = !gui.screenshot_path.empty();
        if (gui.idle_frames >= IDLE_FRAMES_BEFORE_WAIT && !screenshot_waiting)
        {
            WaitMessage();
        }

        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            gui.idle_frames = 0;
            if (msg.message == WM_QUIT)
            {
                gui.quit = true;
            }
        }
        if (gui.quit)
        {
            break;
        }
        if (IsIconic(gui.hwnd))
        {
            continue;
        }
        if (gui.occluded && gui.swap_chain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED)
        {
            Sleep(OCCLUDED_SLEEP_MS);
            continue;
        }
        gui.occluded = false;

        if (gui.resize_width != 0 && gui.resize_height != 0)
        {
            destroy_render_target();
            gui.swap_chain->ResizeBuffers(0, gui.resize_width, gui.resize_height,
                                          DXGI_FORMAT_UNKNOWN, 0);
            gui.resize_width = 0;
            gui.resize_height = 0;
            create_render_target();
        }
        if (gui.new_dpi_scale > 0.0f)
        {
            theme_apply(gui.new_dpi_scale);
            gui.dpi_scale = gui.new_dpi_scale;
            gui.new_dpi_scale = 0.0f;
        }

        run_frame();
        gui.idle_frames++;
    }

    scan_wait(gui.scan);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroy_device();
    DestroyWindow(gui.hwnd);
    UnregisterClassW(WINDOW_CLASS, instance);
    WSACleanup();
    log_info("exiting");
    log_close_file();
    return 0;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam))
    {
        return 1;
    }

    switch (msg)
    {
        case WM_SIZE:
            if (wparam != SIZE_MINIMIZED)
            {
                gui.resize_width = LOWORD(lparam);
                gui.resize_height = HIWORD(lparam);
            }
            return 0;

        case WM_DPICHANGED:
        {
            gui.new_dpi_scale = (float)HIWORD(wparam) / (float)USER_DEFAULT_SCREEN_DPI;
            const RECT* suggested = (const RECT*)lparam;
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }

        case SCAN_PROGRESS_MESSAGE:
            on_scan_progress();
            return 0;

        case WM_SYSCOMMAND:
            if ((wparam & 0xFFF0) == SC_KEYMENU) // no beep on Alt
            {
                return 0;
            }
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static bool read_command_line()
{
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (arguments == nullptr)
    {
        return false;
    }

    bool ok = true;
    int delay_ms = DEFAULT_SCREENSHOT_DELAY_MS;
    int sort_column = -1;
    bool sort_descending = false;
    for (int i = 1; i < count && ok; i++)
    {
        std::string argument;
        std::string next;
        utf8_from_wide(arguments[i], argument);
        bool has_next = i + 1 < count && utf8_from_wide(arguments[i + 1], next);
        if (argument == "--refresh")
        {
            gui.refresh_at_start = true;
        }
        else if (argument == "--devices" && has_next)
        {
            gui.devices_path = next;
            i++;
        }
        else if (argument == "--sort" && has_next)
        {
            sort_column = atoi(next.c_str());
            i++;
        }
        else if (argument == "--test-click" && i + 4 < count)
        {
            std::string values[4];
            for (int j = 0; j < 4; j++)
            {
                utf8_from_wide(arguments[i + 1 + j], values[j]);
            }
            TestClick click;
            click.x = (float)atof(values[0].c_str());
            click.y = (float)atof(values[1].c_str());
            click.button = values[2] == "right" ? ImGuiMouseButton_Right : ImGuiMouseButton_Left;
            click.hover_only = values[2] == "hover";
            click.after_ms = (ULONGLONG)atoi(values[3].c_str());
            gui.test_clicks.push_back(click);
            i += 4;
        }
        else if (argument == "--descending")
        {
            sort_descending = true;
        }
        else if (argument == "--screenshot" && has_next)
        {
            gui.screenshot_path = next;
            i++;
        }
        else if (argument == "--delay" && has_next)
        {
            delay_ms = atoi(next.c_str());
            i++;
        }
        else if (argument == "--page" && has_next)
        {
            gui.page = next == "ports"     ? Page::PORTS
                       : next == "modules" ? Page::MODULES
                                           : Page::DEVICES;
            i++;
        }
        else
        {
            log_error("unknown argument %s", argument.c_str());
            ok = false;
        }
    }
    LocalFree(arguments);
    TableKind kind = gui.page == Page::PORTS     ? TableKind::PORTS
                     : gui.page == Page::MODULES ? TableKind::MODULES
                                                 : TableKind::DEVICES;
    tables_set_sort(kind, sort_column, sort_descending);
    gui.screenshot_at = GetTickCount64() + (ULONGLONG)delay_ms;
    return ok;
}

static bool create_device()
{
    DXGI_SWAP_CHAIN_DESC description = {};
    description.BufferCount = SWAP_CHAIN_BUFFERS;
    description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferDesc.RefreshRate.Numerator = 60;
    description.BufferDesc.RefreshRate.Denominator = 1;
    description.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = gui.hwnd;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL level;
    HRESULT result = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &description,
        &gui.swap_chain, &gui.device, &level, &gui.context);
    if (result == DXGI_ERROR_UNSUPPORTED)
    {
        // No usable GPU (common on plant PCs and VMs): Windows' software rasterizer.
        result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels,
                                               2, D3D11_SDK_VERSION, &description, &gui.swap_chain,
                                               &gui.device, &level, &gui.context);
    }
    if (FAILED(result))
    {
        return false;
    }
    create_render_target();
    return true;
}

static void destroy_device()
{
    destroy_render_target();
    if (gui.swap_chain != nullptr)
    {
        gui.swap_chain->Release();
        gui.swap_chain = nullptr;
    }
    if (gui.context != nullptr)
    {
        gui.context->Release();
        gui.context = nullptr;
    }
    if (gui.device != nullptr)
    {
        gui.device->Release();
        gui.device = nullptr;
    }
}

static void create_render_target()
{
    ID3D11Texture2D* back_buffer = nullptr;
    if (FAILED(gui.swap_chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))))
    {
        return;
    }
    gui.device->CreateRenderTargetView(back_buffer, nullptr, &gui.render_target);
    back_buffer->Release();
}

static void destroy_render_target()
{
    if (gui.render_target != nullptr)
    {
        gui.render_target->Release();
        gui.render_target = nullptr;
    }
}

// Segoe UI from Windows, with Yu Gothic merged in for the title's kanji.
static void setup_imgui()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // no imgui.ini next to the exe
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    theme_apply(gui.dpi_scale);

    ImFont* font = add_font_file(SEGOE_FONT, false, nullptr);
    if (font != nullptr)
    {
        add_font_file(JAPANESE_FONT, true, io.Fonts->GetGlyphRangesJapanese());
    }
    else
    {
        font = io.Fonts->AddFontDefault();
    }
    io.FontDefault = font;

    ImGui_ImplWin32_Init(gui.hwnd);
    ImGui_ImplDX11_Init(gui.device, gui.context);
}

static ImFont* add_font_file(const char* name, bool merge, const ImWchar* ranges)
{
    std::string folder = file_windows_folder();
    std::string path = folder + "Fonts\\" + name;
    if (folder.empty() || !file_exists(path))
    {
        log_warning("font %s not found", name);
        return nullptr;
    }
    ImFontConfig config;
    config.MergeMode = merge;
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), UI_FONT_SIZE, &config, ranges);
}

// Reads devices.ini, creating it with comments the first time.
static void load_devices()
{
    if (!file_exists(gui.devices_path))
    {
        file_write_all(gui.devices_path, scan_default_devices_text());
        log_info("created %s", gui.devices_path.c_str());
    }
    gui.list_found = scan_load_devices(gui.devices_path, gui.list, gui.list_errors);
    for (const std::string& error : gui.list_errors)
    {
        log_warning("%s: %s", gui.devices_path.c_str(), error.c_str());
    }
    snprintf(gui.find_range, sizeof(gui.find_range), "%s", gui.list.find_range.c_str());
}

// Reads every device; the ones in reset_ips get their port counters zeroed just before.
static void start_refresh(const std::vector<std::string>& reset_ips)
{
    if (gui.scan.running)
    {
        return;
    }
    load_devices(); // pick up edits made since the last refresh
    for (DeviceEntry& device : gui.list.devices)
    {
        for (const std::string& ip : reset_ips)
        {
            device.reset_counters = device.reset_counters || device.ip == ip;
        }
    }
    if (gui.list.devices.empty())
    {
        gui.status = "No devices in devices.ini. Use Find devices, or add [device] sections.";
        gui.status_is_error = true;
        return;
    }
    gui.status_is_error = false;
    if (!scan_start(gui.scan, gui.list, gui.hwnd, SCAN_PROGRESS_MESSAGE))
    {
        gui.status = "Couldn't start the refresh (see enip-scan.log).";
        gui.status_is_error = true;
    }
}

// The new results replace the old ones all at once, when every device is read: tables filled
// row by row would resize their columns on every row.
static void on_scan_progress()
{
    if (!scan_check_finished(gui.scan))
    {
        return;
    }
    if (gui.results_at == 0)
    {
        gui.results_at = GetTickCount64();
    }
    gui.results = std::move(gui.scan.reports);
    gui.scan.reports.clear();
    collect_shown();
    gui.have_results = true;
    gui.saved_folder.clear();

    std::string folder;
    bool saved = report_save(gui.app_folder + SNAPSHOTS_FOLDER_NAME, gui.scan.started_time,
                             gui.results, folder);
    int answered = 0;
    int problems = 0;
    int resets_asked = 0;
    int resets_done = 0;
    for (size_t i = 0; i < gui.results.size(); i++)
    {
        const DeviceReport& report = gui.results[i];
        answered += report.result != ProbeResult::NO_ANSWER ? 1 : 0;
        problems += probe_has_problem(report) ? 1 : 0;
        resets_asked += gui.scan.devices[i].reset_counters ? 1 : 0;
        resets_done += report.counter_reset.rfind("Cleared", 0) == 0 ? 1 : 0;
    }
    char text[320];
    snprintf(text, sizeof(text), "Refreshed %s: %d devices, %d answered, %d with problems, %.1f s.",
             report_time_text(gui.scan.started_time).c_str(), (int)gui.results.size(),
             answered, problems, (double)gui.scan.elapsed_ms / 1000.0);
    gui.status = text;
    if (resets_asked > 0)
    {
        snprintf(text, sizeof(text), " Port counters reset on %d of %d adapters.", resets_done,
                 resets_asked);
        gui.status += text;
    }
    gui.status_is_error = !saved;
    if (saved)
    {
        gui.saved_folder = folder;
    }
    else
    {
        gui.status += " Saving the CSV files failed (see enip-scan.log).";
    }
}

static void collect_shown()
{
    gui.shown.clear();
    for (const DeviceReport& report : gui.results)
    {
        gui.shown.push_back(&report);
    }
}

// The IPs of every device in the last results whose port counters may be reset.
static void adapter_ips(std::vector<std::string>& out)
{
    out.clear();
    for (const DeviceReport& report : gui.results)
    {
        if (probe_can_reset_counters(report.identity))
        {
            out.push_back(report.ip);
        }
    }
}

static void run_frame()
{
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    // --test-click: pressed on one frame, released on the next, as a person's click.
    for (TestClick& click : gui.test_clicks)
    {
        if (click.done || gui.results_at == 0 ||
            GetTickCount64() < gui.results_at + click.after_ms)
        {
            continue;
        }
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(click.x, click.y);
        if (click.hover_only)
        {
            click.done = true;
            break;
        }
        io.AddMouseButtonEvent(click.button, !click.pressed);
        click.done = click.pressed;
        click.pressed = true;
        break;
    }
    ImGui::NewFrame();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("main", nullptr, flags);
    theme_draw_pattern(ImGui::GetWindowDrawList(), viewport->WorkPos,
                       ImVec2(viewport->WorkPos.x + viewport->WorkSize.x,
                              viewport->WorkPos.y + viewport->WorkSize.y),
                       gui.dpi_scale);
    tables_set_busy(gui.scan.running);
    draw_toolbar();
    draw_page_tabs();
    draw_page();
    draw_status_bar();
    draw_find_window();
    draw_reset_all_window();
    ImGui::End();

    std::string reset_ip;
    if (tables_take_reset_request(reset_ip))
    {
        log_info("port counter reset asked for %s", reset_ip.c_str());
        start_refresh({ reset_ip });
    }

    ImGui::Render();
    const float clear[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    gui.context->OMSetRenderTargets(1, &gui.render_target, nullptr);
    gui.context->ClearRenderTargetView(gui.render_target, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    if (!gui.screenshot_path.empty() && GetTickCount64() >= gui.screenshot_at)
    {
        save_screenshot();
        gui.screenshot_path.clear();
        gui.quit = true;
    }
    HRESULT result = gui.swap_chain->Present(1, 0); // vsync
    gui.occluded = result == DXGI_STATUS_OCCLUDED;
}

static void draw_toolbar()
{
    const ThemeColors& colors = theme_colors();
    ImGui::PushStyleColor(ImGuiCol_Text, colors.accent);
    ImGui::TextUnformatted(theme_title());
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextUnformatted("enip-scan");
    ImGui::SameLine(0.0f, 24.0f * gui.dpi_scale);

    ImGui::BeginDisabled(gui.scan.running);
    if (ImGui::Button(gui.scan.running ? "Reading..." : "Refresh"))
    {
        start_refresh({});
    }
    ImGui::SameLine();
    if (ImGui::Button("Find devices..."))
    {
        gui.open_find = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Edit devices.ini"))
    {
        open_path(gui.devices_path);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(gui.saved_folder.empty());
    if (ImGui::Button("Open CSV folder"))
    {
        open_path(gui.saved_folder);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    std::vector<std::string> adapters;
    adapter_ips(adapters);
    ImGui::BeginDisabled(gui.scan.running || adapters.empty());
    if (ImGui::Button("Reset All Port Counters..."))
    {
        gui.open_reset_all = true;
    }
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, 24.0f * gui.dpi_scale);
    ImGui::Checkbox("Only problems", &gui.filter.only_problems);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f * gui.dpi_scale);
    if (ImGui::InputTextWithHint("##filter", "Filter name, IP, product", gui.filter_text,
                                 sizeof(gui.filter_text)))
    {
        gui.filter.text = gui.filter_text;
    }

    if (gui.scan.running)
    {
        int done = (int)InterlockedCompareExchange(&gui.scan.done, 0, 0);
        int total = (int)gui.scan.devices.size();
        char text[64];
        snprintf(text, sizeof(text), "%d of %d devices read", done, total);
        ImGui::SameLine(0.0f, 24.0f * gui.dpi_scale);
        ImGui::ProgressBar(total > 0 ? (float)done / (float)total : 0.0f,
                           ImVec2(200.0f * gui.dpi_scale, 0.0f), text);
    }
}

static void draw_page_tabs()
{
    if (!ImGui::BeginTabBar("pages"))
    {
        return;
    }
    const char* names[] = { "Devices", "Ports", "Modules" };
    const Page pages[] = { Page::DEVICES, Page::PORTS, Page::MODULES };
    Page requested = gui.page; // the first tab would overwrite it before the wanted one is drawn
    for (int i = 0; i < 3; i++)
    {
        ImGuiTabItemFlags flags =
            gui.select_page && requested == pages[i] ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(names[i], nullptr, flags))
        {
            gui.page = pages[i];
            ImGui::EndTabItem();
        }
    }
    gui.select_page = false;
    ImGui::EndTabBar();
}

static void draw_page()
{
    float status_height = ImGui::GetFrameHeightWithSpacing();
    ImGui::BeginChild("page", ImVec2(0.0f, -status_height), ImGuiChildFlags_Borders);
    if (!gui.have_results && gui.scan.running)
    {
        ImGui::Spacing();
        ImGui::TextUnformatted("Reading every device once...");
    }
    else if (!gui.have_results)
    {
        ImGui::TextUnformatted("Press Refresh to read every device in devices.ini once.");
        ImGui::Spacing();
        ImGui::Text("%d devices in %s", (int)gui.list.devices.size(), gui.devices_path.c_str());
        for (const std::string& error : gui.list_errors)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, theme_colors().warning);
            ImGui::TextUnformatted(error.c_str());
            ImGui::PopStyleColor();
        }
    }
    else
    {
        switch (gui.page)
        {
            case Page::DEVICES:
                tables_draw_devices(gui.shown, gui.filter);
                break;
            case Page::PORTS:
                tables_draw_ports(gui.shown, gui.filter);
                break;
            case Page::MODULES:
                tables_draw_modules(gui.shown, gui.filter);
                break;
        }
    }
    ImGui::EndChild();
}

static void draw_status_bar()
{
    const ThemeColors& colors = theme_colors();
    std::string text = gui.status;
    if (text.empty())
    {
        text = "Ready.";
    }
    if (!gui.saved_folder.empty())
    {
        text += "  Saved to " + gui.saved_folder;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, gui.status_is_error ? colors.warning : colors.hint);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopStyleColor();
}

// Asks before zeroing the port counters of every adapter and encoder from the last refresh.
static void draw_reset_all_window()
{
    if (gui.open_reset_all)
    {
        ImGui::OpenPopup("Reset All Port Counters");
        gui.open_reset_all = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Reset All Port Counters", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        return;
    }
    std::vector<std::string> adapters;
    adapter_ips(adapters);
    ImGui::Text("Set the Ethernet port counters of %d devices (1734-AENTR adapters and 843ES",
                (int)adapters.size());
    ImGui::TextUnformatted("safety encoders) to zero, then read every device again.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Only the port counters (FCS, alignment, collisions, errors, traffic):");
    ImGui::TextUnformatted("statistics. No setting or configuration changes, and I/O keeps running.");
    ImGui::TextUnformatted("The counts from just before are written to enip-scan.log.");
    ImGui::Spacing();
    if (ImGui::Button("Reset Port Counters"))
    {
        log_info("port counter reset asked for all %d adapters", (int)adapters.size());
        start_refresh(adapters);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel"))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

static void draw_find_window()
{
    if (gui.open_find)
    {
        ImGui::OpenPopup("Find devices");
        gui.open_find = false;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(760.0f * gui.dpi_scale, 520.0f * gui.dpi_scale),
                             ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Find devices", nullptr, ImGuiWindowFlags_NoSavedSettings))
    {
        return;
    }

    ImGui::TextUnformatted("Asks every address in the range who it is (EtherNet/IP ListIdentity).");
    ImGui::SetNextItemWidth(320.0f * gui.dpi_scale);
    ImGui::InputTextWithHint("##range", "10.1.1.1-254 or 10.1.1.0/24", gui.find_range,
                             sizeof(gui.find_range));
    ImGui::SameLine();
    if (ImGui::Button("Search"))
    {
        find_devices();
    }
    ImGui::TextUnformatted(gui.find_status.c_str());

    float buttons_height = ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginTable("found", 6,
                          ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_BordersOuter | ImGuiTableFlags_SizingFixedFit,
                          ImVec2(0.0f, -buttons_height)))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Add");
        ImGui::TableSetupColumn("IP");
        ImGui::TableSetupColumn("Product");
        ImGui::TableSetupColumn("Rev");
        ImGui::TableSetupColumn("Serial");
        ImGui::TableSetupColumn("Note", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < gui.found.size(); i++)
        {
            FoundDevice& device = gui.found[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID((int)i);
            ImGui::BeginDisabled(device.in_list);
            ImGui::Checkbox("##add", &device.selected);
            ImGui::EndDisabled();
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(device.identity.ip.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(device.identity.product_name.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%u.%03u", device.identity.revision_major, device.identity.revision_minor);
            ImGui::TableNextColumn();
            ImGui::Text("%08X", device.identity.serial);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(device.in_list ? "already in devices.ini" : "");
        }
        ImGui::EndTable();
    }

    if (ImGui::Button("Add selected to devices.ini"))
    {
        add_found_devices();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Select all"))
    {
        for (FoundDevice& device : gui.found)
        {
            device.selected = !device.in_list;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Close"))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Blocks for a couple of seconds while replies come in; the window waits with it.
static void find_devices()
{
    std::vector<std::string> addresses;
    std::string error;
    gui.found.clear();
    if (!scan_expand_range(gui.find_range, addresses, error))
    {
        gui.find_status = "Range: " + error;
        return;
    }

    std::vector<EnipIdentity> identities;
    if (!enip_list_identity(addresses, FIND_WAIT_MS, identities))
    {
        gui.find_status = "Couldn't send (see enip-scan.log).";
        return;
    }
    for (const EnipIdentity& identity : identities)
    {
        FoundDevice device;
        device.identity = identity;
        for (const DeviceEntry& entry : gui.list.devices)
        {
            device.in_list = device.in_list || entry.ip == identity.ip;
        }
        device.selected = !device.in_list;
        gui.found.push_back(device);
    }
    char text[160];
    snprintf(text, sizeof(text), "%d addresses asked, %d answered.", (int)addresses.size(),
             (int)identities.size());
    gui.find_status = text;
    gui.list.find_range = gui.find_range;
    log_info("find devices %s: %s", gui.find_range, text);
}

// Appends the selected devices to devices.ini (name left blank to fill in).
static void add_found_devices()
{
    load_devices();
    gui.list.find_range = gui.find_range;
    int added = 0;
    for (const FoundDevice& device : gui.found)
    {
        if (!device.selected || device.in_list)
        {
            continue;
        }
        DeviceEntry entry;
        entry.ip = device.identity.ip;
        gui.list.devices.push_back(entry);
        added++;
    }
    if (scan_save_devices(gui.devices_path, gui.list))
    {
        char text[160];
        snprintf(text, sizeof(text), "Added %d devices to devices.ini. Give them names there.",
                 added);
        gui.status = text;
        gui.status_is_error = false;
    }
    else
    {
        gui.status = "Couldn't save devices.ini (see enip-scan.log).";
        gui.status_is_error = true;
    }
    load_devices();
}

static void open_path(const std::string& path)
{
    ShellExecuteW(nullptr, L"open", wide(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static void save_screenshot()
{
    ID3D11Texture2D* back_buffer = nullptr;
    if (FAILED(gui.swap_chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))))
    {
        log_error("screenshot: can't get the back buffer");
        return;
    }
    D3D11_TEXTURE2D_DESC description;
    back_buffer->GetDesc(&description);
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    if (FAILED(gui.device->CreateTexture2D(&description, nullptr, &staging)))
    {
        back_buffer->Release();
        log_error("screenshot: can't create a staging texture");
        return;
    }
    gui.context->CopyResource(staging, back_buffer);
    back_buffer->Release();

    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(gui.context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)))
    {
        staging->Release();
        log_error("screenshot: can't read the staging texture");
        return;
    }
    bool saved = write_bmp(gui.screenshot_path, (const uint8_t*)mapped.pData,
                           (int)description.Width, (int)description.Height, (int)mapped.RowPitch);
    gui.context->Unmap(staging, 0);
    staging->Release();
    if (saved)
    {
        log_info("screenshot saved to %s", gui.screenshot_path.c_str());
    }
}

// RGBA rows, top first, as a 32-bit BMP (BGRA, bottom-up).
static bool write_bmp(const std::string& path, const uint8_t* pixels, int width, int height,
                      int pitch)
{
    FILE* file = file_open(path, L"wb");
    if (file == nullptr)
    {
        log_error("screenshot: can't write %s", path.c_str());
        return false;
    }
    uint32_t image_size = (uint32_t)(width * height * 4);
    BITMAPFILEHEADER header = {};
    header.bfType = 0x4D42; // "BM"
    header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    header.bfSize = header.bfOffBits + image_size;
    BITMAPINFOHEADER info = {};
    info.biSize = sizeof(info);
    info.biWidth = width;
    info.biHeight = height;
    info.biPlanes = 1;
    info.biBitCount = 32;
    info.biCompression = BI_RGB;
    info.biSizeImage = image_size;
    bool ok =
        fwrite(&header, sizeof(header), 1, file) == 1 && fwrite(&info, sizeof(info), 1, file) == 1;
    std::vector<uint8_t> row((size_t)width * 4);
    for (int y = height - 1; y >= 0 && ok; y--)
    {
        const uint8_t* source = pixels + (size_t)y * (size_t)pitch;
        for (int x = 0; x < width; x++)
        {
            row[(size_t)x * 4 + 0] = source[x * 4 + 2];
            row[(size_t)x * 4 + 1] = source[x * 4 + 1];
            row[(size_t)x * 4 + 2] = source[x * 4 + 0];
            row[(size_t)x * 4 + 3] = 255;
        }
        ok = fwrite(row.data(), 1, row.size(), file) == row.size();
    }
    ok = fclose(file) == 0 && ok;
    return ok;
}

static std::wstring wide(const std::string& text)
{
    std::vector<wchar_t> buffer;
    if (!utf8_to_wide(text, buffer))
    {
        return L"";
    }
    return std::wstring(buffer.data());
}
