/* Research reproducer for upstream report draft #15 (not for upstream inclusion).
 *
 * Mirrors what MoltenVK's mvkWaitSemaphores() does for each wait on a timeline
 * semaphore backed by MTLSharedEvent: a new MTLSharedEventListener, then
 * -notifyListener:atValue:block:, then the listener is released. When the
 * wait times out, the value is never reached. Counts this task's Mach port
 * names before and after.
 *
 * Build: clang -fobjc-arc -framework Metal -framework Foundation -o metal-listener-ports metal-listener-ports.m
 * Run:   ./metal-listener-ports [waits]
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach.h>
#include <stdlib.h>

static unsigned int port_count(void)
{
    mach_port_name_array_t names;
    mach_port_type_array_t types;
    mach_msg_type_number_t n_names, n_types;

    if (mach_port_names(mach_task_self(), &names, &n_names, &types, &n_types) != KERN_SUCCESS) return 0;
    vm_deallocate(mach_task_self(), (vm_address_t)names, n_names * sizeof(*names));
    vm_deallocate(mach_task_self(), (vm_address_t)types, n_types * sizeof(*types));
    return n_names;
}

static void run(id<MTLDevice> device, const char *label, int waits, BOOL reached)
{
    @autoreleasepool
    {
        id<MTLSharedEvent> event = [device newSharedEvent];
        unsigned int before, after;

        event.signaledValue = 1;
        before = port_count();
        for (int i = 0; i < waits; i++)
        {
            @autoreleasepool
            {
                MTLSharedEventListener *listener = [MTLSharedEventListener new];
                [event notifyListener:listener atValue:(reached ? 1 : 1000000 + i)
                                block:^(id<MTLSharedEvent> e, uint64_t v) {}];
            }
        }
        [NSThread sleepForTimeInterval:1.0];
        after = port_count();
        printf("%-34s waits %d: ports %u -> %u (+%d)\n", label, waits, before, after, (int)(after - before));
    }
}

int main(int argc, char **argv)
{
    int waits = argc > 1 ? atoi(argv[1]) : 1000;
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();

    printf("device: %s, macOS %s\n", device.name.UTF8String,
           [NSProcessInfo processInfo].operatingSystemVersionString.UTF8String);
    run(device, "value already reached (fires)", waits, YES);
    run(device, "value never reached (timed out)", waits, NO);
    [NSThread sleepForTimeInterval:1.0];
    printf("after the MTLSharedEvent is released: ports %u\n", port_count());
    return 0;
}
