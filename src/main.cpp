// framehands: the FrameHands window and its command-line API.
//
//   framehands                          open the window
//   framehands status                   current state (JSON)
//   framehands enable | disable | toggle [--restart-steamvr]
//   framehands apply                    set up the saved choice and start tracking (the window does this)
//   framehands release                  stop tracking (the window closed)
//   framehands autostart on|off         open the window (and so tracking) when SteamVR starts
//   framehands hands <look>             the hand you see: off | capsules | ghost | solid | glove
//   framehands gesture [status]         the sleep gesture: on/off, asleep now, triangle or recorded
//   framehands gesture record one|two   record a new one from the cameras (the window shows the progress)
//   framehands gesture cancel|save|reset|on|off
//   framehands restart                  restart the tracker (after a settings or model change)
//   framehands restart-steamvr          restart SteamVR (loads or unloads camtap and the driver)
//   framehands models build             build UmeTrack's models on the headset (a few minutes, ~1 GB download)
//   framehands update [--install]       check GitHub for a newer build / install it
//   framehands rollback                 go back to the version before the last update
//   framehands remove                   undo everything outside FrameHands' folder (the uninstaller)
//   framehands --snapshot out.png [page]
//
// Every API command prints one JSON object on stdout (see status_json) and
// exits 0, or prints {"ok":false,"error":...} and exits 1 (2: bad usage).

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <limits.h>
#include <unistd.h>

#include "autostart.h"
#include "core.h"

int run_panel();                                    // panel/main_panel.cpp
int run_snapshot(const std::string& out, int page);  // panel/main_panel.cpp

namespace {

void print_json(const nlohmann::json& j, bool pretty) {
  const std::string s = pretty ? j.dump(2) : j.dump();
  std::fwrite(s.data(), 1, s.size(), stdout);
  std::fputc('\n', stdout);
  std::fflush(stdout);
}

int fail(const std::string& msg, bool pretty, int code = 1) {
  print_json({{"ok", false}, {"error", msg}}, pretty);
  return code;
}

int print_status(bool pretty) {
  print_json(fh::status_json(fh::status()), pretty);
  return 0;
}

int usage() {
  std::fputs(
      "FrameHands: hand tracking for the Steam Frame.\n"
      "\n"
      "  framehands                           open the window\n"
      "  framehands status                    current state as JSON\n"
      "  framehands enable | disable | toggle [--restart-steamvr]\n"
      "                                       turn hand tracking on or off; camtap and the SteamVR\n"
      "                                       driver follow when SteamVR restarts\n"
      "  framehands autostart on|off          open the window (and so tracking) when SteamVR starts\n"
      "  framehands hands <look>              the hand you see: off, capsules (bones), ghost, solid,\n"
      "                                       glove (applies at once)\n"
      "  framehands gesture [status]          the sleep gesture (hold it: tracking sleeps; again: wakes)\n"
      "  framehands gesture record one|two    record your own from the cameras, then: gesture save\n"
      "  framehands gesture cancel|reset|on|off\n"
      "                                       stop recording, back to the triangle, sleep gesture on/off\n"
      "  framehands restart                   restart the tracker\n"
      "  framehands restart-steamvr           restart SteamVR now\n"
      "  framehands models build              build UmeTrack's models here (a few minutes, ~1 GB download)\n"
      "  framehands update [--install]        check GitHub for a newer build, or install it\n"
      "  framehands rollback                  go back to the version before the last update\n"
      "  framehands version\n"
      "\n"
      "Add --pretty for indented JSON. Exit code 0 on success, 1 on error, 2 on bad usage.\n",
      stderr);
  return 2;
}

std::string self_dir() {
  char buf[PATH_MAX];
  const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n <= 0) return ".";
  buf[n] = 0;
  std::string p(buf);
  return p.substr(0, p.rfind('/'));
}

int change(const fh::Config& c, bool run_tracker, bool restart, bool pretty) {
  std::string err;
  if (!fh::apply(c, run_tracker, &err)) return fail(err, pretty);
  if (restart && fh::steamvr_running() && !fh::restart_steamvr(&err)) return fail(err, pretty);
  return print_status(pretty);
}

