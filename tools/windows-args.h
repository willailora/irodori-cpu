#pragma once

#include <filesystem>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// Windows 11 puts a process without a window into efficiency mode (EcoQoS) and onto the efficiency cores: a worker
// that a service or a windowless script started synthesized 1.5 to 2 times slower on an i9-14900K. Ask the system
// not to slow this process down. It changes nothing where the system does not throttle.
inline void run_at_full_speed() {
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
#ifdef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
    state.ControlMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
#endif
    state.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
}

inline int with_utf8_args(int argc, wchar_t ** wide, int (*command)(int, char **)) {
    std::vector<std::string> args(argc);
    std::vector<char *> argv(argc + 1);
    for (int i = 0; i < argc; i++) {
        args[i] = std::filesystem::path(wide[i]).u8string();
        argv[i] = args[i].data();
    }
    return command(argc, argv.data());
}
