#pragma once

#include <atomic>
#include <string>
#include <thread>

#include "core/types.h"

namespace swd3e
{

constexpr int kMegabyteShift = 20;
constexpr u64 kNanosecondsPerMillisecond = 1000000;

// GlobalMemoryStatus().dwTotalPhys: the physical memory in bytes, at most 0xFFFFFFFF.
u32 TotalPhysicalMemory();
// timeGetTime(): milliseconds since the system started.
u32 SystemUptime();
// timeBeginPeriod(1): SystemUptime and the waits at a millisecond (the default of the systems the game ran on; a
// newer Windows ticks at 15.6 ms, which spaced the 35 ms frames 47 ms apart). Nothing elsewhere.
void UseFineTimer();

// GetLocalTime(): the local date and time (the fields of a SYSTEMTIME).
struct LocalDateTime
{
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int dayOfWeek = 0;  // 0: Sunday
    int second = 0;
    int milliseconds = 0;
};

LocalDateTime LocalTime();
// The id of this process.
u32 ProcessId();
// The rebuild: when this program was linked, local time ("2026-11-07 19:15:09"; the PE header's TimeDateStamp on
// Windows), to tell the builds apart in the logs; empty where the program file keeps no such time.
std::u8string ProgramBuildTime();
// The processor faults that end the process logged first (an unhandled structured exception on Windows, a fault
// signal elsewhere).
void InstallFaultLog();
// The rebuild: the call stack of the calling thread logged (with the PDB's symbols on Windows), as an error dialog
// shows where it was raised. Nothing on other platforms.
void LogCallStack();
// Sleep(): the calling thread waits.
void SleepMilliseconds(u32 milliseconds);

// A watch of the thread that made it (the main loop): when Beat() has not been called for StallSeconds, the thread's
// call stack is logged (with the PDB's symbols on Windows), and again every RepeatSeconds while it stays stalled.
// Nothing on other platforms.
class HangWatch
{
public:
    static constexpr u32 StallSeconds = 5;
    static constexpr u32 RepeatSeconds = 30;

    HangWatch();
    ~HangWatch();
    HangWatch(const HangWatch&) = delete;
    HangWatch& operator=(const HangWatch&) = delete;

    void Beat();

private:
    void Watch();

    std::atomic<u32> beats{0};
    std::atomic<bool> stopping{false};
    [[maybe_unused]] void* watched = nullptr;  // the watched thread's handle (Windows)
    std::thread thread;
};

}  // namespace swd3e
