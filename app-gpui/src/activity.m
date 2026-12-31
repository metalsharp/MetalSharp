#import <CoreServices/CoreServices.h>
#import <Foundation/Foundation.h>
#include <stdatomic.h>

// GPUI drains these coalesced hints on its existing hotkey tick. The backend
// remains authoritative for process groups, launcher handoffs and installs.
enum { Library = 1, Grid = 2, Exited = 4 };

@interface MSActivity : NSObject {
  @public
    atomic_uint changes;
    FSEventStreamRef stream;
    NSMutableArray<dispatch_source_t>* processes;
}
@end

@implementation MSActivity
- (instancetype)init {
    self = [super init];
    if (self) {
        atomic_init(&changes, 0);
        processes = [NSMutableArray array];
    }
    return self;
}
@end

static void changed(ConstFSEventStreamRef stream, void* context, size_t count, void* paths,
                    const FSEventStreamEventFlags flags[], const FSEventStreamEventId ids[]) {
    (void)stream;
    (void)ids;
    MSActivity* activity = (__bridge MSActivity*)context;
    unsigned bits = 0;
    for (size_t i = 0; i < count; i++) {
        if (flags[i] & (kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagRootChanged |
                        kFSEventStreamEventFlagMount | kFSEventStreamEventFlagUnmount)) {
            bits |= Library | Grid;
            break;
        }
        const char* path = ((char**)paths)[i];
        const char* last = strrchr(path, '/');
        const char* name = last ? last + 1 : path;
        const char* ext = strrchr(name, '.');
        if (strstr(path, "/config/grid/") || !strcmp(name, "grid") || !strcmp(name, "userdata") ||
            (strstr(path, "/userdata/") && (flags[i] & kFSEventStreamEventFlagItemIsDir)))
            bits |= Grid;
        if ((!strncasecmp(name, "appmanifest_", 12) && ext && !strcasecmp(ext, ".acf")) ||
            !strcasecmp(name, "libraryfolders.vdf") || !strcasecmp(name, "shortcuts.vdf") ||
            !strcasecmp(name, "steamapps") || !strcasecmp(name, "system.reg") || (ext && !strcasecmp(ext, ".item")))
            bits |= Library;
    }
    if (bits)
        atomic_fetch_or(&activity->changes, bits);
}

void* ms_activity_create(void) {
    return (__bridge_retained void*)[MSActivity new];
}

static void stop_stream(MSActivity* activity) {
    if (activity->stream) {
        FSEventStreamStop(activity->stream);
        FSEventStreamInvalidate(activity->stream);
        FSEventStreamRelease(activity->stream);
        activity->stream = NULL;
    }
}

bool ms_activity_watch(void* handle, const char* const* roots, size_t count) {
    MSActivity* activity = (__bridge MSActivity*)handle;
    NSMutableArray* paths = [NSMutableArray arrayWithCapacity:count];
    for (size_t i = 0; i < count; i++) {
        NSString* path = [NSString stringWithUTF8String:roots[i]];
        if (path.isAbsolutePath)
            [paths addObject:path.stringByResolvingSymlinksInPath];
    }
    if (!paths.count)
        return false;
    // The stream retains the callback context until the last queued delivery.
    FSEventStreamContext context = {0, handle, CFRetain, CFRelease, NULL};
    FSEventStreamRef next =
        FSEventStreamCreate(NULL, changed, &context, (__bridge CFArrayRef)paths, kFSEventStreamEventIdSinceNow, 0.5,
                            kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagWatchRoot);
    if (!next)
        return false;
    FSEventStreamSetDispatchQueue(next, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    if (!FSEventStreamStart(next)) {
        FSEventStreamInvalidate(next);
        FSEventStreamRelease(next);
        return false;
    }
    stop_stream(activity);
    activity->stream = next;
    return true;
}

void ms_activity_processes(void* handle, const int* pids, size_t count) {
    MSActivity* activity = (__bridge MSActivity*)handle;
    for (dispatch_source_t source in activity->processes)
        dispatch_source_cancel(source);
    [activity->processes removeAllObjects];
    for (size_t i = 0; i < count; i++) {
        dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, pids[i], DISPATCH_PROC_EXIT,
                                                          dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
        if (!source)
            continue;
        dispatch_source_set_event_handler(source, ^{
          atomic_fetch_or(&activity->changes, Exited);
        });
        [activity->processes addObject:source];
        dispatch_activate(source);
    }
}

unsigned ms_activity_take(void* handle) {
    MSActivity* activity = (__bridge MSActivity*)handle;
    return atomic_exchange(&activity->changes, 0);
}

void ms_activity_destroy(void* handle) {
    ms_activity_processes(handle, NULL, 0);
    MSActivity* activity = (__bridge_transfer MSActivity*)handle;
    stop_stream(activity);
}
