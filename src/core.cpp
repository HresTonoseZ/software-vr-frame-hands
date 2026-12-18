#include "core.h"

#include "autostart.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fh {
namespace {

using nlohmann::json;

int sh(const std::string& cmd) { return std::system((cmd + " >/dev/null 2>&1").c_str()); }

// Single quotes for the shell (paths under $HOME).
std::string q(const std::string& s) {
  std::string o = "'";
  for (char c : s) o += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return o + "'";
}

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

std::string command_output(const std::string& cmd) {
  std::string out;
  if (FILE* p = popen((cmd + " 2>/dev/null").c_str(), "r")) {
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) out.append(buf, n);
    pclose(p);
  }
  return out;
}

// Splits a systemd Environment= value into its assignments ("A=b" "C=d e" ...).
std::vector<std::string> env_assignments(const std::string& v) {
  std::vector<std::string> out;
  std::string cur;
  bool quoted = false, any = false;
  for (char ch : v) {
    if (ch == '"') {
      quoted = !quoted;
      any = true;
    } else if (!quoted && (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')) {
      if (any) out.push_back(cur);
      cur.clear();
      any = false;
    } else {
      cur += ch;
      any = true;
    }
  }
  if (any) out.push_back(cur);
  return out;
}

std::string tracker_unit_path() { return unit_dir() + "/" + kTrackerUnit; }
std::string tracker_wants_link() { return unit_dir() + "/steamvr.service.wants/" + kTrackerUnit; }

// Pids of processes whose name (comm) is `name`.
std::vector<int> pids_named(const std::string& name) {
  std::vector<int> out;
  DIR* d = opendir("/proc");
  if (!d) return out;
  while (dirent* e = readdir(d)) {
    const int pid = std::atoi(e->d_name);
    if (pid <= 0) continue;
    std::string comm;
    if (read_text_file("/proc/" + std::string(e->d_name) + "/comm", comm) && trim(comm) == name) out.push_back(pid);
  }
  closedir(d);
  return out;
}

bool maps_contain(int pid, const std::string& what) {
  std::ifstream f("/proc/" + std::to_string(pid) + "/maps");
  std::string line;
  while (std::getline(f, line))
    if (line.find(what) != std::string::npos) return true;
  return false;
}

// SteamVR's vrpathreg, if this SteamVR has one.
std::string find_vrpathreg() {
  const std::string candidates[] = {"/opt/steamvr/bin/vrpathreg.sh", "/opt/steamvr/bin/linuxarm64/vrpathreg",
                                    home() + "/.local/share/Steam/steamapps/common/SteamVR/bin/vrpathreg.sh"};
  for (const std::string& c : candidates)
    if (access(c.c_str(), X_OK) == 0) return c;
  return "";
}

// Adds or removes our driver folder in openvrpaths' external_drivers directly
// (when there is no vrpathreg, or it did not do it).
bool edit_openvrpaths(bool add, std::string* err) {
  std::string text;
  if (!read_text_file(openvrpaths(), text)) {
    if (!add) return true;
    if (err) *err = "SteamVR's openvrpaths.vrpath not found (has SteamVR run once?)";
    return false;
  }
  json j = json::parse(text, nullptr, false);
  if (!j.is_object()) {
    if (err) *err = "cannot read " + openvrpaths();
    return false;
  }
  json list = json::array();
  if (j.contains("external_drivers") && j["external_drivers"].is_array())
    for (const json& p : j["external_drivers"])
      if (!(p.is_string() && p.get<std::string>() == driver_dir())) list.push_back(p);
  if (add) list.push_back(driver_dir());
  j["external_drivers"] = list.empty() ? json(nullptr) : list;
  if (!write_text_file_atomic(openvrpaths(), j.dump(1, '\t') + "\n")) {
    if (err) *err = "cannot write " + openvrpaths();
    return false;
  }
  return true;
}

}  // namespace

// ------------------------------------------------------------------ paths --

std::string home() {
  const char* h = std::getenv("HOME");
  return h ? h : "";
}

std::string data_dir() {
  const char* x = std::getenv("XDG_DATA_HOME");
  return ((x && *x) ? std::string(x) : home() + "/.local/share") + "/framehands";
}
std::string program_dir() { return data_dir() + "/app"; }
std::string config_dir() { return data_dir() + "/user"; }
std::string logs_dir() { return data_dir() + "/logs"; }
std::string config_file() { return config_dir() + "/config.json"; }
std::string driver_dir() { return program_dir() + "/driver/framehands"; }
std::string camtap_lib() { return program_dir() + "/lib/libframehands_camtap.so"; }
std::string tracker_exe() { return program_dir() + "/framehands-tracker"; }
std::string umetrack_dir() { return config_dir() + "/models/umetrack"; }

