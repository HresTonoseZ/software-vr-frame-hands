#include "panel.h"

#include "autostart.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fstream>
#include <sstream>

#include <unistd.h>

#include "core.h"

namespace {

// Steam Frame palette, the same as FrameFX: near-black surfaces, Steam blue accent.
const ImU32 kBg = IM_COL32(11, 12, 15, 255);
const ImU32 kSide = IM_COL32(5, 6, 8, 255);
const ImU32 kCard = IM_COL32(23, 25, 30, 255);
const ImU32 kCardHover = IM_COL32(33, 36, 43, 255);
const ImU32 kButton = IM_COL32(40, 44, 52, 255);
const ImU32 kButtonHover = IM_COL32(54, 59, 70, 255);
const ImU32 kTrack = IM_COL32(44, 48, 56, 255);
const ImU32 kAccent = IM_COL32(26, 159, 255, 255);
const ImU32 kAccentHover = IM_COL32(64, 176, 255, 255);
const ImU32 kDanger = IM_COL32(200, 60, 55, 255);
const ImU32 kDangerHover = IM_COL32(220, 80, 75, 255);
const ImU32 kText = IM_COL32(222, 224, 226, 255);
const ImU32 kDim = IM_COL32(128, 135, 145, 255);
const ImU32 kLine = IM_COL32(255, 255, 255, 12);
const ImU32 kGreen = IM_COL32(89, 191, 64, 255);
const ImU32 kWarn = IM_COL32(229, 161, 75, 255);

const char* const kPages[] = {"Home", "Hands", "Gestures", "Developers", "About"};

struct HandLook {
  const char* name;  // hand_model in driver.txt
  const char* title;
  const char* desc;
};
const HandLook kLooks[] = {
    {"capsules", "Bones", "Simple rounded bones on your tracked joints"},
    {"ghost", "Ghost", "A see-through hand, brighter at its outline (the default)"},
    {"solid", "Solid", "The same hand, matte, in the controllers' gray"},
    {"glove", "Glove", "Valve's slim VR glove, from SteamVR's samples"},
    {"off", "Hidden", "No hand is drawn; games still draw their own"},
};

ImVec2 text_size(ImFont* f, const char* s, float wrap = 0.0f) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, wrap, s); }


void draw_text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s, float wrap = 0.0f) {
  dl->AddText(f, f->FontSize, p, c, s, nullptr, wrap);
}

void advance_to(float x, float y) {
  ImGui::SetCursorScreenPos(ImVec2(x, y));
  ImGui::Dummy(ImVec2(1.0f, 0.0f));
}

