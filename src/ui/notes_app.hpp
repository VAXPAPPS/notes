#pragma once
/// @file notes_app.hpp
/// @brief VAXP Notes — Commercial-grade Markdown notes & notebooks application root widget.

#include "enki/tree/widget.hpp"
#include "enki/state/state.hpp"

#include <memory>
#include <string_view>

namespace vnotes {

class NotesApp : public enki::StatefulWidget {
public:
    NotesApp() : StatefulWidget(enki::Key::string("vnotes_root")) {}

    [[nodiscard]] std::unique_ptr<enki::State> createState() override;
    [[nodiscard]] std::string_view typeName() const override { return "NotesApp"; }
};

} // namespace vnotes

