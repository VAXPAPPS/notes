#pragma once
/// @file notes_vault.hpp
/// @brief Atomic Markdown vault engine with YAML frontmatter, notebooks, #tag extraction,
///        interactive checklist toggling, soft Trash/Restore, and HTML/Markdown export.

#include <cstdint>
#include <string>
#include <vector>

namespace vnotes {

struct NoteMetrics {
    size_t words         = 0;
    size_t chars         = 0;
    size_t lines         = 1;
    size_t tasks_total   = 0;
    size_t tasks_done    = 0;
    int    read_minutes  = 1;
};

struct NoteRecord {
    std::string id;
    std::string title;
    std::string body;
    std::string notebook     = "Personal";
    int         color_index  = 0; // 0: Default, 1: Amber, 2: Emerald, 3: Sky, 4: Violet, 5: Rose
    bool        pinned       = false;
    bool        in_trash     = false;
    uint64_t    created_at   = 0;
    uint64_t    updated_at   = 0;
    std::string updated_str;
    std::vector<std::string> tags;
    NoteMetrics metrics{};
};

class NotesVault {
public:
    [[nodiscard]] static std::string vaultDir();
    [[nodiscard]] static std::string trashDir();

    [[nodiscard]] static std::vector<NoteRecord> loadAll();
    static bool saveNoteAtomic(const NoteRecord& note);
    static bool moveToTrash(NoteRecord& note);
    static bool restoreFromTrash(NoteRecord& note);
    static bool deletePermanently(const NoteRecord& note);

    [[nodiscard]] static NoteRecord createBlankNote(const std::string& notebook = "Personal");
    static void recomputeDerived(NoteRecord& note);

    /// Toggles checklist item on 0-based line index (`- [ ] ` <-> `- [x] `). Returns true if changed.
    static bool toggleChecklistLine(std::string& body, size_t line_idx);

    [[nodiscard]] static std::string exportToMarkdown(const NoteRecord& note);
    [[nodiscard]] static std::string exportToHtml(const NoteRecord& note);
    [[nodiscard]] static std::string formatTimestamp(uint64_t epoch);
    [[nodiscard]] static std::string previewSnippet(const std::string& body, size_t max_chars = 88);
};

} // namespace vnotes

