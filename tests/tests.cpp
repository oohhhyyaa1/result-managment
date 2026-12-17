// Core and UI tests. The UI is driven with synthetic key events and rendered
// to an off-screen buffer. Set SRMS_DUMP=1 to print the screens.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "ftxui/component/component.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/dom/elements.hpp"
#include "ftxui/screen/screen.hpp"
#include "ui.hpp"

namespace fs = std::filesystem;
using namespace srms;
using ftxui::Event;

static int failures = 0;
#define CHECK(x)                                                        \
    do {                                                                \
        if (!(x)) {                                                     \
            std::cerr << __FILE__ << ':' << __LINE__ << ": " #x "\n";   \
            ++failures;                                                 \
        }                                                               \
    } while (0)

static fs::path freshDir(const std::string& name) {
    const fs::path dir = fs::temp_directory_path() / ("srms_test_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

static std::string slurp(const fs::path& path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static Student sample(const std::string& name, const std::string& group, double mark) {
    Student s;
    s.name = name;
    s.group = group;
    s.marks = {mark, mark, mark};
    return s;
}

static void testCore() {
    CHECK(sha256Hex("abc") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(!parseMark("101"));
    CHECK(!parseMark("9x"));
    CHECK(!parseMark("nan"));
    CHECK(parseMark(" 88.5 ") == 88.5);
    CHECK(!isValidEmail("a|b@c.com"));

    const fs::path dir = freshDir("core");
    {
        // Files as written by version 4.
        std::ofstream(dir / "students.dat")
            << "Ali Khan|PM001|Pre-Medical|90|80|85|85|A|2025-12-01 10:00:00|"
               "a@b.com|03001234567|0|2025-12-01 10:00:00\n"
            << "garbage line\n";
        std::ofstream(dir / "system_config.dat") << "admin:admin123\nsara:secretpass\n";
    }
    Store store(dir);
    CHECK(store.students().size() == 1);
    CHECK(store.unreadableLines() == 1);
    CHECK(store.students()[0].grade() == 'A');

    // An inactive student still owns the roll number.
    CHECK(store.add(sample("sana", "Pre-Medical", 70)).ok);
    CHECK(store.find("pm002") != nullptr);
    CHECK(store.find("PM002")->name == "Sana");
    CHECK(slurp(dir / "students.dat").find("garbage line") != std::string::npos);
    CHECK(Store(dir).students().size() == 2);

    // Delete, then restore the automatic backup.
    CHECK(store.remove("PM002").ok);
    CHECK(store.students().size() == 1);
    const auto backups = store.listBackups();
    CHECK(backups.size() == 1);
    if (!backups.empty()) CHECK(store.restore(backups[0]).ok);
    CHECK(store.students().size() == 2);
    CHECK(!store.restore("../students.dat").ok);
    CHECK(store.exportCsv().ok);
    CHECK(store.writeResultCard("PM001").ok);
    CHECK(fs::exists(dir / "result_PM001.txt"));
    CHECK(!store.readLog(10).empty());

    Accounts accounts(dir);
    CHECK(slurp(dir / "system_config.dat").find("secretpass") == std::string::npos);
    CHECK(accounts.authenticate("sara", "secretpass"));
    CHECK(!accounts.authenticate("sara", "wrong"));
    CHECK(accounts.usesDefaultPassword("admin"));
    CHECK(!accounts.add("sara", "password1", "password1").ok);
    CHECK(!accounts.add("new", "short", "short").ok);
    CHECK(accounts.changePassword("admin", "admin123", "newpass12", "newpass12").ok);
    CHECK(Accounts(dir).authenticate("admin", "newpass12"));
}

struct Driver {
    ftxui::Component app;

    std::string screen(int width = 120, int height = 34) {
        auto s = ftxui::Screen::Create(ftxui::Dimension::Fixed(width),
                                       ftxui::Dimension::Fixed(height));
        ftxui::Render(s, app->Render());
        std::string out;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const std::string cell(s.PixelAt(x, y).character);
                out += cell.empty() ? " " : cell;
            }
            out += '\n';
        }
        return out;
    }
    void key(const Event& e, int times = 1) {
        for (int i = 0; i < times; ++i) {
            screen();
            app->OnEvent(e);
        }
    }
    void type(const std::string& text) {
        for (const char c : text) key(Event::Character(std::string(1, c)));
    }
    bool shows(const std::string& text) { return screen().find(text) != std::string::npos; }
    void dump(const char* title) {
        if (std::getenv("SRMS_DUMP"))
            std::cout << "\n===== " << title << " =====\n" << screen();
    }
};

static void testUi() {
    const fs::path dir = freshDir("ui");
    Store store(dir);
    Accounts accounts(dir);
    bool quit = false;
    Driver ui{makeApp(store, accounts, [&] { quit = true; })};

    CHECK(ui.shows("STUDENT RESULT MANAGEMENT"));
    ui.dump("home");

    // Menu -> Admin login -> type credentials.
    ui.key(Event::ArrowDown, 2);
    ui.key(Event::Return);
    ui.type("admin");
    ui.key(Event::Return);  // moves to the password field
    ui.type("admin123");
    ui.key(Event::Return);
    CHECK(ui.shows("admin: admin"));
    CHECK(ui.shows("default password"));
    ui.dump("dashboard");

    // Add a student through the form.
    ui.key(Event::ArrowDown, 2);
    ui.key(Event::Return);
    ui.type("ayesha noor");
    ui.key(Event::ArrowDown);  // group
    ui.key(Event::ArrowDown);  // mark 1
    ui.type("91");
    ui.key(Event::ArrowDown);
    ui.type("84");
    ui.key(Event::ArrowDown);
    ui.type("78");
    ui.dump("add form");
    ui.key(Event::ArrowDown);  // email
    ui.key(Event::ArrowDown);  // phone
    ui.key(Event::Return);
    CHECK(store.students().size() == 1);
    if (!store.students().empty()) {
        CHECK(store.students()[0].name == "Ayesha Noor");
        CHECK(store.students()[0].total() == 253);
    }

    // Students list, then delete with confirmation.
    ui.key(Event::Escape);
    ui.key(Event::ArrowUp);
    ui.key(Event::Return);
    CHECK(ui.shows("Ayesha Noor"));
    ui.dump("students");
    ui.key(Event::Tab, 7);  // search -> ... -> Delete button
    ui.key(Event::Return);
    CHECK(ui.shows("Please confirm"));
    ui.dump("confirm delete");
    ui.key(Event::Escape);
    CHECK(!ui.shows("Please confirm"));
    CHECK(store.students().size() == 1);
    ui.key(Event::Return);
    ui.key(Event::ArrowRight);
    ui.key(Event::Return);
    CHECK(store.students().empty());
    ui.dump("after delete");

    // Every admin page renders, also in a small terminal.
    store.add(sample("bilal", "Computer Science", 40));
    ui.key(Event::Escape);
    ui.key(Event::ArrowDown, 2);
    CHECK(ui.shows("Reports"));
    ui.dump("reports");
    ui.key(Event::ArrowDown);
    ui.dump("accounts");
    ui.key(Event::ArrowDown);
    CHECK(ui.shows("backup_"));
    ui.dump("backup");
    ui.key(Event::ArrowDown);
    CHECK(ui.shows("Login admin"));
    ui.dump("log");
    ui.screen(80, 24);
    ui.key(Event::F2);
    CHECK(ui.shows("Theme: Matrix"));

    ui.key(Event::ArrowDown);  // Log out
    ui.key(Event::Return);
    CHECK(ui.shows("guest"));
    ui.key(Event::ArrowDown, 4);
    ui.key(Event::Return);
    CHECK(quit);
}

int main() {
    testCore();
    testUi();
    std::cout << (failures ? "FAILED: " + std::to_string(failures) : std::string("All tests passed"))
              << '\n';
    return failures ? 1 : 0;
}
