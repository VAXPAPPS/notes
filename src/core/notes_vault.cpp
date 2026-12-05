/// @file notes_vault.cpp
/// @brief Crash-safe atomic Markdown vault, #tag parser, checklist engine, Trash, and HTML/MD exporter.

#include "core/notes_vault.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace vnotes {

namespace {

uint64_t nowEpoch() {
    return static_cast<uint64_t>(std::time(nullptr));
}

std::string generateId() {
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::system_clock::now().time_since_epoch())
                  .count();
    static uint32_t seq = 1;
    char buf[48];
    std::snprintf(buf, sizeof(buf), "note_%lld_%u", static_cast<long long>(ms), seq++);
    return buf;
}

std::string trimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string sanitizeFilename(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == ' ') {
            out.push_back(c == ' ' ? '_' : c);
        }
    }
    if (out.empty()) out = "note";
    if (out.size() > 48) out.resize(48);
    return out;
}

std::string htmlEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        if (c == '&')      out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else               out.push_back(c);
    }
    return out;
}

std::string noteFilePath(const NoteRecord& note) {
    return (note.in_trash ? NotesVault::trashDir() : NotesVault::vaultDir()) + "/" + note.id + ".md";
}

bool parseNoteFile(const std::string& file_path, bool in_trash, NoteRecord& out) {
    std::ifstream ifs(file_path);
    if (!ifs.is_open()) return false;

    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    out = NoteRecord{};
    out.id       = fs::path(file_path).stem().string();
    out.in_trash = in_trash;

    // Parse YAML-style frontmatter between --- ... ---
    if (content.rfind("---\n", 0) == 0) {
        size_t end_pos = content.find("\n---\n", 4);
        if (end_pos != std::string::npos) {
            std::string fm = content.substr(4, end_pos - 4);
            std::istringstream iss(fm);
            std::string line;
            while (std::getline(iss, line)) {
                size_t col = line.find(':');
                if (col == std::string::npos) continue;
                std::string k = trimCopy(line.substr(0, col));
                std::string v = trimCopy(line.substr(col + 1));
                if (k == "title")         out.title       = v;
                else if (k == "notebook") out.notebook    = v.empty() ? "Personal" : v;
                else if (k == "color")    out.color_index = std::clamp(std::atoi(v.c_str()), 0, 5);
                else if (k == "pinned")   out.pinned      = (v == "true" || v == "1");
                else if (k == "created")  out.created_at  = static_cast<uint64_t>(std::strtoull(v.c_str(), nullptr, 10));
                else if (k == "updated")  out.updated_at  = static_cast<uint64_t>(std::strtoull(v.c_str(), nullptr, 10));
            }
            out.body = content.substr(end_pos + 5);
        } else {
            out.body = content;
        }
    } else {
        out.body = content;
    }

    if (out.title.empty()) out.title = "Untitled Note";
    if (out.created_at == 0) out.created_at = nowEpoch();
    if (out.updated_at == 0) out.updated_at = out.created_at;
    NotesVault::recomputeDerived(out);
    return true;
}