ImU32 fade(ImU32 c, float a) {
  const unsigned alpha = unsigned(float((c >> IM_COL32_A_SHIFT) & 0xFF) * a);
  return (c & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
}

std::string short_sha(const std::string& s) { return s.size() > 7 ? s.substr(0, 7) : s; }

// ---------------------------------------------------------- hand drawing --
// A hand seen from behind, fingers up, drawn from a gesture's finger straightness: a curled finger folds towards
// you, so it shows shorter and ends over the palm. Fingertips come back for the touches.

struct Tips {
  ImVec2 p[5];  // thumb, index, middle, ring, little
};

const ImU32 kSkin = IM_COL32(196, 203, 214, 255);
const ImU32 kSkinDark = IM_COL32(120, 128, 142, 255);
const ImU32 kPalm = IM_COL32(64, 70, 82, 255);

ImU32 mix(ImU32 a, ImU32 b, float t) {
  auto ch = [&](int sh) {
    const float x = float((a >> sh) & 0xFF), y = float((b >> sh) & 0xFF);
    return unsigned(x + (y - x) * t) << sh;
  };
  return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
}

// side: +1 the thumb on the right, -1 on the left. tilt: radians, about the palm's centre. u: one unit in pixels.
Tips draw_hand(ImDrawList* dl, ImVec2 c, float u, float side, float tilt, const fht::HandShape& h, float alpha) {
  const float cs = std::cos(tilt), sn = std::sin(tilt);
  auto at = [&](float x, float y) {  // hand units (x right, y down) -> screen
    return ImVec2(c.x + (x * cs - y * sn) * u, c.y + (x * sn + y * cs) * u);
  };
  auto col = [&](ImU32 k) { return fade(k, alpha); };
  Tips t;
  // Palm: a rounded block, the wrist below it.
  const ImVec2 pa[] = {at(-2.3f, -0.4f), at(2.3f, -0.4f), at(2.1f, 2.6f), at(1.2f, 3.6f), at(-1.2f, 3.6f), at(-2.1f, 2.6f)};
  dl->AddConvexPolyFilled(pa, 6, col(kPalm));
  dl->AddPolyline(pa, 6, col(kSkinDark), ImDrawFlags_Closed, 2.0f);
  // Fingers: index next to the thumb.
  struct F { float x, len[3], w; };
  const F fingers[4] = {{1.6f, {1.9f, 1.2f, 0.9f}, 0.82f},
                        {0.55f, {2.1f, 1.3f, 0.95f}, 0.86f},
                        {-0.55f, {2.0f, 1.2f, 0.9f}, 0.82f},
                        {-1.6f, {1.5f, 0.95f, 0.75f}, 0.7f}};
  const float bend[3] = {1.31f, 1.66f, 1.13f};  // 75, 95, 65 degrees at a full curl
  for (int f = 0; f < 4; ++f) {
    const F& fi = fingers[f];
    const float curl = std::clamp((0.98f - h.straight[f + 1]) / 0.55f, 0.0f, 1.0f);
    float x = side * fi.x, y = -0.4f, phi = 0;
    ImVec2 prev = at(x, y);
    for (int k = 0; k < 3; ++k) {
      phi += curl * bend[k];
      y -= fi.len[k] * std::cos(phi);
      const ImVec2 p = at(x, y);
      const ImU32 k_col = mix(kSkin, kSkinDark, std::clamp(phi / 3.0f, 0.0f, 0.7f));
      dl->AddLine(prev, p, col(k_col), fi.w * u);
      dl->AddCircleFilled(p, fi.w * u * 0.5f, col(k_col), 20);
      prev = p;
    }
    dl->AddCircleFilled(at(side * fi.x, -0.4f), fi.w * u * 0.5f, col(kSkin), 20);
    t.p[f + 1] = prev;
  }
  // Thumb: from the side of the palm, up and out; curling turns it across the palm. Touching a fingertip, it ends
  // there (a smooth curve to it).
  int touch = -1;
  for (int f = 0; f < 4; ++f)
    if (h.thumb_touch[f] == 1) touch = f;
  const ImVec2 base = at(side * 1.9f, 2.4f);
  const float tcurl = std::clamp((0.98f - h.straight[0]) / 0.4f, 0.0f, 1.0f);
  float dir = side * 0.62f, tx = side * 1.9f, ty = 2.4f;
  const float tlen[3] = {1.4f, 1.1f, 0.9f}, tturn[3] = {0.5f, 0.8f, 0.7f};
  ImVec2 pts[4] = {base};
  for (int k = 0; k < 3; ++k) {
    dir -= side * tcurl * tturn[k];
    tx += tlen[k] * std::sin(dir);
    ty -= tlen[k] * std::cos(dir);
    pts[k + 1] = at(tx, ty);
  }
  if (touch >= 0) {
    const ImVec2 tip = t.p[touch + 1];
    const ImVec2 mid = at(side * 3.4f, 0.4f);
    ImVec2 prev = base;
    for (int i = 1; i <= 12; ++i) {
      const float s = i / 12.0f, a = (1 - s) * (1 - s), b = 2 * (1 - s) * s, d = s * s;
      const ImVec2 p(a * base.x + b * mid.x + d * tip.x, a * base.y + b * mid.y + d * tip.y);
      dl->AddLine(prev, p, col(kSkin), 0.88f * u);
      dl->AddCircleFilled(p, 0.44f * u, col(kSkin), 16);
      prev = p;
    }
    t.p[0] = tip;
  } else {
    for (int k = 0; k < 3; ++k) {
      dl->AddLine(pts[k], pts[k + 1], col(kSkin), 0.88f * u);
      dl->AddCircleFilled(pts[k + 1], 0.44f * u, col(kSkin), 16);
    }
    dl->AddCircleFilled(base, 0.44f * u, col(kSkin), 16);
    t.p[0] = pts[3];
  }
  return t;
}

// A glowing dot where two fingertips touch.
void touch_mark(ImDrawList* dl, ImVec2 a, ImVec2 b, float u, float alpha, ImU32 accent) {
  const ImVec2 m((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
  if (std::fabs(a.x - b.x) + std::fabs(a.y - b.y) > u * 0.6f) dl->AddLine(a, b, fade(accent, 0.9f * alpha), 0.35f * u);
  dl->AddCircleFilled(m, 1.1f * u, fade(accent, 0.22f * alpha), 24);
  dl->AddCircleFilled(m, 0.55f * u, fade(accent, alpha), 24);
}

void draw_gesture(ImDrawList* dl, ImVec2 c, float u, const fht::GestureShape& g, float alpha, ImU32 accent) {
  if (g.hands == 1) {
    const Tips t = draw_hand(dl, c, u, -1.0f, 0.0f, g.hand[0], alpha);
    for (int f = 0; f < 4; ++f)
      if (g.hand[0].thumb_touch[f] == 1) touch_mark(dl, t.p[0], t.p[f + 1], u, alpha, accent);
    return;
  }
  if (g.hands != 2) return;
  bool cross = false;
  for (int i = 0; i < 5; ++i)
    for (int j = 0; j < 5; ++j) cross = cross || g.cross[i][j] == 1;
  // Thumbs towards each other; touching hands lean in so their fingertips meet.
  // (0.5 rad, 3.5 units: the straight index tips and the thumbs of the two hands meet in the middle.)
  const float gap = cross ? 3.5f : 3.6f, tilt = cross ? 0.5f : 0.0f;
  const Tips l = draw_hand(dl, ImVec2(c.x - gap * u, c.y), u, 1.0f, tilt, g.hand[0], alpha);
  const Tips r = draw_hand(dl, ImVec2(c.x + gap * u, c.y), u, -1.0f, -tilt, g.hand[1], alpha);
  for (int k = 0; k < 2; ++k)
    for (int f = 0; f < 4; ++f)
      if (g.hand[k].thumb_touch[f] == 1) {
        const Tips& t = k ? r : l;
        touch_mark(dl, t.p[0], t.p[f + 1], u, alpha, accent);
      }
  for (int i = 0; i < 5; ++i)
    for (int j = 0; j < 5; ++j)
      if (g.cross[i][j] == 1) touch_mark(dl, l.p[i], r.p[j], u, alpha, accent);
}

}  // namespace

int Panel::page_count() { return int(sizeof(kPages) / sizeof(kPages[0])); }

Panel::Panel(ApiClient* api, const UiFonts& fonts, std::string exe_dir)
    : api_(api), fonts_(fonts), exe_dir_(std::move(exe_dir)) {
  st_ = api_->status();
  seen_gen_ = api_->generation();
  enabled_ = st_.enabled;
  autostart_ = st_.autostart;
  hand_model_ = st_.hand_model;
  sleep_enabled_ = st_.sleep_enabled;
  sleep_after_s_ = st_.sleep_after_s;
  gestures_on_ = st_.gestures_on;
  // The page that was open last time.
  std::ifstream f(fh::config_dir() + "/ui.json");
  const nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
  if (j.is_object() && j.contains("page") && j["page"].is_number_integer())
    page_ = std::clamp(j["page"].get<int>(), 0, page_count() - 1);
  saved_page_ = page_;
}

void Panel::save_ui() {
  if (page_ == saved_page_) return;
  saved_page_ = page_;
  fh::make_dirs(fh::config_dir());
  std::ofstream(fh::config_dir() + "/ui.json") << nlohmann::json{{"page", page_}}.dump() << std::endl;
}

// ---------------------------------------------------------------- actions --

void Panel::set_enabled(bool on) {
  enabled_ = on;
  local_until_s_ = now_s_ + 6.0;
  api_->run({on ? "enable" : "disable"});
  toast(on ? "Hand tracking on" : "Hand tracking off");
}

void Panel::set_autostart(bool on) {
  // A second tap right after the first (VR pointer bounce, or tapping again
  // before the switch moved) would undo the change.
  if (now_s_ < autostart_tap_until_s_) return;
  autostart_tap_until_s_ = now_s_ + 1.0;
  autostart_ = on;
  local_until_s_ = now_s_ + 6.0;
  api_->run({"autostart", on ? "on" : "off"});
  toast(on ? "Opens with the headset" : "Opens only when you start it");
}

// Builds UmeTrack's models in the background (minutes); the status shows it.
void Panel::set_hand_model(const std::string& name) {
  if (name == hand_model_ && name == st_.hand_model) return;
  hand_model_ = name;
  local_until_s_ = now_s_ + 6.0;
  api_->run({"hands", name});
  toast(name == "off" ? std::string("No hand drawn") : "Hand: " + name);
}

void Panel::start_model_build() {
  const std::string cmd = "setsid '" + exe_dir_ + "/framehands' models build >/dev/null 2>&1 < /dev/null &";
  if (std::system(cmd.c_str()) == 0) {
    model_build_started_s_ = now_s_;
    toast("Building UmeTrack's models... a few minutes", 6.0);
  } else {
    toast("Could not start the model build");
  }
}

void Panel::restart_steamvr() {
  api_->run({"restart-steamvr"});
  toast("Restarting SteamVR...", 6.0);
}

// The updater closes this window, installs and opens it again.
void Panel::start_update() {
  std::remove(update_progress_file().c_str());
  const std::string cmd = "setsid '" + exe_dir_ + "/framehands' update --install >/dev/null 2>&1 < /dev/null &";
  updating_ = std::system(cmd.c_str()) == 0;
  toast(updating_ ? "Updating... FrameHands will reopen" : "Could not start the update", 10.0);
}

// The updater's progress (update.sh writes it): "downloading PERCENT", "installing", "done", "failed MESSAGE"; in
// between, the PC's driver going first (pc_update.sh): "pc asking", "pc downloading PERCENT", "pc installing",
// "pc restarting" (its SteamVR restarts to load the new driver; the stream drops meanwhile), "pc reconnect" (waits
// for you to connect to the PC again), "pc done".
std::string Panel::update_progress_file() const { return autostart::runtime_dir("framehands") + "/update.progress"; }

void Panel::draw_update_progress() {
  const std::string& p = update_progress_;
  float frac = 0.0f;
  std::string label = "Starting the update...";
  if (p.rfind("downloading ", 0) == 0) {
    const int pc = std::clamp(std::atoi(p.c_str() + 12), 0, 100);
    frac = pc / 100.0f;
    label = "Downloading the update... " + std::to_string(pc) + "%";
  } else if (p.rfind("pc downloading ", 0) == 0) {
    const int pc = std::clamp(std::atoi(p.c_str() + 15), 0, 100);
    frac = pc / 100.0f;
    label = "Updating the PC first... " + std::to_string(pc) + "%";
  } else if (p == "pc restarting") {
    frac = 1.0f;
    label = "The PC is updated and restarts SteamVR. Please wait, do not close this window...";
  } else if (p == "pc reconnect") {
    frac = 1.0f;
    label = "The PC is updated. Connect to the PC again (Steam Link); the headset's update goes on then...";
  } else if (p == "pc asking") {
    label = "Asking the PC to update first...";
  } else if (p == "pc installing" || p == "pc done") {
    frac = 1.0f;
    label = "Updating the PC first... done";
  } else if (p == "installing" || p == "done") {
    frac = 1.0f;
    label = "Installing... this window closes and opens again by itself";
  }
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 a = ImGui::GetCursorScreenPos();
  const float w = std::min(ImGui::GetContentRegionAvail().x, 720.0f), bh = 14.0f;
  dl->AddRectFilled(a, ImVec2(a.x + w, a.y + bh), kTrack, bh * 0.5f);
  if (frac > 0.0f) dl->AddRectFilled(a, ImVec2(a.x + std::max(bh, w * frac), a.y + bh), kAccent, bh * 0.5f);
  advance_to(a.x, a.y + bh + 18);
  note(label.c_str(), 0);
}

void Panel::toast(const std::string& text, double seconds) {
  toast_ = text;
  toast_until_s_ = now_s_ + seconds;
}

std::string Panel::status_line(int* level) const {
  if (!st_.valid) {
    *level = 2;
    return st_.error.empty() ? "Connecting..." : st_.error;
  }
  if (!enabled_) {
    *level = 0;
    return st_.restart_needed ? "Off · restart SteamVR to unload" : "Off";
  }
  if (api_->busy()) {
    *level = 2;
    return "Applying...";
  }
  if (st_.restart_needed) {
    *level = 2;
    return "Restart SteamVR to start";
  }
  if (!st_.steamvr) {
    *level = 2;
    return "Waiting for SteamVR";
  }
  if (!st_.tracker) {
    *level = 2;
    return "Tracker not running";
  }
  *level = 1;
  if (st_.model.empty()) return "Starting...";
  return st_.model == "umetrack" ? "Tracking · UmeTrack" : "Tracking · MediaPipe only";
}

// --------------------------------------------------------------- widgets --

void Panel::toggle_switch(ImVec2 right_centre, bool on) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float w = 76, h = 40;
  const ImVec2 a(right_centre.x - w, right_centre.y - h * 0.5f);
  dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), on ? kAccent : kTrack, h * 0.5f);
  const float kx = on ? a.x + w - h * 0.5f : a.x + h * 0.5f;
  dl->AddCircleFilled(ImVec2(kx, right_centre.y), h * 0.5f - 5, on ? IM_COL32_WHITE : kText, 32);
}

