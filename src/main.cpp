/// @file main.cpp
/// @brief VAXP Notes entry point.

#include "enki/app/app.hpp"
#include "enki/rendering/color.hpp"
#include "ui/notes_app.hpp"

#include <memory>

int main(int, char*[]) {
    enki::AppConfig config;
    config.title       = "Notes";
    config.app_id      = "org.vaxp.notes";
    config.width       = 1180;
    config.height      = 760;
    config.enable_csd  = true;
    config.enable_blur = true;
    config.clear_color = enki::Colors::Transparent;

    return enki::runApp(std::make_shared<vnotes::NotesApp>(), config);
}