// Runs ARGS in a scope of its own (systemd-run --scope), out of the window's: the window runs as a transient
// service, and when the installer closes it, systemd stops everything left in that service, the installer too
// (it then died half-way, the window and tracker staying off). Plain exec without systemd-run.
[[noreturn]] void exec_detached(std::vector<std::string> a) {
  std::vector<std::string> sd = {"systemd-run", "--user", "--scope", "--collect", "--quiet", "--"};
  sd.insert(sd.end(), a.begin(), a.end());
  for (auto* list : {&sd, &a}) {
    std::vector<char*> argv;
    for (std::string& s : *list) argv.push_back(s.data());
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
  }
  std::fprintf(stderr, "cannot run %s\n", a[0].c_str());
  std::_Exit(127);
}

// Hands over to update.sh (exec, so that the installer's "stop the window"
// does not stop this process too).
int update(bool install, bool pretty) {
  const std::string dir = self_dir();
  const std::string script = dir + "/update.sh";
  if (access(script.c_str(), R_OK) != 0) return fail("update.sh not found next to framehands", pretty);
  std::vector<std::string> a = {"bash",      script,       "--repo",  fh::kRepo,
                                "--current", fh::kVersion, "--asset", "framehands-aarch64.tar.gz",
                                "--dir",     "framehands", "--mode",  install ? "install" : "check"};
  if (install) {
    a.insert(a.end(), {"--stop", "framehands", "--restart", dir + "/framehands"});
    // The PC's driver first (one update button for both), while this window still shows the progress.
    if (access((dir + "/pc_update.sh").c_str(), R_OK) == 0) a.insert(a.end(), {"--before-install", dir + "/pc_update.sh"});
  }
  if (install) exec_detached(a);
  std::vector<char*> argv;
  for (std::string& s : a) argv.push_back(s.data());
  argv.push_back(nullptr);
  execvp("bash", argv.data());
  return fail("cannot run bash", pretty);
}

// Goes back to the version kept in app.previous/ (install.sh --rollback, exec
// for the same reason as update) and opens the window again.
int rollback(bool pretty) {
  const std::string script = self_dir() + "/install.sh";
  if (access(script.c_str(), R_OK) != 0) return fail("install.sh not found next to framehands", pretty);
  (void)pretty;
  exec_detached({"bash", script, "--rollback", "--restart"});
}

// build_models.sh prints its progress on stderr and keeps a log in logs/.
int build_models(bool pretty) {
  const std::string script = self_dir() + "/build_models.sh";
  if (access(script.c_str(), R_OK) != 0) return fail("build_models.sh not found next to framehands", pretty);
  if (fh::models_building()) return fail("the models are already being built", pretty);
  const int rc = std::system(("bash '" + script + "' 1>&2").c_str());
  if (rc != 0) return fail("building the models failed; see " + fh::logs_dir() + "/models.log", pretty);
  return print_status(pretty);
}

