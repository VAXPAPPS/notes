/// @file notes_app.cpp
/// @brief VAXP Notes — Commercial 3-Pane Markdown Workspace powered by ENKI native TextArea,
///        TextField, and compositor ContextMenu (full mouse/keyboard selection, clipboard,
///        Undo/Redo, interactive checklists, live split preview, notebooks, #tags, and springs).

#include "ui/notes_app.hpp"
#include "ui/notes_canvas.hpp"
#include "core/global_menu_exporter.hpp"
#include "core/notes_vault.hpp"

#include "enki/animation/ticker.hpp"
#include "enki/app/app.hpp"
#include "enki/app/theme.hpp"
#include "enki/platform/platform.hpp"
#include "enki/rendering/canvas.hpp"
#include "enki/rendering/color.hpp"
#include "enki/rendering/paint.hpp"
#include "enki/widgets/container.hpp"
#include "enki/widgets/context_menu.hpp"
#include "enki/widgets/flexbox.hpp"
#include "enki/widgets/gesture_detector.hpp"
#include "enki/widgets/scroll_view.hpp"
#include "enki/widgets/stack.hpp"
#include "enki/widgets/text.hpp"
#include "enki/widgets/text_area.hpp"
#include "enki/widgets/text_field.hpp"
#include "enki/widgets/tooltip.hpp"
#include "enki/widgets/window_frame.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace vnotes {

using namespace enki;

namespace {

std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string trimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

WidgetPtr makeEllipsisText(std::string str, TextStyle style, TextAlign align = TextAlign::Start) {
    auto t = std::make_shared<Text>(std::move(str), std::move(style));
    t->max_lines  = 1;
    t->overflow   = TextOverflow::Ellipsis;
    t->soft_wrap  = false;
    t->text_align = align;
    return t;
}

TooltipOptions transparentTooltipStyle(const ThemeData& theme) {
    TooltipOptions opts;
    opts.background_color = Colors::Transparent;
    opts.border_color     = Colors::Transparent;
    opts.border_width     = 0.0f;
    opts.elevation        = 0.0f;
    opts.shadow_color     = Colors::Transparent;
    opts.arrow_size       = 0.0f;
    opts.text_color       = theme.text;
    opts.font_size        = 11.5f;
    return opts;
}

ContextMenuOptions themedContextMenuOptions(const ThemeData& theme) {
    ContextMenuOptions o;
    const bool dark    = theme.is_dark;
    o.background_color = dark ? 0xF2151B26 : 0xF6FFFFFF;
    o.text_color       = theme.text;
    o.shortcut_color   = theme.disabled_text;
    o.hover_color      = theme_colors::withAlpha(theme.accent, dark ? 0.24f : 0.14f);
    o.disabled_color   = theme_colors::withAlpha(theme.disabled_text, 0.55f);
    o.danger_color     = 0xFFEF4444;
    o.border_color     = dark ? 0x26FFFFFF : 0x20000000;
    o.border_radius    = 11.0f;
    o.item_height      = 30.0f;
    o.font_size        = 12.5f;
    return o;
}

// ── 4-Axis GPU Spring Reveal RenderBox (Reusable for Both Sidebar & Notes List) ──

class RenderPanelSpring : public RenderBox {
public:
    float progress_   = 1.0f;
    float full_width_ = 206.0f;

    RenderPanelSpring(float p, float fw) : progress_(p), full_width_(fw) {
        applyWidth();
    }

    void update(float p, float fw) {
        if (std::abs(progress_ - p) > 1e-4f || std::abs(full_width_ - fw) > 0.1f) {
            progress_   = p;
            full_width_ = fw;
            applyWidth();
            markNeedsLayout();
            markNeedsPaint();
        }
    }

    bool hitTest(HitTestResult& result, Point localPoint) override {
        if (progress_ < 0.05f) return false;
        return RenderBox::hitTest(result, localPoint);
    }

    bool hitTestChildren(HitTestResult& result, Point localPoint) override {
        if (progress_ < 0.05f) return false;
        return RenderBox::hitTestChildren(result, localPoint);
    }

    void paint(PaintContext& ctx) override {
        if (progress_ <= 0.002f || size_.width <= 0.5f || size_.height <= 0.5f) return;

        const float p     = std::clamp(progress_, 0.0f, 1.08f);
        const float alpha = std::clamp(p * 1.15f, 0.0f, 1.0f);
        const float dx    = (p - 1.0f) * 28.0f;
        const float sc    = 0.94f + 0.06f * p;

        const Rect clip_rect{ctx.offset.x, ctx.offset.y, size_.width + 4.0f, size_.height};
        const float px = ctx.offset.x + full_width_ * 0.5f;
        const float py = ctx.offset.y + size_.height * 0.5f;

        auto& c = ctx.canvas;
        c.save();
        c.clipRect(clip_rect, true);
        if (alpha < 0.995f) c.saveLayerAlpha(alpha, &clip_rect);
        if (std::abs(dx) > 0.05f || std::abs(sc - 1.0f) > 0.001f) {
            c.translate(px + dx, py);
            c.scale(sc, sc);
            c.translate(-px, -py);
        }
        for (auto* child : children_) {
            if (child) {
                auto child_ctx = ctx.withOffset(child->offset());
                child->paint(child_ctx);
            }
        }
        if (alpha < 0.995f) c.restore();
        c.restore();
    }

private:
    void applyWidth() {
        FlexboxStyle st;
        st.width  = StyleValue::point(std::max(0.0f, full_width_ * std::clamp(progress_, 0.0f, 1.0f)));
        st.height = StyleValue::percent(100.0f);
        applyFlexboxStyle(anuNode(), st);
    }
};

class PanelSpringWidget : public SingleChildRenderObjectWidget {
public:
    float progress;
    float full_width;

    PanelSpringWidget(Key k, float p, float fw, WidgetPtr child)
        : SingleChildRenderObjectWidget(std::move(k), std::move(child)),
          progress(p), full_width(fw) {}

    [[nodiscard]] std::string_view typeName() const override { return "PanelSpringWidget"; }
    [[nodiscard]] std::unique_ptr<RenderObject> createRenderObject(BuildContext&) override {
        return std::make_unique<RenderPanelSpring>(progress, full_width);
    }
    void updateRenderObject(BuildContext&, RenderObject& ro) override {
        static_cast<RenderPanelSpring&>(ro).update(progress, full_width);
    }
};

enum class FilterScope : uint8_t {
    AllNotes = 0,
    Pinned,
    Checklists,
    Trash,
    Notebook,
    Tag,
};

// ── Main Commercial Notes Application State ──

class NotesAppState : public State {
public:
    void initState() override {
        State::initState();
        last_tick_ = std::chrono::steady_clock::now();

        body_ctrl_   = std::make_shared<TextAreaController>("");
        title_ctrl_  = std::make_shared<TextFieldController>("");
        search_ctrl_ = std::make_shared<TextFieldController>("");
        new_nb_ctrl_ = std::make_shared<TextFieldController>("");

        notes_ = NotesVault::loadAll();
        rebuildNotebooksAndTags();
        if (!notes_.empty()) {
            selectNoteById(notes_.front().id);
        }

        menu_exporter_.start(currentMenuState());

        // App-level Ctrl shortcuts ONLY (never steals typing, selection, Ctrl+A/C/X/V/Z/Y from TextArea/TextField!)
        if (auto* plat = Platform::instance()) {
            key_slot_ = plat->onKeyDown().connect([this](int key, int mods) {
                if (!mounted()) return;
                const bool ctrl  = (mods & 2) != 0 || (mods & 4) != 0;
                const bool shift = (mods & 1) != 0;
                if (!ctrl) return;

                char ch = static_cast<char>(std::tolower(static_cast<unsigned char>(key & 0xFF)));
                if (ch == 'n') { createNewNote(); return; }
                if (ch == 'f') { toggleSearch(); return; }
                if (ch == 'b') { toggleSidebar(); return; }
                if (ch == '\\') { toggleFocusMode(); return; }
                if (ch == 's') { flushActiveNoteSave(); showToast("Note saved"); return; }
                if (ch == 'e') {
                    if (shift) exportCurrentHtml();
                    else       exportCurrentMarkdown();
                    return;
                }
                if (ch == 'q') {
                    flushActiveNoteSave();
                    if (App::instance()) App::instance()->quit();
                    return;
                }
            });
        }

        // 60fps Master Animation & Debounced Auto-Save Heartbeat (Zero Idle Rebuilds!)
        frame_cb_ = SchedulerBinding::instance().addFrameCallback([this]() {
            if (!mounted()) return;

            auto now = std::chrono::steady_clock::now();
            float dt = std::chrono::duration<float>(now - last_tick_).count();
            last_tick_ = now;
            dt = std::clamp(dt, 0.001f, 0.05f);

            bool needs_rebuild = false;

            // 1. Sidebar 4-axis spring
            const float sb_target = (show_sidebar_ && !focus_mode_) ? 1.0f : 0.0f;
            if (std::abs(sb_target - sidebar_pos_) > 0.0008f || std::abs(sidebar_vel_) > 0.002f) {
                const float f = (sb_target - sidebar_pos_) * 340.0f - sidebar_vel_ * 26.5f;
                sidebar_vel_ += f * dt;
                sidebar_pos_ += sidebar_vel_ * dt;
                if (std::abs(sb_target - sidebar_pos_) < 0.0008f && std::abs(sidebar_vel_) < 0.002f) {
                    sidebar_pos_ = sb_target;
                    sidebar_vel_ = 0.0f;
                }
                needs_rebuild = true;
            }

            // 2. Note-list 4-axis spring (collapses cleanly in Focus Mode!)
            const float nl_target = focus_mode_ ? 0.0f : 1.0f;
            if (std::abs(nl_target - list_pos_) > 0.0008f || std::abs(list_vel_) > 0.002f) {
                const float f = (nl_target - list_pos_) * 340.0f - list_vel_ * 26.5f;
                list_vel_ += f * dt;
                list_pos_ += list_vel_ * dt;
                if (std::abs(nl_target - list_pos_) < 0.0008f && std::abs(list_vel_) < 0.002f) {
                    list_pos_ = nl_target;
                    list_vel_ = 0.0f;
                }
                needs_rebuild = true;
            }

            // 3. Debounced atomic auto-save (450ms after last edit)
            if (dirty_autosave_) {
                autosave_accum_ += dt;
                if (autosave_accum_ >= 0.45f) {
                    autosave_accum_ = 0.0f;
                    flushActiveNoteSave();
                    needs_rebuild = true;
                }
            }

            // 4. Toast timer
            if (toast_timer_ > 0.0f) {
                toast_timer_ = std::max(0.0f, toast_timer_ - dt);
                if (toast_timer_ <= 0.0f) {
                    toast_msg_.clear();
                    needs_rebuild = true;
                }
            }

            // 5. Window resize tracking
            if (App::instance()) {
                Size wsz = App::instance()->window().getSize();
                if (wsz.width > 200.0f && std::abs(wsz.width - last_win_w_) > 1.0f) {
                    last_win_w_   = wsz.width;
                    needs_rebuild = true;
                }
            }

            processMenuActions();

            if (needs_rebuild) {
                setState([] {});
            }
        });
    }

