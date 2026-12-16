// Unit tests for the FrameHands core: settings, paths and the files it reads.
// Runs in a temporary HOME; never calls systemctl or SteamVR's tools.
#include <cstdio>
#include <cstdlib>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

#include "core.h"

static int failures = 0;
#define CHECK(c)                                                       \
  do {                                                                 \
    if (!(c)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      ++failures;                                                      \
    }                                                                  \
  } while (0)

int main() {
  char tmpl[] = "/tmp/framehands-test-XXXXXX";
  const char* d = mkdtemp(tmpl);
  const std::string home = d ? d : "/tmp/framehands-test";
  setenv("HOME", home.c_str(), 1);
  unsetenv("XDG_DATA_HOME");
  unsetenv("XDG_CONFIG_HOME");

  // Paths.
  CHECK(fh::data_dir() == home + "/.local/share/framehands");
  CHECK(fh::program_dir() == home + "/.local/share/framehands/app");
  CHECK(fh::config_dir() == home + "/.local/share/framehands/user");
  CHECK(fh::driver_dir() == home + "/.local/share/framehands/app/driver/framehands");
  CHECK(fh::dropin_file() == home + "/.config/systemd/user/steamvr.service.d/framehands-camtap.conf");

  // Settings: off by default, saved and read back.
  CHECK(!fh::load_config().enabled);
  CHECK(!fh::load_config().autostart);
  fh::Config c;
  c.enabled = true;
  c.autostart = true;
  CHECK(fh::save_config(c));
  CHECK(fh::load_config().enabled && fh::load_config().autostart);
  c.enabled = false;
  CHECK(fh::save_config(c));
  CHECK(!fh::load_config().enabled && fh::load_config().autostart);

  // The default settings files are copied once and then kept.
  CHECK(fh::write_text_file_atomic(fh::program_dir() + "/config/handtracking.conf", "backend = auto\n"));
  CHECK(fh::write_text_file_atomic(fh::program_dir() + "/config/driver.txt", "enabled = 1\n"));
  fh::ensure_user_configs();
  std::string text;
  CHECK(fh::read_text_file(fh::config_dir() + "/handtracking.conf", text) && text == "backend = auto\n");
  CHECK(fh::write_text_file_atomic(fh::config_dir() + "/driver.txt", "enabled = 0\n"));
  fh::ensure_user_configs();
  CHECK(fh::read_text_file(fh::config_dir() + "/driver.txt", text) && text == "enabled = 0\n");

  // driver.txt: a setting is changed in place, or added; comments and other lines stay.
  CHECK(fh::write_text_file_atomic(fh::driver_txt(), "# hands\nhand_model = ghost  # look\nsmooth = 1\n"));
  CHECK(fh::driver_setting("hand_model", "x") == "ghost");
  CHECK(fh::set_driver_setting("hand_model", "capsules", nullptr));
  CHECK(fh::read_text_file(fh::driver_txt(), text) && text == "# hands\nhand_model = capsules\nsmooth = 1\n");
  CHECK(fh::set_driver_setting("hand_color", "303132", nullptr));
  CHECK(fh::driver_setting("hand_color", "auto") == "303132");
  CHECK(fh::driver_setting("missing", "def") == "def");
  CHECK(fh::valid_hand_model("glove") && !fh::valid_hand_model("../x"));

  // UmeTrack's models count as built only when all three files are there.
  CHECK(!fh::umetrack_models_built());
  CHECK(fh::write_text_file_atomic(fh::umetrack_dir() + "/umetrack_hand_model.json", "{}"));
  CHECK(fh::write_text_file_atomic(fh::umetrack_dir() + "/umetrack_1view_int8.onnx", "x"));
  CHECK(!fh::umetrack_models_built());
  CHECK(fh::write_text_file_atomic(fh::umetrack_dir() + "/umetrack_2view_int8.onnx", "x"));
  CHECK(fh::umetrack_models_built());

  // The driver counts as registered when openvrpaths lists our folder.
  CHECK(!fh::driver_registered());
  CHECK(fh::write_text_file_atomic(fh::openvrpaths(), "{\"external_drivers\": null}"));
  CHECK(!fh::driver_registered());
  CHECK(fh::write_text_file_atomic(fh::openvrpaths(),
                                   "{\"external_drivers\": [\"/other\", \"" + fh::driver_dir() + "\"]}"));
  CHECK(fh::driver_registered());

  // Turning on is all or nothing: without SteamVR's openvrpaths.vrpath the driver cannot be
  // registered, and camtap and the tracker service must not stay behind. A stand-in
  // systemctl first in PATH keeps the test away from the real one.
  {
    const std::string bin = home + "/bin";
    CHECK(fh::write_text_file_atomic(bin + "/systemctl", "#!/bin/sh\nexit 1\n"));
    chmod((bin + "/systemctl").c_str(), 0755);
    const std::string old_path = std::getenv("PATH") ? std::getenv("PATH") : "";
    setenv("PATH", (bin + ":" + old_path).c_str(), 1);
    std::remove(fh::openvrpaths().c_str());
    CHECK(fh::write_text_file_atomic(fh::camtap_lib(), "x"));
    CHECK(fh::write_text_file_atomic(fh::driver_dir() + "/driver.vrdrivermanifest", "{}"));
    fh::Config off;
    CHECK(fh::save_config(off));
    fh::Config on;
    on.enabled = true;
    std::string err;
    CHECK(!fh::apply(on, false, &err) && !err.empty());
    CHECK(!fh::file_exists(fh::dropin_file()));
    CHECK(!fh::file_exists(home + "/.config/systemd/user/framehands-tracker.service"));
    CHECK(!fh::load_config().enabled);
    setenv("PATH", old_path.c_str(), 1);
  }

  // Status JSON has what the window and scripts read.
  fh::Status s;
  s.cfg.enabled = true;
  s.tracker_running = true;
  s.tracker_model = "umetrack";
  const nlohmann::json j = fh::status_json(s);
  CHECK(j["ok"] == true && j["enabled"] == true);
  CHECK(j["tracker"]["running"] == true && j["tracker"]["model"] == "umetrack");
  CHECK(j.contains("restart_needed") && j.contains("models") && j.contains("driver") && j.contains("camtap"));

  if (std::system(("rm -rf '" + home + "'").c_str()) != 0) std::fprintf(stderr, "could not remove %s\n", home.c_str());
  if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
  else std::fprintf(stderr, "all core tests passed\n");
  return failures ? 1 : 0;
}