void seedStarterNotes() {
    NoteRecord n1 = NotesVault::createBlankNote("Personal");
    n1.title       = "Welcome to VAXP Notes";
    n1.pinned      = true;
    n1.color_index = 3; // Sky
    n1.body =
        "# Welcome to VAXP Notes\n"
        "A fast, distraction-free Markdown workspace designed for **VAXP OS**.\n\n"
        "## Quick Highlights\n"
        "- Switch between **Edit**, **Split**, and **Preview** modes from the top bar\n"
        "- Organize ideas with **Notebooks**, **Color Accents**, and inline `#tags`\n"
        "- Click checkboxes directly in Preview or Split mode to check them off\n\n"
        "## Getting Started Checklist\n"
        "- [x] Create your first pinned note\n"
        "- [ ] Try Split Preview mode for live Markdown rendering\n"
        "- [ ] Press Ctrl+N to add a new note or Ctrl+F to search\n"
        "- [ ] Export any note to Markdown or styled HTML\n\n"
        "> Tip: Use `#work`, `#ideas`, or `#todo` anywhere in your text to build automatic tag filters.\n\n"
        "#welcome #vaxp #guide\n";
    NotesVault::recomputeDerived(n1);
    NotesVault::saveNoteAtomic(n1);

    NoteRecord n2 = NotesVault::createBlankNote("Work");
    n2.title       = "Release Sprint Checklist";
    n2.color_index = 2; // Emerald
    n2.body =
        "## VAXP Desktop Apps Sprint\n"
        "- [x] Weather live atmospheric engine\n"
        "- [x] System Logs real-time classifier\n"
        "- [x] Gallery hardware-accelerated lightbox\n"
        "- [x] Disk Usage sunburst analyzer\n"
        "- [x] Studio Sound Recorder with VU meters\n"
        "- [ ] Review final Notes export templates\n\n"
        "```\n"
        "meson setup build --buildtype=release && ninja -C build\n"
        "```\n\n"
        "#work #sprint #release\n";
    NotesVault::recomputeDerived(n2);
    NotesVault::saveNoteAtomic(n2);
}

} // namespace

