#include <iostream>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <string>
#include <iomanip>
#include <sstream> 

#ifdef _WIN32
    #include <windows.h>
    #pragma comment(lib, "external/hidapi.lib")
    #pragma comment(lib, "external/ViGEmClient.lib")
    #pragma comment(lib, "SetupAPI.Lib")
#endif

#include "hidapi.h"
#include "ViGEm/Client.h"

#define VENDOR_ID  0x19F5
#define PRODUCT_ID 0xFB42

hid_device* g_dev = nullptr;

#include "globals.h"

PVIGEM_CLIENT vigemClient = nullptr;
PVIGEM_TARGET xboxTarget = nullptr;

int wVal = 0;
int aVal = 0;
int sVal = 0;
int dVal = 0;

SHORT convertToStick(int value)
{
    if (value < 0) value = 0;
    if (value > 400) value = 400;

    float normalized = value / 400.0f;
    return static_cast<SHORT>(normalized * 32767.0f);
}

void update_left_stick()
{
    if (!vigemClient || !xboxTarget)
        return;

    static XUSB_REPORT report; // persist
    
    int rawX = dVal - aVal;   // range: -400 → 400
    int rawY = wVal - sVal;   // range: -400 → 400

    // Clamp to expected range
    if (rawX < -400) rawX = -400;
    if (rawX >  400) rawX =  400;
    if (rawY < -400) rawY = -400;
    if (rawY >  400) rawY =  400;

    // Convert full signed range manually
    report.sThumbLX = static_cast<SHORT>((rawX / 400.0f) * 32767.0f);
    report.sThumbLY = static_cast<SHORT>((rawY / 400.0f) * 32767.0f);

    vigem_target_x360_update(vigemClient, xboxTarget, report);
}

bool init_vigem()
{
    vigemClient = vigem_alloc();
    if (!vigemClient)
        return false;

    if (!VIGEM_SUCCESS(vigem_connect(vigemClient)))
        return false;

    xboxTarget = vigem_target_x360_alloc();
    if (!xboxTarget)
        return false;

    if (!VIGEM_SUCCESS(vigem_target_add(vigemClient, xboxTarget)))
        return false;

    std::cout << "ViGEm Xbox 360 controller created\n";
    return true;
}

void send_payload_off()
{
    if (!g_dev)
        return;

    unsigned char write_buf[65] = {0};
    write_buf[0] = 0x00;


    memcpy(&write_buf[1], payload_off, 64);
    hid_write(g_dev, write_buf, sizeof(write_buf));

    std::cout << "\nAnalog OFF packet sent.\n";
}

bool g_cleaned_up = false;

void cleanup()
{
    if (g_cleaned_up)
        return;

    g_cleaned_up = true;

    std::cout << "\nCleaning up...\n";

    send_payload_off();

    if (g_dev)
        hid_close(g_dev);
    if (xboxTarget)
    {
        vigem_target_remove(vigemClient, xboxTarget);
        vigem_target_free(xboxTarget);
    }

    if (vigemClient)
    {
        vigem_disconnect(vigemClient);
        vigem_free(vigemClient);
    }
    hid_exit();
}
void signal_handler(int)
{
    cleanup();
    std::_Exit(0);
}

#ifdef _WIN32
BOOL WINAPI ConsoleHandler(DWORD signal)
{
    if (signal == CTRL_C_EVENT ||
        signal == CTRL_CLOSE_EVENT ||
        signal == CTRL_BREAK_EVENT)
    {
        signal_handler(0);
    }
    return TRUE;
}
#endif

hid_device* open_correct_device()
{
    struct hid_device_info* devs;
    struct hid_device_info* cur;

    devs = hid_enumerate(VENDOR_ID, PRODUCT_ID);
    cur = devs;

    hid_device* handle = nullptr;

    while (cur)
    {
        std::string manufacturer = "";

        if (cur->manufacturer_string)
        {
            std::wstring ws(cur->manufacturer_string);
            manufacturer = std::string(ws.begin(), ws.end());
        }

        printf("Found: %s | MFG: %s | usage_page=%04X usage=%04X\n",
               cur->path,
               manufacturer.c_str(),
               cur->usage_page,
               cur->usage);

        if (manufacturer == "DrunkDeer" &&
            cur->usage_page == 0x01 &&
            cur->usage == 0x00)
        {
            printf("Opening correct interface: %s\n", cur->path);
            handle = hid_open_path(cur->path);
            break;
        }

        cur = cur->next;
    }

    hid_free_enumeration(devs);
    return handle;
}

std::string buildHexString(const uint8_t* packed)
{
    std::ostringstream oss;

    for (int i = 0; i < 4; ++i) {
        oss << std::hex
            << std::setw(2)
            << std::setfill('0')
            << static_cast<int>(packed[i]);
    }

    return oss.str();
}

int main()
{
    if (hid_init())
    {
        std::cout << "hid_init failed\n";
        return 1;
    }

    g_dev = open_correct_device();

    if (!g_dev)
    {
        std::cout << "Failed to open correct DrunkDeer interface\n";
        return 1;
    }

    std::cout << "Device opened successfully\n";
    
    atexit(cleanup);
    
    std::signal(SIGINT,  signal_handler);
    std::signal(SIGTERM, signal_handler);

    #ifndef _WIN32
    std::signal(SIGHUP,  signal_handler);
    #endif

#ifdef _WIN32
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);
#endif
    if (!init_vigem())
    {
        std::cout << "ViGEm init failed\n";
        return 1;
    }
    unsigned char write_buf[65] = {0};
    write_buf[0] = 0x00;

    memcpy(&write_buf[1], enable_payload, 64);
    int res = hid_write(g_dev, write_buf, sizeof(write_buf));
    if (res < 0)
    {
        std::cout << "Write failed: " << hid_error(g_dev) << "\n";
        signal_handler(0);
    }

    std::cout << "Analog enable packet sent\n";
    std::cout << "Reading input reports...\n\n";

    hid_set_nonblocking(g_dev, 0);
    std::string key2 = "0";
    std::string key = key2+"a";
    while (true)
    {
        unsigned char read_buf[30] = {0};

        int bytes_read = hid_read_timeout(g_dev, read_buf, sizeof(read_buf), 1000);
    
        if (bytes_read > 0)
        {
            uint8_t packed[4] = {
                    read_buf[3],
                    read_buf[11],
                    read_buf[14],
                    read_buf[18],
                };
            key = buildHexString(packed);
            int value = read_buf[6] << 8 | read_buf[7];
            auto it = keyMap.find(key);
            if (it != keyMap.end()) {
                std::string k = it->second;

                if (k == "w") wVal = value;
                if (k == "a") aVal = value;
                if (k == "s") sVal = value;
                if (k == "d") dVal = value;

                update_left_stick();
                printf("%s: value: %d\n", it->second, value);
            } else {

            printf("%s: value: %d\n", key, value);}
            key2 = key;
        }
        else if (bytes_read == 0)
        {
            std::cout << "Timeout...\n";
        }
        else
        {
            std::cout << "Read error\n";
            break;
        }
    }
    signal_handler(0);
    return 0;
}
