# MoltenVK: timed-out timeline waits leak Mach ports

A small macOS program that shows the Metal behaviour behind a Mach port leak
in MoltenVK's `vkWaitSemaphores()`. It uses Metal only: no Vulkan, MoltenVK,
Wine or DXVK is needed.

## What it shows

For each host wait on a timeline semaphore, MoltenVK's `mvkWaitSemaphores()`
creates a new `MVKFenceSitter`, and `MVKTimelineSemaphoreMTLEvent::registerWait()`
registers its `MTLSharedEventListener` with
`-[MTLSharedEvent notifyListener:atValue:block:]`. When the wait times out,
`unregisterWait()` only removes the sitter from `_sitters`; the Metal
registration stays.

Metal keeps one Mach port for each registration that has not fired, and does
not give it back when the listener or the event is released. So every
timed-out wait leaves one port behind for the life of the process.

The program does the same thing per "wait": a new listener,
`notifyListener:atValue:block:`, then the listener is released. It runs this
twice and counts the task's Mach port names before and after each run:

1. with a value the event has already reached, so every registration fires;
2. with values the event never reaches, which is what a timed-out wait leaves.

## Requirements

- macOS with a Metal device (Apple Silicon or Intel).
- Xcode Command Line Tools (`xcode-select --install`).

## Build

```sh
clang -fobjc-arc -framework Metal -framework Foundation \
    -o metal-listener-ports metal-listener-ports.m
```

## Run

```sh
./metal-listener-ports 2000
```

The argument is the number of waits per run (default 1000). The program
takes about three seconds.

## Expected output

On an Apple M4 with macOS 27.2.1:

```
value already reached (fires)      waits 2000: ports 53 -> 58 (+5)
value never reached (timed out)    waits 2000: ports 58 -> 2058 (+2000)
after the MTLSharedEvent is released: ports 2058
```

The first line also prints the device name and macOS version. The starting
port count differs between machines. What matters is the change: a few ports
when the registrations fire, and exactly one port per wait when they never
fire, which stay after the event is released.

## In a real application

DXVK on Wine waits on timeline semaphores with short timeouts many times per
second. With MapleStory Classic (Taiwan version, a Unity game) on a
CrossOver 26.3 based Wine with DXVK, the game process's port count grows by
about 80 per second and the game stutters until it is restarted. WineD3D and
D3DMetal, which do not go through Vulkan, show no such growth.

We first saw this with the MoltenVK 1.2.10 that comes with CrossOver 26, and
it is still there after moving to upstream MoltenVK 1.4.2. The same code is on
MoltenVK's main branch.

## The fix we use

A Metal registration cannot be cancelled, so our build keeps host waits off it:
`mvkWaitSemaphores()` polls each semaphore's counter value until the wait is
satisfied or the timeout runs out, sleeping about 100 µs between checks. See
[`patches/cyder-moltenvk-timeline-wait-poll.patch`](../../../../patches/cyder-moltenvk-timeline-wait-poll.patch).
With it, the port count no longer grows in the game.

## AI assistance

AI tools (Claude and Cursor) assisted throughout this work: the investigation,
the fix, this program and this README. The results above come from runs on
our own Macs.