    void dispose() override {
        flushActiveNoteSave();
        if (frame_cb_ != 0) {
            SchedulerBinding::instance().removeFrameCallback(frame_cb_);
            frame_cb_ = 0;
        }
        if (auto* plat = Platform::instance()) {
            if (key_slot_ != 0) plat->onKeyDown().disconnect(key_slot_);
        }
        menu_exporter_.stop();
        State::dispose();
    }

    WidgetPtr build(BuildContext&) override {
        return themeBuilder([this](BuildContext&, const ThemeData& theme) -> WidgetPtr {
            const bool dark = theme.is_dark;
            const NoteRecord* cur = activeNote();
            const Color active_accent = cur ? gfx::noteAccentColor(cur->color_index, theme) : theme.accent;

            // ── Transparent Sovereign CSD Header (Mathematically Centered) ──
            WidgetPtr leading = container({
                .max_width = 160_px,
                .child = row({
                    .align_items = Align::Center,
                    .gap = 10.0f,
                    .children = {
                        // Sidebar toggle — intentionally NO tooltip
                        gestureDetector({
                            .child = container({
                                .color = (show_sidebar_ && !focus_mode_)
                                             ? theme_colors::withAlpha(theme.accent, dark ? 0.22f : 0.14f)
                                             : (dark ? 0x16FFFFFF : 0x0E000000),
                                .border_radius = BorderRadius::circular(8.0f),
                                .align = Alignment::Center,
                                .width = 30_px,
                                .height = 28_px,
                                .child = gfx::sidebarGlyph((show_sidebar_ && !focus_mode_) ? theme.accent : theme.text, 15.0f),
                            }),
                            .on_tap = [this]() { toggleSidebar(); },
                        }),
                        text("Notes", {
                            .color = theme.text,
                            .font_size = 14.0f,
                            .font_weight = FontWeight::Bold,
                        }),
                    },
                }),
            });

            // 3-Mode Segmented Pill (Edit | Split | Preview)
            auto modeBtn = [&](const char* lbl, int mode) -> WidgetPtr {
                const bool on = (view_mode_ == mode);
                return gestureDetector({
                    .child = container({
                        .color = on ? theme_colors::withAlpha(theme.accent, dark ? 0.30f : 0.18f) : Colors::Transparent,
                        .border_radius = BorderRadius::circular(11.0f),
                        .align = Alignment::Center,
                        .height = 24_px,
                        .padding = StyleInsets::symmetric(0.0f, 10.0f),
                        .child = text(lbl, {
                            .color = on ? theme.accent : theme.disabled_text,
                            .font_size = 11.5f,
                            .font_weight = on ? FontWeight::Bold : FontWeight::Medium,
                        }),
                    }),
                    .on_tap = [this, mode]() {
                        setState([this, mode]() { view_mode_ = mode; });
                        menu_exporter_.sync_state(currentMenuState());
                    },
                });
            };

            WidgetPtr mode_segmented = container({
                .color = dark ? 0x18FFFFFF : 0x0E000000,
                .border_radius = BorderRadius::circular(14.0f),
                .border = Border(dark ? 0x1FFFFFFF : 0x16000000, 1.0f),
                .align = Alignment::Center,
                .height = 28_px,
                .padding = StyleInsets::symmetric(0.0f, 2.0f),
                .child = row({
                    .align_items = Align::Center,
                    .gap = 2.0f,
                    .children = {modeBtn("Edit", 0), modeBtn("Split", 1), modeBtn("Preview", 2)},
                }),
            });

            auto circleBtn = [&](WidgetPtr icon, const char* tip, std::function<void()> cb, bool hi = false) -> WidgetPtr {
                return gestureDetector({
                    .child = tooltip(
                        container({
                            .color = hi ? theme_colors::withAlpha(theme.accent, dark ? 0.24f : 0.14f)
                                        : (dark ? 0x1AFFFFFF : 0x10000000),
                            .border_radius = BorderRadius::circular(14.0f),
                            .border = Border(hi ? theme_colors::withAlpha(theme.accent, 0.45f)
                                                : (dark ? 0x1FFFFFFF : 0x16000000), 1.0f),
                            .align = Alignment::Center,
                            .width = 28_px,
                            .height = 28_px,
                            .child = std::move(icon),
                        }),
                        tip,
                        transparentTooltipStyle(theme)),
                    .on_tap = std::move(cb),
                });
            };

            WidgetPtr new_note_btn = gestureDetector({
                .child = tooltip(
                    container({
                        .color = theme.accent,
                        .border_radius = BorderRadius::circular(14.0f),
                        .align = Alignment::Center,
                        .height = 28_px,
                        .padding = StyleInsets::symmetric(0.0f, 11.0f),
                        .child = row({
                            .align_items = Align::Center,
                            .gap = 5.0f,
                            .children = {
                                gfx::plusGlyph(0xFFFFFFFF, 11.5f),
                                text("New Note", {.color = 0xFFFFFFFF, .font_size = 11.5f, .font_weight = FontWeight::Bold}),
                            },
                        }),
                    }),
                    "Create New Note (Ctrl+N)",
                    transparentTooltipStyle(theme)),
                .on_tap = [this]() { createNewNote(); },
            });

            WidgetPtr controls_cluster = row({
                .align_items = Align::Center,
                .gap = 8.0f,
                .children = {
                    mode_segmented,
                    circleBtn(gfx::searchGlyph(search_open_ ? theme.accent : theme.text, 13.5f),
                              "Search Notes (Ctrl+F)", [this]() { toggleSearch(); }, search_open_),
                    circleBtn(gfx::focusGlyph(focus_mode_ ? theme.accent : theme.text, 13.5f),
                              "Zen Focus Mode (Ctrl+\\)", [this]() { toggleFocusMode(); }, focus_mode_),
                    circleBtn(gfx::exportGlyph(theme.text, 13.5f),
                              "Export Markdown (Ctrl+E)", [this]() { exportCurrentMarkdown(); }),
                    new_note_btn,
                },
            });

            float cur_w = last_win_w_;
            if (App::instance()) {
                Size wsz = App::instance()->window().getSize();
                if (wsz.width > 300.0f) cur_w = wsz.width;
            }
            const float avail_w = std::max(320.0f, cur_w - 320.0f);

            auto make_drag_zone = []() -> WidgetPtr {
                GestureDetectorProps gp;
                gp.hit_test_behavior = HitTestBehavior::Opaque;
                gp.child = container(ContainerProps{.height = StyleValue::percent(100.0f)});
                gp.on_tap_down = [](const TapDownDetails& d) {
                    if (App::instance()) {
                        App::instance()->window().beginMove(d.global_position.x, d.global_position.y, 1);
                    }
                };
                gp.on_double_tap = []() {
                    if (App::instance()) {
                        auto& w = App::instance()->window();
                        w.setMaximized(!w.isMaximized());
                    }
                };
                return expanded({.child = std::make_shared<GestureDetector>(gp)});
            };

            WidgetPtr centered_bar = row({
                .align_items = Align::Center,
                .width = StyleValue::point(avail_w),
                .height = StyleValue::percent(100.0f),
                .children = {make_drag_zone(), controls_cluster, make_drag_zone()},
            });

            // ── 3-Pane Floating Island Workspace ──
            WidgetPtr nav_sidebar = std::make_shared<PanelSpringWidget>(
                Key::string("vnotes_nav_spring"), sidebar_pos_, 206.0f, buildNotebooksSidebar(theme));

            WidgetPtr note_list = std::make_shared<PanelSpringWidget>(
                Key::string("vnotes_list_spring"), list_pos_, 246.0f, buildNotesListPane(theme));

            WidgetPtr editor_pane = expanded({
                .child = buildEditorWorkspace(cur, active_accent, theme),
            });

            WidgetPtr foreground = row({
                .width = StyleValue::percent(100.0f),
                .height = StyleValue::percent(100.0f),
                .children = {nav_sidebar, note_list, editor_pane},
            });

            WidgetPtr body = Stack{
                .fit = StackFit::Expand,
                .width = StyleValue::percent(100.0f),
                .height = StyleValue::percent(100.0f),
                .children = {
                    gfx::liveNotesBackdrop(active_accent, theme),
                    positioned({
                        .child = foreground,
                        .top = 0_px,
                        .right = 0_px,
                        .bottom = 0_px,
                        .left = 0_px,
                    }),
                },
            };

            return windowFrame({
                .window = App::instance() ? &App::instance()->window() : nullptr,
                .content = body,
                .titlebar_leading = leading,
                .titlebar_title_widget = centered_bar,
                .title = "Notes",
                .border_color = dark ? 0x26FFFFFFu : 0x20000000u,
                .background_color = theme.background,
                .titlebar_background_color = Colors::Transparent,
                .titlebar_inactive_background_color = Colors::Transparent,
                .titlebar_height = 46.0f,
                .titlebar_style = TitleBarStyle::Sovereign,
            });
        });
    }

private:
    // ── Pane 1: Floating Island Notebooks & #Tags Sidebar ──

