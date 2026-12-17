#include "core.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace srms {

const std::array<std::string, 3> kGroups = {"Pre-Medical", "Pre-Engineering",
                                            "Computer Science"};

namespace {

constexpr int kHashRounds = 20000;

std::string formatNow(const char* format) {
    const std::time_t now = std::time(nullptr);
    char buffer[64];
    std::strftime(buffer, sizeof(buffer), format, std::localtime(&now));
    return buffer;
}

std::string timestamp() { return formatNow("%Y-%m-%d %H:%M:%S"); }

std::string rollPrefix(const std::string& group) {
    if (group == kGroups[0]) return "PM";
    if (group == kGroups[1]) return "PE";
    return "CS";
}

std::string formatNumber(double value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

std::string fixed2(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

void stripCarriageReturn(std::string& line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
}

// Write to a temporary file, then swap it in, so a crash cannot leave a
// half-written data file behind.
bool writeFile(const fs::path& path, const std::string& content) {
    fs::path temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::trunc);
        if (!out) return false;
        out << content;
        out.flush();
        if (!out) return false;
    }
    std::error_code ec;
    fs::rename(temp, path, ec);
    return !ec;
}

std::string randomSalt() {
    std::random_device device;
    std::ostringstream out;
    out << std::hex << device() << device() << device() << device();
    return out.str();
}

std::string hashPassword(const std::string& password, const std::string& salt) {
    std::string digest = sha256Hex(salt + password);
    for (int i = 1; i < kHashRounds; ++i)
        digest = sha256Hex(digest + salt + password);
    return "sha256$" + salt + "$" + digest;
}

bool isHashed(const std::string& stored) { return stored.rfind("sha256$", 0) == 0; }

bool verifyPassword(const std::string& password, const std::string& stored) {
    if (!isHashed(stored)) return false;
    const auto end = stored.find('$', 7);
    if (end == std::string::npos) return false;
    return hashPassword(password, stored.substr(7, end - 7)) == stored;
}

}  // namespace

std::array<std::string, 3> subjectsFor(const std::string& group) {
    if (group == kGroups[0]) return {"Biology", "Chemistry", "Physics"};
    if (group == kGroups[1]) return {"Mathematics", "Chemistry", "Physics"};
    return {"Computer", "Mathematics", "Physics"};
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

std::string toUpper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string toLower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string capitalizeName(const std::string& name) {
    std::string result = name;
    bool newWord = true;
    for (auto& c : result) {
        const auto u = static_cast<unsigned char>(c);
        if (newWord && std::isalpha(u)) {
            c = static_cast<char>(std::toupper(u));
            newWord = false;
        } else if (std::isspace(u)) {
            newWord = true;
        } else {
            c = static_cast<char>(std::tolower(u));
        }
    }
    return result;
}

bool isValidName(const std::string& name) {
    if (trim(name).empty() || name.size() > 50) return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) || c == ' ' ||
               c == '.' || c == '\'' || c == '-';
    });
}

bool isValidEmail(const std::string& email) {
    if (email.empty()) return true;
    if (email.find_first_of("| \t,\"") != std::string::npos) return false;
    const auto at = email.find('@');
    const auto dot = email.rfind('.');
    return at != std::string::npos && at > 0 && dot != std::string::npos &&
           dot > at + 1 && dot < email.size() - 1;
}

bool isValidPhone(const std::string& phone) {
    if (phone.empty()) return true;
    if (phone.size() < 10 || phone.size() > 15) return false;
    for (std::size_t i = (phone[0] == '+' ? 1 : 0); i < phone.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(phone[i]))) return false;
    return true;
}

std::optional<double> parseMark(const std::string& text) {
    const std::string value = trim(text);
    if (value.empty()) return std::nullopt;
    char* end = nullptr;
    const double mark = std::strtod(value.c_str(), &end);
    // The negated range test also rejects NaN.
    if (*end != '\0' || !(mark >= 0 && mark <= 100)) return std::nullopt;
    return mark;
}

char Student::grade() const {
    const double p = percentage();
    if (p >= 85) return 'A';
    if (p >= 75) return 'B';
    if (p >= 65) return 'C';
    if (p >= 55) return 'D';
    if (p >= 45) return 'E';
    return 'F';
}

