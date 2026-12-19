// Valve's Steam Controller for src/pad.rs. macOS's GameController does not know it: without Steam it is a keyboard
// and a mouse ("lizard mode": the left pad is the arrow keys, A is Return, the right pad moves the pointer). This
// reads its own reports from its vendor-defined HID interface, wired and on its dongle, so it works MetalSharp like
// any gamepad, and turns the keyboard and mouse off while MetalSharp is the one using it, so nothing is pressed twice.
#import <Foundation/Foundation.h>
#import <IOKit/hid/IOHIDLib.h>

enum {
    kUp = 1 << 0,
    kDown = 1 << 1,
    kLeft = 1 << 2,
    kRight = 1 << 3,
    kA = 1 << 4,
    kB = 1 << 5,
    kX = 1 << 6,
    kY = 1 << 7,
    kL1 = 1 << 8,
    kR1 = 1 << 9,
    kMenu = 1 << 10,
    kView = 1 << 11,
    kL3 = 1 << 12,
    kR3 = 1 << 13,
};

enum { kValve = 0x28de, kWired = 0x1102, kDongle = 0x1142, kReport = 64, kMaxPads = 8 };

// What a report says: 1 a state (buttons and axes are set), 2 the pad left its dongle, 0 anything else.
// axes: left stick or pad x, y (up is positive), right pad x, y, each -1 to 1.
int ms_steam_parse(const uint8_t *data, size_t length, uint32_t *buttons, float *axes) {
    if (length < kReport || data[0] != 1 || data[1] != 0)
        return 0;
    if (data[2] == 3)
        return length > 4 && data[4] == 1 ? 2 : 0;
    if (data[2] != 1)
        return 0;
    const uint8_t b8 = data[8], b9 = data[9], b10 = data[10];
    uint32_t pressed = 0;
    pressed |= b8 & 0x80 ? kA : 0;
    pressed |= b8 & 0x20 ? kB : 0;
    pressed |= b8 & 0x40 ? kX : 0;
    pressed |= b8 & 0x10 ? kY : 0;
    // a bumper, or a trigger pulled all the way
    pressed |= b8 & (0x08 | 0x02) ? kL1 : 0;
    pressed |= b8 & (0x04 | 0x01) ? kR1 : 0;
    // the left pad clicked at an edge
    pressed |= b9 & 0x01 ? kUp : 0;
    pressed |= b9 & 0x02 ? kRight : 0;
    pressed |= b9 & 0x04 ? kLeft : 0;
    pressed |= b9 & 0x08 ? kDown : 0;
    pressed |= b9 & 0x40 ? kMenu : 0;
    pressed |= b9 & 0x10 ? kView : 0;
    pressed |= b10 & 0x40 ? kL3 : 0;
    pressed |= b10 & 0x04 ? kR3 : 0;
    *buttons = pressed;
    // bytes 16 to 19 are the stick, or the left pad while only it is touched: a finger resting there is no stick
    const bool pad_only = (b10 & 0x08) && !(b10 & 0x80);
    const int16_t lx = (int16_t)(data[16] | data[17] << 8), ly = (int16_t)(data[18] | data[19] << 8);
    const int16_t rx = (int16_t)(data[20] | data[21] << 8), ry = (int16_t)(data[22] | data[23] << 8);
    axes[0] = pad_only ? 0 : lx / 32767.0f;
    axes[1] = pad_only ? 0 : ly / 32767.0f;
    // the right pad only while a finger is on it
    const bool right = b10 & 0x10;
    axes[2] = right ? rx / 32767.0f : 0;
    axes[3] = right ? ry / 32767.0f : 0;
    return 1;
}

typedef struct {
    IOHIDDeviceRef device;
    uint8_t report[kReport];
    uint32_t buttons;
    float axes[4];
    bool live;
    bool lizard_off;
} SteamPad;

static SteamPad pads[kMaxPads];
static IOHIDManagerRef manager;
static bool taken;

static SteamPad *pad_of(IOHIDDeviceRef device) {
    for (int i = 0; i < kMaxPads; i++)
        if (pads[i].device == device)
            return &pads[i];
    return NULL;
}

static void feature(IOHIDDeviceRef device, const uint8_t *bytes, size_t count) {
    uint8_t report[kReport + 1] = {0};
    memcpy(report + 1, bytes, count);
    // report 0: the pad has no report numbers
    IOHIDDeviceSetReport(device, kIOHIDReportTypeFeature, 0, report + 1, kReport);
}