    WidgetPtr buildNotebooksSidebar(const ThemeData& theme) {
        const bool dark = theme.is_dark;
        const Color island_bg = dark ? 0x56101520 : 0xBCFFFFFF;
        const Color island_bd = dark ? 0x1EFFFFFF : 0x1A000000;

        size_t cnt_all = 0, cnt_pin = 0, cnt_chk = 0, cnt_trash = 0;
        for (const auto& n : notes_) {
            if (n.in_trash) { cnt_trash++; continue; }
            cnt_all++;
            if (n.pinned) cnt_pin++;
            if (n.metrics.tasks_total > 0) cnt_chk++;
        }

        auto navItem = [&](const std::string& label, size_t count, bool active, Color ac, std::function<void()> cb) -> WidgetPtr {
            return gestureDetector({
                .child = container({
                    .color = active ? theme_colors::withAlpha(ac, dark ? 0.22f : 0.14f) : Colors::Transparent,
                    .border_radius = BorderRadius::circular(9.0f),
                    .border = Border(active ? theme_colors::withAlpha(ac, 0.40f) : Colors::Transparent, 1.0f),
                    .width = StyleValue::percent(100.0f),
                    .padding = StyleInsets::only(6.0f, 8.0f, 6.0f, 6.0f),
                    .child = row({
                        .align_items = Align::Center,
                        .gap = 7.0f,
                        .children = {
                            container({
                                .color = active ? ac : Colors::Transparent,
                                .border_radius = BorderRadius::circular(2.0f),
                                .width = 3_px,
                                .height = 16_px,
                            }),
                            expanded({
                                .child = makeEllipsisText(label, {
                                    .color = theme.text,
                                    .font_size = 12.0f,
                                    .font_weight = active ? FontWeight::Bold : FontWeight::Medium,
                                }),
                            }),
                            text(std::to_string(count), {
                                .color = active ? ac : theme.disabled_text,
                                .font_size = 10.5f,
                                .font_weight = FontWeight::Bold,
                            }),
                        },
                    }),
                }),
                .on_tap = std::move(cb),
            });
        };

        std::vector<WidgetPtr> items;
        items.push_back(text("LIBRARY", {.color = theme.disabled_text, .font_size = 10.0f, .font_weight = FontWeight::Bold}));
        items.push_back(navItem("All Notes", cnt_all, scope_ == FilterScope::AllNotes, theme.accent, [this]() { setScope(FilterScope::AllNotes); }));
        items.push_back(navItem("Pinned", cnt_pin, scope_ == FilterScope::Pinned, 0xFFF59E0B, [this]() { setScope(FilterScope::Pinned); }));
        items.push_back(navItem("Checklists", cnt_chk, scope_ == FilterScope::Checklists, 0xFF10B981, [this]() { setScope(FilterScope::Checklists); }));
        items.push_back(navItem("Trash", cnt_trash, scope_ == FilterScope::Trash, 0xFFEF4444, [this]() { setScope(FilterScope::Trash); }));

        // Notebooks section + native TextField "+ New" notebook creator
        items.push_back(container({
            .padding = StyleInsets::only(8.0f, 0.0f, 0.0f, 0.0f),
            .child = row({
                .justify_content = Justify::SpaceBetween,
                .align_items = Align::Center,
                .width = StyleValue::percent(100.0f),
                .children = {
                    text("NOTEBOOKS", {.color = theme.disabled_text, .font_size = 10.0f, .font_weight = FontWeight::Bold}),
                    gestureDetector({
                        .child = text("+ New", {.color = theme.accent, .font_size = 10.5f, .font_weight = FontWeight::Bold}),
                        .on_tap = [this]() {
                            setState([this]() {
                                adding_notebook_ = !adding_notebook_;
                                new_nb_ctrl_->text.clear();
                                new_nb_ctrl_->clearSelection();
                            });
                        },
                    }),
                },
            }),
        }));

        if (adding_notebook_) {
            items.push_back(container({
                .color = dark ? 0x24000000 : 0x0E000000,
                .border_radius = BorderRadius::circular(8.0f),
                .border = Border(theme.accent, 1.0f),
                .width = StyleValue::percent(100.0f),
                .padding = StyleInsets::symmetric(5.0f, 8.0f),
                .child = TextField{
                    .key = Key::string("vnotes_new_nb_field"),
                    .controller = new_nb_ctrl_,
                    .style = {.color = theme.text, .font_size = 11.5f},
                    .hint = "Notebook name + Enter",
                    .auto_focus = true,
                    .cursor_color = theme.accent,
                    .selection_color = theme_colors::withAlpha(theme.accent, 0.35f),
                    .on_submitted = [this](std::string val) {
                        std::string nb = trimCopy(val);
                        setState([this, nb]() {
                            if (!nb.empty()) {
                                custom_notebooks_.push_back(nb);
                                rebuildNotebooksAndTags();
                            }
                            adding_notebook_ = false;
                            new_nb_ctrl_->text.clear();
                        });
                    },
                },
            }));
        }

        for (const auto& nb : notebooks_) {
            size_t c = 0;
            for (const auto& n : notes_) if (!n.in_trash && n.notebook == nb) c++;
            bool act = (scope_ == FilterScope::Notebook && filter_value_ == nb);
            items.push_back(navItem(nb, c, act, theme.accent, [this, nb]() { setScope(FilterScope::Notebook, nb); }));
        }

        if (!all_tags_.empty()) {
            items.push_back(container({
                .padding = StyleInsets::only(8.0f, 0.0f, 0.0f, 0.0f),
                .child = text("TAGS", {.color = theme.disabled_text, .font_size = 10.0f, .font_weight = FontWeight::Bold}),
            }));

            std::vector<WidgetPtr> tag_pills;
            for (const auto& tg : all_tags_) {
                bool act = (scope_ == FilterScope::Tag && filter_value_ == tg);
                tag_pills.push_back(gestureDetector({
                    .child = container({
                        .color = act ? theme_colors::withAlpha(theme.accent, dark ? 0.28f : 0.16f)
                                     : (dark ? 0x14FFFFFF : 0x0A000000),
                        .border_radius = BorderRadius::circular(8.0f),
                        .border = Border(act ? theme_colors::withAlpha(theme.accent, 0.45f) : Colors::Transparent, 1.0f),
                        .padding = StyleInsets::symmetric(3.0f, 7.0f),
                        .child = text("#" + tg, {
                            .color = act ? theme.accent : theme.disabled_text,
                            .font_size = 10.5f,
                            .font_weight = act ? FontWeight::Bold : FontWeight::Medium,
                        }),
                    }),
                    .on_tap = [this, tg]() { setScope(FilterScope::Tag, tg); },
                }));
            }
            items.push_back(wrap({
                .gap = 5.0f,
                .width = StyleValue::percent(100.0f),
                .children = std::move(tag_pills),
            }));
        }

        return container({
            .width = StyleValue::point(206.0f),
            .height = StyleValue::percent(100.0f),
            .padding = StyleInsets::only(4.0f, 4.0f, 12.0f, 10.0f),
            .child = container({
                .color = island_bg,
                .border_radius = BorderRadius::circular(16.0f),
                .border = Border(island_bd, 1.0f),
                .clip_content = true,
                .width = StyleValue::percent(100.0f),
                .height = StyleValue::percent(100.0f),
                .padding = StyleInsets::only(12.0f, 10.0f, 10.0f, 10.0f),
                .child = scrollView({
                    .child = column({
                        .gap = 4.0f,
                        .width = StyleValue::percent(100.0f),
                        .children = std::move(items),
                    }),
                }),
            }),
        });
    }

