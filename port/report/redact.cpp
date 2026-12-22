// What keeps the player's own names out of a text (redact.hpp). From Holyland's port/report/report_text.cpp.
#include "redact.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace report {
namespace {

bool word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// (a folder's two slashes are one letter)
int letter(char c) {
    return c == '\\' ? '/' : std::tolower(static_cast<unsigned char>(c));
}

bool same_letters(std::string_view text, std::size_t at, std::string_view word) {
    if (at + word.size() > text.size())
        return false;
    for (std::size_t k = 0; k < word.size(); k++) {
        if (letter(text[at + k]) != letter(word[k]))
            return false;
    }
    return true;
}

// The redaction that starts at `at`, if any (the longest first)
const Redaction *match_at(std::string_view text, std::size_t at, const std::vector<const Redaction *> &words) {
    for (const Redaction *r : words) {
        if (!same_letters(text, at, r->word))
            continue;
        const std::size_t end = at + r->word.size();
        if (r->whole_word && ((at > 0 && word_char(text[at - 1])) || (end < text.size() && word_char(text[end]))))
            continue;
        return r;
    }
    return nullptr;
}

bool mail_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+';
}

// An e-mail address around the '@' at `at`: its start and end, or false
bool mail_around(std::string_view text, std::size_t at, std::size_t *start, std::size_t *end) {
    std::size_t s = at, e = at + 1;
    while (s > 0 && mail_char(text[s - 1]))
        s--;
    bool dot = false;
    while (e < text.size() && mail_char(text[e])) {
        dot = dot || text[e] == '.';
        e++;
    }
    while (e > at + 1 && text[e - 1] == '.') // (a sentence's full stop)
        e--;
    if (s == at || e == at + 1 || !dot || text[e - 1] == '.')
        return false;
    *start = s;
    *end = e;
    return true;
}

std::string without_mail(std::string text) {
    std::string out;
    out.reserve(text.size());
    std::size_t copied = 0;
    for (std::size_t at = text.find('@'); at != std::string::npos; at = text.find('@', at + 1)) {
        std::size_t start = 0, end = 0;
        if (at < copied || !mail_around(text, at, &start, &end) || start < copied)
            continue;
        out.append(text, copied, start - copied);
        out += "<e-mail>";
        copied = end;
        at = end - 1;
    }
    out.append(text, copied, std::string::npos);
    return out;
}

} // namespace

std::string redact(std::string_view text, const std::vector<Redaction> &words) {
    std::vector<const Redaction *> order;
    for (const Redaction &r : words) {
        if (!r.word.empty())
            order.push_back(&r);
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const Redaction *a, const Redaction *b) { return a->word.size() > b->word.size(); });
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        if (const Redaction *r = match_at(text, at, order)) {
            out += r->stand_in;
            at += r->word.size();
        } else {
            out += text[at++];
        }
    }
    return without_mail(std::move(out));
}

namespace {

const char *variable(const char *first, const char *second) {
    const char *value = std::getenv(first);
    return value != nullptr && value[0] != 0 ? value : std::getenv(second);
}

std::string computer_name() {
#ifdef _WIN32
    char name[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD size = sizeof(name);
    return GetComputerNameA(name, &size) ? name : "";
#else
    char name[256] = {};
    return gethostname(name, sizeof(name) - 1) == 0 ? name : "";
#endif
}

// A name the system gave the computer, which says nothing of who has it, and would take the system's own out of a text
bool default_name(const std::string &computer) {
    std::string system;
#ifndef _WIN32
    std::ifstream release("/etc/os-release");
    for (std::string line; std::getline(release, line);) {
        if (line.compare(0, 3, "ID=") == 0) {
            system = line.substr(3);
            system.erase(std::remove(system.begin(), system.end(), '"'), system.end());
        }
    }
#endif
    for (std::string_view name : {std::string_view("localhost"), std::string_view("localhost.localdomain"),
                                  std::string_view("steamdeck"), std::string_view(system)}) {
        if (computer.size() == name.size() && same_letters(computer, 0, name)) {
            return true;
        }
    }
    return false;
}

// As settings.json writes a folder of Windows
std::string json_escaped(const std::string &folder) {
    std::string out;
    for (char c : folder) {
        out += c;
        out += c == '\\' ? "\\" : "";
    }
    return out;
}

} // namespace

std::vector<Redaction> private_words(const char *data_folder) {
    std::vector<Redaction> words;
    const char *home = variable("USERPROFILE", "HOME"), *user = variable("USERNAME", "USER");
    auto add = [&words](const char *word, const char *stand_in, bool whole) {
        // (a folder of one letter or two is a root: "/", "C:")
        if (word != nullptr && std::string_view(word).size() > (whole ? 1u : 3u)) {
            words.push_back({word, stand_in, whole});
            const std::string escaped = json_escaped(word);
            if (escaped != word) {
                words.push_back({escaped, stand_in, whole});
            }
        }
    };
    add(data_folder, "<data folder>", false);
    add(home, "~", false);
    add(user, "<user>", true);
    if (home != nullptr) { // (Windows cuts the folder's name short: not always the user's)
        const std::string_view folder(home);
        const size_t slash = folder.find_last_of("/\\");
        if (slash != std::string_view::npos && slash > 0) {
            add(std::string(folder.substr(slash + 1)).c_str(), "<user>", true);
        }
    }
    const std::string computer = computer_name();
    if (!default_name(computer)) {
        add(computer.c_str(), "<computer>", true);
    }
    return words;
}

} // namespace report