// off: no keys and no pointer from the pad. on: Valve's defaults again.
static void lizard(SteamPad *pad, bool off) {
    if (!pad->device || pad->lizard_off == off)
        return;
    pad->lizard_off = off;
    if (off) {
        const uint8_t clear_keys[] = {0x81};
        const uint8_t no_pointer[] = {0x87, 0x03, 0x08, 0x07, 0x00};
        feature(pad->device, clear_keys, sizeof(clear_keys));
        feature(pad->device, no_pointer, sizeof(no_pointer));
    } else {
        const uint8_t default_keys[] = {0x85};
        const uint8_t default_pointer[] = {0x8e};
        feature(pad->device, default_keys, sizeof(default_keys));
        feature(pad->device, default_pointer, sizeof(default_pointer));
    }
}

static void reported(void *context, IOReturn result, __unused void *sender, __unused IOHIDReportType type,
                     __unused uint32_t report_id, uint8_t *report, CFIndex length) {
    SteamPad *pad = context;
    if (result != kIOReturnSuccess || !pad->device)
        return;
    uint32_t buttons = 0;
    float axes[4] = {0};
    switch (ms_steam_parse(report, (size_t)length, &buttons, axes)) {
    case 1:
        // a pad that just came up on its dongle sends keys again
        if (!pad->live)
            pad->lizard_off = false;
        pad->live = true;
        pad->buttons = buttons;
        memcpy(pad->axes, axes, sizeof(axes));
        lizard(pad, taken);
        break;
    case 2:
        pad->live = false;
        pad->buttons = 0;
        break;
    }
}

static void matched(__unused void *context, __unused IOReturn result, __unused void *sender, IOHIDDeviceRef device) {
    if (pad_of(device))
        return;
    for (int i = 0; i < kMaxPads; i++) {
        SteamPad *pad = &pads[i];
        if (pad->device)
            continue;
        if (IOHIDDeviceOpen(device, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
            return;
        *pad = (SteamPad){.device = (IOHIDDeviceRef)CFRetain(device)};
        IOHIDDeviceRegisterInputReportCallback(device, pad->report, kReport, reported, pad);
        return;
    }
}

static void removed(__unused void *context, __unused IOReturn result, __unused void *sender, IOHIDDeviceRef device) {
    SteamPad *pad = pad_of(device);
    if (!pad)
        return;
    CFRelease(pad->device);
    *pad = (SteamPad){0};
}

static NSDictionary *matching(int product) {
    // the interface of its own reports; the keyboard and mouse ones are left alone (opening those would ask for
    // Input Monitoring)
    return @{
        @kIOHIDVendorIDKey : @(kValve),
        @kIOHIDProductIDKey : @(product),
        @kIOHIDPrimaryUsagePageKey : @(0xff00),
    };
}

// All Steam Controllers as one: how many are on, what is held, the sticks furthest out. On the main thread.
uint32_t ms_steam_pads(uint32_t *buttons, float *axes) {
    if (!manager) {
        manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
        IOHIDManagerSetDeviceMatchingMultiple(manager, (__bridge CFArrayRef) @[ matching(kWired), matching(kDongle) ]);
        IOHIDManagerRegisterDeviceMatchingCallback(manager, matched, NULL);
        IOHIDManagerRegisterDeviceRemovalCallback(manager, removed, NULL);
        IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
        IOHIDManagerOpen(manager, kIOHIDOptionsTypeNone);
    }
    uint32_t count = 0;
    for (int i = 0; i < kMaxPads; i++) {
        const SteamPad *pad = &pads[i];
        if (!pad->device || !pad->live)
            continue;
        count++;
        *buttons |= pad->buttons;
        for (int axis = 0; axis < 4; axis++)
            if (fabsf(pad->axes[axis]) > fabsf(axes[axis]))
                axes[axis] = pad->axes[axis];
    }
    return count;
}

// Whether MetalSharp is using the gamepads now: the pads stop being a keyboard and a mouse while it is.
void ms_steam_pads_take(bool take) {
    if (taken == take)
        return;
    taken = take;
    for (int i = 0; i < kMaxPads; i++)
        if (pads[i].live)
            lizard(&pads[i], take);
}