    // ── Pane 2: Floating Notes List with Right-Click ContextMenu on Every Card ──

    WidgetPtr buildNotesListPane(const ThemeData& theme) {
        const bool dark = theme.is_dark;
        const Color island_bg = dark ? 0x4E101520 : 0xB4FFFFFF;
        const Color island_bd = dark ? 0x1EFFFFFF : 0x18000000;

        auto visible = filteredNotes();
        std::vector<WidgetPtr> kids;

        if (search_open_) {
            kids.push_back(container({
                .color = dark ? 0x26000000 : 0x0E000000,
                .border_radius = BorderRadius::circular(9.0f),
                .border = Border(theme_colors::withAlpha(theme.accent, 0.50f), 1.0f),
                .width = StyleValue::percent(100.0f),
                .padding = StyleInsets::symmetric(5.0f, 9.0f),
                .child = TextField{
                    .key = Key::string("vnotes_search_field"),
                    .controller = search_ctrl_,
                    .style = {.color = theme.text, .font_size = 11.5f},
                    .hint = "Search notes, #tags...",
                    .auto_focus = true,
                    .cursor_color = theme.accent,
                    .selection_color = theme_colors::withAlpha(theme.accent, 0.35f),
                    .on_changed = [this](std::string val) {
                        setState([this, val = std::move(val)]() { search_query_ = val; });
                    },
                },
            }));
        }

        const auto cm_opts = themedContextMenuOptions(theme);
        std::vector<WidgetPtr> cards;
        for (size_t idx : visible) {
            const auto& n = notes_[idx];
            const bool active = (n.id == selected_note_id_);
            const Color ac = gfx::noteAccentColor(n.color_index, theme);
            std::string snip = NotesVault::previewSnippet(n.body, 66);
            if (snip.empty()) snip = "Empty note";

            std::string meta = n.updated_str;
            if (n.metrics.tasks_total > 0) {
                meta += " • " + std::to_string(n.metrics.tasks_done) + "/" + std::to_string(n.metrics.tasks_total);
            }

            std::vector<ContextMenuItemPtr> card_menu;
            if (n.in_trash) {
                card_menu.push_back(contextMenuItem("Restore Note", [this, id = n.id]() {
                    selectNoteById(id);
                    restoreActiveNote();
                }));
                card_menu.push_back(contextMenuDivider());
                card_menu.push_back(contextMenuItem("Delete Forever", [this, id = n.id]() {
                    selectNoteById(id);
                    deleteActiveNoteForever();
                }, "", nullptr, false, true));
            } else {
                card_menu.push_back(contextMenuItem(n.pinned ? "Unpin Note" : "Pin Note", [this, id = n.id]() {
                    selectNoteById(id);
                    toggleActiveNotePin();
                }));
                card_menu.push_back(contextMenuItem("Duplicate Note", [this, id = n.id]() {
                    duplicateNoteById(id);
                }));
                card_menu.push_back(contextMenuDivider());
                card_menu.push_back(contextMenuItem("Export Markdown", [this, id = n.id]() {
                    selectNoteById(id);
                    exportCurrentMarkdown();
                }, "Ctrl+E"));
                card_menu.push_back(contextMenuItem("Export HTML", [this, id = n.id]() {
                    selectNoteById(id);
                    exportCurrentHtml();
                }, "Ctrl+Shift+E"));
                card_menu.push_back(contextMenuDivider());
                card_menu.push_back(contextMenuItem("Move to Trash", [this, id = n.id]() {
                    selectNoteById(id);
                    trashActiveNote();
                }, "", nullptr, false, true));
            }

            WidgetPtr card_body = gestureDetector({
                .child = container({
                    .color = active ? theme_colors::withAlpha(ac, dark ? 0.20f : 0.13f) : Colors::Transparent,
                    .border_radius = BorderRadius::circular(11.0f),
                    .border = Border(active ? theme_colors::withAlpha(ac, 0.42f) : (dark ? 0x10FFFFFF : 0x0C000000), 1.0f),
                    .width = StyleValue::percent(100.0f),
                    .padding = StyleInsets::symmetric(9.0f, 10.0f),
                    .child = column({
                        .gap = 3.0f,
                        .width = StyleValue::percent(100.0f),
                        .children = {
                            row({
                                .align_items = Align::Center,
                                .gap = 6.0f,
                                .width = StyleValue::percent(100.0f),
                                .children = {
                                    container({
                                        .color = ac,
                                        .border_radius = BorderRadius::circular(4.0f),
                                        .width = 7_px,
                                        .height = 7_px,
                                    }),
                                    expanded({
                                        .child = makeEllipsisText(n.title, {
                                            .color = theme.text,
                                            .font_size = 12.5f,
                                            .font_weight = FontWeight::Bold,
                                        }),
                                    }),
                                    n.pinned ? gfx::pinGlyph(true, 0xFFF59E0B, 11.0f) : container({}),
                                },
                            }),
                            makeEllipsisText(snip, {
                                .color = theme.disabled_text,
                                .font_size = 11.0f,
                            }),
                            row({
                                .justify_content = Justify::SpaceBetween,
                                .width = StyleValue::percent(100.0f),
                                .children = {
                                    text(meta, {.color = theme.disabled_text, .font_size = 10.0f}),
                                    text(n.notebook, {.color = ac, .font_size = 10.0f, .font_weight = FontWeight::Medium}),
                                },
                            }),
                        },
                    }),
                }),
                .on_tap = [this, id = n.id]() { selectNoteById(id); },
            });

            cards.push_back(ContextMenu{
                .key = Key::string("note_cm_" + n.id),
                .child = std::move(card_body),
                .items = std::move(card_menu),
                .options = cm_opts,
            });
        }

        if (cards.empty()) {
            cards.push_back(container({
                .align = Alignment::Center,
                .width = StyleValue::percent(100.0f),
                .padding = StyleInsets::symmetric(34.0f, 10.0f),
                .child = text(scope_ == FilterScope::Trash ? "Trash is empty" : "No notes here", {
                    .color = theme.disabled_text,
                    .font_size = 12.0f,
                }),
            }));
        }

        kids.push_back(expanded({
            .child = scrollView({
                .child = column({
                    .gap = 5.0f,
                    .width = StyleValue::percent(100.0f),
                    .children = std::move(cards),
                }),
            }),
        }));

        return container({
            .width = StyleValue::point(246.0f),
            .height = StyleValue::percent(100.0f),
            .padding = StyleInsets::only(4.0f, 4.0f, 12.0f, 4.0f),
            .child = container({
                .color = island_bg,
                .border_radius = BorderRadius::circular(16.0f),
                .border = Border(island_bd, 1.0f),
                .clip_content = true,
                .width = StyleValue::percent(100.0f),
                .height = StyleValue::percent(100.0f),
                .padding = StyleInsets::only(10.0f, 8.0f, 8.0f, 8.0f),
                .child = column({
                    .gap = 8.0f,
                    .width = StyleValue::percent(100.0f),
                    .height = StyleValue::percent(100.0f),
                    .children = std::move(kids),
                }),
            }),
        });
    }

    // ── Pane 3: Commercial Rich Editor (Native TextArea + ContextMenu) + Live Split Preview ──

