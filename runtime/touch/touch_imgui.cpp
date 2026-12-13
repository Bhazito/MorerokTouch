// Touch controls in the overlay (see touch_imgui.h).
#include "touch_imgui.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "touch.h"
#include "touch_glue.h"

namespace {

std::atomic<bool> g_open{false};
bool g_edit = false;       // the layout editor: drag a control to move it
int g_selected = TID_X;    // the control the editor's panel is about
int g_lang = 0;
bool g_saved_ok = false;
int g_saved_frames = 0;

const char *T(const char *en, const char *es) { return g_lang == 1 ? es : en; }

ImU32 col(TColor c) { return IM_COL32((c >> 24) & 255, (c >> 16) & 255, (c >> 8) & 255, c & 255); }

void p_circle(void *, float x, float y, float r, TColor fill, TColor stroke, float sw) {
    ImDrawList *d = ImGui::GetForegroundDrawList();
    if (fill & 255) d->AddCircleFilled(ImVec2(x, y), r, col(fill), 40);
    if (stroke & 255) d->AddCircle(ImVec2(x, y), r, col(stroke), 40, sw);
}
void p_rrect(void *, float x, float y, float w, float h, float rad, TColor fill, TColor stroke, float sw) {
    ImDrawList *d = ImGui::GetForegroundDrawList();
    ImVec2 a(x - w / 2, y - h / 2), b(x + w / 2, y + h / 2);
    if (fill & 255) d->AddRectFilled(a, b, col(fill), rad);
    if (stroke & 255) d->AddRect(a, b, col(stroke), rad, 0, sw);
}
void p_poly(void *, const float *xy, int n, TColor fill, TColor stroke, float sw, bool closed) {
    ImDrawList *d = ImGui::GetForegroundDrawList();
    ImVec2 pts[16];
    n = std::min(n, 16);
    for (int i = 0; i < n; i++) pts[i] = ImVec2(xy[2 * i], xy[2 * i + 1]);
    if ((fill & 255) && closed) d->AddConvexPolyFilled(pts, n, col(fill));
    if (stroke & 255) d->AddPolyline(pts, n, col(stroke), closed ? ImDrawFlags_Closed : ImDrawFlags_None, sw);
}
void p_text(void *, float x, float y, float size, const char *s, TColor c) {
    ImDrawList *d = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    ImVec2 ext = font->CalcTextSizeA(size, FLT_MAX, 0.0f, s);
    d->AddText(font, size, ImVec2(x - ext.x / 2, y - ext.y / 2), col(c), s);
}
const TouchPainter g_painter = {nullptr, p_circle, p_rrect, p_poly, p_text};

const char *control_name(int id) {
    static const char *en[TID_COUNT] = {"Stick", "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Plus", "Minus", "D-pad up", "D-pad down",
                                        "D-pad left", "D-pad right", "Left stick click", "Right stick click", "Settings gear",
                                        "Item bar left", "Item bar right"};
    static const char *es[TID_COUNT] = {"Stick", "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Más", "Menos", "Cruceta arriba",
                                        "Cruceta abajo", "Cruceta izquierda", "Cruceta derecha", "Click del stick izq.",
                                        "Click del stick der.", "Engranaje de ajustes", "Barra de objetos: izquierda",
                                        "Barra de objetos: derecha"};
    return (g_lang == 1 ? es : en)[id];
}

const char *color_label(int i) {
    static const char *en[TS_COLORS] = {"Button", "Button, pressed", "Outline", "Outline, pressed", "Letter", "Letter, pressed",
                                        "Main buttons", "Main buttons, pressed", "Main buttons' letter", "Stick plate",
                                        "Stick thumb", "Run ring", "Run lock", "Run lock, on", "Shadow"};
    static const char *es[TS_COLORS] = {"Botón", "Botón, pulsado", "Borde", "Borde, pulsado", "Letra", "Letra, pulsada",
                                        "Botones principales", "Principales, pulsados", "Letra de los principales", "Base del stick",
                                        "Pulgar del stick", "Anillo de carrera", "Bloqueo de carrera", "Bloqueo, activo", "Sombra"};
    return (g_lang == 1 ? es : en)[i];
}

// The colours the editor shows grouped by what they paint.
const int color_groups[][5] = {
    {TS_FILL, TS_FILL_DOWN, TS_STROKE, TS_STROKE_DOWN, -1},
    {TS_GLYPH, TS_GLYPH_DOWN, -1, 0, 0},
    {TS_ACCENT, TS_ACCENT_DOWN, TS_ACCENT_GLYPH, -1, 0},
    {TS_STICK_BASE, TS_STICK_KNOB, TS_STICK_RING, -1, 0},
    {TS_LOCK, TS_LOCK_ON, TS_SHADOW, -1, 0},
};

bool color_row(TouchSkin *s, int i) {
    TColor c = s->c[i];
    float v[4] = {(float)((c >> 24) & 255) / 255.0f, (float)((c >> 16) & 255) / 255.0f, (float)((c >> 8) & 255) / 255.0f, (float)(c & 255) / 255.0f};
    ImGui::PushID(i);
    bool changed = ImGui::ColorEdit4("##c", v, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf);
    ImGui::SameLine();
    ImGui::TextUnformatted(color_label(i));
    ImGui::PopID();
    if (changed) {
        auto b = [](float f) { return (TColor)std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f); };
        s->c[i] = b(v[0]) << 24 | b(v[1]) << 16 | b(v[2]) << 8 | b(v[3]);
    }
    return changed;
}

