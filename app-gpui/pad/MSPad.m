// What gamepads do (src/pad.rs), read with macOS's GameController: PlayStation, Xbox, Nintendo (Switch Pro, Joy-Cons),
// 8BitDo and every other controller macOS knows as a full gamepad, over USB or Bluetooth. Valve's Steam Controller,
// which macOS does not know, is read in MSSteamPad.m.
#import <AppKit/AppKit.h>
#import <GameController/GameController.h>

typedef struct {
    uint32_t count;
    uint32_t buttons;
    uint32_t sony;
    float lx, ly, rx, ry;
} MSPadState;

// In the order of pad.rs's `RAW`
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

uint32_t ms_steam_pads(uint32_t *buttons, float *axes);

// All gamepads as one. On the main thread.
void ms_pad_read(MSPadState *out) {
    *out = (MSPadState){0};
    @autoreleasepool {
        static bool started;
        if (!started) {
            started = true;
            // in the headset MetalSharp is used while another app, or none, is in front on the Mac
            GCController.shouldMonitorBackgroundEvents = YES;
        }
        for (GCController *controller in GCController.controllers) {
            GCExtendedGamepad *pad = controller.extendedGamepad;
            if (!pad)
                continue;
            out->count++;
            uint32_t buttons = 0;
            buttons |= pad.dpad.up.pressed ? kUp : 0;
            buttons |= pad.dpad.down.pressed ? kDown : 0;
            buttons |= pad.dpad.left.pressed ? kLeft : 0;
            buttons |= pad.dpad.right.pressed ? kRight : 0;
            buttons |= pad.buttonA.pressed ? kA : 0;
            buttons |= pad.buttonB.pressed ? kB : 0;
            buttons |= pad.buttonX.pressed ? kX : 0;
            buttons |= pad.buttonY.pressed ? kY : 0;
            buttons |= pad.leftShoulder.pressed || pad.leftTrigger.value > 0.6f ? kL1 : 0;
            buttons |= pad.rightShoulder.pressed || pad.rightTrigger.value > 0.6f ? kR1 : 0;
            buttons |= pad.buttonMenu.pressed ? kMenu : 0;
            buttons |= pad.buttonOptions.pressed ? kView : 0;
            buttons |= pad.leftThumbstickButton.pressed ? kL3 : 0;
            buttons |= pad.rightThumbstickButton.pressed ? kR3 : 0;
            out->buttons |= buttons;
            // the stick that is furthest out counts, so a second pad lying on the table does not
            if (fabsf(pad.leftThumbstick.xAxis.value) > fabsf(out->lx))
                out->lx = pad.leftThumbstick.xAxis.value;
            if (fabsf(pad.leftThumbstick.yAxis.value) > fabsf(out->ly))
                out->ly = pad.leftThumbstick.yAxis.value;
            if (fabsf(pad.rightThumbstick.xAxis.value) > fabsf(out->rx))
                out->rx = pad.rightThumbstick.xAxis.value;
            if (fabsf(pad.rightThumbstick.yAxis.value) > fabsf(out->ry))
                out->ry = pad.rightThumbstick.yAxis.value;
            if (buttons || !out->sony)
                out->sony = [controller.productCategory containsString:@"Dual"];
        }
        uint32_t buttons = 0;
        float axes[4] = {out->lx, out->ly, out->rx, out->ry};
        uint32_t steam = ms_steam_pads(&buttons, axes);
        if (steam) {
            out->count += steam;
            out->buttons |= buttons;
            if (buttons)
                out->sony = 0;
            out->lx = axes[0];
            out->ly = axes[1];
            out->rx = axes[2];
            out->ry = axes[3];
        }
    }
}

bool ms_pad_app_active(void) {
    return NSApp.active;
}

// A key for a window that is AppKit's own: an alert, a sign-in page
void ms_pad_native_key(uint16_t code, uint32_t character, bool shift) {
    NSWindow *window = NSApp.keyWindow;
    if (!window)
        return;
    @autoreleasepool {
        unichar unit = (unichar)character;
        NSString *text = [NSString stringWithCharacters:&unit length:1];
        const NSEventType types[] = {NSEventTypeKeyDown, NSEventTypeKeyUp};
        for (int i = 0; i < 2; i++) {
            NSEvent *event = [NSEvent keyEventWithType:types[i]
                                              location:NSZeroPoint
                                         modifierFlags:shift ? NSEventModifierFlagShift : 0
                                             timestamp:NSProcessInfo.processInfo.systemUptime
                                          windowNumber:window.windowNumber
                                               context:nil
                                            characters:text
                           charactersIgnoringModifiers:text
                                             isARepeat:NO
                                               keyCode:code];
            [NSApp postEvent:event atStart:NO];
        }
    }
}

void ms_pad_native_close(void) {
    [NSApp.keyWindow performClose:nil];
}

bool ms_pad_native_alert(void) {
    return NSApp.modalWindow != nil;
}
