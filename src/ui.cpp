#include "ui.hpp"

#include <algorithm>
#include <memory>

#include "ftxui/component/component.hpp"
#include "ftxui/component/component_options.hpp"
#include "ftxui/component/event.hpp"
#include "ftxui/dom/elements.hpp"
#include "ftxui/dom/table.hpp"

using namespace ftxui;

namespace srms {
namespace {

// ---------------------------------------------------------------- theme

struct Theme {
    const char* name;
    Color accent, accentText, border, dim, good, bad, background, text;
};

const std::vector<Theme> kThemes = {
    {"Midnight", Color::RGB(122, 162, 247), Color::RGB(16, 18, 27),
     Color::RGB(65, 72, 104), Color::RGB(130, 139, 184),
     Color::RGB(158, 206, 106), Color::RGB(247, 118, 142),
     Color::RGB(26, 27, 38), Color::RGB(192, 202, 245)},
    {"Matrix", Color::RGB(80, 250, 123), Color::RGB(0, 20, 0),
     Color::RGB(30, 100, 50), Color::RGB(70, 160, 90), Color::RGB(150, 255, 150),
     Color::RGB(255, 110, 90), Color::RGB(5, 14, 8), Color::RGB(180, 240, 190)},
    {"Amber", Color::RGB(255, 176, 0), Color::RGB(28, 18, 0),
     Color::RGB(120, 84, 20), Color::RGB(180, 135, 60), Color::RGB(200, 220, 90),
     Color::RGB(255, 100, 60), Color::RGB(22, 15, 4), Color::RGB(255, 214, 140)},
    // Uses the terminal's own colours, for terminals without true colour.
    {"Classic", Color::Cyan, Color::Black, Color::GrayDark, Color::GrayLight,
     Color::Green, Color::Red, Color::Default, Color::Default},
};

enum Page {
    kHome, kLookup, kLogin, kAbout,
    kDashboard, kStudents, kForm, kReports, kAccounts, kBackup, kLog,
};

struct MenuItem {
    const char* label;
    int page;  // -1: action
};

const std::vector<MenuItem> kPublicMenu = {
    {"Home", kHome}, {"View result", kLookup}, {"Admin login", kLogin},
    {"About", kAbout}, {"Quit", -1}};
const std::vector<MenuItem> kAdminMenu = {
    {"Dashboard", kDashboard}, {"Students", kStudents}, {"Add student", kForm},
    {"Reports", kReports}, {"Accounts", kAccounts}, {"Backup", kBackup},
    {"Activity log", kLog}, {"Log out", -1}};

std::string number(double value, int decimals = 2) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    return buffer;
}

std::string pad(const std::string& s, std::size_t width) {
    if (s.size() >= width) return s.substr(0, width - 1) + " ";
    return s + std::string(width - s.size(), ' ');
}

// ---------------------------------------------------------------- app

class App {
public:
    App(Store& store, Accounts& accounts, std::function<void()> quit)
        : store_(store), accounts_(accounts), quit_(std::move(quit)) {}

    const Theme& theme() const { return kThemes[themeIndex_]; }

    Component build() {
        setMenu(kPublicMenu);

        MenuOption nav = MenuOption::Vertical();
        nav.entries_option.transform = [this](const EntryState& s) {
            auto line = text((s.active ? " ▌ " : "   ") + s.label);
            if (s.focused)
                return line | bold | bgcolor(theme().accent) |
                       color(theme().accentText);
            if (s.active) return line | bold | color(theme().accent);
            return line;
        };
        nav.on_change = [this] {
            const auto& item = menu()[navSelected_];
            if (item.page >= 0) open(item.page);
        };
        nav.on_enter = [this] { activateMenu(); };
        sidebar_ = Menu(&navLabels_, &navSelected_, nav);

        content_ = Container::Tab(
            {
                homePage(), lookupPage(), loginPage(), aboutPage(),
                dashboardPage(), studentsPage(), formPage(), reportsPage(),
                accountsPage(), backupPage(), logPage(),
            },
            &page_);

        auto main = Container::Horizontal({sidebar_, content_});
        auto layout = Renderer(main, [this] { return frame(); });
        auto withDialog = Modal(layout, dialog(), &dialogOpen_);

        return CatchEvent(withDialog, [this](Event e) {
            if (!dialogOpen_ && (e == Event::Tab || e == Event::TabReverse)) {
                cycleFocus(e == Event::Tab ? 1 : -1);
                return true;
            }
            if (e == Event::F2) {
                themeIndex_ = (themeIndex_ + 1) % kThemes.size();
                notify(true, std::string("Theme: ") + theme().name);
                return true;
            }
            if (e == Event::Escape) {
                if (dialogOpen_)
                    dialogOpen_ = false;
                else
                    sidebar_->TakeFocus();
                return true;
            }
            return false;
        });
    }

private:
    // ------------------------------------------------------ navigation