std::string unit_dir() {
  const char* x = std::getenv("XDG_CONFIG_HOME");
  return ((x && *x) ? std::string(x) : home() + "/.config") + "/systemd/user";
}
std::string dropin_file() { return unit_dir() + "/steamvr.service.d/framehands-camtap.conf"; }
std::string openvrpaths() {
  const char* x = std::getenv("XDG_CONFIG_HOME");
  return ((x && *x) ? std::string(x) : home() + "/.config") + "/openvr/openvrpaths.vrpath";
}
std::string runtime_file(const char* name) { return "/run/user/" + std::to_string(getuid()) + "/" + name; }

// ------------------------------------------------------------------ files --

bool read_text_file(const std::string& path, std::string& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

bool make_dirs(const std::string& path) {
  for (size_t i = 1; i <= path.size(); ++i)
    if (i == path.size() || path[i] == '/') {
      const std::string p = path.substr(0, i);
      if (mkdir(p.c_str(), 0755) != 0 && errno != EEXIST) return false;
    }
  return true;
}

bool write_text_file_atomic(const std::string& path, const std::string& text) {
  const size_t slash = path.rfind('/');
  if (slash != std::string::npos && !make_dirs(path.substr(0, slash))) return false;
  const std::string tmp = path + ".tmp";
  struct stat st;
  const bool existed = stat(path.c_str(), &st) == 0;
  const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  if (existed) fchmod(fd, st.st_mode & 0777);  // keep the file's permissions
  bool ok = true;
  for (size_t done = 0; ok && done < text.size();) {
    const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) ok = false;
    else done += size_t(n);
  }
  // On the disk before the rename: if the battery dies right then, the old file or the
  // new one is there afterwards, never an empty one.
  ok = ok && ::fsync(fd) == 0;
  ok = ::close(fd) == 0 && ok;
  if (ok && std::rename(tmp.c_str(), path.c_str()) == 0) return true;
  std::remove(tmp.c_str());
  return false;
}

bool file_exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

Config load_config() {
  Config c;
  std::string text;
  if (!read_text_file(config_file(), text)) return c;
  const json j = json::parse(text, nullptr, false);
  if (j.is_object()) {
    c.enabled = j.value("enabled", false);
    c.autostart = j.value("autostart", false);
  }
  return c;
}

bool save_config(const Config& c) {
  return write_text_file_atomic(config_file(), json{{"enabled", c.enabled}, {"autostart", c.autostart}}.dump(2) + "\n");
}

// ----------------------------------------------------------------- pieces --

// The drop-in adds camtap to LD_PRELOAD of steamvr.service, keeping any
// LD_PRELOAD the service already has (other mods), with ours first.
bool camtap_set(bool on, std::string* err) {
  const std::string f = dropin_file();
  if (!on) {
    if (!file_exists(f)) return true;
    unlink(f.c_str());
    rmdir(f.substr(0, f.rfind('/')).c_str());  // only if empty
    sh("systemctl --user daemon-reload");
    return true;
  }
  if (!file_exists(camtap_lib())) {
    if (err) *err = "camtap is not installed (" + camtap_lib() + ")";
    return false;
  }
  // Other mods' LD_PRELOAD as steamvr.service's own files set it, ours left out: read from
  // our own drop-in, a library another mod has since dropped would be carried along forever.
  std::string others, preload;
  bool ours = false;
  std::istringstream unit(command_output("systemctl --user cat steamvr.service"));
  for (std::string line; std::getline(unit, line);) {
    if (line.rfind("# /", 0) == 0) {  // "# /path/of/the/next/file"
      ours = line.substr(2) == f;
      continue;
    }
    if (ours || line.rfind("Environment=", 0) != 0) continue;
    for (const std::string& a : env_assignments(line.substr(12)))
      if (a.rfind("LD_PRELOAD=", 0) == 0) preload = a.substr(11);  // the last one wins, as in systemd
  }
  for (char& c : preload)
    if (c == ' ') c = ':';  // LD_PRELOAD takes both
  std::istringstream libs(preload);
  for (std::string lib; std::getline(libs, lib, ':');)
    if (!lib.empty() && lib.find("framehands_camtap") == std::string::npos) others += " " + lib;
  const std::string text = "# FrameHands: camtap reads the camera frames for hand tracking (removed when it is off)\n"
                           "[Service]\nEnvironment=\"LD_PRELOAD=" + camtap_lib() + others + "\"\n";
  std::string old;
  if (read_text_file(f, old) && old == text) return true;
  if (!write_text_file_atomic(f, text)) {
    if (err) *err = "cannot write " + f;
    return false;
  }
  sh("systemctl --user daemon-reload");
  return true;
}