bool Panel::nav_item(const char* label, bool selected, float width) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = 68.0f;
  const bool clicked = interact(ImGui::InvisibleButton("##nav", ImVec2(width, h)));
  if (selected || ImGui::IsItemHovered())
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), selected ? kCard : IM_COL32(255, 255, 255, 6), 6);
  if (selected) dl->AddRectFilled(ImVec2(p.x, p.y + 14), ImVec2(p.x + 5, p.y + h - 14), kAccent, 3);
  ImFont* f = selected ? fonts_.bold : fonts_.regular;
  draw_text(dl, f, ImVec2(p.x + 26, p.y + (h - f->FontSize) * 0.5f), selected ? IM_COL32_WHITE : kText, label);
  advance_to(p.x, p.y + h + 4);
  ImGui::PopID();
  return clicked;
}

bool Panel::button(const char* label, bool primary, float width, bool danger) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const ImVec2 ts = text_size(fonts_.bold, label);
  const float w = width > 0 ? width : ts.x + 64, h = 60.0f;
  const bool clicked = interact(ImGui::InvisibleButton("##btn", ImVec2(w, h)));
  const bool hover = ImGui::IsItemHovered();
  const ImU32 bg = danger ? (hover ? kDangerHover : kDanger)
                   : primary ? (hover ? kAccentHover : kAccent)
                             : (hover ? kButtonHover : kButton);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, 6);
  draw_text(dl, fonts_.bold, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), IM_COL32_WHITE, label);
  ImGui::PopID();
  return clicked;
}