    const std::vector<MenuItem>& menu() const {
        return user_.empty() ? kPublicMenu : kAdminMenu;
    }

    // Tab / Shift+Tab walk every control on the page. FTXUI's own handling
    // would stay inside whichever menu or button row has the focus.
    void cycleFocus(int step) {
        const auto& ring = tabOrder_[page_];
        std::vector<Component> usable;
        for (const auto& c : ring)
            if (c->Focusable()) usable.push_back(c);
        if (usable.empty()) return;
        const int n = static_cast<int>(usable.size());
        int next = step > 0 ? 0 : n - 1;
        for (int i = 0; i < n; ++i)
            if (usable[i]->Focused()) next = (i + step + n) % n;
        usable[next]->TakeFocus();
    }

    void setMenu(const std::vector<MenuItem>& items) {
        navLabels_.clear();
        for (const auto& item : items) navLabels_.push_back(item.label);
        navSelected_ = 0;
    }

    void open(int page) {
        // The add/edit form and the record list share state with the store.
        if (page == kForm) startForm(nullptr);
        if (page == kStudents) refreshStudents();
        if (page == kBackup) refreshBackups();
        if (page == kLog) refreshLog();
        page_ = page;
        status_.clear();
    }

    void activateMenu() {
        const auto& item = menu()[navSelected_];
        if (item.page >= 0) {
            content_->TakeFocus();
        } else if (user_.empty()) {
            quit_();
        } else {
            logout();
        }
    }

    void logout() {
        store_.log("Logout " + user_);
        user_.clear();
        setMenu(kPublicMenu);
        open(kHome);
        sidebar_->TakeFocus();
    }

    void notify(bool ok, std::string message) {
        statusOk_ = ok;
        status_ = std::move(message);
    }
    void notify(const Result& r) { notify(r.ok, r.message); }

    void confirm(std::string question, std::function<void()> action) {
        question_ = std::move(question);
        pending_ = std::move(action);
        dialogChoice_ = 0;  // "Cancel" is preselected
        dialogOpen_ = true;
        dialog_->TakeFocus();
    }

    // ------------------------------------------------------ widgets

    Component button(const std::string& label, std::function<void()> action) {
        ButtonOption option;
        option.label = label;
        option.on_click = std::move(action);
        option.transform = [this](const EntryState& s) {
            auto e = text(" " + s.label + " ");
            if (s.focused)
                return e | bold | bgcolor(theme().accent) |
                       color(theme().accentText);
            return hbox({text("["), e, text("]")}) | color(theme().accent);
        };
        return Button(option);
    }

    Component field(std::string* value, const std::string& placeholder,
                    std::function<void()> onEnter = [] {},
                    bool password = false) {
        InputOption option;
        option.content = value;
        option.placeholder = placeholder;
        option.multiline = false;
        option.password = password;
        option.on_enter = std::move(onEnter);
        option.cursor_position = static_cast<int>(value->size());
        option.transform = [this](InputState s) {
            auto e = s.element;
            if (s.is_placeholder) e = e | color(theme().dim);
            if (s.focused) return e | underlined | color(theme().accent);
            return e | underlined;
        };
        return Input(option);
    }

    Component toggle(std::vector<std::string>* entries, int* selected,
                     std::function<void()> onChange = {}) {
        MenuOption option = MenuOption::Toggle();
        option.on_change = std::move(onChange);
        option.entries_option.transform = [this](const EntryState& s) {
            auto e = text(" " + s.label + " ");
            if (s.focused)
                return e | bold | bgcolor(theme().accent) |
                       color(theme().accentText);
            if (s.active) return e | bold | color(theme().accent) | inverted;
            return e | color(theme().dim);
        };
        return Menu(entries, selected, option);
    }

    Component list(std::vector<std::string>* rows, int* selected,
                   std::function<void()> onEnter = {}) {
        MenuOption option = MenuOption::Vertical();
        option.on_enter = std::move(onEnter);
        option.entries_option.transform = [this](const EntryState& s) {
            auto e = text((s.active ? "› " : "  ") + s.label);
            if (s.focused)
                return e | bgcolor(theme().accent) | color(theme().accentText);
            if (s.active) return e | color(theme().accent);
            return e;
        };
        return Menu(rows, selected, option);
    }