bool driver_registered() {
  std::string text;
  if (!read_text_file(openvrpaths(), text)) return false;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object() || !j.contains("external_drivers") || !j["external_drivers"].is_array()) return false;
  for (const json& p : j["external_drivers"])
    if (p.is_string() && p.get<std::string>() == driver_dir()) return true;
  return false;
}

bool driver_set(bool on, std::string* err) {
  if (driver_registered() == on) return true;
  if (on && !file_exists(driver_dir() + "/driver.vrdrivermanifest")) {
    if (err) *err = "the SteamVR driver is not installed (" + driver_dir() + ")";
    return false;
  }
  const std::string reg = find_vrpathreg();
  if (!reg.empty()) sh(q(reg) + (on ? " adddriver " : " removedriver ") + q(driver_dir()));
  if (driver_registered() == on) return true;
  return edit_openvrpaths(on, err);
}

bool tracker_unit_set(bool on, std::string* err) {
  const std::string path = tracker_unit_path();
  if (!on) {
    if (!file_exists(path)) return true;
    sh(std::string("systemctl --user stop ") + kTrackerUnit);
    unlink(tracker_wants_link().c_str());  // older versions started the tracker with SteamVR
    unlink(path.c_str());
    rmdir((unit_dir() + "/steamvr.service.wants").c_str());  // only if empty
    sh("systemctl --user daemon-reload");
    return true;
  }
  const std::string text =
      "# FrameHands: hand tracking (camera frames -> hand poses -> the SteamVR driver)\n"
      "[Unit]\n"
      "Description=FrameHands hand tracking\n"
      "After=steamvr.service\n"
      "PartOf=steamvr.service\n"
      "# A tracker that keeps failing stops after 5 tries in 2 minutes instead of\n"
      "# restarting every 3 s for good (the window shows it; turning it on again retries).\n"
      "StartLimitIntervalSec=120\n"
      "StartLimitBurst=5\n"
      "\n"
      "[Service]\n"
      "ExecStart=" + tracker_exe() + "\n"
      "Restart=on-failure\n"
      "RestartSec=3\n"
      "Nice=5\n"
      "StandardOutput=truncate:" + logs_dir() + "/tracker.log\n"
      "StandardError=inherit\n";
  std::string old;
  if (read_text_file(path, old) && old == text) return true;
  make_dirs(logs_dir());
  if (!write_text_file_atomic(path, text)) {
    if (err) *err = "cannot write " + path;
    return false;
  }
  sh("systemctl --user daemon-reload");
  return true;
}

// "Start with the headset" is FrameAwake's autostart service: it opens the window when SteamVR starts; tracking runs
// while the window is open (see `framehands service`).
bool autostart_enabled() { return autostart::enabled("framehands"); }

bool autostart_link(bool on, std::string* err) {
  if (on == autostart_enabled()) return true;
  return autostart::set("framehands", "FrameHands: open hand tracking with the headset",
                        program_dir() + "/framehands service", on, err);
}

bool tracker_running() {
  return sh(std::string("systemctl --user is-active --quiet ") + kTrackerUnit) == 0;
}
void tracker_start() {
  sh(std::string("systemctl --user reset-failed ") + kTrackerUnit);  // a start limit hit before
  sh(std::string("systemctl --user start --no-block ") + kTrackerUnit);
}
void tracker_stop() { sh(std::string("systemctl --user stop ") + kTrackerUnit); }
void tracker_restart() {
  sh(std::string("systemctl --user reset-failed ") + kTrackerUnit);
  sh(std::string("systemctl --user restart --no-block ") + kTrackerUnit);
}

bool steamvr_running() { return sh("systemctl --user is-active --quiet steamvr.service") == 0; }

bool camtap_loaded() {
  std::string text;
  if (!read_text_file(runtime_file("framehands-camtap.loaded"), text)) return false;
  const int pid = std::atoi(text.c_str());
  return pid > 0 && maps_contain(pid, "libframehands_camtap.so");
}

bool driver_loaded() {
  for (int pid : pids_named("vrserver"))
    if (maps_contain(pid, "driver_framehands.so")) return true;
  return false;
}

bool umetrack_models_built() {
  const std::string d = umetrack_dir() + "/";
  return file_exists(d + "umetrack_hand_model.json") && file_exists(d + "umetrack_1view_int8.onnx") &&
         file_exists(d + "umetrack_2view_int8.onnx");
}

