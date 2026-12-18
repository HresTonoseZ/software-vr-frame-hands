// The window talks to FrameHands only through its own command-line API
// (framehands status / enable / autostart ...), on a worker thread so the UI
// never waits on SteamVR. Other programs use exactly the same commands.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct UiStatus {
  bool valid = false;  // got an answer from the API at least once
  bool enabled = false;
  bool autostart = false;
  bool steamvr = false;
  bool restart_needed = false;  // SteamVR must restart to load / unload camtap and the driver
  bool tracker = false;         // the tracker runs
  std::string model;            // what it runs: umetrack | mediapipe ("" while starting)
  bool umetrack_models = false;
  bool models_building = false;
  std::string hand_model;  // the hand you see
  bool sleep_enabled = true;    // the sleep gesture is on
  bool asleep = false;          // tracking sleeps now
  int sleep_after_s = 30;       // no hands this long: tracking sleeps by itself (0 = never)
  bool gestures_on = true;      // gestures reach SteamVR (driver.txt gestures)
  // The PC the Frame streams to, with FrameHands' PC driver ("" address: none heard from).
  std::string pc_address, pc_running, pc_installed, pc_update, pc_asked;
  std::string json;   // last answer, pretty-printed
  std::string error;  // last command's error, empty if it worked
};

// Answer of `framehands update` (check for a newer build on GitHub).
struct UpdateInfo {
  enum class State { Idle, Checking, Done } state = State::Idle;
  bool ok = false;
  bool available = false;
  std::string current, latest, error;
};

class ApiClient {
 public:
  explicit ApiClient(std::string exe);
  ~ApiClient();

  void stop();                                  // finishes the running command, stops the worker
  void start();                                 // starts the worker (polls status every few seconds)
  void run(const std::vector<std::string>& args);  // queue a command
  void refresh_now();                           // blocking status (snapshots)
  void run_now(const std::vector<std::string>& args);  // blocking command (on exit)
  void check_update();                          // queue `update` (check only)
  UiStatus status();
  UpdateInfo update_info();
  unsigned generation() const { return gen_.load(); }  // bumps on every new answer
  bool busy();

 private:
  void loop();
  void exec(const std::vector<std::string>& args);

  std::string exe_;
  std::thread thread_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::vector<std::string>> queue_;
  bool stop_ = false;
  bool running_cmd_ = false;
  UiStatus status_;
  UpdateInfo update_;
  std::atomic<unsigned> gen_{0};
};