    Element panel(const std::string& title, Element body) const {
        return window(text(" " + title + " ") | bold | color(theme().accent),
                      std::move(body) | color(theme().text),
                      ROUNDED) |
               color(theme().border);
    }

    Element labelled(const std::string& label, const Component& c) const {
        return hbox({text(pad(label, 18)) | color(theme().dim),
                     c->Render() | flex});
    }

    Element row(const std::string& label, const std::string& value) const {
        return hbox({text(pad(label, 18)) | color(theme().dim), text(value)});
    }

    Element bar(const std::string& label, double fraction,
                const std::string& value) const {
        return hbox({text(pad(label, 18)) | color(theme().dim),
                     gauge(static_cast<float>(fraction)) | color(theme().accent) |
                         flex,
                     text(" " + value) | size(WIDTH, EQUAL, 14)});
    }

    Element studentCard(const Student& s) const {
        const auto subjects = subjectsFor(s.group);
        Elements lines = {
            text(s.name) | bold,
            text(s.roll + "  ·  " + s.group) | color(theme().dim),
            separator(),
        };
        for (int i = 0; i < 3; ++i)
            lines.push_back(bar(subjects[i], s.marks[i] / 100.0,
                                number(s.marks[i], 1) + "/100"));
        lines.push_back(separator());
        lines.push_back(row("Total", number(s.total(), 1) + "/300"));
        lines.push_back(row("Percentage", number(s.percentage()) + "%"));
        lines.push_back(hbox(
            {text(pad("Grade", 18)) | color(theme().dim),
             text(std::string(1, s.grade())) | bold |
                 color(s.grade() == 'F' ? theme().bad : theme().good)}));
        lines.push_back(row("Status", s.active ? "Active" : "Inactive"));
        return vbox(std::move(lines));
    }

    Element frame() {
        auto header = hbox({
            text(" ◆ STUDENT RESULT MANAGEMENT ") | bold |
                bgcolor(theme().accent) | color(theme().accentText),
            text(" v" SRMS_VERSION) | color(theme().dim),
            filler(),
            text(user_.empty() ? "guest " : "admin: " + user_ + " ") |
                color(theme().accent),
        });
        auto side = vbox({sidebar_->Render(), filler()}) |
                    size(WIDTH, EQUAL, 18);
        auto footer = vbox({
            hbox({text(" "), text(status_) |
                                 color(statusOk_ ? theme().good : theme().bad),
                  filler()}),
            text(" ↑↓←→ move · Enter select · Tab next · Esc menu · F2 theme · "
                 "Ctrl+C quit") |
                color(theme().dim),
        });
        return vbox({
                   header,
                   separator() | color(theme().border),
                   hbox({side, separator() | color(theme().border),
                         content_->Render() | flex}) |
                       flex,
                   separator() | color(theme().border),
                   footer,
               }) |
               color(theme().text) | bgcolor(theme().background);
    }

    Component dialog() {
        auto cancel = button("Cancel", [this] { dialogOpen_ = false; });
        auto yes = button("Yes, continue", [this] {
            dialogOpen_ = false;
            if (pending_) pending_();
        });
        auto buttons = Container::Horizontal({cancel, yes}, &dialogChoice_);
        dialog_ = Renderer(buttons, [this, cancel, yes] {
            return panel("Please confirm",
                         vbox({text(question_), text(""),
                               hbox({filler(), cancel->Render(), text("  "),
                                     yes->Render(), filler()})})) |
                   size(WIDTH, GREATER_THAN, 46) |
                   bgcolor(theme().background) | clear_under;
        });
        return dialog_;
    }

    // ------------------------------------------------------ public pages

    Component homePage() {
        return Renderer([this] {
            return panel(
                "Welcome",
                vbox({
                    filler(),
                    text("STUDENT RESULT MANAGEMENT SYSTEM") | bold |
                        color(theme().accent) | hcenter,
                    text("Developed by RAYYAN") | color(theme().dim) | hcenter,
                    text(""),
                    text("Choose an option on the left and press Enter.") |
                        hcenter,
                    text(std::to_string(store_.students().size()) +
                         " student record(s) loaded") |
                        color(theme().dim) | hcenter,
                    filler(),
                }));
        });
    }