std::string NotesVault::vaultDir() {
    const char* home = std::getenv("HOME");
    std::string dir = (home && home[0]) ? (std::string(home) + "/.local/share/vaxp-notes/vault")
                                        : "/tmp/vaxp-notes/vault";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

std::string NotesVault::trashDir() {
    const char* home = std::getenv("HOME");
    std::string dir = (home && home[0]) ? (std::string(home) + "/.local/share/vaxp-notes/trash")
                                        : "/tmp/vaxp-notes/trash";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

std::string NotesVault::formatTimestamp(uint64_t epoch) {
    if (epoch == 0) return "";
    std::time_t tt = static_cast<std::time_t>(epoch);
    std::tm tm_val{};
    localtime_r(&tt, &tm_val);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%b %d, %H:%M", &tm_val);
    return buf;
}

std::string NotesVault::previewSnippet(const std::string& body, size_t max_chars) {
    std::string out;
    out.reserve(max_chars + 4);
    bool last_space = true;
    for (char c : body) {
        if (c == '#' || c == '*' || c == '`' || c == '>') continue;
        if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
            if (!last_space) {
                out.push_back(' ');
                last_space = true;
            }
        } else {
            out.push_back(c);
            last_space = false;
        }
        if (out.size() >= max_chars) break;
    }
    return trimCopy(out);
}

void NotesVault::recomputeDerived(NoteRecord& note) {
    note.updated_str = formatTimestamp(note.updated_at);

    NoteMetrics m{};
    m.chars = note.body.size();
    bool in_word = false;
    bool in_code = false;
    std::set<std::string> found_tags;

    std::istringstream iss(note.body);
    std::string line;
    size_t line_count = 0;

    while (std::getline(iss, line)) {
        line_count++;
        std::string trimmed = trimCopy(line);
        if (trimmed.rfind("```", 0) == 0) {
            in_code = !in_code;
            continue;
        }
        if (!in_code) {
            if (trimmed.rfind("- [ ]", 0) == 0 || trimmed.rfind("* [ ]", 0) == 0) {
                m.tasks_total++;
            } else if (trimmed.rfind("- [x]", 0) == 0 || trimmed.rfind("- [X]", 0) == 0 ||
                       trimmed.rfind("* [x]", 0) == 0 || trimmed.rfind("* [X]", 0) == 0) {
                m.tasks_total++;
                m.tasks_done++;
            }

            // Extract inline #tags (must follow whitespace or start of line, not markdown headings)
            for (size_t i = 0; i < line.size(); ++i) {
                if (line[i] == '#' && (i == 0 || std::isspace(static_cast<unsigned char>(line[i - 1])))) {
                    size_t j = i + 1;
                    while (j < line.size() &&
                           (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '_' || line[j] == '-')) {
                        ++j;
                    }
                    if (j > i + 1) {
                        std::string tag = line.substr(i + 1, j - (i + 1));
                        std::transform(tag.begin(), tag.end(), tag.begin(), [](unsigned char c) {
                            return static_cast<char>(std::tolower(c));
                        });
                        found_tags.insert(std::move(tag));
                        i = j;
                    }
                }
            }
        }

        for (unsigned char c : line) {
            if (std::isspace(c)) {
                in_word = false;
            } else if (!in_word) {
                in_word = true;
                m.words++;
            }
        }
        in_word = false;
    }

    m.lines        = std::max<size_t>(1, line_count);
    m.read_minutes = std::max(1, static_cast<int>((m.words + 199) / 200));
    note.metrics   = m;
    note.tags.assign(found_tags.begin(), found_tags.end());
}

bool NotesVault::toggleChecklistLine(std::string& body, size_t target_line) {
    std::vector<std::string> lines;
    std::istringstream iss(body);
    std::string l;
    while (std::getline(iss, l)) lines.push_back(l);
    if (target_line >= lines.size()) return false;

    std::string& ln = lines[target_line];
    size_t pos = ln.find("- [ ]");
    if (pos != std::string::npos) {
        ln.replace(pos, 5, "- [x]");
    } else {
        pos = ln.find("- [x]");
        if (pos == std::string::npos) pos = ln.find("- [X]");
        if (pos != std::string::npos) {
            ln.replace(pos, 5, "- [ ]");
        } else {
            return false;
        }
    }

    std::string rebuilt;
    rebuilt.reserve(body.size() + 8);
    for (size_t i = 0; i < lines.size(); ++i) {
        rebuilt += lines[i];
        if (i + 1 < lines.size() || (!body.empty() && body.back() == '\n')) {
            rebuilt.push_back('\n');
        }
    }
    body = std::move(rebuilt);
    return true;
}

NoteRecord NotesVault::createBlankNote(const std::string& notebook) {
    NoteRecord n;
    n.id          = generateId();
    n.title       = "Untitled Note";
    n.notebook    = notebook.empty() ? "Personal" : notebook;
    n.color_index = 0;
    n.pinned      = false;
    n.in_trash    = false;
    n.created_at  = nowEpoch();
    n.updated_at  = n.created_at;
    recomputeDerived(n);
    return n;
}

bool NotesVault::saveNoteAtomic(const NoteRecord& note) {
    std::string dst = noteFilePath(note);
    std::string tmp = dst + ".tmp";

    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;

    ofs << "---\n"
        << "title: " << note.title << "\n"
        << "notebook: " << note.notebook << "\n"
        << "color: " << note.color_index << "\n"
        << "pinned: " << (note.pinned ? "true" : "false") << "\n"
        << "created: " << note.created_at << "\n"
        << "updated: " << note.updated_at << "\n"
        << "---\n"
        << note.body;
    ofs.flush();
    bool ok = ofs.good();
    ofs.close();
    if (!ok) return false;

    std::error_code ec;
    fs::rename(tmp, dst, ec);
    return !ec;
}

bool NotesVault::moveToTrash(NoteRecord& note) {
    if (note.in_trash) return true;
    std::string old_p = noteFilePath(note);
    note.in_trash     = true;
    note.pinned       = false;
    note.updated_at   = nowEpoch();
    recomputeDerived(note);
    bool saved = saveNoteAtomic(note);
    if (saved) {
        std::error_code ec;
        fs::remove(old_p, ec);
    }
    return saved;
}

bool NotesVault::restoreFromTrash(NoteRecord& note) {
    if (!note.in_trash) return true;
    std::string old_p = noteFilePath(note);
    note.in_trash     = false;
    note.updated_at   = nowEpoch();
    recomputeDerived(note);
    bool saved = saveNoteAtomic(note);
    if (saved) {
        std::error_code ec;
        fs::remove(old_p, ec);
    }
    return saved;
}

bool NotesVault::deletePermanently(const NoteRecord& note) {
    std::error_code ec;
    return fs::remove(noteFilePath(note), ec) && !ec;
}

std::vector<NoteRecord> NotesVault::loadAll() {
    std::vector<NoteRecord> out;
    std::error_code ec;

    auto scanDir = [&](const std::string& dir, bool is_trash) {
        if (!fs::is_directory(dir, ec)) return;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() != ".md") continue;
            NoteRecord rec;
            if (parseNoteFile(entry.path().string(), is_trash, rec)) {
                out.push_back(std::move(rec));
            }
        }
    };

    scanDir(vaultDir(), false);
    scanDir(trashDir(), true);

    if (out.empty()) {
        seedStarterNotes();
        scanDir(vaultDir(), false);
    }

    std::sort(out.begin(), out.end(), [](const NoteRecord& a, const NoteRecord& b) {
        if (a.pinned != b.pinned) return a.pinned > b.pinned;
        return a.updated_at > b.updated_at;
    });
    return out;
}