// Runs while SteamVR runs (started by the autostart unit), as FrameAwake's does: opens the window on the headset,
// which starts tracking; when SteamVR stops, stops tracking unless the window is still open.
int service() {
  if (!autostart::take_lock("framehands", "service.lock")) return 0;
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGTERM);
  sigaddset(&set, SIGINT);
  sigaddset(&set, SIGHUP);
  sigprocmask(SIG_BLOCK, &set, nullptr);
  autostart::open_window("framehands", self_dir() + "/framehands");
  int sig = 0;
  sigwait(&set, &sig);
  if (!autostart::lock_held("framehands", "panel.lock")) fh::release();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  autostart::use_main_session();
  bool pretty = false, install = false, restart = false;
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--pretty") == 0)
      pretty = true;
    else if (std::strcmp(argv[i], "--install") == 0)
      install = true;
    else if (std::strcmp(argv[i], "--restart-steamvr") == 0)
      restart = true;
    else
      args.emplace_back(argv[i]);
  }

  if (args.empty() || args[0] == "panel") return run_panel();
  const std::string& cmd = args[0];

  if (cmd == "--snapshot" && args.size() >= 2)
    return run_snapshot(args[1], args.size() >= 3 ? std::atoi(args[2].c_str()) : 0);
  if (cmd == "help" || cmd == "--help" || cmd == "-h") return usage();
  if (cmd == "version" || cmd == "--version") {
    print_json({{"ok", true}, {"name", "FrameHands"}, {"version", fh::kVersion}, {"commit", fh::kCommit},
                {"repository", fh::kRepo}},
               pretty);
    return 0;
  }
  if (cmd == "update") return update(install, pretty);
  if (cmd == "rollback") return rollback(pretty);
  if (cmd == "status") return print_status(pretty);
  if (cmd == "service") return service();

  fh::Config c = fh::load_config();
  // The window is open: tracking runs while it is, also without autostart.
  const bool window = autostart::lock_held("framehands", "panel.lock");
  if (cmd == "enable" || cmd == "disable" || cmd == "toggle") {
    c.enabled = cmd == "enable" ? true : cmd == "disable" ? false : !c.enabled;
    return change(c, window, restart, pretty);
  }
  if (cmd == "apply") return change(c, true, restart, pretty);
  if (cmd == "autostart") {
    if (args.size() == 2 && (args[1] == "on" || args[1] == "off")) {
      c.autostart = args[1] == "on";
      return change(c, window, false, pretty);
    }
    if (args.size() != 1) return fail("usage: framehands autostart [on|off]", pretty, 2);
    return print_status(pretty);
  }
  if (cmd == "release") {
    fh::release();
    return print_status(pretty);
  }
  if (cmd == "hands") {
    if (args.size() == 1) return print_status(pretty);
    if (args.size() != 2 || !fh::valid_hand_model(args[1]))
      return fail("usage: framehands hands off|capsules|ghost|solid|glove", pretty, 2);
    std::string err;
    if (!fh::set_driver_setting("hand_model", args[1], &err)) return fail(err, pretty);
    return print_status(pretty);
  }
  if (cmd == "gesture") {
    const std::string sub = args.size() >= 2 ? args[1] : "status";
    std::string err;
    const auto info = [&] {
      print_json({{"ok", true}, {"sleep", fh::sleep_gesture_json(fh::sleep_gesture_info())}}, pretty);
      return 0;
    };
    if (sub == "status" && args.size() <= 2) return info();
    if (sub == "record" && args.size() == 3 && (args[2] == "one" || args[2] == "two" || args[2] == "1" || args[2] == "2")) {
      if (!fh::request_gesture_recording(args[2] == "two" || args[2] == "2" ? 2 : 1, &err)) return fail(err, pretty);
      print_json({{"ok", true}, {"recording", true}, {"progress", fht::gesture_progress_file()}}, pretty);
      return 0;
    }
    if (sub == "cancel" && args.size() == 2) {
      fh::cancel_gesture_recording();
      return info();
    }
    if (sub == "save" && args.size() == 2) {
      if (!fh::save_recorded_gesture(&err)) return fail(err, pretty);
      return info();
    }
    if (sub == "reset" && args.size() == 2) {
      fh::reset_gesture();
      return info();
    }
    if ((sub == "on" || sub == "off") && args.size() == 2) {
      if (!fh::set_tracker_setting("sleep_gesture", sub == "on" ? "1" : "0", &err)) return fail(err, pretty);
      return info();
    }
    return fail("usage: framehands gesture [status|record one|two|cancel|save|reset|on|off]", pretty, 2);
  }
  if (cmd == "restart") {
    if (!c.enabled) return fail("hand tracking is off", pretty);
    fh::tracker_restart();
    return print_status(pretty);
  }
  if (cmd == "restart-steamvr") {
    std::string err;
    if (!fh::restart_steamvr(&err)) return fail(err, pretty);
    return print_status(pretty);
  }
  if (cmd == "models") {
    if (args.size() == 2 && args[1] == "build") return build_models(pretty);
    if (args.size() == 1 || (args.size() == 2 && args[1] == "status")) return print_status(pretty);
    return fail("usage: framehands models [build|status]", pretty, 2);
  }
  if (cmd == "remove") {
    std::string err;
    if (!fh::remove_all(&err)) return fail(err, pretty);
    return print_status(pretty);
  }
  return fail("unknown command: " + cmd + " (see framehands help)", pretty, 2);
}