bool Panel::switch_row(const char* label, const char* desc, bool on) {
  ImGui::PushID(label);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x, h = 104.0f;
  const bool clicked = interact(ImGui::InvisibleButton("##switch", ImVec2(w, h)));
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::IsItemHovered() ? kCardHover : kCard, 8);
  draw_text(dl, fonts_.bold, ImVec2(p.x + 24, p.y + 18), kText, label);
  draw_text(dl, fonts_.small, ImVec2(p.x + 24, p.y + 26 + fonts_.bold->FontSize), kDim, desc, w - 160);
  toggle_switch(ImVec2(p.x + w - 24, p.y + h * 0.5f), on);
  advance_to(p.x, p.y + h + 4);
  ImGui::PopID();
  return clicked;
}

bool Panel::option_card(const char* title, const char* desc, bool selected, bool dim, float width, float height) {
  ImGui::PushID(title);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool clicked = interact(ImGui::InvisibleButton("##card", ImVec2(width, height)));
  const float a = dim ? 0.5f : 1.0f;
  dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::IsItemHovered() ? kCardHover : kCard, 8);
  if (selected) dl->AddRect(p, ImVec2(p.x + width, p.y + height), fade(kAccent, a), 8, 0, 3.0f);
  draw_text(dl, fonts_.bold, ImVec2(p.x + 22, p.y + 18), fade(selected ? IM_COL32_WHITE : kText, a), title);
  draw_text(dl, fonts_.small, ImVec2(p.x + 22, p.y + 26 + fonts_.bold->FontSize), fade(kDim, a), desc, width - 44);
  ImGui::PopID();
  return clicked;
}

void Panel::page_title(const char* title, const char* subtitle) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  draw_text(dl, fonts_.title, p, IM_COL32_WHITE, title);
  float y = p.y + fonts_.title->FontSize + 8;
  if (subtitle) {
    const float wrap = ImGui::GetContentRegionAvail().x;
    draw_text(dl, fonts_.small, ImVec2(p.x, y), kDim, subtitle, wrap);
    y += text_size(fonts_.small, subtitle, wrap).y + 4;
  }
  advance_to(p.x, y + 16);
}

void Panel::section(const char* title) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  draw_text(ImGui::GetWindowDrawList(), fonts_.bold, ImVec2(p.x, p.y + 34), kDim, title);
  advance_to(p.x, p.y + 34 + fonts_.bold->FontSize + 14);
}

void Panel::note(const char* text, ImU32 colour) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float wrap = ImGui::GetContentRegionAvail().x;
  draw_text(ImGui::GetWindowDrawList(), fonts_.small, p, colour ? colour : kDim, text, wrap);
  advance_to(p.x, p.y + text_size(fonts_.small, text, wrap).y + 20);
}

void Panel::command_row(const char* cmd, const char* desc) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float h = 16.0f + fonts_.bold->FontSize + 6.0f + fonts_.small->FontSize + 18.0f;
  draw_text(dl, fonts_.bold, ImVec2(p.x, p.y + 16), kAccent, cmd);
  draw_text(dl, fonts_.small, ImVec2(p.x, p.y + 22 + fonts_.bold->FontSize), kDim, desc, w);
  dl->AddLine(ImVec2(p.x, p.y + h - 0.5f), ImVec2(p.x + w, p.y + h - 0.5f), kLine, 1.0f);
  advance_to(p.x, p.y + h);
}

void Panel::code_block(const std::string& text) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const ImVec2 ts = text_size(fonts_.small, text.c_str(), w - 48);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + ts.y + 44), kCard, 8);
  draw_text(dl, fonts_.small, ImVec2(p.x + 24, p.y + 22), kText, text.c_str(), w - 48);
  advance_to(p.x, p.y + ts.y + 44 + 20);
}

void Panel::about_card(const char* name, const std::string& version_line) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float h = 28 + fonts_.bold->FontSize + 8 + 2 * (fonts_.small->FontSize + 6) + 22;
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), kCard, 8);
  float y = p.y + 28;
  draw_text(dl, fonts_.bold, ImVec2(p.x + 28, y), IM_COL32_WHITE, name);
  y += fonts_.bold->FontSize + 8;
  draw_text(dl, fonts_.small, ImVec2(p.x + 28, y), kDim, version_line.c_str());
  y += fonts_.small->FontSize + 6;
  draw_text(dl, fonts_.small, ImVec2(p.x + 28, y), kDim, "Developer: HresTonoseZ");
  advance_to(p.x, p.y + h + 4);
}

// Steam-style scrolling: press on empty space and drag up or down; a flick
// keeps coasting. Call inside the scrolling child, after its items.
void Panel::drag_scroll() {
  ImGuiIO& io = ImGui::GetIO();
  const float dt = std::max(io.DeltaTime, 1e-3f);
  if (ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered()) {
    dragging_ = true;
    scroll_vel_ = 0;
  }
  if (dragging_) {
    if (ImGui::IsMouseDown(0)) {
      const float dy = io.MouseDelta.y;
      ImGui::SetScrollY(ImGui::GetScrollY() - dy);
      scroll_vel_ = 0.6f * scroll_vel_ + 0.4f * (-dy / dt);
    } else {
      dragging_ = false;
    }
  } else if (std::fabs(scroll_vel_) > 30.0f) {
    const float y = ImGui::GetScrollY() + scroll_vel_ * dt;
    ImGui::SetScrollY(y);
    scroll_vel_ *= std::exp(-dt * 5.0f);
    if (y <= 0.0f || y >= ImGui::GetScrollMaxY()) scroll_vel_ = 0;
  } else {
    scroll_vel_ = 0;
  }
}

// ----------------------------------------------------------------- pages --