    Component lookupPage() {
        auto search = [this] {
            const Student* s = store_.find(lookupRoll_);
            lookupFound_ = s ? s->roll : "";
            notify(s != nullptr, s ? "Result found." : "Student not found.");
        };
        auto input = field(&lookupRoll_, "e.g. PM001", search);
        auto show = button("Show result", search);
        auto save = button("Save result card", [this] {
            if (lookupFound_.empty()) return notify(false, "Look up a roll number first.");
            notify(store_.writeResultCard(lookupFound_));
        });
        tabOrder_[kLookup] = {input, show, save};
        auto all = Container::Vertical({input, Container::Horizontal({show, save})});
        return Renderer(all, [this, input, show, save] {
            const Student* s = store_.find(lookupFound_);
            return panel("View result",
                         vbox({
                             labelled("Roll number", input),
                             hbox({show->Render(), text(" "), save->Render()}),
                             separator(),
                             s ? studentCard(*s)
                               : text("Enter a roll number to see the result.") |
                                     color(theme().dim),
                         }));
        });
    }

    Component loginPage() {
        auto submit = [this] {
            if (!accounts_.authenticate(loginUser_, loginPassword_)) {
                loginPassword_.clear();
                store_.log("Failed login for '" + loginUser_ + "'");
                return notify(false, "Invalid username or password.");
            }
            user_ = loginUser_;
            const bool isDefault = accounts_.usesDefaultPassword(user_);
            loginUser_.clear();
            loginPassword_.clear();
            store_.log("Login " + user_);
            setMenu(kAdminMenu);
            open(kDashboard);
            sidebar_->TakeFocus();
            if (isDefault)
                notify(false, "You are using the default password. Change it under Accounts.");
            else if (store_.unreadableLines())
                notify(false, std::to_string(store_.unreadableLines()) +
                                  " unreadable line(s) in students.dat (kept as they are).");
            else
                notify(true, "Welcome, " + user_ + ".");
        };
        auto password = field(&loginPassword_, "password", submit, true);
        auto name = field(&loginUser_, "username",
                          [password] { password->TakeFocus(); });
        auto ok = button("Log in", submit);
        tabOrder_[kLogin] = {name, password, ok};
        auto all = Container::Vertical({name, password, ok});
        return Renderer(all, [this, name, password, ok] {
            return panel("Admin login", vbox({
                                            labelled("Username", name),
                                            labelled("Password", password),
                                            text(""),
                                            hbox({ok->Render()}),
                                        }));
        });
    }

    Component aboutPage() {
        return Renderer([this] {
            return panel(
                "About",
                vbox({
                    row("Version", SRMS_VERSION),
                    row("Developed by", "RAYYAN"),
                    row("Interface", "FTXUI terminal UI"),
                    separator(),
                    text("Roll numbers") | bold,
                    row("PMxxx", "Pre-Medical"),
                    row("PExxx", "Pre-Engineering"),
                    row("CSxxx", "Computer Science"),
                    separator(),
                    text("Grades") | bold,
                    text("A ≥85   B ≥75   C ≥65   D ≥55   E ≥45   F below 45"),
                }));
        });
    }

    // ------------------------------------------------------ admin pages

    Component dashboardPage() {
        return Renderer([this] {
            const auto& all = store_.students();
            int active = 0, passed = 0;
            double sum = 0;
            const Student* top = nullptr;
            for (const auto& s : all) {
                if (!s.active) continue;
                ++active;
                sum += s.percentage();
                if (s.grade() != 'F') ++passed;
                if (!top || s.percentage() > top->percentage()) top = &s;
            }
            auto tile = [this](const std::string& label, const std::string& value) {
                return vbox({text(value) | bold | color(theme().accent) | hcenter,
                             text(label) | color(theme().dim) | hcenter}) |
                       borderRounded | color(theme().border) | flex;
            };
            Elements groups;
            for (const auto& group : kGroups) {
                const auto n = std::count_if(all.begin(), all.end(), [&](const Student& s) {
                    return s.active && s.group == group;
                });
                groups.push_back(bar(group, active ? double(n) / active : 0,
                                     std::to_string(n) + " student(s)"));
            }
            return panel(
                "Dashboard",
                vbox({
                    hbox({
                        tile("students", std::to_string(all.size())),
                        tile("active", std::to_string(active)),
                        tile("average", active ? number(sum / active, 1) + "%" : "-"),
                        tile("pass rate",
                             active ? number(100.0 * passed / active, 1) + "%" : "-"),
                    }),
                    text("Active students by group") | bold,
                    vbox(std::move(groups)),
                    separator(),
                    row("Top performer",
                        top ? top->name + " (" + number(top->percentage()) + "%)" : "-"),
                }));
        });
    }