std::string Student::serialize() const {
    std::ostringstream out;
    out << name << '|' << roll << '|' << group << '|' << formatNumber(marks[0])
        << '|' << formatNumber(marks[1]) << '|' << formatNumber(marks[2]) << '|'
        << formatNumber(percentage()) << '|' << grade() << '|' << admissionDate
        << '|' << email << '|' << phone << '|' << (active ? '1' : '0') << '|'
        << lastModified;
    return out.str();
}

std::optional<Student> Student::parse(const std::string& line) {
    std::vector<std::string> fields;
    std::istringstream stream(line);
    for (std::string field; std::getline(stream, field, '|');)
        fields.push_back(field);
    if (fields.size() < 13) return std::nullopt;

    Student s;
    s.name = fields[0];
    s.roll = fields[1];
    s.group = fields[2];
    for (int i = 0; i < 3; ++i) {
        const auto mark = parseMark(fields[3 + i]);
        if (!mark) return std::nullopt;
        s.marks[i] = *mark;
    }
    // Percentage and grade (fields 6 and 7) are recalculated from the marks.
    s.admissionDate = fields[8];
    s.email = fields[9];
    s.phone = fields[10];
    s.active = fields[11] == "1";
    s.lastModified = fields[12];
    return s;
}

// ---------------------------------------------------------------- Store

Store::Store(fs::path dir) : dir_(std::move(dir)) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    load();
}

void Store::load() {
    students_.clear();
    unreadable_.clear();
    std::ifstream in(dir_ / "students.dat");
    for (std::string line; std::getline(in, line);) {
        stripCarriageReturn(line);
        if (line.empty()) continue;
        if (auto s = Student::parse(line))
            students_.push_back(*s);
        else
            unreadable_.push_back(line);
    }
}

bool Store::save() const {
    std::string content;
    for (const auto& s : students_) content += s.serialize() + "\n";
    for (const auto& line : unreadable_) content += line + "\n";
    return writeFile(dir_ / "students.dat", content);
}

const Student* Store::find(const std::string& roll) const {
    const std::string wanted = toUpper(trim(roll));
    for (const auto& s : students_)
        if (s.roll == wanted) return &s;
    return nullptr;
}

std::string Store::nextRoll(const std::string& group) const {
    std::set<std::string> used;
    for (const auto& s : students_) used.insert(s.roll);
    for (int n = 1; n <= 999; ++n) {
        char roll[16];
        std::snprintf(roll, sizeof(roll), "%s%03d", rollPrefix(group).c_str(), n);
        if (!used.count(roll)) return roll;
    }
    return "";
}

namespace {
Result validate(const Student& s) {
    if (!isValidName(s.name))
        return {false, "Name: letters, spaces . ' - only (max 50)."};
    if (std::find(kGroups.begin(), kGroups.end(), s.group) == kGroups.end())
        return {false, "Choose a group."};
    for (const double mark : s.marks)
        if (!(mark >= 0 && mark <= 100)) return {false, "Marks must be 0-100."};
    if (!isValidEmail(s.email)) return {false, "Email looks wrong."};
    if (!isValidPhone(s.phone))
        return {false, "Phone: 10-15 characters, digits with optional +."};
    return {true, ""};
}
}  // namespace

Result Store::add(Student s) {
    s.name = capitalizeName(trim(s.name));
    if (auto check = validate(s); !check.ok) return check;
    s.roll = nextRoll(s.group);
    if (s.roll.empty()) return {false, "No roll numbers left in this group."};
    s.admissionDate = s.lastModified = timestamp();
    students_.push_back(s);
    if (!save()) {
        students_.pop_back();
        return {false, "Could not write students.dat."};
    }
    log("Added " + s.roll + " (" + s.name + ")");
    return {true, "Added " + s.name + " as " + s.roll + "."};
}

Result Store::update(const Student& changed) {
    Student s = changed;
    s.name = capitalizeName(trim(s.name));
    if (auto check = validate(s); !check.ok) return check;
    for (auto& existing : students_) {
        if (existing.roll != s.roll) continue;
        const Student previous = existing;
        s.lastModified = timestamp();
        existing = s;
        if (!save()) {
            existing = previous;
            return {false, "Could not write students.dat."};
        }
        log("Updated " + s.roll);
        return {true, "Saved " + s.roll + "."};
    }
    return {false, "Student not found."};
}

Result Store::setActive(const std::string& roll, bool active) {
    const Student* found = find(roll);
    if (!found) return {false, "Student not found."};
    Student s = *found;
    s.active = active;
    Result result = update(s);
    if (result.ok)
        result.message = s.roll + (active ? " is now active." : " is now inactive.");
    return result;
}

