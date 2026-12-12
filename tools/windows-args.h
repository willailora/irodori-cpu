#pragma once

#include <filesystem>
#include <string>
#include <vector>

inline int with_utf8_args(int argc, wchar_t ** wide, int (*command)(int, char **)) {
    std::vector<std::string> args(argc);
    std::vector<char *> argv(argc + 1);
    for (int i = 0; i < argc; i++) {
        args[i] = std::filesystem::path(wide[i]).u8string();
        argv[i] = args[i].data();
    }
    return command(argc, argv.data());
}