    WidgetPtr buildEditorWorkspace(const NoteRecord* note, Color accent, const ThemeData& theme) {
        const bool dark = theme.is_dark;
        const Color card_bg = dark ? 0x56101520 : 0xC2FFFFFF;
        const Color card_bd = dark ? 0x1EFFFFFF : 0x18000000;

        std::vector<WidgetPtr> parts;

        if (!toast_msg_.empty()) {
            parts.push_back(container({
                .color = theme_colors::withAlpha(theme.accent, dark ? 0.24f : 0.14f),
                .border_radius = BorderRadius::circular(11.0f),
                .border = Border(theme_colors::withAlpha(theme.accent, 0.45f), 1.0f),
                .width = StyleValue::percent(100.0f),
                .padding = StyleInsets::symmetric(7.0f, 12.0f),
                .child = makeEllipsisText(toast_msg_, {.color = theme.text, .font_size = 11.5f, .font_weight = FontWeight::Medium}),
            }));
        }

        if (!note) {
            parts.push_back(expanded({
                .child = container({
                    .color = card_bg,
                    .border_radius = BorderRadius::circular(16.0f),
                    .border = Border(card_bd, 1.0f),
                    .align = Alignment::Center,
                    .width = StyleValue::percent(100.0f),
                    .child = column({
                        .align_items = Align::Center,
                        .gap = 8.0f,
                        .children = {
                            text("Select a note or press Ctrl+N", {.color = theme.text, .font_size = 16.0f, .font_weight = FontWeight::Bold}),
                            text("Your Markdown notes auto-save atomically to ~/.local/share/vaxp-notes", {.color = theme.disabled_text, .font_size = 12.0f}),
                        },
                    }),
                }),
            }));
            return container({
                .width = StyleValue::percent(100.0f),
                .height = StyleValue::percent(100.0f),
                .padding = StyleInsets::only(4.0f, 12.0f, 12.0f, 6.0f),
                .child = column({.gap = 8.0f, .width = StyleValue::percent(100.0f), .height = StyleValue::percent(100.0f), .children = std::move(parts)}),
            });
        }

        // 1. Note Header (Native TextField Title + Color Dots + Notebook Pill + Pin + Trash/Restore)
        std::vector<WidgetPtr> color_dots;
        for (int ci = 0; ci < 6; ++ci) {
            Color dc = gfx::noteAccentColor(ci, theme);
            bool sel_c = (note->color_index == ci);
            color_dots.push_back(gestureDetector({
                .child = container({
                    .color = dc,
                    .border_radius = BorderRadius::circular(7.0f),
                    .border = Border(sel_c ? 0xFFFFFFFF : Colors::Transparent, sel_c ? 1.8f : 0.0f),
                    .width = 13_px,
                    .height = 13_px,
                }),
                .on_tap = [this, ci]() { setActiveNoteColor(ci); },
            }));
        }

        std::vector<WidgetPtr> hdr_actions = {
            gestureDetector({
                .child = tooltip(
                    container({
                        .color = theme_colors::withAlpha(accent, dark ? 0.20f : 0.13f),
                        .border_radius = BorderRadius::circular(8.0f),
                        .padding = StyleInsets::symmetric(4.0f, 9.0f),
                        .child = text(note->notebook, {.color = accent, .font_size = 11.0f, .font_weight = FontWeight::Bold}),
                    }),
                    "Cycle Notebook",
                    transparentTooltipStyle(theme)),
                .on_tap = [this]() { cycleActiveNoteNotebook(); },
            }),
            row({.align_items = Align::Center, .gap = 5.0f, .children = std::move(color_dots)}),
        };

        if (note->in_trash) {
            hdr_actions.push_back(gestureDetector({
                .child = container({
                    .color = theme_colors::withAlpha(0xFF10B981, dark ? 0.24f : 0.14f),
                    .border_radius = BorderRadius::circular(8.0f),
                    .padding = StyleInsets::symmetric(4.0f, 10.0f),
                    .child = text("Restore", {.color = 0xFF10B981, .font_size = 11.5f, .font_weight = FontWeight::Bold}),
                }),
                .on_tap = [this]() { restoreActiveNote(); },
            }));
            hdr_actions.push_back(gestureDetector({
                .child = container({
                    .color = 0xFFEF4444,
                    .border_radius = BorderRadius::circular(8.0f),
                    .padding = StyleInsets::symmetric(4.0f, 10.0f),
                    .child = text("Delete Forever", {.color = 0xFFFFFFFF, .font_size = 11.5f, .font_weight = FontWeight::Bold}),
                }),
                .on_tap = [this]() { deleteActiveNoteForever(); },
            }));
        } else {
            hdr_actions.push_back(gestureDetector({
                .child = tooltip(
                    container({
                        .color = note->pinned ? theme_colors::withAlpha(0xFFF59E0B, dark ? 0.24f : 0.14f)
                                              : (dark ? 0x16FFFFFF : 0x0C000000),
                        .border_radius = BorderRadius::circular(8.0f),
                        .align = Alignment::Center,
                        .width = 26_px,
                        .height = 26_px,
                        .child = gfx::pinGlyph(note->pinned, note->pinned ? 0xFFF59E0B : theme.text, 13.0f),
                    }),
                    note->pinned ? "Unpin Note" : "Pin Note",
                    transparentTooltipStyle(theme)),
                .on_tap = [this]() { toggleActiveNotePin(); },
            }));
            hdr_actions.push_back(gestureDetector({
                .child = tooltip(
                    container({
                        .color = theme_colors::withAlpha(0xFFEF4444, dark ? 0.16f : 0.10f),
                        .border_radius = BorderRadius::circular(8.0f),
                        .align = Alignment::Center,
                        .width = 26_px,
                        .height = 26_px,
                        .child = gfx::trashGlyph(0xFFEF4444, 13.0f),
                    }),
                    "Move to Trash",
                    transparentTooltipStyle(theme)),
                .on_tap = [this]() { trashActiveNote(); },
            }));
        }

        std::vector<WidgetPtr> surface_children;
        surface_children.push_back(row({
            .justify_content = Justify::SpaceBetween,
            .align_items = Align::Center,
            .gap = 10.0f,
            .width = StyleValue::percent(100.0f),
            .children = {
                expanded({
                    .child = TextField{
                        .key = Key::string("vnotes_title_" + note->id),
                        .controller = title_ctrl_,
                        .style = {
                            .color = theme.text,
                            .font_size = 20.0f,
                            .font_weight = FontWeight::Bold,
                        },
                        .hint = "Note title...",
                        .read_only = note->in_trash,
                        .cursor_color = accent,
                        .selection_color = theme_colors::withAlpha(accent, 0.35f),
                        .on_changed = [this](std::string val) {
                            if (auto* n = activeNoteMut()) {
                                setState([this, n, val = std::move(val)]() {
                                    n->title = val.empty() ? "Untitled Note" : val;
                                    markActiveNoteDirty();
                                });
                            }
                        },
                    },
                }),
                row({.align_items = Align::Center, .gap = 8.0f, .children = std::move(hdr_actions)}),
            },
        }));

        // 2. Rich Markdown Formatting Toolbar (wraps selected text when selection exists!)
        if (view_mode_ != 2 && !note->in_trash) {
            auto fmtBtn = [&](const char* lbl, const char* tip, std::function<void()> cb) -> WidgetPtr {
                return gestureDetector({
                    .child = tooltip(
                        container({
                            .color = dark ? 0x14FFFFFF : 0x0A000000,
                            .border_radius = BorderRadius::circular(7.0f),
                            .padding = StyleInsets::symmetric(4.0f, 8.0f),
                            .child = text(lbl, {.color = theme.text, .font_size = 11.0f, .font_weight = FontWeight::Bold}),
                        }),
                        tip,
                        transparentTooltipStyle(theme)),
                    .on_tap = std::move(cb),
                });
            };
            surface_children.push_back(wrap({
                .gap = 5.0f,
                .width = StyleValue::percent(100.0f),
                .children = {
                    fmtBtn("H1", "Heading 1", [this]() { applyLinePrefix("# "); }),
                    fmtBtn("H2", "Heading 2", [this]() { applyLinePrefix("## "); }),
                    fmtBtn("B", "Bold Selection", [this]() { wrapSelection("**", "**", "bold"); }),
                    fmtBtn("I", "Italic Selection", [this]() { wrapSelection("*", "*", "italic"); }),
                    fmtBtn("</>", "Inline Code", [this]() { wrapSelection("`", "`", "code"); }),
                    fmtBtn("❝", "Blockquote", [this]() { applyLinePrefix("> "); }),
                    fmtBtn("• List", "Bullet Item", [this]() { applyLinePrefix("- "); }),
                    fmtBtn("☑ Task", "Checklist Task", [this]() { applyLinePrefix("- [ ] "); }),
                    fmtBtn("—", "Horizontal Rule", [this]() { insertAtCursor("\n---\n"); }),
                    fmtBtn("Undo", "Undo (Ctrl+Z)", [this]() { performUndo(); }),
                    fmtBtn("Redo", "Redo (Ctrl+Y)", [this]() { performRedo(); }),
                },
            }));
        }

        // 3. Native TextArea Editor (wrapped in Native Right-Click ContextMenu) + Interactive Preview
        WidgetPtr editor_box  = buildNativeEditorBox(*note, accent, theme);
        WidgetPtr preview_box = buildMarkdownPreviewBox(*note, accent, theme);

        WidgetPtr content_area;
        if (view_mode_ == 0) {
            content_area = expanded({.child = editor_box});
        } else if (view_mode_ == 2) {
            content_area = expanded({.child = preview_box});
        } else {
            content_area = expanded({
                .child = row({
                    .gap = 10.0f,
                    .width = StyleValue::percent(100.0f),
                    .height = StyleValue::percent(100.0f),
                    .children = {
                        expanded({.child = editor_box}),
                        expanded({.child = preview_box}),
                    },
                }),
            });
        }
        surface_children.push_back(content_area);

        // 4. Document Telemetry Footer
        std::string stats_s = std::to_string(note->metrics.words) + " words  •  " +
                              std::to_string(note->metrics.chars) + " chars  •  ~" +
                              std::to_string(note->metrics.read_minutes) + " min read";

        std::vector<WidgetPtr> footer_right;
        if (note->metrics.tasks_total > 0) {
            float r = static_cast<float>(note->metrics.tasks_done) / static_cast<float>(note->metrics.tasks_total);
            footer_right.push_back(text(
                std::to_string(note->metrics.tasks_done) + "/" + std::to_string(note->metrics.tasks_total) + " tasks",
                {.color = theme.disabled_text, .font_size = 10.5f, .font_weight = FontWeight::Bold}));
            footer_right.push_back(gfx::checklistProgressBar(r, accent, theme));
        }
        footer_right.push_back(text(dirty_autosave_ ? "Saving..." : "Saved", {
            .color = dirty_autosave_ ? 0xFFF59E0B : 0xFF10B981,
            .font_size = 10.5f,
            .font_weight = FontWeight::Bold,
        }));

        surface_children.push_back(row({
            .justify_content = Justify::SpaceBetween,
            .align_items = Align::Center,
            .width = StyleValue::percent(100.0f),
            .children = {
                text(stats_s, {.color = theme.disabled_text, .font_size = 10.5f}),
                row({.align_items = Align::Center, .gap = 10.0f, .children = std::move(footer_right)}),
            },
        }));

        parts.push_back(expanded({
            .child = container({
                .color = card_bg,
                .border_radius = BorderRadius::circular(16.0f),
                .border = Border(card_bd, 1.0f),
                .clip_content = true,
                .width = StyleValue::percent(100.0f),
                .padding = StyleInsets::symmetric(14.0f, 18.0f),
                .child = column({
                    .gap = 10.0f,
                    .width = StyleValue::percent(100.0f),
                    .height = StyleValue::percent(100.0f),
                    .children = std::move(surface_children),
                }),
            }),
        }));

        return container({
            .width = StyleValue::percent(100.0f),
            .height = StyleValue::percent(100.0f),
            .padding = StyleInsets::only(4.0f, 12.0f, 12.0f, 4.0f),
            .child = column({
                .gap = 8.0f,
                .width = StyleValue::percent(100.0f),
                .height = StyleValue::percent(100.0f),
                .children = std::move(parts),
            }),
        });
    }

