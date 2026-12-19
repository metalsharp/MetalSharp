// The window that MetalVR's home shows in the headset (src/vr_panel.rs): GPUI draws it like any other, into pictures
// shared with MetalVR instead of onto the screen. The window is never ordered in, and nothing of the Mac's screen is
// read: its Metal layer hands GPUI our own IOSurface textures where a layer on screen hands out the display's.
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>

enum { kImages = 3 };

@interface MSVRPanelImages : NSObject {
@public
    IOSurfaceRef surfaces[kImages];
    uint32_t next, newest, serial;
}
@property(nonatomic, strong) NSMutableArray<id<MTLTexture>> *textures;
@end

@implementation MSVRPanelImages
- (void)dealloc {
    for (int i = 0; i < kImages; ++i)
        if (surfaces[i])
            CFRelease(surfaces[i]);
}
@end

// What GPUI gets from the layer: a texture to draw into, and "present", which here only notes the picture as the
// newest. GPUI presents within the layer's transaction, so it calls -present itself once its commands are on the GPU.
@interface MSVRPanelDrawable : NSObject <CAMetalDrawable>
@property(nonatomic, strong) MSVRPanelImages *images;
@property(nonatomic) uint32_t index;
@property(nonatomic, strong) id<MTLTexture> texture;
@property(nonatomic, strong) CAMetalLayer *layer;
@end

@implementation MSVRPanelDrawable
- (NSUInteger)drawableID {
    return self.index;
}
- (CFTimeInterval)presentedTime {
    return 0;
}
- (void)present {
    // taking the surface for the CPU waits until the GPU has written it, so that MetalVR never reads half a picture
    IOSurfaceRef surface = self.images->surfaces[self.index];
    IOSurfaceLock(surface, kIOSurfaceLockReadOnly, NULL);
    IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, NULL);
    self.images->newest = self.index;
    if (++self.images->serial == 0)
        self.images->serial = 1;
}
- (void)presentAtTime:(CFTimeInterval)time {
    [self present];
}
- (void)presentAfterMinimumDuration:(CFTimeInterval)duration {
    [self present];
}
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)block {
}
@end

static char kImagesKey;

@interface MSVRPanelLayer : CAMetalLayer
@end

@implementation MSVRPanelLayer
- (id<CAMetalDrawable>)nextDrawable {
    MSVRPanelImages *images = objc_getAssociatedObject(self, &kImagesKey);
    if (!images)
        return nil;
    MSVRPanelDrawable *drawable = [MSVRPanelDrawable new];
    drawable.images = images;
    drawable.index = images->next;
    drawable.texture = images.textures[images->next];
    drawable.layer = self;
    images->next = (images->next + 1) % kImages;
    return drawable;
}
@end

// Moves `view`'s window off every screen and makes its layer draw into shared pictures of width x height pixels, whose
// global IOSurface ids go into `ids`. Call it on the main thread, outside of any GPUI update.
bool ms_vr_panel_attach(void *view_pointer, uint32_t width, uint32_t height, uint32_t ids[3]) {
    NSView *view = (__bridge NSView *)view_pointer;
    if (![view.layer isKindOfClass:CAMetalLayer.class])
        return false;
    CAMetalLayer *layer = (CAMetalLayer *)view.layer;
    if (class_getInstanceSize(object_getClass(layer)) != class_getInstanceSize(MSVRPanelLayer.class))
        return false;
    // a window that is on no screen is drawn at 2x
    [view.window setFrameOrigin:NSMakePoint(-30000, -30000)];
    [view viewDidChangeBackingProperties];
    if ((uint32_t)layer.drawableSize.width != width || (uint32_t)layer.drawableSize.height != height)
        return false;

    MSVRPanelImages *images = [MSVRPanelImages new];
    images.textures = [NSMutableArray new];
    for (int i = 0; i < kImages; ++i) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        // global: MetalVR, another process, finds them by their ids
        NSDictionary *properties = @{
            (id)kIOSurfaceWidth : @(width),
            (id)kIOSurfaceHeight : @(height),
            (id)kIOSurfaceBytesPerElement : @4,
            (id)kIOSurfacePixelFormat : @((uint32_t)'BGRA'),
            (id)kIOSurfaceIsGlobal : @YES,
        };
#pragma clang diagnostic pop
        images->surfaces[i] = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
        if (!images->surfaces[i])
            return false;
        ids[i] = IOSurfaceGetID(images->surfaces[i]);
        MTLTextureDescriptor *descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                               width:width
                                                              height:height
                                                           mipmapped:NO];
        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = layer.device.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
        id<MTLTexture> texture = [layer.device newTextureWithDescriptor:descriptor
                                                              iosurface:images->surfaces[i]
                                                                  plane:0];
        if (!texture)
            return false;
        [images.textures addObject:texture];
    }
    objc_setAssociatedObject(layer, &kImagesKey, images, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    object_setClass(layer, MSVRPanelLayer.class);
    return true;
}

