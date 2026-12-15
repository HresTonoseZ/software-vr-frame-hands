// FrameHands core: turns hand tracking on the Steam Frame on and off.
//
// Hand tracking is three pieces, all in the user's home (nothing on the
// read-only system partition, SteamVR's own settings untouched):
//   camtap   a small library loaded into SteamVR's camera service (XRService)
//            through a systemd drop-in; it only reads the camera frames
//   tracker  framehands-tracker, a systemd user service: camera frames ->
//            hand poses (UmeTrack, MediaPipe finding the hands)
//   driver   driver_framehands, a SteamVR driver registered in openvrpaths:
//            hand poses -> SteamVR hands, pinch input, the laser
// camtap and the driver are loaded when SteamVR starts, so turning tracking on
// or off takes a SteamVR restart for them; the tracker starts and stops at once.
#pragma once

#include <string>

#include <nlohmann/json.hpp>

#include "common/gesture_files.h"
#include "gestures/gesture_shape.h"

namespace fh {

#ifndef FRAMEHANDS_VERSION
#define FRAMEHANDS_VERSION "0.0.0"
#endif
#ifndef FRAMEHANDS_COMMIT
#define FRAMEHANDS_COMMIT ""
#endif
#ifndef FRAMEHANDS_REPO
#define FRAMEHANDS_REPO ""
#endif
constexpr const char* kVersion = FRAMEHANDS_VERSION;  // project(VERSION) in CMakeLists.txt
constexpr const char* kCommit = FRAMEHANDS_COMMIT;    // source commit of this build (CI)
constexpr const char* kRepo = FRAMEHANDS_REPO;        // owner/name on GitHub

constexpr const char* kTrackerUnit = "framehands-tracker.service";

// What the user wants. Stored in ~/.local/share/framehands/user/config.json.
struct Config {
  bool enabled = false;
  bool autostart = false;  // the tracker starts with SteamVR (while enabled), not only while the window is open
};

struct Status {
  Config cfg;
  bool installed = true;          // the program files are in app/
  bool steamvr_running = false;
  bool camtap_on = false;         // the drop-in is there (loaded at SteamVR's next start)
  bool camtap_loaded = false;     // camtap runs in XRService now
  bool driver_registered = false;
  bool driver_loaded = false;     // vrserver has the driver loaded now
  bool tracker_running = false;
  std::string tracker_model;      // the model the tracker runs (umetrack / mediapipe), "" if not running
  bool umetrack_models = false;   // UmeTrack's models are built
  bool models_building = false;
  bool restart_needed = false;    // SteamVR must restart for camtap / the driver to follow cfg.enabled
  std::string hand_model;         // the hand you see (hand_model in driver.txt)
  bool handview_running = false;  // framehands-handview draws it now
  // The PC the Frame streams to, with FrameHands' PC driver, as the tracker last heard it (empty address: none).
  struct Pc {
    std::string address, running, installed, update, asked;  // asked: the version the PC was asked to install
  } pc;
};

// The hands framehands-handview can draw (hand_model in driver.txt), in the order the window shows them.
constexpr const char* kHandModels[] = {"off", "capsules", "ghost", "solid", "glove"};
constexpr const char* kDefaultHandModel = "ghost";
bool valid_hand_model(const std::string& name);

// Paths.
std::string home();
std::string data_dir();      // ~/.local/share/framehands
std::string program_dir();   // .../app (replaced as a whole on update)
std::string config_dir();    // .../user (settings and built models, survive updates)
std::string logs_dir();      // .../logs
std::string config_file();   // .../user/config.json
std::string driver_dir();    // .../app/driver/framehands (registered with SteamVR)
std::string camtap_lib();    // .../app/lib/libframehands_camtap.so
std::string tracker_exe();   // .../app/framehands-tracker
std::string umetrack_dir();  // .../user/models/umetrack
std::string unit_dir();      // ~/.config/systemd/user
std::string dropin_file();   // .../steamvr.service.d/framehands-camtap.conf
std::string openvrpaths();   // ~/.config/openvr/openvrpaths.vrpath
std::string runtime_file(const char* name);  // /run/user/<uid>/<name>

// Files.
bool read_text_file(const std::string& path, std::string& out);
bool write_text_file_atomic(const std::string& path, const std::string& text);
bool make_dirs(const std::string& path);
bool file_exists(const std::string& path);

Config load_config();
bool save_config(const Config& c);

// The pieces, one by one (each is a no-op when already so).
bool camtap_set(bool on, std::string* err);
bool driver_set(bool on, std::string* err);
bool tracker_unit_set(bool on, std::string* err);  // the unit file (not whether it starts with SteamVR)
bool autostart_link(bool on, std::string* err);    // the autostart service that opens the window (follows cfg)
bool autostart_enabled();                          // it is on
void tracker_start();
void tracker_stop();
void tracker_restart();
bool tracker_running();
bool steamvr_running();
bool camtap_loaded();
bool driver_loaded();
bool driver_registered();
bool umetrack_models_built();
bool models_building();
// Copies the default handtracking.conf / driver.txt into user/ if they are missing.
void ensure_user_configs();
std::string driver_txt();  // .../user/driver.txt
// Reads / sets one "key = value" in driver.txt (the driver and the hand view reload it live).
std::string driver_setting(const std::string& key, const std::string& def);
bool set_driver_setting(const std::string& key, const std::string& value, std::string* err);
// The same for the tracker's handtracking.conf (the tracker reloads it within a second).
std::string tracker_conf();
std::string tracker_setting(const std::string& key, const std::string& def);
bool set_tracker_setting(const std::string& key, const std::string& value, std::string* err);

// The sleep gesture: the triangle, or one recorded from the cameras (engine/src/common/gesture_files.h).
struct SleepGestureInfo {
  bool enabled = true;    // sleep_gesture in handtracking.conf
  bool recorded = false;  // user/gestures/sleep.txt is in use (else the triangle)
  bool asleep = false;    // the tracker runs and sleeps now
  fht::GestureShape shape;  // the gesture in use
};
SleepGestureInfo sleep_gesture_info();
nlohmann::json sleep_gesture_json(const SleepGestureInfo& g);
// Asks the tracker to record a gesture (1 or 2 hands); it writes its progress for the window.
bool request_gesture_recording(int hands, std::string* err);
void cancel_gesture_recording();
bool save_recorded_gesture(std::string* err);  // the last recording becomes the sleep gesture
void reset_gesture();                          // back to the triangle

// Makes the headset match `c` and saves it. `run_tracker`: start the tracker
// now (the window is open, or autostart is on and SteamVR runs); false leaves
// it as autostart has it.
bool apply(const Config& c, bool run_tracker, std::string* err);
// Stops the tracker unless autostart keeps it (the window closed).
void release();
// Removes everything FrameHands set up outside its folder (uninstall).
bool remove_all(std::string* err);
// Restarts SteamVR (systemctl --user restart steamvr.service).
bool restart_steamvr(std::string* err);

Status status();
nlohmann::json status_json(const Status& s);

}  // namespace fh