Result Store::remove(const std::string& roll) {
    const Student* found = find(roll);
    if (!found) return {false, "Student not found."};
    const std::string id = found->roll;
    const Result backup = createBackup();
    if (!backup.ok) return {false, "Not deleted: " + backup.message};
    const auto previous = students_;
    students_.erase(students_.begin() + (found - students_.data()));
    if (!save()) {
        students_ = previous;
        return {false, "Could not write students.dat."};
    }
    log("Deleted " + id);
    return {true, "Deleted " + id + ". A backup was made first."};
}

fs::path Store::uniquePath(const std::string& stem,
                           const std::string& extension) const {
    fs::path path = dir_ / (stem + extension);
    for (int n = 2; fs::exists(path); ++n)
        path = dir_ / (stem + "_" + std::to_string(n) + extension);
    return path;
}

Result Store::createBackup() {
    const fs::path path =
        uniquePath("backup_" + formatNow("%Y%m%d_%H%M%S"), ".dat");
    std::string content;
    for (const auto& s : students_) content += s.serialize() + "\n";
    for (const auto& line : unreadable_) content += line + "\n";
    if (!writeFile(path, content)) return {false, "Could not create the backup."};
    log("Backup " + path.filename().string());
    return {true, "Backup created: " + path.filename().string()};
}

std::vector<std::string> Store::listBackups() const {
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir_, ec)) {
        const std::string name = entry.path().filename().string();
        const bool backup = name.rfind("backup_", 0) == 0 ||
                            name == "students_backup.dat";
        if (backup && entry.path().extension() == ".dat") names.push_back(name);
    }
    std::sort(names.rbegin(), names.rend());
    return names;
}

Result Store::restore(const std::string& fileName) {
    const auto known = listBackups();
    if (std::find(known.begin(), known.end(), fileName) == known.end())
        return {false, "Backup not found."};

    std::vector<Student> restored;
    std::vector<std::string> unreadable;
    {
        std::ifstream in(dir_ / fileName);
        if (!in) return {false, "Cannot open " + fileName + "."};
        for (std::string line; std::getline(in, line);) {
            stripCarriageReturn(line);
            if (line.empty()) continue;
            if (auto s = Student::parse(line))
                restored.push_back(*s);
            else
                unreadable.push_back(line);
        }
    }
    if (restored.empty() && !unreadable.empty())
        return {false, fileName + " has no readable records."};

    const Result safety = createBackup();
    if (!safety.ok) return {false, "Not restored: " + safety.message};
    students_ = std::move(restored);
    unreadable_ = std::move(unreadable);
    if (!save()) {
        load();
        return {false, "Could not write students.dat."};
    }
    log("Restored " + fileName);
    return {true, "Restored " + std::to_string(students_.size()) +
                      " student(s) from " + fileName + "."};
}

Result Store::exportCsv() {
    const fs::path path =
        uniquePath("students_report_" + formatNow("%Y%m%d_%H%M%S"), ".csv");
    std::ostringstream out;
    out << "Name,Roll Number,Group,Subject1,Subject2,Subject3,Total,Percentage,"
           "Grade,Email,Phone,Admission Date,Last Modified,Status\n";
    auto quote = [](const std::string& value) {
        std::string q = "\"";
        for (const char c : value) {
            if (c == '"') q += '"';
            q += c;
        }
        return q + "\"";
    };
    for (const auto& s : students_) {
        out << quote(s.name) << ',' << quote(s.roll) << ',' << quote(s.group) << ','
            << s.marks[0] << ',' << s.marks[1] << ',' << s.marks[2] << ','
            << s.total() << ',' << fixed2(s.percentage()) << ',' << s.grade()
            << ',' << quote(s.email) << ',' << quote(s.phone) << ','
            << quote(s.admissionDate) << ',' << quote(s.lastModified) << ','
            << (s.active ? "Active" : "Inactive") << '\n';
    }
    if (!writeFile(path, out.str())) return {false, "Could not write the CSV."};
    log("Exported " + path.filename().string());
    return {true, "Exported to " + path.filename().string()};
}