    void refreshStudents() {
        const std::string needle = toLower(trim(filter_));
        std::vector<const Student*> matches;
        for (const auto& s : store_.students()) {
            if (groupFilter_ > 0 && s.group != kGroups[groupFilter_ - 1]) continue;
            if (statusFilter_ == 1 && !s.active) continue;
            if (statusFilter_ == 2 && s.active) continue;
            const std::string haystack =
                toLower(s.name + " " + s.roll + " grade:" + s.grade());
            if (!needle.empty() && haystack.find(needle) == std::string::npos)
                continue;
            matches.push_back(&s);
        }
        std::sort(matches.begin(), matches.end(),
                  [](const Student* a, const Student* b) { return a->roll < b->roll; });
        studentRows_.clear();
        studentRolls_.clear();
        for (const auto* s : matches) {
            studentRows_.push_back(pad(s->roll, 7) + pad(s->name, 22) +
                                   pad(number(s->percentage(), 1) + "%", 8) +
                                   pad(std::string(1, s->grade()), 3) +
                                   (s->active ? "" : "off"));
            studentRolls_.push_back(s->roll);
        }
        studentSelected_ = std::clamp(
            studentSelected_, 0,
            std::max(0, static_cast<int>(studentRows_.size()) - 1));
    }

    const Student* selectedStudent() const {
        if (studentSelected_ < 0 ||
            studentSelected_ >= static_cast<int>(studentRolls_.size()))
            return nullptr;
        return store_.find(studentRolls_[studentSelected_]);
    }

    void editSelected() {
        const Student* s = selectedStudent();
        if (!s) return notify(false, "No student selected.");
        startForm(s);
        page_ = kForm;
        content_->TakeFocus();
    }

    Component studentsPage() {
        InputOption search;
        search.content = &filter_;
        search.placeholder = "name, roll or grade:a";
        search.multiline = false;
        search.on_change = [this] { refreshStudents(); };
        search.transform = [this](InputState s) {
            auto e = s.element | underlined;
            if (s.is_placeholder) e = e | color(theme().dim);
            return s.focused ? e | color(theme().accent) : e;
        };
        auto query = Input(search);
        auto groups = toggle(&groupNames_, &groupFilter_, [this] { refreshStudents(); });
        auto states = toggle(&statusNames_, &statusFilter_, [this] { refreshStudents(); });
        auto rows = list(&studentRows_, &studentSelected_, [this] { editSelected(); });

        auto edit = button("Edit", [this] { editSelected(); });
        auto flip = button("Activate/deactivate", [this] {
            const Student* s = selectedStudent();
            if (!s) return notify(false, "No student selected.");
            notify(store_.setActive(s->roll, !s->active));
            refreshStudents();
        });
        auto card = button("Result card", [this] {
            const Student* s = selectedStudent();
            if (!s) return notify(false, "No student selected.");
            notify(store_.writeResultCard(s->roll));
        });
        auto del = button("Delete", [this] {
            const Student* s = selectedStudent();
            if (!s) return notify(false, "No student selected.");
            const std::string roll = s->roll;
            confirm("Delete " + s->name + " (" + roll + ")?", [this, roll] {
                notify(store_.remove(roll));
                refreshStudents();
            });
        });

        tabOrder_[kStudents] = {query, groups, states, rows, edit, flip, card, del};
        auto all = Container::Vertical(
            {query, groups, states, rows,
             Container::Horizontal({edit, flip, card, del})});
        return Renderer(all, [=] {
            const Student* s = selectedStudent();
            auto table = vbox({
                text("  " + pad("ROLL", 7) + pad("NAME", 22) + pad("PCT", 8) + "GR") |
                    bold | color(theme().dim),
                studentRows_.empty()
                    ? text("  No matching students.") | color(theme().dim)
                    : rows->Render() | vscroll_indicator | yframe,
                filler(),
            });
            Elements columns = {table | size(WIDTH, GREATER_THAN, 44) | flex};
            if (s) {
                columns.push_back(separator() | color(theme().border));
                columns.push_back(studentCard(*s) | size(WIDTH, EQUAL, 46));
            }
            return panel("Students (" + std::to_string(studentRows_.size()) + ")",
                         vbox({
                             labelled("Search", query),
                             labelled("Group", groups),
                             labelled("Status", states),
                             separator(),
                             hbox(std::move(columns)) | flex,
                             separator(),
                             hbox({edit->Render(), text(" "), flip->Render(), text(" "),
                                   card->Render(), text(" "), del->Render()}),
                         }));
        });
    }

