#include <filesystem>
#include <iostream>
#include <string>

#include "ftxui/component/component.hpp"
#include "ftxui/component/screen_interactive.hpp"
#include "ui.hpp"

int main(int argc, char** argv) {
    std::filesystem::path dataDir = ".";
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            std::cout << "srms " << SRMS_VERSION << '\n';
            return 0;
        }
        if (arg == "--data-dir" && i + 1 < argc) {
            dataDir = argv[++i];
            continue;
        }
        std::cout << "Usage: srms [--data-dir <folder>] [--version]\n";
        return arg == "--help" ? 0 : 1;
    }

    srms::Store store(dataDir);
    srms::Accounts accounts(dataDir);

    auto screen = ftxui::ScreenInteractive::Fullscreen();
    screen.Loop(srms::makeApp(store, accounts, screen.ExitLoopClosure()));
    return 0;
}