void Panel::draw_sidebar(float width, float height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 o = ImGui::GetCursorScreenPos();
  dl->AddRectFilled(o, ImVec2(o.x + width, o.y + height), kSide);

  const float pad = 28.0f, inner = width - 2 * pad;
  draw_text(dl, fonts_.title, ImVec2(o.x + pad, o.y + 36), IM_COL32_WHITE, "FrameHands");

  int level = 0;
  const std::string status = status_line(&level);
  float y = o.y + 44 + fonts_.title->FontSize;
  const ImU32 dot = level == 1 ? kGreen : level == 2 ? kWarn : kDim;
  dl->AddCircleFilled(ImVec2(o.x + pad + 8, y + fonts_.small->FontSize * 0.5f + 1), 7, dot, 16);
  draw_text(dl, fonts_.small, ImVec2(o.x + pad + 26, y), level == 2 ? kWarn : kText, status.c_str(), inner - 26);
  y += text_size(fonts_.small, status.c_str(), inner - 26).y + 6;
  const char* vr = !st_.valid ? "" : st_.steamvr ? "SteamVR running" : "SteamVR not running";
  draw_text(dl, fonts_.small, ImVec2(o.x + pad, y), kDim, vr, inner);

  advance_to(o.x + pad - 8, y + fonts_.small->FontSize + 30);
  for (int i = 0; i < page_count(); ++i)
    if (nav_item(kPages[i], page_ == i, inner + 16)) page_ = i;

  // Master switch pinned to the bottom of the sidebar.
  const float by = o.y + height - 120;
  dl->AddLine(ImVec2(o.x + pad, by), ImVec2(o.x + width - pad, by), kLine, 1.0f);
  ImGui::SetCursorScreenPos(ImVec2(o.x + pad, by + 12));
  if (interact(ImGui::InvisibleButton("##master", ImVec2(inner, 96)))) set_enabled(!enabled_);
  draw_text(dl, fonts_.bold, ImVec2(o.x + pad, by + 24), kText, "Hand tracking");
  draw_text(dl, fonts_.small, ImVec2(o.x + pad, by + 30 + fonts_.bold->FontSize), kDim, enabled_ ? "on" : "off");
  toggle_switch(ImVec2(o.x + width - pad, by + 60), enabled_);
  advance_to(o.x, o.y + height);
}

void Panel::page_home() {
  page_title("Home", "Hand tracking for the Steam Frame: your hands in SteamVR and in games. A left fist opens Steam, "
                     "you point by looking and pinch with the right hand to click (Gestures).");
  if (switch_row("Start with the headset",
                 "This window opens when SteamVR starts. Tracking runs while the window is open; closing it "
                 "stops tracking until the next start.",
                 autostart_))
    set_autostart(!autostart_);
  ImGui::Dummy(ImVec2(1, 12));
  sleep_settings();

  if (st_.valid && st_.restart_needed) {
    section("SteamVR");
    note(enabled_ ? "SteamVR loads the camera tap and the hand driver when it starts. Restart it once to start "
                    "hand tracking; the headset shows the loading screen for a few seconds."
                  : "The camera tap and the hand driver stay in SteamVR until it restarts.",
         kWarn);
    if (now_s_ < confirm_restart_until_s_) {
      if (button("Confirm restart", true)) {
        confirm_restart_until_s_ = 0;
        restart_steamvr();
      }
      ImGui::SameLine(0, 16);
      if (button("Cancel", false)) confirm_restart_until_s_ = 0;
    } else if (button("Restart SteamVR", true)) {
      confirm_restart_until_s_ = now_s_ + 5.0;
    }
  }

  section("Tracking models");
  const bool building = st_.models_building || now_s_ - model_build_started_s_ < 5.0;
  if (building) {
    note("Building UmeTrack's models on the headset: a few minutes, ~1 GB downloaded the first time and deleted "
         "afterwards. Tracking switches to them when it is done.",
         kWarn);
  } else if (st_.umetrack_models) {
    note("UmeTrack's models are built: the tracker uses UmeTrack, with MediaPipe finding the hands.", kGreen);
  } else {
    note("UmeTrack's models are not built yet, so hands are tracked with MediaPipe alone (less accurate). "
         "They are built from Meta's public UmeTrack release on the headset: a few minutes, ~1 GB downloaded "
         "and deleted afterwards. UmeTrack is for non-commercial use only (CC BY-NC 4.0).");
    if (button("Build UmeTrack's models", true)) start_model_build();
  }

  ImGui::Dummy(ImVec2(1, 20));
  note("Hand tracking reads the cameras through camtap, a small library in SteamVR's camera service. It only "
       "reads the frames: the camera mode, the IR light and SteamVR's settings are left as they are.");
}

void Panel::page_hands() {
  page_title("Hands", "The hand you see in the SteamVR dashboard and while no game draws its own. Games draw their "
                      "own hands from the same tracking.");
  const float avail = ImGui::GetContentRegionAvail().x;
  const int cols = 3;
  const float gap = 20.0f, cw = (avail - gap * (cols - 1)) / cols, ch = 150.0f;
  const ImVec2 start = ImGui::GetCursorScreenPos();
  int i = 0;
  const char* picked = nullptr;
  for (const HandLook& l : kLooks) {
    ImGui::SetCursorScreenPos(ImVec2(start.x + (i % cols) * (cw + gap), start.y + (i / cols) * (ch + gap)));
    if (option_card(l.title, l.desc, hand_model_ == l.name, !enabled_, cw, ch)) picked = l.name;
    ++i;
  }
  advance_to(start.x, start.y + ((i + cols - 1) / cols) * (ch + gap));
  if (picked) set_hand_model(picked);

  ImGui::Dummy(ImVec2(1, 20));
  bool builtin = false;
  for (const HandLook& l : kLooks) builtin = builtin || hand_model_ == l.name;
  if (!builtin && !hand_model_.empty())
    note(("Your own model is in use: " + hand_model_ + " (~/.local/share/framehands/user/hands/).").c_str(), kGreen);
  note("Switches at once. Hands from UmeFrame: Ultraleap's GenericHand (Apache-2.0) for Ghost and Solid, Valve's VR "
       "glove (BSD-3) for the glove. Your own rigged hand: put <name>.glb in ~/.local/share/framehands/user/hands/ "
       "and run: framehands hands <name>.");
}

