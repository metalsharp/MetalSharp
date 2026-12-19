// Which windows on the Mac's screen belong to a game or program MetalSharp started (src/ui_live.rs waits for one to
// take the Play button out of "Loading..."). Only places, sizes and owners are read, which needs no permission; no
// window's picture or title is.
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <libproc.h>

// The ids of the windows, at most `max`; returns how many there are
uint32_t ms_game_windows(uint32_t *ids, uint32_t max) {
    uint32_t count = 0;
    @autoreleasepool {
        NSArray *windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
        for (NSDictionary *window in windows) {
            if ([window[(id)kCGWindowLayer] intValue] != 0)
                continue;
            CGRect bounds = CGRectZero;
            CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)window[(id)kCGWindowBounds], &bounds);
            // a launcher's "Preparing to launch" box is smaller than any game
            if (bounds.size.width < 480 || bounds.size.height < 300)
                continue;
            char path[PROC_PIDPATHINFO_MAXSIZE] = "";
            if (proc_pidpath([window[(id)kCGWindowOwnerPID] intValue], path, sizeof(path)) <= 0)
                continue;
            // Wine's processes, and the Linux engine's, run from MetalSharp's runtime folder or its app
            if (!strstr(path, "/.metalsharp/") && !strstr(path, "MetalSharp-Wine") && !strstr(path, "/wine"))
                continue;
            if (count < max)
                ids[count] = [window[(id)kCGWindowNumber] unsignedIntValue];
            count++;
        }
    }
    return count < max ? count : max;
}