bool checkbox_pref(const char *label, bool *v) { return ImGui::Checkbox(label, v); }

// The layout editor: a window over everything with a drag area per control.
void edit_layer(TouchUi *ui, float w, float h) {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin("##touch_edit", nullptr, f)) {
        ImGui::End();
        return;
    }
    ImDrawList *fg = ImGui::GetForegroundDrawList();
    for (int i = 0; i < touch_ui_count(ui); i++) {
        const TouchCtl *c = touch_ui_control(ui, i);
        float hw = c->w / 2, hh = c->h / 2;
        if (c->kind == TK_STICK) hw = hh = c->w / 2 * 1.3f;
        ImVec2 a(c->x - hw, c->y - hh);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(c->id);
        ImGui::InvisibleButton("##drag", ImVec2(hw * 2, hh * 2));
        if (ImGui::IsItemActivated()) g_selected = c->id;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            ImVec2 d = ImGui::GetIO().MouseDelta;
            if (d.x != 0 || d.y != 0) touch_ui_nudge(ui, c->id, d.x, d.y);
        }
        ImGui::PopID();
        bool sel = c->id == g_selected;
        c = touch_ui_find(ui, c->id) ? touch_ui_find(ui, c->id) : c;  // (it may have moved this frame)
        ImU32 line = sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 255, 255, 110);
        float r = c->kind == TK_STICK ? c->w / 2 * 1.3f : std::max(c->w, c->h) / 2 + 3.0f;
        if (c->shape == TSH_PILL) fg->AddRect(ImVec2(c->x - c->w / 2 - 3, c->y - c->h / 2 - 3), ImVec2(c->x + c->w / 2 + 3, c->y + c->h / 2 + 3), line, c->h / 2, 0, sel ? 2.5f : 1.2f);
        else fg->AddCircle(ImVec2(c->x, c->y), r, line, 36, sel ? 2.5f : 1.2f);
    }
    ImGui::End();
}