void Panel::gesture_card(const fht::GestureShape& g, const char* title, const char* how, const char* what,
                         const char* chip, ImU32 chip_colour, const fht::GestureShape* first) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float pic_w = std::min(300.0f, w * 0.34f), pic_h = 190.0f;
  const float tx = p.x + 20 + pic_w + 32, tw = p.x + w - 28 - tx;
  float th = 24 + fonts_.bold->FontSize + 10 + text_size(fonts_.small, how, tw).y + 12 + text_size(fonts_.small, what, tw).y + 24;
  if (chip) th += fonts_.small->FontSize + 26;
  const float h = std::max(pic_h + 40, th);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), kCard, 10);
  // The picture, with a soft spotlight behind the hands.
  const ImVec2 a(p.x + 20, p.y + (h - pic_h) * 0.5f), b(a.x + pic_w, a.y + pic_h);
  dl->AddRectFilled(a, b, IM_COL32(15, 17, 21, 255), 10);
  const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
  for (int i = 6; i >= 1; --i) dl->AddCircleFilled(c, pic_h * 0.09f * i, IM_COL32(26, 159, 255, 5), 48);
  if (first) {
    // First pose, an arrow, then the second.
    const float u = std::min(pic_w / 15.0f, pic_h / 12.0f);
    const float dx = pic_w * 0.25f;
    draw_gesture(dl, ImVec2(c.x - dx, c.y + u * 0.9f), u, *first, 1.0f, kAccent);
    draw_gesture(dl, ImVec2(c.x + dx, c.y + u * 0.9f), u, g, 1.0f, kAccent);
    const float ay = c.y, ax0 = c.x - u * 1.1f, ax1 = c.x + u * 1.1f;
    dl->AddLine(ImVec2(ax0, ay), ImVec2(ax1, ay), kAccent, 3.0f);
    dl->AddTriangleFilled(ImVec2(ax1 + u * 0.5f, ay), ImVec2(ax1 - u * 0.1f, ay - u * 0.4f),
                          ImVec2(ax1 - u * 0.1f, ay + u * 0.4f), kAccent);
  } else {
    const float u = g.hands == 2 ? std::min(pic_w / 14.5f, pic_h / 11.5f) : pic_h / 10.0f;
    draw_gesture(dl, ImVec2(c.x, c.y + u * 0.9f), u, g, 1.0f, kAccent);
  }
  // What it is and what it does.
  float y = p.y + 24;
  draw_text(dl, fonts_.bold, ImVec2(tx, y), IM_COL32_WHITE, title);
  y += fonts_.bold->FontSize + 10;
  if (chip) {
    const ImVec2 ts = text_size(fonts_.small, chip);
    dl->AddRectFilled(ImVec2(tx, y), ImVec2(tx + ts.x + 44, y + ts.y + 12), fade(chip_colour, 0.16f), (ts.y + 12) * 0.5f);
    dl->AddCircleFilled(ImVec2(tx + 18, y + (ts.y + 12) * 0.5f), 6, chip_colour, 16);
    draw_text(dl, fonts_.small, ImVec2(tx + 32, y + 6), chip_colour, chip);
    y += ts.y + 12 + 14;
  }
  draw_text(dl, fonts_.small, ImVec2(tx, y), kText, how, tw);
  y += text_size(fonts_.small, how, tw).y + 12;
  draw_text(dl, fonts_.small, ImVec2(tx, y), kDim, what, tw);
  advance_to(p.x, p.y + h + 16);
}

void Panel::sleep_settings() {
  const bool sleep_on = sleep_enabled_ && enabled_;
  gesture_card(fht::triangle_shape(), "Sleep",
               "A triangle with both hands: thumb on thumb, index on index, the other fingers straight.",
               "Hold it for a second: your hands go away and tracking runs only a few times a second, so the headset "
               "stays cooler (typing at a PC, watching something). The triangle again brings them back.",
               !sleep_on ? "Off" : st_.asleep ? "Asleep now" : "Awake", !sleep_on ? kDim : st_.asleep ? kAccent : kGreen);
  if (switch_row("Sleep gesture", "Off: tracking never sleeps.", sleep_enabled_)) {
    sleep_enabled_ = !sleep_enabled_;
    local_until_s_ = now_s_ + 6.0;
    api_->run({"gestures", "sleep", sleep_enabled_ ? "on" : "off"});
    toast(sleep_enabled_ ? "Sleep gesture on" : "Sleep gesture off");
  }
  section("Sleep without hands");
  note("No hand in view (and no controller in a hand) for this long: tracking goes to sleep by itself, and wakes as "
       "soon as a hand is back. (Sleep by the triangle still waits for the triangle.)");
  {
    struct Choice {
      int s;
      const char* title;
    };
    static const Choice kChoices[] = {{0, "Never"}, {15, "15 s"}, {30, "30 s"}, {60, "1 min"}, {120, "2 min"}, {300, "5 min"}};
    constexpr int n = static_cast<int>(sizeof(kChoices) / sizeof(kChoices[0]));
    const float avail = ImGui::GetContentRegionAvail().x, gap = 12.0f, cw = (avail - gap * (n - 1)) / n, ch = 64.0f;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    int picked = -1;
    for (int i = 0; i < n; ++i) {
      ImGui::SetCursorScreenPos(ImVec2(start.x + i * (cw + gap), start.y));
      if (option_card(kChoices[i].title, "", sleep_after_s_ == kChoices[i].s, !sleep_on, cw, ch)) picked = i;
    }
    ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + ch + 8));
    ImGui::Dummy(ImVec2(1, 1));
    if (picked >= 0 && sleep_enabled_ && kChoices[picked].s != sleep_after_s_) {
      sleep_after_s_ = kChoices[picked].s;
      local_until_s_ = now_s_ + 6.0;
      api_->run({"gestures", "sleep-after", std::to_string(sleep_after_s_)});
      toast(sleep_after_s_ ? std::string("Sleep after ") + kChoices[picked].title + " without hands"
                           : std::string("Never sleeps by itself"));
    }
  }
}