std::string NotesVault::exportToMarkdown(const NoteRecord& note) {
    const char* home = std::getenv("HOME");
    std::string dir = (home && home[0]) ? (std::string(home) + "/Documents") : "/tmp";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string path = dir + "/" + sanitizeFilename(note.title) + ".md";
    std::ofstream ofs(path, std::ios::trunc);
    if (!ofs.is_open()) return "";
    ofs << "# " << note.title << "\n\n" << note.body;
    ofs.close();
    return path;
}

std::string NotesVault::exportToHtml(const NoteRecord& note) {
    const char* home = std::getenv("HOME");
    std::string dir = (home && home[0]) ? (std::string(home) + "/Documents") : "/tmp";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string path = dir + "/" + sanitizeFilename(note.title) + ".html";
    std::ofstream ofs(path, std::ios::trunc);
    if (!ofs.is_open()) return "";

    ofs << "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        << "<title>" << htmlEscape(note.title) << "</title>"
        << "<style>body{font-family:system-ui,sans-serif;max-width:760px;margin:40px auto;padding:0 20px;"
        << "line-height:1.65;color:#1e293b;background:#f8fafc;}h1,h2,h3{color:#0f172a;}"
        << "blockquote{border-left:4px solid #3b82f6;margin:12px 0;padding:4px 16px;color:#475569;}"
        << "pre{background:#0f172a;color:#e2e8f0;padding:14px;border-radius:10px;overflow:auto;}</style>"
        << "</head><body><h1>" << htmlEscape(note.title) << "</h1>\n";

    std::istringstream iss(note.body);
    std::string line;
    bool in_code = false;
    while (std::getline(iss, line)) {
        std::string t = trimCopy(line);
        if (t.rfind("```", 0) == 0) {
            ofs << (in_code ? "</pre>\n" : "<pre>");
            in_code = !in_code;
            continue;
        }
        if (in_code) {
            ofs << htmlEscape(line) << "\n";
        } else if (t.rfind("### ", 0) == 0) {
            ofs << "<h3>" << htmlEscape(t.substr(4)) << "</h3>\n";
        } else if (t.rfind("## ", 0) == 0) {
            ofs << "<h2>" << htmlEscape(t.substr(3)) << "</h2>\n";
        } else if (t.rfind("# ", 0) == 0) {
            ofs << "<h1>" << htmlEscape(t.substr(2)) << "</h1>\n";
        } else if (t.rfind("> ", 0) == 0) {
            ofs << "<blockquote>" << htmlEscape(t.substr(2)) << "</blockquote>\n";
        } else if (t.rfind("- [x] ", 0) == 0 || t.rfind("- [X] ", 0) == 0) {
            ofs << "<p>&#9745; " << htmlEscape(t.substr(6)) << "</p>\n";
        } else if (t.rfind("- [ ] ", 0) == 0) {
            ofs << "<p>&#9744; " << htmlEscape(t.substr(6)) << "</p>\n";
        } else if (t == "---") {
            ofs << "<hr>\n";
        } else if (!t.empty()) {
            ofs << "<p>" << htmlEscape(line) << "</p>\n";
        }
    }
    if (in_code) ofs << "</pre>\n";
    ofs << "</body></html>\n";
    ofs.close();
    return path;
}

} // namespace vnotes