void window_body(TouchUi *ui, TouchPrefs *p, TouchSkin *s) {
    bool relayout = false;
    ImGui::TextWrapped("%s", T("Edit here, tap Save to keep it. The controls behind this window are live: what you change shows at once.",
                               "Edita aquí y toca Guardar para conservarlo. Los controles de detrás son reales: lo que cambias se ve al instante."));
    ImGui::Separator();

    // ---- when they show
    int mode = p->enabled_auto ? 0 : p->enabled ? 1 : 2;
    const char *modes[] = {T("Automatic (hide with a controller)", "Automático (se ocultan con mando)"), T("Always on", "Siempre activos"), T("Off", "Apagados")};
    if (ImGui::Combo(T("Touch controls", "Controles táctiles"), &mode, modes, 3)) {
        p->enabled_auto = mode == 0, p->enabled = mode != 2;
    }

    // ---- skin
    if (ImGui::CollapsingHeader(T("Skin and colours", "Skin y colores"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextUnformatted(T("Start from", "Partir de"));
        for (int i = 0; i < TOUCH_PRESETS; i++) {
            if (i) ImGui::SameLine();
            if (ImGui::Button(touch_preset_name(i))) {
                touch_skin_preset(s, i);
                relayout = true;
            }
        }
        ImGui::TextDisabled("%s: %s", T("Current", "Actual"), s->name);
        for (const auto &g : color_groups)
            for (int k = 0; k < 5 && g[k] >= 0; k++) {
                if (g[k] == -1) break;
                if (color_row(s, g[k])) snprintf(s->name, sizeof s->name, "%s", T("Custom", "Personalizada"));
            }
        ImGui::SliderFloat(T("Opacity", "Opacidad"), &s->opacity, 0.15f, 1.0f, "%.2f");
        ImGui::SliderFloat(T("Outline", "Grosor del borde"), &s->stroke, 0.0f, 1.2f, "%.2f");
        if (ImGui::SliderFloat(T("Size", "Tamaño"), &s->size, 0.6f, 1.5f, "%.2f")) relayout = true;
        ImGui::SliderFloat(T("Pressed shrink", "Encogido al pulsar"), &s->pressed_scale, 0.8f, 1.0f, "%.2f");
        ImGui::SliderFloat(T("Letters", "Letras"), &s->glyph_scale, 0.6f, 1.4f, "%.2f");
        const char *shapes[] = {T("Circle", "Círculo"), T("Rounded square", "Cuadrado redondeado"), T("Diamond", "Rombo")};
        ImGui::Combo(T("Face button shape", "Forma de A B X Y"), &s->shape, shapes, 3);
        ImGui::Checkbox(T("Inner ring", "Anillo interior"), &s->rings);
    }

    // ---- behaviour
    if (ImGui::CollapsingHeader(T("Behaviour", "Comportamiento"))) {
        int layout = p->layout;
        const char *layouts[] = {T("Diamond (like a controller)", "Rombo (como un mando)"), T("Arc (for hunting)", "Arco (para cazar)")};
        if (ImGui::Combo(T("Layout", "Disposición"), &layout, layouts, 2)) p->layout = layout, relayout = true;
        if (checkbox_pref(T("Left-handed (swap sides)", "Zurdo (intercambiar lados)"), &p->left_handed)) relayout = true;
        checkbox_pref(T("Floating stick", "Stick flotante"), &p->floating_stick);
        checkbox_pref(T("Slide between buttons presses both", "Deslizar entre botones pulsa ambos"), &p->slide);
        checkbox_pref(T("Run: past the stick's edge", "Correr: pasar el borde del stick"), &p->run_assist);
        if (p->run_assist) ImGui::SliderFloat(T("Walk range", "Rango de caminar"), &p->walk_cap, 0.4f, 0.95f, "%.2f");
        ImGui::SliderFloat(T("Game dead zone", "Zona muerta del juego"), &p->game_deadzone, 0.0f, 0.6f, "%.2f");
        checkbox_pref(T("Run lock (padlock above the stick)", "Bloqueo de carrera (candado sobre el stick)"), &p->run_lock);
        checkbox_pref(T("Hold a finger still to hide the controls", "Dejar un dedo quieto oculta los controles"), &p->long_hide);
        checkbox_pref(T("Vibrate on touch", "Vibrar al tocar"), &p->haptics);
        ImGui::SliderFloat(T("Camera speed", "Velocidad de cámara"), &p->cam_sens, 0.3f, 3.0f, "%.2f");
        checkbox_pref(T("Camera from the right half only", "Cámara solo desde la mitad derecha"), &p->cam_right_only);
    }

    // ---- which controls, and the editor
    if (ImGui::CollapsingHeader(T("Buttons", "Botones"), ImGuiTreeNodeFlags_DefaultOpen)) {
        for (int i = 0; i < TID_COUNT; i++) {
            bool shown = !(p->hidden & (1u << i));
            if (i % 2) ImGui::SameLine(ImGui::GetWindowWidth() * 0.5f);
            if (ImGui::Checkbox(control_name(i), &shown)) {
                p->hidden = shown ? p->hidden & ~(1u << i) : p->hidden | (1u << i);
                relayout = true;
            }
        }
        ImGui::Checkbox(T("Edit layout: drag the buttons", "Editar disposición: arrastra los botones"), &g_edit);
        if (g_edit) {
            const TouchCtl *c = touch_ui_find(ui, g_selected);
            ImGui::Text("%s: %s", T("Selected", "Seleccionado"), control_name(g_selected));
            if (c) {
                float sc = p->sc[g_selected];
                if (ImGui::SliderFloat(T("Its size", "Su tamaño"), &sc, 0.5f, 2.0f, "%.2f")) touch_ui_set_scale(ui, g_selected, sc);
                bool hold = p->hold & (1u << g_selected);
                if (c->kind == TK_BUTTON && c->mask && ImGui::Checkbox(T("A tap holds it down", "Un toque lo mantiene pulsado"), &hold))
                    p->hold = hold ? p->hold | (1u << g_selected) : p->hold & ~(1u << g_selected);
            }
            if (ImGui::Button(T("Reset layout", "Restablecer disposición"))) touch_ui_reset_layout(ui);
        }
    }
    if (relayout) touch_ui_relayout(ui);

    ImGui::Separator();
    if (ImGui::Button(T("Save", "Guardar"))) {
        g_saved_ok = touch_glue_save_nolock();
        g_saved_frames = 180;
    }
    if (g_saved_frames > 0) {
        g_saved_frames--;
        ImGui::SameLine();
        ImGui::TextUnformatted(g_saved_ok ? T("Saved", "Guardado") : T("Could not write touch.ini", "No se pudo escribir touch.ini"));
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Close", "Cerrar"))) g_open = false;
}

}  // namespace

extern "C" {

void touch_imgui_open(void) { g_open = true; }
bool touch_imgui_is_open(void) { return g_open; }
bool touch_imgui_wants_frame(void) { return g_open || touch_glue_visible(); }

void touch_imgui_frame(float w, float h, int language) {
    g_lang = language == 1 ? 1 : 0;
    touch_glue_lock();
    TouchUi *ui = touch_glue_ui();
    if (!ui) {
        touch_glue_unlock();
        return;
    }
    touch_ui_resize(ui, (int)w, (int)h);
    bool open = g_open;
    if (open) touch_ui_paint_preview(ui, &g_painter);
    else touch_ui_paint(ui, &g_painter);
    if (open) {
        if (g_edit) edit_layer(ui, w, h);
        float ww = std::min(w * 0.46f, 560.0f);
        ImGui::SetNextWindowPos(ImVec2(w - ww - 8.0f, 8.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(ww, h - 16.0f), ImGuiCond_FirstUseEver);
        bool keep = true;
        if (ImGui::Begin(T("Touch controls", "Controles táctiles"), &keep)) window_body(ui, touch_ui_prefs(ui), touch_ui_skin(ui));
        ImGui::End();
        if (!keep) g_open = false;
        if (!g_open) g_edit = false;
    }
    touch_glue_unlock();
}

}  // extern "C"