void Panel::page_gestures() {
  page_title("Gestures", "What your hands do in SteamVR. The left hand's start with the open palm towards you, so they don't "
                         "fire by chance; nothing else your hands do clicks anything.");
  if (switch_row("Gestures", "Off: your hands are shown and nothing more, no pointer and no clicks.", gestures_on_)) {
    gestures_on_ = !gestures_on_;
    local_until_s_ = now_s_ + 6.0;
    api_->run({"gestures", gestures_on_ ? "on" : "off"});
    toast(gestures_on_ ? "Gestures on" : "Gestures off");
  }
  ImGui::Dummy(ImVec2(1, 12));
  gesture_card(fht::pinch_shape(), "Click",
               "Right hand: pinch (thumb on index) and let go quickly.",
               "A click where the dot is (SteamVR's head pointer, a dot where you look, as with the headset's side "
               "button). Works while the Steam menu is open.");
  gesture_card(fht::pinch_shape(), "Hold and drag",
               "Right hand: pinch and keep pinching.",
               "Holds the click until you let go: drag by looking. Meanwhile a left pinch held is a second hold for "
               "apps that use it (the virtual desktop turns and moves what you carry with it).");
  const fht::GestureShape palm = fht::palm_shape();
  gesture_card(fht::fist_shape(), "Steam menu",
               "Left hand: open palm towards you, then a fist towards you, within a second.",
               "Opens the dashboard (with the head pointer, as the side button does) or closes it, as the "
               "controller's Steam button.", nullptr, 0, &palm);
  gesture_card(fht::ok_shape(), "Passthrough",
               "Left hand: open palm towards you, then the OK sign (thumb on index, the other fingers straight).",
               "Passthrough on. Again: off.", nullptr, 0, &palm);
  gesture_card(fht::open_hands_shape(), "Recenter",
               "Both hands open, palms towards you.",
               "Hold them a bit over a second (SteamVR shows its recenter ring), then lower them: the view recenters where "
               "you look, as with the Steam button's long press.");
}

void Panel::page_developers() {
  page_title("Developers", "Control FrameHands from your own apps and scripts. Every command prints one JSON object.");
  section("Commands");
  command_row("framehands status", "Current state");
  command_row("framehands enable · disable · toggle", "Turn hand tracking on or off; nothing is uninstalled");
  command_row("framehands autostart on · off", "Open the window (and so tracking) when SteamVR starts");
  command_row("framehands hands ghost", "The hand you see: off, capsules, ghost, solid, glove");
  command_row("framehands restart-steamvr", "Restart SteamVR: loads or unloads the camera tap and the driver");
  command_row("framehands gestures on · off", "Gestures in SteamVR on or off (the pointer, clicks, OK, palms)");
  command_row("framehands gestures sleep on · off", "The sleep triangle on or off");
  command_row("framehands gestures sleep-after 30", "Seconds without hands before tracking sleeps (0 = never)");
  command_row("framehands restart", "Restart the tracker (after changing handtracking.conf's backend)");
  command_row("framehands models build", "Build UmeTrack's models on the headset (a few minutes)");
  command_row("framehands update [--install]", "Check GitHub releases for a newer version, or install it");
  command_row("framehands rollback", "Go back to the version before the last update");
  ImGui::Dummy(ImVec2(1, 16));
  note("Path: ~/.local/bin/framehands. Settings: ~/.local/share/framehands/user/handtracking.conf "
       "(tracker) and driver.txt (SteamVR driver). Exit code 0 on success, 1 on error (see \"error\"), 2 on bad usage. "
       "Add --pretty for indented JSON. Changes made here show up in the window at once.");
  section("status, right now");
  code_block(st_.json.empty() ? std::string("(no answer yet)") : st_.json);
}

// The version kept in app.previous/ by the installer for a rollback ("" if none).
// The program runs from ~/.local/share/<app>/app, so it is next to exe_dir.
static std::string previous_version(const std::string& exe_dir) {
  std::ifstream f(exe_dir + "/../app.previous/VERSION");
  std::string v;
  std::getline(f, v);
  while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
  return v;
}