// build_models.sh holds this lock while it runs.
bool models_building() {
  const std::string lock = runtime_file("framehands/models.lock");
  const int fd = open(lock.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const bool free = flock(fd, LOCK_EX | LOCK_NB) == 0;
  close(fd);
  return !free;
}

void ensure_user_configs() {
  make_dirs(config_dir());
  for (const char* name : {"handtracking.conf", "driver.txt"}) {
    const std::string dst = config_dir() + "/" + name;
    std::string text;
    if (!file_exists(dst) && read_text_file(program_dir() + "/config/" + name, text)) write_text_file_atomic(dst, text);
  }
}

std::string driver_txt() { return config_dir() + "/driver.txt"; }

bool valid_hand_model(const std::string& name) {
  for (const char* m : kHandModels)
    if (name == m) return true;
  return false;
}

namespace {
// The value of an uncommented "key = value" line, or "" if there is none.
bool find_setting(const std::string& text, const std::string& key, size_t* line_start, size_t* line_end,
                  std::string* value) {
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(pos, end - pos);
    const size_t k = line.find_first_not_of(" \t");
    if (k != std::string::npos && line.compare(k, key.size(), key) == 0) {
      const size_t eq = line.find_first_not_of(" \t", k + key.size());
      if (eq != std::string::npos && line[eq] == '=') {
        if (line_start) *line_start = pos;
        if (line_end) *line_end = end;
        if (value) {
          std::string v = line.substr(eq + 1);
          const size_t hash = v.find('#');
          if (hash != std::string::npos) v.resize(hash);
          const size_t a = v.find_first_not_of(" \t\r"), b = v.find_last_not_of(" \t\r");
          *value = a == std::string::npos ? "" : v.substr(a, b - a + 1);
        }
        return true;
      }
    }
    pos = end + 1;
  }
  return false;
}
}  // namespace

namespace {

std::string file_setting(const std::string& file, const std::string& key, const std::string& def) {
  std::string text, v;
  if (read_text_file(file, text) && find_setting(text, key, nullptr, nullptr, &v) && !v.empty()) return v;
  return def;
}

bool set_file_setting(const std::string& file, const std::string& key, const std::string& value, std::string* err) {
  ensure_user_configs();
  std::string text;
  read_text_file(file, text);
  size_t a = 0, b = 0;
  const std::string line = key + " = " + value;
  if (find_setting(text, key, &a, &b, nullptr)) {
    text.replace(a, b - a, line);
  } else {
    if (!text.empty() && text.back() != '\n') text += '\n';
    text += line + "\n";
  }
  if (!write_text_file_atomic(file, text)) {
    if (err) *err = "cannot write " + file;
    return false;
  }
  return true;
}

}  // namespace

std::string driver_setting(const std::string& key, const std::string& def) { return file_setting(driver_txt(), key, def); }

bool set_driver_setting(const std::string& key, const std::string& value, std::string* err) {
  return set_file_setting(driver_txt(), key, value, err);
}

std::string tracker_conf() { return config_dir() + "/handtracking.conf"; }

std::string tracker_setting(const std::string& key, const std::string& def) {
  return file_setting(tracker_conf(), key, def);
}

bool set_tracker_setting(const std::string& key, const std::string& value, std::string* err) {
  return set_file_setting(tracker_conf(), key, value, err);
}

// ---------------------------------------------------------------- gestures --

SleepGestureInfo sleep_gesture_info() {
  SleepGestureInfo g;
  auto on = [](const std::string& v) { return !(v == "0" || v == "false" || v == "off" || v == "no"); };
  g.enabled = on(tracker_setting("sleep_gesture", "1"));
  g.gesture_set = tracker_setting("gesture_set", "framehands");
  try {
    g.auto_after_s = std::max(0, std::stoi(tracker_setting("sleep_auto_after_s", "30")));
  } catch (...) {
    g.auto_after_s = 30;
  }
  g.gestures_on = on(driver_setting("gestures", "1"));
  std::string state;
  g.asleep = tracker_running() && read_text_file(runtime_file("framehands-tracker.sleep"), state) &&
             state.rfind("asleep", 0) == 0;
  return g;
}

// --------------------------------------------------------------- the whole --