    WidgetPtr buildNativeEditorBox(const NoteRecord& note, Color accent, const ThemeData& theme) {
        const bool dark = theme.is_dark;

        // Native Multi-Line TextArea (full mouse drag selection, Shift+Arrows, Ctrl+A/C/X/V/Z/Y, UTF-8/Arabic!)
        WidgetPtr area = TextArea{
            .key = Key::string("vnotes_body_" + note.id),
            .controller = body_ctrl_,
            .style = {
                .color = theme.text,
                .font_size = 13.5f,
                .font_family = "monospace",
            },
            .hint_text = "Start writing in Markdown... (# headings, - [ ] tasks, #tags)",
            .read_only = note.in_trash,
            .auto_focus = false,
            .min_lines = 24,
            .max_lines = 400,
            .auto_grow = true,
            .show_line_numbers = false,
            .show_counter = false,
            .cursor_color = accent,
            .selection_color = theme_colors::withAlpha(accent, 0.35f),
            .background_color = dark ? 0x26000000u : 0x0A000000u,
            .border_color = dark ? 0x18FFFFFFu : 0x14000000u,
            .focus_border_color = theme_colors::withAlpha(accent, 0.55f),
            .border_radius = 12.0f,
            .padding = EdgeInsets::all(12.0f),
            .on_changed = [this](std::string val) {
                if (auto* n = activeNoteMut()) {
                    setState([this, n, val = std::move(val)]() {
                        n->body = val;
                        markActiveNoteDirty();
                    });
                }
            },
        };

        // Native Compositor Right-Click ContextMenu for the Editor
        // Cut/Copy/Undo/Redo stay live-enabled and inspect body_ctrl_ at click time
        // so mouse-drag selection never suffers from stale menu disable state.
        std::vector<ContextMenuItemPtr> editor_menu = {
            contextMenuItem("Cut", [this]() {
                if (body_ctrl_ && body_ctrl_->hasSelection() && body_ctrl_->cutToClipboard()) {
                    syncBodyFromController();
                }
            }, "Ctrl+X", nullptr, note.in_trash),
            contextMenuItem("Copy", [this]() {
                if (body_ctrl_ && body_ctrl_->hasSelection()) {
                    (void)body_ctrl_->copyToClipboard();
                }
            }, "Ctrl+C"),
            contextMenuItem("Paste", [this]() {
                if (body_ctrl_ && body_ctrl_->pasteFromClipboard()) syncBodyFromController();
            }, "Ctrl+V", nullptr, note.in_trash),
            contextMenuItem("Select All", [this]() {
                if (body_ctrl_) {
                    body_ctrl_->selectAll();
                    setState([] {});
                }
            }, "Ctrl+A"),
            contextMenuDivider(),
            contextMenuItem("Undo", [this]() { performUndo(); }, "Ctrl+Z", nullptr, note.in_trash),
            contextMenuItem("Redo", [this]() { performRedo(); }, "Ctrl+Y", nullptr, note.in_trash),
            contextMenuDivider(),
            contextMenuSubMenu("Format", {
                contextMenuItem("Heading 1",      [this]() { applyLinePrefix("# "); }),
                contextMenuItem("Heading 2",      [this]() { applyLinePrefix("## "); }),
                contextMenuItem("Bold",           [this]() { wrapSelection("**", "**", "bold"); }),
                contextMenuItem("Italic",         [this]() { wrapSelection("*", "*", "italic"); }),
                contextMenuItem("Inline Code",    [this]() { wrapSelection("`", "`", "code"); }),
                contextMenuItem("Code Block",     [this]() { insertAtCursor("\n```\ncode\n```\n"); }),
                contextMenuItem("Blockquote",     [this]() { applyLinePrefix("> "); }),
                contextMenuItem("Checklist Task", [this]() { applyLinePrefix("- [ ] "); }),
                contextMenuItem("Divider",        [this]() { insertAtCursor("\n---\n"); }),
            }, nullptr, note.in_trash),
            contextMenuDivider(),
            contextMenuItem("Export Markdown", [this]() { exportCurrentMarkdown(); }, "Ctrl+E"),
            contextMenuItem("Export HTML",     [this]() { exportCurrentHtml(); }, "Ctrl+Shift+E"),
        };

        return ContextMenu{
            .key = Key::string("vnotes_editor_cm_" + note.id),
            .child = scrollView({.child = std::move(area)}),
            .items = std::move(editor_menu),
            .options = themedContextMenuOptions(theme),
        };
    }

    WidgetPtr buildMarkdownPreviewBox(const NoteRecord& note, Color accent, const ThemeData& theme) {
        const bool dark = theme.is_dark;
        std::vector<WidgetPtr> blocks;
        std::istringstream iss(note.body);
        std::string line;
        size_t line_idx = 0;
        bool in_code = false;
        std::string code_accum;

        auto flushCode = [&]() {
            if (code_accum.empty()) return;
            blocks.push_back(container({
                .color = dark ? 0x44000000 : 0x12000000,
                .border_radius = BorderRadius::circular(10.0f),
                .border = Border(dark ? 0x1EFFFFFF : 0x16000000, 1.0f),
                .width = StyleValue::percent(100.0f),
                .padding = StyleInsets::symmetric(10.0f, 12.0f),
                .child = text(code_accum, {
                    .color = theme.text,
                    .font_size = 12.5f,
                    .font_family = "monospace",
                }),
            }));
            code_accum.clear();
        };

        while (std::getline(iss, line)) {
            const size_t this_line = line_idx++;
            std::string t = trimCopy(line);

            if (t.rfind("```", 0) == 0) {
                if (in_code) flushCode();
                in_code = !in_code;
                continue;
            }
            if (in_code) {
                if (!code_accum.empty()) code_accum.push_back('\n');
                code_accum += line;
                continue;
            }

            if (t.empty()) {
                blocks.push_back(container({.height = 6_px}));
            } else if (t == "---" || t == "***") {
                blocks.push_back(container({
                    .color = dark ? 0x22FFFFFF : 0x1A000000,
                    .width = StyleValue::percent(100.0f),
                    .height = 1_px,
                    .margin = StyleInsets::symmetric(6.0f, 0.0f),
                }));
            } else if (t.rfind("### ", 0) == 0) {
                blocks.push_back(text(t.substr(4), {.color = theme.text, .font_size = 15.5f, .font_weight = FontWeight::Bold}));
            } else if (t.rfind("## ", 0) == 0) {
                blocks.push_back(text(t.substr(3), {.color = theme.text, .font_size = 18.0f, .font_weight = FontWeight::Bold}));
            } else if (t.rfind("# ", 0) == 0) {
                blocks.push_back(text(t.substr(2), {.color = accent, .font_size = 21.5f, .font_weight = FontWeight::Bold}));
            } else if (t.rfind("> ", 0) == 0) {
                blocks.push_back(container({
                    .color = theme_colors::withAlpha(accent, dark ? 0.12f : 0.08f),
                    .border_radius = BorderRadius::circular(8.0f),
                    .width = StyleValue::percent(100.0f),
                    .padding = StyleInsets::symmetric(8.0f, 12.0f),
                    .child = row({
                        .align_items = Align::Center,
                        .gap = 10.0f,
                        .children = {
                            container({.color = accent, .border_radius = BorderRadius::circular(2.0f), .width = 3_px, .height = 20_px}),
                            expanded({.child = text(t.substr(2), {.color = theme.disabled_text, .font_size = 13.0f, .font_style = FontStyle::Italic})}),
                        },
                    }),
                }));
            } else if (t.rfind("- [ ] ", 0) == 0 || t.rfind("- [x] ", 0) == 0 || t.rfind("- [X] ", 0) == 0) {
                const bool checked = (t[3] == 'x' || t[3] == 'X');
                blocks.push_back(gestureDetector({
                    .child = row({
                        .align_items = Align::Center,
                        .gap = 9.0f,
                        .width = StyleValue::percent(100.0f),
                        .children = {
                            gfx::checkBoxGlyph(checked, accent, theme, 16.0f),
                            expanded({
                                .child = text(t.substr(6), {
                                    .color = checked ? theme.disabled_text : theme.text,
                                    .font_size = 13.5f,
                                }),
                            }),
                        },
                    }),
                    .on_tap = [this, this_line]() { toggleChecklistInActiveNote(this_line); },
                }));
            } else if (t.rfind("- ", 0) == 0 || t.rfind("* ", 0) == 0) {
                blocks.push_back(row({
                    .align_items = Align::Center,
                    .gap = 8.0f,
                    .width = StyleValue::percent(100.0f),
                    .children = {
                        container({.color = accent, .border_radius = BorderRadius::circular(3.0f), .width = 5_px, .height = 5_px}),
                        expanded({.child = text(t.substr(2), {.color = theme.text, .font_size = 13.5f})}),
                    },
                }));
            } else {
                blocks.push_back(text(line, {.color = theme.text, .font_size = 13.5f}));
            }
        }
        if (in_code) flushCode();

        if (!note.tags.empty()) {
            std::vector<WidgetPtr> pills;
            for (const auto& tg : note.tags) {
                pills.push_back(gestureDetector({
                    .child = container({
                        .color = theme_colors::withAlpha(accent, dark ? 0.22f : 0.14f),
                        .border_radius = BorderRadius::circular(8.0f),
                        .padding = StyleInsets::symmetric(3.0f, 8.0f),
                        .child = text("#" + tg, {.color = accent, .font_size = 11.0f, .font_weight = FontWeight::Bold}),
                    }),
                    .on_tap = [this, tg]() { setScope(FilterScope::Tag, tg); },
                }));
            }
            blocks.push_back(container({
                .padding = StyleInsets::only(8.0f, 0.0f, 0.0f, 0.0f),
                .child = wrap({.gap = 6.0f, .width = StyleValue::percent(100.0f), .children = std::move(pills)}),
            }));
        }

        return container({
            .color = dark ? 0x1A000000 : 0x06000000,
            .border_radius = BorderRadius::circular(12.0f),
            .border = Border(dark ? 0x16FFFFFF : 0x12000000, 1.0f),
            .width = StyleValue::percent(100.0f),
            .height = StyleValue::percent(100.0f),
            .padding = StyleInsets::all(14.0f),
            .child = scrollView({
                .child = column({
                    .gap = 7.0f,
                    .width = StyleValue::percent(100.0f),
                    .children = std::move(blocks),
                }),
            }),
        });
    }