Result Store::writeResultCard(const std::string& roll) {
    const Student* s = find(roll);
    if (!s) return {false, "Student not found."};
    const std::string rule(60, '='), thin(60, '-');
    const auto subjects = subjectsFor(s->group);
    std::ostringstream out;
    out << rule << "\n              OFFICIAL RESULT CARD\n" << rule << "\n\n"
        << "Student Name    : " << s->name << '\n'
        << "Roll Number     : " << s->roll << '\n'
        << "Group           : " << s->group << '\n'
        << "Admission Date  : " << s->admissionDate << "\n\n"
        << thin << "\nMARKS OBTAINED:\n" << thin << '\n';
    for (int i = 0; i < 3; ++i)
        out << subjects[i] << std::string(16 - subjects[i].size(), ' ') << ": "
            << s->marks[i] << "/100\n";
    out << '\n' << thin << '\n'
        << "Total Marks     : " << s->total() << "/300\n"
        << "Percentage      : " << fixed2(s->percentage()) << "%\n"
        << "Grade           : " << s->grade() << '\n'
        << rule << "\n\nIssued Date: " << formatNow("%B %d, %Y")
        << "\nThis is a computer generated result.\n";

    // The roll number comes from the data file, so keep only safe characters.
    std::string id;
    for (const char c : s->roll)
        if (std::isalnum(static_cast<unsigned char>(c))) id += c;
    const std::string name = "result_" + id + ".txt";
    if (!writeFile(dir_ / name, out.str()))
        return {false, "Could not write the result card."};
    return {true, "Result card saved to " + name};
}

void Store::log(const std::string& entry) const {
    std::ofstream out(dir_ / "system_log.txt", std::ios::app);
    out << timestamp() << "  " << entry << '\n';
}

std::vector<std::string> Store::readLog(std::size_t maxLines) const {
    std::deque<std::string> lines;
    std::ifstream in(dir_ / "system_log.txt");
    for (std::string line; std::getline(in, line);) {
        stripCarriageReturn(line);
        lines.push_back(line);
        if (lines.size() > maxLines) lines.pop_front();
    }
    return {lines.rbegin(), lines.rend()};
}

// ---------------------------------------------------------------- Accounts

Accounts::Accounts(fs::path dir) : path_(dir / "system_config.dat") {
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool upgrade = false;
    {
        std::ifstream in(path_);
        for (std::string line; std::getline(in, line);) {
            stripCarriageReturn(line);
            const auto colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string stored = line.substr(colon + 1);
            // Version 4 stored plain text: hash it on first run.
            if (!isHashed(stored)) {
                stored = hashPassword(stored, randomSalt());
                upgrade = true;
            }
            hashes_[line.substr(0, colon)] = stored;
        }
    }
    if (hashes_.empty()) {
        hashes_[kDefaultUser] = hashPassword(kDefaultPassword, randomSalt());
        upgrade = true;
    }
    if (upgrade) save();
}

bool Accounts::save() const {
    std::string content;
    for (const auto& [user, hash] : hashes_) content += user + ":" + hash + "\n";
    return writeFile(path_, content);
}

bool Accounts::authenticate(const std::string& user,
                            const std::string& password) const {
    const auto it = hashes_.find(user);
    return it != hashes_.end() && verifyPassword(password, it->second);
}

bool Accounts::usesDefaultPassword(const std::string& user) const {
    return authenticate(user, kDefaultPassword);
}

namespace {
Result checkNewPassword(const std::string& password, const std::string& confirm) {
    if (password.size() < 8)
        return {false, "Password must be at least 8 characters."};
    if (password != confirm) return {false, "Passwords do not match."};
    return {true, ""};
}
}  // namespace

Result Accounts::add(const std::string& user, const std::string& password,
                     const std::string& confirm) {
    if (user.empty() || user.find_first_of(": \t") != std::string::npos)
        return {false, "Username cannot be empty or contain spaces or ':'."};
    if (hashes_.count(user)) return {false, "Username already exists."};
    if (auto check = checkNewPassword(password, confirm); !check.ok) return check;
    hashes_[user] = hashPassword(password, randomSalt());
    if (!save()) {
        hashes_.erase(user);
        return {false, "Could not save the account."};
    }
    return {true, "Account '" + user + "' created."};
}

Result Accounts::changePassword(const std::string& user,
                                const std::string& oldPassword,
                                const std::string& password,
                                const std::string& confirm) {
    if (!authenticate(user, oldPassword))
        return {false, "Current password is wrong."};
    if (auto check = checkNewPassword(password, confirm); !check.ok) return check;
    const std::string previous = hashes_[user];
    hashes_[user] = hashPassword(password, randomSalt());
    if (!save()) {
        hashes_[user] = previous;
        return {false, "Could not save the password."};
    }
    return {true, "Password changed."};
}

}  // namespace srms
