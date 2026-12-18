#include "api_client.h"

#include <chrono>
#include <cstdio>

#include <nlohmann/json.hpp>

namespace {

// Arguments come from the window's own fixed strings, never from user text;
// quote them anyway.
std::string shell_quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return out + "'";
}

}  // namespace

ApiClient::ApiClient(std::string exe) : exe_(std::move(exe)) {}

ApiClient::~ApiClient() { stop(); }

void ApiClient::stop() {
  {
    std::lock_guard<std::mutex> l(mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void ApiClient::start() {
  if (!thread_.joinable()) thread_ = std::thread([this] { loop(); });
}

void ApiClient::run(const std::vector<std::string>& args) {
  {
    std::lock_guard<std::mutex> l(mu_);
    queue_.push_back(args);
  }
  cv_.notify_all();
}

void ApiClient::refresh_now() { exec({"status"}); }

void ApiClient::run_now(const std::vector<std::string>& args) { exec(args); }

void ApiClient::check_update() {
  {
    std::lock_guard<std::mutex> l(mu_);
    if (update_.state == UpdateInfo::State::Checking) return;
    update_.state = UpdateInfo::State::Checking;
  }
  run({"update"});
}

UpdateInfo ApiClient::update_info() {
  std::lock_guard<std::mutex> l(mu_);
  return update_;
}

UiStatus ApiClient::status() {
  std::lock_guard<std::mutex> l(mu_);
  return status_;
}

bool ApiClient::busy() {
  std::lock_guard<std::mutex> l(mu_);
  return running_cmd_ || !queue_.empty();
}

void ApiClient::loop() {
  for (;;) {
    std::vector<std::string> args;
    {
      std::unique_lock<std::mutex> l(mu_);
      cv_.wait_for(l, std::chrono::seconds(3), [this] { return stop_ || !queue_.empty(); });
      if (stop_) {  // finish the user's changes (not update checks), then quit
        while (!queue_.empty() && queue_.front().at(0) == "update") queue_.pop_front();
        if (queue_.empty()) return;
      }
      if (!queue_.empty()) {
        args = queue_.front();
        queue_.pop_front();
        running_cmd_ = true;
      } else {
        args = {"status"};
      }
    }
    exec(args);
    std::lock_guard<std::mutex> l(mu_);
    running_cmd_ = false;
  }
}

void ApiClient::exec(const std::vector<std::string>& args) {
  std::string cmd = shell_quote(exe_);
  for (const std::string& a : args) cmd += " " + shell_quote(a);
  cmd += " 2>/dev/null";
  std::string out;
  if (FILE* p = popen(cmd.c_str(), "r")) {
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) out.append(buf, n);
    pclose(p);
  }
  const nlohmann::json j = nlohmann::json::parse(out, nullptr, false);
  std::lock_guard<std::mutex> l(mu_);
  if (!args.empty() && args[0] == "update") {
    update_.state = UpdateInfo::State::Done;
    const bool parsed = j.is_object();
    update_.ok = parsed && j.value("ok", false);
    update_.available = parsed && j.value("available", false);
    update_.current = parsed ? j.value("current", std::string()) : "";
    update_.latest = parsed ? j.value("latest", std::string()) : "";
    update_.error = parsed ? j.value("error", std::string()) : "No answer from the updater";
    gen_.fetch_add(1);
    return;
  }
  if (j.is_discarded() || !j.is_object()) {
    status_.error = "framehands did not answer";
  } else if (!j.value("ok", false)) {
    status_.error = j.value("error", std::string("error"));
  } else {
    status_.valid = true;
    status_.error.clear();
    status_.enabled = j.value("enabled", false);
    status_.autostart = j.value("autostart", false);
    status_.steamvr = j.value("steamvr_running", false);
    status_.restart_needed = j.value("restart_needed", false);
    const nlohmann::json none = nlohmann::json::object();
    const nlohmann::json& t = j.contains("tracker") ? j["tracker"] : none;
    status_.tracker = t.value("running", false);
    status_.model = t.value("model", std::string());
    const nlohmann::json& m = j.contains("models") ? j["models"] : none;
    status_.umetrack_models = m.value("umetrack", false);
    status_.models_building = m.value("building", false);
    const nlohmann::json& h = j.contains("hands") ? j["hands"] : none;
    status_.hand_model = h.value("model", std::string("ghost"));
    const nlohmann::json& pc = j.contains("pc") && j["pc"].is_object() ? j["pc"] : none;
    status_.pc_address = pc.value("address", std::string());
    status_.pc_running = pc.value("running", std::string());
    status_.pc_installed = pc.value("installed", std::string());
    status_.pc_update = pc.value("update", std::string());
    status_.pc_asked = pc.value("asked", std::string());
    const nlohmann::json& gs = j.contains("gestures") && j["gestures"].is_object() ? j["gestures"] : none;
    status_.sleep_enabled = gs.value("sleep_gesture", true);
    status_.asleep = gs.value("asleep", false);
    status_.sleep_after_s = gs.value("sleep_after_s", 30);
    status_.gestures_on = gs.value("in_steamvr", true);
    status_.json = j.dump(2);
  }
  gen_.fetch_add(1);
}
