// Data model, validation and storage. No UI code in here.
#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace srms {

extern const std::array<std::string, 3> kGroups;

std::array<std::string, 3> subjectsFor(const std::string& group);

std::string trim(const std::string& s);
std::string toUpper(std::string s);
std::string toLower(std::string s);
std::string capitalizeName(const std::string& name);

bool isValidName(const std::string& name);
bool isValidEmail(const std::string& email);  // empty is allowed
bool isValidPhone(const std::string& phone);  // empty is allowed
std::optional<double> parseMark(const std::string& text);  // 0..100

struct Student {
    std::string name;
    std::string roll;
    std::string group;
    std::array<double, 3> marks{0, 0, 0};
    std::string admissionDate;
    std::string email;
    std::string phone;
    bool active = true;
    std::string lastModified;

    double total() const { return marks[0] + marks[1] + marks[2]; }
    double percentage() const { return total() / 3.0; }
    char grade() const;

    // One line of students.dat. Same layout as version 4.
    std::string serialize() const;
    static std::optional<Student> parse(const std::string& line);
};

// Outcome of an operation: ok flag plus a message fit to show the user.
struct Result {
    bool ok;
    std::string message;
};

class Store {
public:
    explicit Store(std::filesystem::path dir);

    const std::vector<Student>& students() const { return students_; }
    // Lines of students.dat that could not be read. They are kept on save.
    std::size_t unreadableLines() const { return unreadable_.size(); }

    const Student* find(const std::string& roll) const;
    // Lowest number not held by any student (active or not); "" if full.
    std::string nextRoll(const std::string& group) const;

    Result add(Student s);           // assigns roll number and dates
    Result update(const Student& s);  // matched by roll number
    Result setActive(const std::string& roll, bool active);
    Result remove(const std::string& roll);  // backs up first

    Result createBackup();
    std::vector<std::string> listBackups() const;  // newest first
    Result restore(const std::string& fileName);

    Result exportCsv();
    Result writeResultCard(const std::string& roll);

    void log(const std::string& entry) const;
    std::vector<std::string> readLog(std::size_t maxLines) const;

private:
    bool save() const;
    void load();
    std::filesystem::path uniquePath(const std::string& stem,
                                     const std::string& extension) const;

    std::filesystem::path dir_;
    std::vector<Student> students_;
    std::vector<std::string> unreadable_;
};

// Administrator accounts, kept in system_config.dat as "user:salted-hash".
class Accounts {
public:
    static constexpr const char* kDefaultUser = "admin";
    static constexpr const char* kDefaultPassword = "admin123";

    explicit Accounts(std::filesystem::path dir);

    bool authenticate(const std::string& user, const std::string& password) const;
    bool usesDefaultPassword(const std::string& user) const;
    Result add(const std::string& user, const std::string& password,
               const std::string& confirm);
    Result changePassword(const std::string& user, const std::string& oldPassword,
                          const std::string& password,
                          const std::string& confirm);

private:
    bool save() const;

    std::filesystem::path path_;
    std::map<std::string, std::string> hashes_;
};

std::string sha256Hex(const std::string& data);

}  // namespace srms