    void startForm(const Student* s) {
        editing_ = s ? s->roll : "";
        formName_ = s ? s->name : "";
        formEmail_ = s ? s->email : "";
        formPhone_ = s ? s->phone : "";
        formGroup_ = 0;
        for (int i = 0; i < 3; ++i) {
            if (s && s->group == kGroups[i]) formGroup_ = i;
            formMarks_[i] = s ? number(s->marks[i], 1) : "";
        }
    }

    void submitForm() {
        Student s;
        if (!editing_.empty()) {
            const Student* existing = store_.find(editing_);
            if (!existing) return notify(false, "That student no longer exists.");
            s = *existing;
        } else {
            s.group = kGroups[formGroup_];
        }
        s.name = trim(formName_);
        s.email = trim(formEmail_);
        s.phone = trim(formPhone_);
        const auto subjects = subjectsFor(s.group);
        for (int i = 0; i < 3; ++i) {
            // An untouched mark keeps its exact stored value.
            if (!editing_.empty() && formMarks_[i] == number(s.marks[i], 1)) continue;
            const auto mark = parseMark(formMarks_[i]);
            if (!mark) return notify(false, subjects[i] + " marks must be 0-100.");
            s.marks[i] = *mark;
        }
        const Result result = editing_.empty() ? store_.add(s) : store_.update(s);
        notify(result);
        if (!result.ok) return;
        if (editing_.empty()) {
            startForm(nullptr);
        } else {
            refreshStudents();
            page_ = kStudents;
        }
    }

    Component formPage() {
        auto save = [this] { submitForm(); };
        auto name = field(&formName_, "full name");
        auto group = toggle(&formGroupNames_, &formGroup_);
        // The group fixes the roll number, so it cannot change after admission.
        auto groupWhenNew = Maybe(group, [this] { return editing_.empty(); });
        std::array<Component, 3> marks;
        for (int i = 0; i < 3; ++i) marks[i] = field(&formMarks_[i], "0-100");
        auto email = field(&formEmail_, "optional");
        auto phone = field(&formPhone_, "optional, e.g. +923001234567", save);
        auto ok = button("Save", save);
        auto cancel = button("Cancel", [this] {
            const bool wasEditing = !editing_.empty();
            startForm(nullptr);
            if (wasEditing) {
                refreshStudents();
                page_ = kStudents;
            } else {
                sidebar_->TakeFocus();
            }
        });
        tabOrder_[kForm] = {name,  groupWhenNew, marks[0], marks[1], marks[2],
                            email, phone,        ok,       cancel};
        auto all = Container::Vertical({name, groupWhenNew, marks[0], marks[1], marks[2],
                                        email, phone,
                                        Container::Horizontal({ok, cancel})});
        return Renderer(all, [=] {
            const bool isNew = editing_.empty();
            const Student* existing = store_.find(editing_);
            const std::string groupName =
                existing ? existing->group : kGroups[formGroup_];
            const auto subjects = subjectsFor(groupName);
            return panel(
                isNew ? "Add student" : "Edit " + editing_,
                vbox({
                    row("Roll number",
                        isNew ? store_.nextRoll(groupName) + "  (automatic)" : editing_),
                    labelled("Name", name),
                    isNew ? labelled("Group", group) : row("Group", groupName),
                    separator(),
                    labelled(subjects[0], marks[0]),
                    labelled(subjects[1], marks[1]),
                    labelled(subjects[2], marks[2]),
                    separator(),
                    labelled("Email", email),
                    labelled("Phone", phone),
                    text(""),
                    hbox({ok->Render(), text(" "), cancel->Render()}),
                }));
        });
    }

    std::vector<Student> ranked() const {
        std::vector<Student> active;
        for (const auto& s : store_.students())
            if (s.active) active.push_back(s);
        std::stable_sort(active.begin(), active.end(),
                         [](const Student& a, const Student& b) {
                             return a.percentage() > b.percentage();
                         });
        return active;
    }

