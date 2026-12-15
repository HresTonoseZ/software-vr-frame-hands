// The FrameHands window (Dear ImGui, styled after the Steam Frame UI; the same
// look, layout and widgets as FrameFX).
#pragma once

#include <functional>
#include <string>

#include "api_client.h"
#include "gestures/gesture_shape.h"
#include "imgui.h"

struct UiFonts {
  ImFont* regular = nullptr;
  ImFont* bold = nullptr;
  ImFont* title = nullptr;
  ImFont* small = nullptr;
};

class Panel {
 public:
  enum class Feedback { Hover, Step, Edge };

  Panel(ApiClient* api, const UiFonts& fonts, std::string exe_dir);

  void set_feedback(std::function<void(Feedback)> f) { feedback_ = std::move(f); }
  void draw();
  // Picks up API answers. Returns true if the window should be redrawn.
  bool tick(double now_s);
  bool wants_quit() const { return quit_; }

  void set_page(int page) { page_ = page; }
  // Snapshots: show the state as an open window would have it (applied).
  void set_preview(bool on) { preview_ = on; }
  static int page_count();

 private:
  void draw_sidebar(float width, float height);
  void page_home();
  void page_hands();
  void page_gestures();
  void gesture_recorder();  // the "Change gesture" steps on the Gestures page
  // A gesture drawn as hands (seen from behind, fingers up), in a dark rounded box.
  void gesture_picture(const fht::GestureShape& g, ImVec2 size, bool live);
  void page_developers();
  void page_about();

  // Widgets (as in FrameFX). Each returns true when clicked / changed.
  bool nav_item(const char* label, bool selected, float width);
  bool button(const char* label, bool primary, float width = 0, bool danger = false);
  bool switch_row(const char* label, const char* desc, bool on);
  bool option_card(const char* title, const char* desc, bool selected, bool dim, float width, float height);
  void page_title(const char* title, const char* subtitle = nullptr);
  void section(const char* title);
  void note(const char* text, ImU32 colour = 0);
  void command_row(const char* cmd, const char* desc);
  void code_block(const std::string& text);
  void about_card(const char* name, const std::string& version_line);
  void toggle_switch(ImVec2 right_centre, bool on);
  bool interact(bool pressed);
  void drag_scroll();
  void feedback(Feedback f) {
    if (feedback_) feedback_(f);
  }

  void set_enabled(bool on);
  void set_hand_model(const std::string& name);
  void start_model_build();
  void restart_steamvr();
  void set_autostart(bool on);
  void start_recording(int hands);
  void read_recording();
  void save_ui();  // remembers the open page
  void start_update();
  void draw_update_progress();
  std::string update_progress_file() const;
  void toast(const std::string& text, double seconds = 3.0);
  std::string status_line(int* level) const;  // level: 0 off, 1 ok, 2 warning

  ApiClient* api_;
  UiFonts fonts_;
  std::string exe_dir_;
  UiStatus st_;
  UpdateInfo upd_;
  unsigned seen_gen_ = 0;
  int page_ = 0;
  bool quit_ = false;
  bool preview_ = false;

  // The user's choice, shown at once; replaced by the API's answer once it arrives.
  bool enabled_ = false;
  bool autostart_ = false;
  std::string hand_model_;
  int saved_page_ = -1;
  double local_until_s_ = 0;
  double autostart_tap_until_s_ = 0;

  std::function<void(Feedback)> feedback_;
  unsigned hovered_now_ = 0, hovered_last_ = 0;

  // Drag scrolling (press on empty space and drag, like Steam; flicks coast).
  bool dragging_ = false;
  float scroll_vel_ = 0;

  double confirm_uninstall_until_s_ = 0;
  double confirm_restart_until_s_ = 0;
  double model_build_started_s_ = -100;
  double next_apply_s_ = 0;
  std::string last_error_;
  std::string toast_;
  double toast_until_s_ = 0;
  bool updating_ = false;  // the updater runs: About shows its progress
  std::string update_progress_;
  double update_read_s_ = 0;
  double now_s_ = 0;

  // Gestures page.
  fht::GestureShape sleep_shape_;     // the gesture in use (read with the status)
  bool sleep_enabled_ = true;
  enum class Rec { None, Choose, Recording, Done, Failed } rec_ = Rec::None;
  int rec_hands_ = 2;
  double rec_started_s_ = 0, rec_read_s_ = 0;
  std::string rec_state_;             // "waiting", "only-one", "holding 40", "done", "failed ..."
  fht::GestureShape rec_shape_;       // what the cameras see now, or the recorded result
};