// Lets GPUI draw the window if anything in it changed, as the display's refresh does for a window on screen, and tells
// which picture is the newest (serial 0: none yet)
void ms_vr_panel_draw(void *view_pointer, uint32_t *image, uint32_t *serial) {
    NSView *view = (__bridge NSView *)view_pointer;
    MSVRPanelImages *images = objc_getAssociatedObject(view.layer, &kImagesKey);
    *image = *serial = 0;
    if (!images)
        return;
    @autoreleasepool {
        [(id<CALayerDelegate>)view displayLayer:view.layer];
    }
    *image = images->newest;
    *serial = images->serial;
}

// While the headset shows the window, MetalSharp is in use although none of its windows may be in sight on the Mac:
// macOS must not slow it down
void ms_vr_panel_keep_awake(bool on) {
    static id activity;
    if (on && !activity) {
        activity = [NSProcessInfo.processInfo
            beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                              reason:@"MetalSharp is shown in the VR headset"];
    } else if (!on && activity) {
        [NSProcessInfo.processInfo endActivity:activity];
        activity = nil;
    }
}

// How many windows of MetalSharp one can work with are on the Mac's screen: one more after a press in the headset is a
// file dialog or a sign-in page, which the headset does not show
uint32_t ms_vr_panel_mac_windows(void) {
    uint32_t count = 0;
    for (NSWindow *window in NSApp.windows)
        count += window.visible && !window.ignoresMouseEvents && window.canBecomeKeyWindow;
    return count;
}

// A turn of the thumbstick, as GPUI reads a trackpad's scrolling
@interface MSVRPanelScroll : NSEvent
@property(nonatomic) NSPoint at;
@property(nonatomic) NSPoint by;
@end

@implementation MSVRPanelScroll
- (NSEventType)type {
    return NSEventTypeScrollWheel;
}
- (NSPoint)locationInWindow {
    return self.at;
}
- (CGFloat)scrollingDeltaX {
    return self.by.x;
}
- (CGFloat)scrollingDeltaY {
    return self.by.y;
}
- (BOOL)hasPreciseScrollingDeltas {
    return YES;
}
- (NSEventPhase)phase {
    return NSEventPhaseChanged;
}
- (NSEventModifierFlags)modifierFlags {
    return 0;
}
@end

enum { kMove, kDrag, kDown, kUp };

// The pointer at x, y points from the window's top left corner. GPUI's view takes it as it takes a mouse on the
// screen; the Mac's own pointer has no part in it. Like drawing, outside of any GPUI update.
void ms_vr_panel_mouse(void *view_pointer, uint32_t what, float x, float y) {
    NSView *view = (__bridge NSView *)view_pointer;
    const NSEventType types[] = {NSEventTypeMouseMoved, NSEventTypeLeftMouseDragged, NSEventTypeLeftMouseDown,
                                 NSEventTypeLeftMouseUp};
    @autoreleasepool {
        NSEvent *event = [NSEvent mouseEventWithType:types[what]
                                            location:NSMakePoint(x, view.bounds.size.height - y)
                                       modifierFlags:0
                                           timestamp:NSProcessInfo.processInfo.systemUptime
                                        windowNumber:view.window.windowNumber
                                             context:nil
                                         eventNumber:0
                                          clickCount:1
                                            pressure:what == kDown || what == kDrag ? 1 : 0];
        switch (what) {
        case kMove:
            [view mouseMoved:event];
            break;
        case kDrag:
            [view mouseDragged:event];
            break;
        case kDown:
            [view mouseDown:event];
            break;
        case kUp:
            [view mouseUp:event];
            break;
        }
    }
}

void ms_vr_panel_scroll(void *view_pointer, float x, float y, float dx, float dy) {
    NSView *view = (__bridge NSView *)view_pointer;
    @autoreleasepool {
        MSVRPanelScroll *event = [MSVRPanelScroll new];
        event.at = NSMakePoint(x, view.bounds.size.height - y);
        event.by = NSMakePoint(dx, dy);
        [view scrollWheel:event];
    }
}