    Element toppersReport() const {
        const auto all = ranked();
        if (all.empty()) return text("No active students.");
        std::vector<std::vector<std::string>> data = {
            {" Rank ", " Name ", " Roll ", " Group ", " Percentage ", " Grade "}};
        for (std::size_t i = 0; i < all.size() && i < 10; ++i)
            data.push_back({" " + std::to_string(i + 1), " " + all[i].name + " ",
                            " " + all[i].roll + " ", " " + all[i].group + " ",
                            " " + number(all[i].percentage()) + "%",
                            std::string(" ") + all[i].grade()});
        Table table(data);
        table.SelectAll().Border(LIGHT);
        table.SelectRow(0).Decorate(bold);
        table.SelectRow(0).SeparatorVertical(LIGHT);
        table.SelectRow(0).Border(LIGHT);
        table.SelectAll().SeparatorVertical(LIGHT);
        return table.Render();
    }

    Element groupsReport() const {
        Elements blocks;
        for (const auto& group : kGroups) {
            double sum = 0;
            int n = 0;
            const Student* top = nullptr;
            const auto all = ranked();
            for (const auto& s : all) {
                if (s.group != group) continue;
                if (!top) top = &s;
                sum += s.percentage();
                ++n;
            }
            blocks.push_back(text(group) | bold | color(theme().accent));
            blocks.push_back(row("Students", std::to_string(n)));
            blocks.push_back(bar("Average", n ? sum / n / 100.0 : 0,
                                 n ? number(sum / n) + "%" : "-"));
            blocks.push_back(row("Best", top ? top->name + " (" + top->roll + ")" : "-"));
            blocks.push_back(separator());
        }
        return vbox(std::move(blocks));
    }

    Element gradesReport() const {
        const auto all = ranked();
        Elements lines = {text("Active students per grade") | bold};
        for (char grade = 'A'; grade <= 'F'; ++grade) {
            const auto n = std::count_if(all.begin(), all.end(), [&](const Student& s) {
                return s.grade() == grade;
            });
            lines.push_back(bar(std::string("Grade ") + grade,
                                all.empty() ? 0 : double(n) / all.size(),
                                std::to_string(n)));
        }
        return vbox(std::move(lines));
    }

    Element enrollmentReport() const {
        const auto total = store_.students().size();
        const auto active = ranked().size();
        const double rate = total ? 100.0 * active / total : 0;
        Elements lines = {
            row("Total students", std::to_string(total)),
            row("Active", std::to_string(active)),
            row("Inactive", std::to_string(total - active)),
            bar("Active rate", rate / 100.0, number(rate, 1) + "%"),
        };
        if (total && rate < 80)
            lines.push_back(text("Warning: less than 80% of students are active.") |
                            color(theme().bad));
        return vbox(std::move(lines));
    }

    Component reportsPage() {
        auto tabs = toggle(&reportNames_, &report_);
        auto csv = button("Export all to CSV", [this] { notify(store_.exportCsv()); });
        tabOrder_[kReports] = {tabs, csv};
        auto all = Container::Vertical({tabs, csv});
        return Renderer(all, [=] {
            Element body = report_ == 0   ? toppersReport()
                           : report_ == 1 ? groupsReport()
                           : report_ == 2 ? gradesReport()
                                          : enrollmentReport();
            return panel("Reports", vbox({tabs->Render(), separator(), body | yframe | flex,
                                          hbox({csv->Render()})}));
        });
    }

    Component accountsPage() {
        auto change = [this] {
            const Result r = accounts_.changePassword(user_, oldPassword_, newPassword_,
                                                      newConfirm_);
            notify(r);
            if (!r.ok) return;
            store_.log("Password changed for " + user_);
            oldPassword_.clear();
            newPassword_.clear();
            newConfirm_.clear();
        };
        auto create = [this] {
            const Result r = accounts_.add(addUser_, addPassword_, addConfirm_);
            notify(r);
            if (!r.ok) return;
            store_.log("Account created: " + addUser_ + " by " + user_);
            addUser_.clear();
            addPassword_.clear();
            addConfirm_.clear();
        };
        auto oldP = field(&oldPassword_, "current password", [] {}, true);
        auto newP = field(&newPassword_, "at least 8 characters", [] {}, true);
        auto confirmP = field(&newConfirm_, "repeat it", change, true);
        auto changeButton = button("Change password", change);
        auto user = field(&addUser_, "username");
        auto pass = field(&addPassword_, "at least 8 characters", [] {}, true);
        auto passAgain = field(&addConfirm_, "repeat it", create, true);
        auto createButton = button("Create account", create);
        tabOrder_[kAccounts] = {oldP, newP, confirmP, changeButton,
                                user, pass, passAgain, createButton};
        auto all = Container::Vertical(
            {oldP, newP, confirmP, changeButton, user, pass, passAgain, createButton});
        return Renderer(all, [=] {
            return vbox({
                panel("Change my password",
                      vbox({labelled("Current", oldP), labelled("New", newP),
                            labelled("Confirm", confirmP),
                            hbox({changeButton->Render()})})),
                panel("Add admin account",
                      vbox({labelled("Username", user), labelled("Password", pass),
                            labelled("Confirm", passAgain),
                            hbox({createButton->Render()})})),
                filler(),
            });
        });
    }