bool apply(const Config& c, bool run_tracker, std::string* err) {
  if (c.enabled) {
    ensure_user_configs();
    if (!tracker_unit_set(true, err) || !camtap_set(true, err) || !driver_set(true, err) ||
        !autostart_link(c.autostart, err)) {
      // All or nothing: a half-done "on" (say, SteamVR has never run, so it has no
      // openvrpaths.vrpath yet) would leave camtap in SteamVR while the window says off.
      const Config before = load_config();
      if (!before.enabled) {
        autostart_link(false, nullptr);
        tracker_unit_set(false, nullptr);
        camtap_set(false, nullptr);
        driver_set(false, nullptr);
      }
      return false;
    }
    unlink(tracker_wants_link().c_str());  // older versions started the tracker with SteamVR
    if (run_tracker) tracker_start();
  } else {
    autostart_link(false, nullptr);
    tracker_stop();
    camtap_set(false, nullptr);
    driver_set(false, nullptr);
  }
  if (!save_config(c)) {
    if (err) *err = "cannot write " + config_file();
    return false;
  }
  return true;
}

void release() { tracker_stop(); }

bool remove_all(std::string* err) {
  autostart::set("framehands", "", "", false, nullptr);
  tracker_unit_set(false, nullptr);
  camtap_set(false, nullptr);
  if (!driver_set(false, err)) return false;
  std::remove(runtime_file("framehands-tracker.model").c_str());
  return true;
}

bool restart_steamvr(std::string* err) {
  if (sh("systemctl --user restart steamvr.service") != 0) {
    if (err) *err = "could not restart SteamVR (steamvr.service)";
    return false;
  }
  return true;
}

Status status() {
  Status s;
  s.cfg = load_config();
  s.installed = file_exists(tracker_exe());
  s.steamvr_running = steamvr_running();
  s.camtap_on = file_exists(dropin_file());
  s.camtap_loaded = camtap_loaded();
  s.driver_registered = driver_registered();
  s.driver_loaded = s.steamvr_running && driver_loaded();
  s.tracker_running = tracker_running();
  if (s.tracker_running) {
    std::string m;
    if (read_text_file(runtime_file("framehands-tracker.model"), m)) s.tracker_model = trim(m);
  }
  if (s.tracker_running) {  // key=value lines from the tracker (see trackerd.cpp, write_pc_state)
    std::string text;
    if (read_text_file(runtime_file("framehands-tracker.pc"), text)) {
      size_t pos = 0;
      while (pos < text.size()) {
        size_t e = text.find('\n', pos);
        std::string line = text.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
        pos = e == std::string::npos ? text.size() : e + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = trim(line.substr(eq + 1));
        if (k == "address") s.pc.address = v;
        else if (k == "running") s.pc.running = v;
        else if (k == "installed") s.pc.installed = v;
        else if (k == "update") s.pc.update = v;
        else if (k == "asked") s.pc.asked = v;
      }
    }
  }
  s.umetrack_models = umetrack_models_built();
  s.models_building = models_building();
  s.hand_model = driver_setting("hand_model", kDefaultHandModel);
  s.handview_running = !pids_named("framehands-hand").empty();  // comm is cut to 15 characters
  s.restart_needed = s.steamvr_running && (s.cfg.enabled ? !(s.camtap_loaded && s.driver_loaded)
                                                          : (s.camtap_loaded || s.driver_loaded));
  return s;
}

json sleep_gesture_json(const SleepGestureInfo& g) {
  return {{"sleep_gesture", g.enabled}, {"asleep", g.asleep}, {"sleep_after_s", g.auto_after_s}, {"set", g.gesture_set},
          {"in_steamvr", g.gestures_on}};
}

json status_json(const Status& s) {
  return {{"ok", true},
          {"version", kVersion},
          {"enabled", s.cfg.enabled},
          {"autostart", s.cfg.autostart},
          {"steamvr_running", s.steamvr_running},
          {"restart_needed", s.restart_needed},
          {"tracker", {{"running", s.tracker_running}, {"model", s.tracker_model}, {"log", logs_dir() + "/tracker.log"}}},
          {"camtap", {{"on", s.camtap_on}, {"loaded", s.camtap_loaded}}},
          {"driver", {{"registered", s.driver_registered}, {"loaded", s.driver_loaded}, {"path", driver_dir()}}},
          {"hands", {{"model", s.hand_model}, {"drawn", s.handview_running}, {"choices", kHandModels}}},
          {"models", {{"umetrack", s.umetrack_models}, {"building", s.models_building}, {"folder", umetrack_dir()}}},
          {"gestures", sleep_gesture_json(sleep_gesture_info())},
          {"pc", s.pc.address.empty() ? json(nullptr)
                                      : json{{"address", s.pc.address}, {"running", s.pc.running},
                                             {"installed", s.pc.installed}, {"update", s.pc.update},
                                             {"asked", s.pc.asked}}}};
}

}  // namespace fh