void Panel::page_about() {
  page_title("About");
  const std::string commit = short_sha(fh::kCommit);
  about_card("FrameHands", std::string("Version ") + fh::kVersion + (commit.empty() ? "" : " · build " + commit));

  section("Updates");
  const bool checking = upd_.state == UpdateInfo::State::Checking;
  std::string text = "Get the newest release from GitHub.";
  ImU32 colour = 0;
  if (checking)
    text = "Checking GitHub...";
  else if (upd_.state == UpdateInfo::State::Done && !upd_.ok)
    text = upd_.error, colour = kWarn;
  else if (upd_.state == UpdateInfo::State::Done && upd_.available)
    text = "A new version is available: " + upd_.latest, colour = kGreen;
  else if (upd_.state == UpdateInfo::State::Done)
    text = "You have the newest version.";
  note(text.c_str(), colour);
  if (updating_) {
    draw_update_progress();
  } else if (upd_.state == UpdateInfo::State::Done && upd_.ok && upd_.available) {
    if (button("Update now", true)) start_update();
  } else if (button(checking ? "Checking..." : "Check for updates", false) && !checking) {
    api_->check_update();
    upd_.state = UpdateInfo::State::Checking;
  }
  // The PC follows this headset's version by itself: its driver updates when told (see engine/src/common/pc_link.h).
  if (!st_.pc_address.empty()) {
    section("This PC");
    const std::string mine = fh::kVersion;
    // The PC updater's last word: "downloading 0.3.0 45", "installing 0.3.0", "ready 0.3.0", "failed 0.3.0 why".
    std::string word, ver, rest;
    {
      const std::string& u = st_.pc_update;
      const size_t a = u.find(' '), b = a == std::string::npos ? a : u.find(' ', a + 1);
      word = u.substr(0, a);
      if (a != std::string::npos) ver = u.substr(a + 1, b == std::string::npos ? b : b - a - 1);
      if (b != std::string::npos) rest = u.substr(b + 1);
    }
    std::string line;
    ImU32 c = 0;
    if (word == "downloading" || word == "installing") {
      line = "Updating FrameHands on the PC (" + st_.pc_address + ") to " + ver + "..." +
             (word == "downloading" && !rest.empty() ? " " + rest + "%" : "");
    } else if (st_.pc_installed == mine && st_.pc_running != mine) {
      line = "The PC (" + st_.pc_address + ") has " + mine + " now: restart SteamVR on the PC to use it (SteamVR asks).";
      c = kGreen;
    } else if (st_.pc_installed == mine) {
      line = "The PC (" + st_.pc_address + ") has the same version, " + mine + ". It follows this headset's updates.";
    } else if (word == "failed") {
      line = "Could not update the PC (" + st_.pc_address + ") to " + mine + ": " + rest +
             ". It tries again in a few minutes, or run Install.bat --pc-only on the PC.";
      c = kWarn;
    } else {
      line = "The PC (" + st_.pc_address + ") has " + st_.pc_installed + "; asking it to install " + mine + "...";
    }
    note(line.c_str(), c);
  }
  const std::string previous = previous_version(exe_dir_);
  if (!previous.empty()) {
    section("Rollback");
    note(("Version " + previous + " is kept from before the last update. Going back closes this window and "
          "opens it again.").c_str());
    if (button(("Go back to " + previous).c_str(), false)) {
      const std::string cmd = "setsid '" + exe_dir_ + "/framehands' rollback >/dev/null 2>&1 < /dev/null &";
      if (std::system(cmd.c_str()) == 0)
        quit_ = true;
      else
        toast("Could not start the rollback");
    }
  }

  section("Built on");
  note("UmeFrame by Minty and Lumince (MIT): the camera tap, the tracker and the SteamVR driver. "
       "UmeTrack by Meta (CC BY-NC 4.0, non-commercial use only): the tracking network, built on the headset "
       "and never shipped. MediaPipe by Google (Apache-2.0): finds the hands. ncnn (BSD-3), ONNX Runtime (MIT), "
       "OpenVR (BSD-3). Hands: Ultraleap's GenericHand (Apache-2.0), Valve's VR glove (BSD-3), stb_image (MIT).");

  section("Uninstall");
  note("Removes FrameHands and everything it set up (the camera tap, the SteamVR driver, the tracker, the "
       "built models) and restarts SteamVR if they were loaded.");
  if (now_s_ < confirm_uninstall_until_s_) {
    if (button("Confirm uninstall", false, 0, true)) {
      const std::string script = exe_dir_ + "/uninstall.sh";
      // In a scope of its own: the uninstaller closes this window, and systemd would stop it with the window.
      const std::string cmd = "{ if command -v systemd-run >/dev/null; then systemd-run --user --scope --collect "
                              "--quiet -- bash '" + script + "'; else setsid bash '" + script +
                              "'; fi; } >/dev/null 2>&1 < /dev/null &";
      if (access(script.c_str(), R_OK) == 0 && std::system(cmd.c_str()) == 0)
        quit_ = true;
      else
        toast("Could not start the uninstaller");
      confirm_uninstall_until_s_ = 0;
    }
    ImGui::SameLine(0, 16);
    if (button("Cancel", false)) confirm_uninstall_until_s_ = 0;
  } else if (button("Uninstall", false)) {
    confirm_uninstall_until_s_ = now_s_ + 5.0;
  }
}

void Panel::draw() {
  ImGuiIO& io = ImGui::GetIO();
  hovered_now_ = 0;
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(16, 0));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kBg));
  ImGui::Begin("FrameHands", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoScrollWithMouse);

  const float sidebar_w = io.DisplaySize.x < 1100.0f ? 300.0f : 380.0f;
  draw_sidebar(sidebar_w, io.DisplaySize.y);

  ImGui::SetCursorScreenPos(ImVec2(sidebar_w, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(56, 44));
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::BeginChild("content", ImVec2(io.DisplaySize.x - sidebar_w, io.DisplaySize.y),
                    ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);
  switch (page_) {
    case 0: page_home(); break;
    case 1: page_hands(); break;
    case 2: page_gestures(); break;
    case 3: page_developers(); break;
    default: page_about(); break;
  }
  ImGui::Dummy(ImVec2(1, 40));
  drag_scroll();
  ImGui::EndChild();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();

  if (!toast_.empty() && now_s_ < toast_until_s_) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 ts = text_size(fonts_.regular, toast_.c_str());
    const ImVec2 a(io.DisplaySize.x - ts.x - 80, io.DisplaySize.y - ts.y - 70);
    dl->AddRectFilled(a, ImVec2(a.x + ts.x + 48, a.y + ts.y + 32), kCardHover, 8);
    draw_text(dl, fonts_.regular, ImVec2(a.x + 24, a.y + 16), kText, toast_.c_str());
  }

  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);

  if (!preview_) save_ui();
  if (hovered_now_ && hovered_now_ != hovered_last_) feedback(Feedback::Hover);
  hovered_last_ = hovered_now_;
}

bool Panel::interact(bool pressed) {
  if (ImGui::IsItemHovered()) hovered_now_ = ImGui::GetItemID();
  return pressed;
}

// ------------------------------------------------------------------ tick --

bool Panel::tick(double now_s) {
  now_s_ = now_s;
  bool redraw = dragging_ || scroll_vel_ != 0.0f;  // keep coasting
  if (updating_ && now_s >= update_read_s_ + 0.2) {
    update_read_s_ = now_s;
    std::string p;
    {
      std::ifstream f(update_progress_file());
      std::getline(f, p);
    }
    if (p != update_progress_) {
      update_progress_ = p;
      redraw = true;
    }
    if (p.rfind("failed ", 0) == 0) {
      updating_ = false;
      toast("Update failed: " + p.substr(7), 8.0);
    }
  }

  const unsigned g = api_->generation();
  if (g != seen_gen_) {
    seen_gen_ = g;
    st_ = api_->status();
    upd_ = api_->update_info();
    redraw = true;
    if (!st_.error.empty() && st_.error != last_error_) toast("Error: " + st_.error, 5.0);
    last_error_ = st_.error;
    // Follow the real state (also changes made by other programs through the API),
    // unless the user just changed something that is still on its way.
    if (st_.valid && now_s >= local_until_s_ && !api_->busy()) {
      enabled_ = st_.enabled;
      autostart_ = st_.autostart;
      hand_model_ = st_.hand_model;
      sleep_enabled_ = st_.sleep_enabled;
      sleep_after_s_ = st_.sleep_after_s;
      gestures_on_ = st_.gestures_on;
    }
  }
  if (!toast_.empty() && now_s >= toast_until_s_) {
    toast_.clear();
    redraw = true;
  }
  if (confirm_uninstall_until_s_ > 0 && now_s >= confirm_uninstall_until_s_) {
    confirm_uninstall_until_s_ = 0;
    redraw = true;
  }
  return redraw;
}