    void refreshBackups() {
        backups_ = store_.listBackups();
        backupSelected_ = 0;
    }

    Component backupPage() {
        auto restore = [this] {
            if (backups_.empty()) return notify(false, "There are no backups yet.");
            const std::string name = backups_[backupSelected_];
            confirm("Replace all current data with " + name + "?", [this, name] {
                notify(store_.restore(name));
                refreshBackups();
            });
        };
        auto rows = list(&backups_, &backupSelected_, restore);
        auto create = button("Create backup", [this] {
            notify(store_.createBackup());
            refreshBackups();
        });
        auto use = button("Restore selected", restore);
        tabOrder_[kBackup] = {create, use, rows};
        auto all = Container::Vertical({Container::Horizontal({create, use}), rows});
        return Renderer(all, [=] {
            return panel("Backup & restore",
                         vbox({
                             hbox({create->Render(), text(" "), use->Render()}),
                             separator(),
                             backups_.empty()
                                 ? text("No backups yet.") | color(theme().dim)
                                 : rows->Render() | vscroll_indicator | yframe | flex,
                         }));
        });
    }

    void refreshLog() {
        logLines_ = store_.readLog(200);
        logSelected_ = 0;
    }

    Component logPage() {
        auto rows = list(&logLines_, &logSelected_);
        tabOrder_[kLog] = {rows};
        return Renderer(rows, [=] {
            return panel("Activity log (newest first)",
                         logLines_.empty()
                             ? text("Nothing logged yet.") | color(theme().dim)
                             : rows->Render() | vscroll_indicator | yframe);
        });
    }

    // ------------------------------------------------------ state

    Store& store_;
    Accounts& accounts_;
    std::function<void()> quit_;

    Component sidebar_, content_, dialog_;
    std::vector<std::string> navLabels_;
    int navSelected_ = 0;
    int page_ = kHome;
    int themeIndex_ = 0;
    std::string user_;
    std::array<std::vector<Component>, kLog + 1> tabOrder_;

    std::string status_;
    bool statusOk_ = true;
    bool dialogOpen_ = false;
    int dialogChoice_ = 0;
    std::string question_;
    std::function<void()> pending_;

    std::string lookupRoll_, lookupFound_;
    std::string loginUser_, loginPassword_;

    std::string filter_;
    std::vector<std::string> groupNames_ = {"All", "Pre-Med", "Pre-Eng", "CS"};
    std::vector<std::string> statusNames_ = {"All", "Active", "Inactive"};
    int groupFilter_ = 0, statusFilter_ = 0, studentSelected_ = 0;
    std::vector<std::string> studentRows_, studentRolls_;

    std::string editing_, formName_, formEmail_, formPhone_;
    std::array<std::string, 3> formMarks_;
    std::vector<std::string> formGroupNames_{kGroups.begin(), kGroups.end()};
    int formGroup_ = 0;

    std::vector<std::string> reportNames_ = {"Toppers", "Groups", "Grades", "Enrollment"};
    int report_ = 0;

    std::string oldPassword_, newPassword_, newConfirm_;
    std::string addUser_, addPassword_, addConfirm_;

    std::vector<std::string> backups_, logLines_;
    int backupSelected_ = 0, logSelected_ = 0;
};

// Keeps the App alive for as long as its component tree.
class Root : public ComponentBase {
public:
    Root(Store& store, Accounts& accounts, std::function<void()> quit)
        : app_(std::make_unique<App>(store, accounts, std::move(quit))) {
        Add(app_->build());
    }

private:
    std::unique_ptr<App> app_;
};

}  // namespace

Component makeApp(Store& store, Accounts& accounts, std::function<void()> quit) {
    return Make<Root>(store, accounts, std::move(quit));
}

}  // namespace srms