    // ── Controller Sync, Formatting Helpers & Vault Operations ──

    void syncBodyFromController() {
        auto* n = activeNoteMut();
        if (!n || !body_ctrl_) return;
        setState([this, n]() {
            n->body = body_ctrl_->text;
            markActiveNoteDirty();
        });
    }

    void wrapSelection(const std::string& pre, const std::string& post, const std::string& placeholder) {
        auto* n = activeNoteMut();
        if (!n || !body_ctrl_ || n->in_trash) return;
        body_ctrl_->pushUndo(body_ctrl_->text);

        size_t a = std::min(body_ctrl_->selection_start, body_ctrl_->selection_end);
        size_t b = std::max(body_ctrl_->selection_start, body_ctrl_->selection_end);
        a = std::min(a, body_ctrl_->text.size());
        b = std::min(b, body_ctrl_->text.size());

        std::string inner = (b > a) ? body_ctrl_->text.substr(a, b - a) : placeholder;
        std::string rep   = pre + inner + post;
        body_ctrl_->text.replace(a, b - a, rep);
        body_ctrl_->selection_start = a + pre.size();
        body_ctrl_->selection_end   = a + pre.size() + inner.size();
        syncBodyFromController();
    }

    void applyLinePrefix(const std::string& prefix) {
        auto* n = activeNoteMut();
        if (!n || !body_ctrl_ || n->in_trash) return;
        body_ctrl_->pushUndo(body_ctrl_->text);

        size_t cur = std::min(body_ctrl_->selection_start, body_ctrl_->text.size());
        size_t ls  = (cur == 0) ? std::string::npos : body_ctrl_->text.rfind('\n', cur - 1);
        size_t pos = (ls == std::string::npos) ? 0 : (ls + 1);
        body_ctrl_->text.insert(pos, prefix);
        body_ctrl_->selection_start = pos + prefix.size();
        body_ctrl_->selection_end   = body_ctrl_->selection_start;
        syncBodyFromController();
    }

    void insertAtCursor(const std::string& snip) {
        auto* n = activeNoteMut();
        if (!n || !body_ctrl_ || n->in_trash) return;
        body_ctrl_->pushUndo(body_ctrl_->text);

        size_t a = std::min(body_ctrl_->selection_start, body_ctrl_->selection_end);
        size_t b = std::max(body_ctrl_->selection_start, body_ctrl_->selection_end);
        a = std::min(a, body_ctrl_->text.size());
        b = std::min(b, body_ctrl_->text.size());
        body_ctrl_->text.replace(a, b - a, snip);
        body_ctrl_->selection_start = a + snip.size();
        body_ctrl_->selection_end   = body_ctrl_->selection_start;
        syncBodyFromController();
    }

    void performUndo() {
        if (body_ctrl_ && body_ctrl_->undo()) {
            syncBodyFromController();
        }
    }

    void performRedo() {
        if (body_ctrl_ && body_ctrl_->redo()) {
            syncBodyFromController();
        }
    }

    NoteRecord* activeNoteMut() {
        for (auto& n : notes_) if (n.id == selected_note_id_) return &n;
        return nullptr;
    }

    const NoteRecord* activeNote() const {
        for (const auto& n : notes_) if (n.id == selected_note_id_) return &n;
        return nullptr;
    }

    std::vector<size_t> filteredNotes() const {
        std::vector<size_t> out;
        const std::string q = toLowerCopy(search_query_);
        for (size_t i = 0; i < notes_.size(); ++i) {
            const auto& n = notes_[i];
            if (scope_ == FilterScope::Trash) {
                if (!n.in_trash) continue;
            } else {
                if (n.in_trash) continue;
                if (scope_ == FilterScope::Pinned && !n.pinned) continue;
                if (scope_ == FilterScope::Checklists && n.metrics.tasks_total == 0) continue;
                if (scope_ == FilterScope::Notebook && n.notebook != filter_value_) continue;
                if (scope_ == FilterScope::Tag) {
                    if (std::find(n.tags.begin(), n.tags.end(), filter_value_) == n.tags.end()) continue;
                }
            }
            if (!q.empty()) {
                if (toLowerCopy(n.title).find(q) == std::string::npos &&
                    toLowerCopy(n.body).find(q) == std::string::npos &&
                    toLowerCopy(n.notebook).find(q) == std::string::npos) {
                    continue;
                }
            }
            out.push_back(i);
        }
        return out;
    }

    void rebuildNotebooksAndTags() {
        std::set<std::string> nbs = {"Personal", "Work", "Ideas"};
        for (const auto& nb : custom_notebooks_) nbs.insert(nb);
        std::set<std::string> tgs;
        for (const auto& n : notes_) {
            if (!n.notebook.empty()) nbs.insert(n.notebook);
            if (!n.in_trash) {
                for (const auto& tg : n.tags) tgs.insert(tg);
            }
        }
        notebooks_.assign(nbs.begin(), nbs.end());
        all_tags_.assign(tgs.begin(), tgs.end());
    }

    void markActiveNoteDirty() {
        if (auto* n = activeNoteMut()) {
            n->updated_at = static_cast<uint64_t>(std::time(nullptr));
            NotesVault::recomputeDerived(*n);
            rebuildNotebooksAndTags();
            dirty_autosave_ = true;
            autosave_accum_ = 0.0f;
        }
    }

    void flushActiveNoteSave() {
        if (!dirty_autosave_) return;
        if (const auto* n = activeNote()) {
            NotesVault::saveNoteAtomic(*n);
        }
        dirty_autosave_ = false;
    }

    void loadActiveNoteIntoControllers() {
        const auto* n = activeNote();
        body_ctrl_  = std::make_shared<TextAreaController>(n ? n->body : "");
        title_ctrl_ = std::make_shared<TextFieldController>(n ? n->title : "");
    }

    void selectNoteById(const std::string& id) {
        if (id == selected_note_id_) return;
        flushActiveNoteSave();
        setState([this, id]() {
            selected_note_id_ = id;
            loadActiveNoteIntoControllers();
        });
    }

    void setScope(FilterScope sc, std::string val = "") {
        flushActiveNoteSave();
        setState([this, sc, val = std::move(val)]() {
            scope_        = sc;
            filter_value_ = val;
            auto vis      = filteredNotes();
            if (!vis.empty()) {
                bool still_vis = false;
                for (size_t i : vis) if (notes_[i].id == selected_note_id_) still_vis = true;
                if (!still_vis) {
                    selected_note_id_ = notes_[vis.front()].id;
                    loadActiveNoteIntoControllers();
                }
            } else {
                selected_note_id_.clear();
                loadActiveNoteIntoControllers();
            }
        });
    }

    void createNewNote() {
        flushActiveNoteSave();
        std::string target_nb = (scope_ == FilterScope::Notebook && !filter_value_.empty())
                                    ? filter_value_
                                    : "Personal";
        NoteRecord fresh = NotesVault::createBlankNote(target_nb);
        NotesVault::saveNoteAtomic(fresh);
        setState([this, fresh = std::move(fresh)]() mutable {
            if (scope_ == FilterScope::Trash) scope_ = FilterScope::AllNotes;
            std::string new_id = fresh.id;
            notes_.insert(notes_.begin(), std::move(fresh));
            selected_note_id_ = new_id;
            if (view_mode_ == 2) view_mode_ = 1;
            loadActiveNoteIntoControllers();
            rebuildNotebooksAndTags();
        });
    }

    void duplicateNoteById(const std::string& id) {
        flushActiveNoteSave();
        const NoteRecord* orig = nullptr;
        for (const auto& n : notes_) if (n.id == id) { orig = &n; break; }
        if (!orig) return;

        NoteRecord copy = NotesVault::createBlankNote(orig->notebook);
        copy.title       = orig->title + " (Copy)";
        copy.body        = orig->body;
        copy.color_index = orig->color_index;
        NotesVault::recomputeDerived(copy);
        NotesVault::saveNoteAtomic(copy);
        setState([this, copy = std::move(copy)]() mutable {
            std::string cid = copy.id;
            notes_.insert(notes_.begin(), std::move(copy));
            selected_note_id_ = cid;
            loadActiveNoteIntoControllers();
            rebuildNotebooksAndTags();
            showToast("Note duplicated");
        });
    }

    void toggleChecklistInActiveNote(size_t line_idx) {
        auto* n = activeNoteMut();
        if (!n || n->in_trash) return;
        if (NotesVault::toggleChecklistLine(n->body, line_idx)) {
            if (body_ctrl_) body_ctrl_->setText(n->body);
            setState([this]() { markActiveNoteDirty(); });
            flushActiveNoteSave();
        }
    }

    void setActiveNoteColor(int ci) {
        auto* n = activeNoteMut();
        if (!n) return;
        setState([this, n, ci]() {
            n->color_index = ci;
            markActiveNoteDirty();
        });
        flushActiveNoteSave();
    }

    void cycleActiveNoteNotebook() {
        auto* n = activeNoteMut();
        if (!n || notebooks_.empty()) return;
        auto it = std::find(notebooks_.begin(), notebooks_.end(), n->notebook);
        size_t next_i = (it == notebooks_.end()) ? 0 : ((static_cast<size_t>(it - notebooks_.begin()) + 1) % notebooks_.size());
        setState([this, n, next_nb = notebooks_[next_i]]() {
            n->notebook = next_nb;
            markActiveNoteDirty();
        });
        flushActiveNoteSave();
    }

    void toggleActiveNotePin() {
        auto* n = activeNoteMut();
        if (!n) return;
        setState([this, n]() {
            n->pinned = !n->pinned;
            markActiveNoteDirty();
        });
        flushActiveNoteSave();
    }

    void trashActiveNote() {
        auto* n = activeNoteMut();
        if (!n) return;
        flushActiveNoteSave();
        NotesVault::moveToTrash(*n);
        setState([this]() {
            rebuildNotebooksAndTags();
            auto vis = filteredNotes();
            selected_note_id_ = vis.empty() ? "" : notes_[vis.front()].id;
            loadActiveNoteIntoControllers();
            showToast("Note moved to Trash (can be restored anytime)");
        });
    }

    void restoreActiveNote() {
        auto* n = activeNoteMut();
        if (!n) return;
        NotesVault::restoreFromTrash(*n);
        setState([this]() {
            rebuildNotebooksAndTags();
            auto vis = filteredNotes();
            selected_note_id_ = vis.empty() ? "" : notes_[vis.front()].id;
            loadActiveNoteIntoControllers();
            showToast("Note restored to library");
        });
    }

    void deleteActiveNoteForever() {
        auto* n = activeNoteMut();
        if (!n) return;
        std::string id = n->id;
        NotesVault::deletePermanently(*n);
        setState([this, id]() {
            notes_.erase(std::remove_if(notes_.begin(), notes_.end(), [&](const NoteRecord& r) { return r.id == id; }),
                         notes_.end());
            rebuildNotebooksAndTags();
            auto vis = filteredNotes();
            selected_note_id_ = vis.empty() ? "" : notes_[vis.front()].id;
            loadActiveNoteIntoControllers();
            showToast("Note permanently deleted");
        });
    }

    void exportCurrentMarkdown() {
        const auto* n = activeNote();
        if (!n) return;
        flushActiveNoteSave();
        std::string p = NotesVault::exportToMarkdown(*n);
        showToast(p.empty() ? "Export failed" : ("Exported Markdown to " + p));
    }

    void exportCurrentHtml() {
        const auto* n = activeNote();
        if (!n) return;
        flushActiveNoteSave();
        std::string p = NotesVault::exportToHtml(*n);
        showToast(p.empty() ? "Export failed" : ("Exported HTML to " + p));
    }

    void showToast(const std::string& msg) {
        setState([this, msg]() {
            toast_msg_   = msg;
            toast_timer_ = 4.0f;
        });
    }

    GlobalMenuState currentMenuState() const {
        GlobalMenuState s;
        s.show_sidebar = show_sidebar_;
        s.focus_mode   = focus_mode_;
        s.view_mode    = view_mode_;
        s.theme_mode   = theme_mode_;
        return s;
    }

    void toggleSidebar() {
        setState([this]() {
            if (focus_mode_) focus_mode_ = false;
            show_sidebar_ = !show_sidebar_;
        });
        menu_exporter_.sync_state(currentMenuState());
    }

    void toggleFocusMode() {
        setState([this]() { focus_mode_ = !focus_mode_; });
        menu_exporter_.sync_state(currentMenuState());
    }

    void toggleSearch() {
        setState([this]() {
            search_open_ = !search_open_;
            if (search_open_) {
                if (focus_mode_) focus_mode_ = false;
            } else {
                search_query_.clear();
                search_ctrl_->text.clear();
            }
        });
    }

    void processMenuActions() {
        auto actions = menu_exporter_.take_pending_actions();
        for (auto act : actions) {
            switch (act) {
                case GlobalMenuAction::NewNote:        createNewNote(); break;
                case GlobalMenuAction::ExportMarkdown: exportCurrentMarkdown(); break;
                case GlobalMenuAction::ExportHtml:     exportCurrentHtml(); break;
                case GlobalMenuAction::QuitApp:
                    flushActiveNoteSave();
                    if (App::instance()) App::instance()->quit();
                    break;
                case GlobalMenuAction::ToggleSidebar:   toggleSidebar(); break;
                case GlobalMenuAction::ToggleFocusMode: toggleFocusMode(); break;
                case GlobalMenuAction::ModeEdit:        setState([this]() { view_mode_ = 0; }); menu_exporter_.sync_state(currentMenuState()); break;
                case GlobalMenuAction::ModeSplit:       setState([this]() { view_mode_ = 1; }); menu_exporter_.sync_state(currentMenuState()); break;
                case GlobalMenuAction::ModePreview:     setState([this]() { view_mode_ = 2; }); menu_exporter_.sync_state(currentMenuState()); break;
                case GlobalMenuAction::ThemeSystem:     theme_mode_ = 0; ThemeManager::setMode(ThemeMode::System); menu_exporter_.sync_state(currentMenuState()); break;
                case GlobalMenuAction::ThemeLight:      theme_mode_ = 1; ThemeManager::setMode(ThemeMode::Light);  menu_exporter_.sync_state(currentMenuState()); break;
                case GlobalMenuAction::ThemeDark:       theme_mode_ = 2; ThemeManager::setMode(ThemeMode::Dark);   menu_exporter_.sync_state(currentMenuState()); break;
                case GlobalMenuAction::ThemeLive:       theme_mode_ = 3; ThemeManager::setMode(ThemeMode::Live);   menu_exporter_.sync_state(currentMenuState()); break;
                default: break;
            }
        }
    }

    // ── State Members ──
    std::chrono::steady_clock::time_point last_tick_{};
    SlotId key_slot_  = 0;
    size_t frame_cb_  = 0;
    float  last_win_w_ = 1180.0f;

    // 4-Axis Panel Springs
    bool  show_sidebar_ = true;
    bool  focus_mode_   = false;
    float sidebar_pos_  = 1.0f;
    float sidebar_vel_  = 0.0f;
    float list_pos_     = 1.0f;
    float list_vel_     = 0.0f;

    // Native ENKI Text Controllers
    std::shared_ptr<TextAreaController>  body_ctrl_;
    std::shared_ptr<TextFieldController> title_ctrl_;
    std::shared_ptr<TextFieldController> search_ctrl_;
    std::shared_ptr<TextFieldController> new_nb_ctrl_;

    // Vault & Selection
    std::vector<NoteRecord>  notes_;
    std::vector<std::string> notebooks_;
    std::vector<std::string> custom_notebooks_;
    std::vector<std::string> all_tags_;
    std::string              selected_note_id_;

    // Filter & UI state
    FilterScope scope_ = FilterScope::AllNotes;
    std::string filter_value_;
    bool        search_open_     = false;
    std::string search_query_;
    bool        adding_notebook_ = false;

    int   view_mode_      = 1; // 0: Edit, 1: Split, 2: Preview
    int   theme_mode_     = 0;
    bool  dirty_autosave_ = false;
    float autosave_accum_ = 0.0f;

    std::string toast_msg_;
    float       toast_timer_ = 0.0f;

    GlobalMenuExporter menu_exporter_;
};

} // namespace

std::unique_ptr<State> NotesApp::createState() {
    return std::make_unique<NotesAppState>();
}

} // namespace vnotes
