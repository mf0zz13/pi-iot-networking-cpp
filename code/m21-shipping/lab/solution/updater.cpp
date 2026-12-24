// Given. The command line of the updater. systemd starts it (units/sentinel-update.service).
//   updater install  BASE PUBLIC_KEY_FILE MANIFEST_URL   fetch, check and switch
//   updater activate BASE VERSION                        first release, put there by hand
//   updater rollback BASE                                back to the release before
//   updater status   BASE
#include <chrono>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "nk/http.hpp"
#include "nk/log.hpp"
#include "updater.hpp"

// Plain HTTP is enough here: the signature protects the content, whatever road it takes.
nk::Bytes download_http(const std::string& text) {
  const auto url = nk::Url::parse(text);
  if (!url) throw nk::ParseError("not a URL: " + text);
  const nk::HttpResponse response = nk::http_get(*url, std::chrono::seconds(30));
  if (response.status != 200)
    throw std::runtime_error("GET " + text + ": status " + std::to_string(response.status));
  const nk::ByteView body = nk::as_bytes(response.body);
  return nk::Bytes(body.begin(), body.end());
}

std::string read_text_file(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) nk::throw_errno("open " + path);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

int main(int argc, char** argv) {
  const std::vector<std::string> args(argv + 1, argv + argc);
  const std::string command = args.empty() ? "" : args[0];
  try {
    if (command == "install" && args.size() == 4) {
      const std::string version = install_update(args[1], read_text_file(args[2]), args[3], download_http);
      nk::log(nk::LogLevel::Info, "installed " + version + ", restart the service to run it");
    } else if (command == "activate" && args.size() == 3) {
      parse_version(args[2]);
      remember_highest(args[1]);  // before as well: this may be a step back
      nk::activate_release(args[1], args[2]);
      remember_highest(args[1]);
      nk::log(nk::LogLevel::Info, "current release is " + args[2]);
    } else if (command == "rollback" && args.size() == 2) {
      if (!undo_update(args[1])) {
        nk::log(nk::LogLevel::Error, "there is no release to go back to");
        return 1;
      }
      nk::log(nk::LogLevel::Warning, "rolled back to " + nk::current_release(args[1]));
    } else if (command == "status" && args.size() == 2) {
      nk::log(nk::LogLevel::Info, "current " + nk::current_release(args[1]) + ", highest " +
                                      highest_release(args[1]));
    } else {
      nk::log(nk::LogLevel::Error, "usage: updater install BASE KEY URL | activate BASE VERSION | "
                                   "rollback BASE | status BASE");
      return 2;
    }
    return 0;
  } catch (const UpdateRefused& refusal) {
    nk::log(nk::LogLevel::Warning, std::string("update refused: ") + refusal.what());
  } catch (const std::exception& problem) {
    nk::log(nk::LogLevel::Error, problem.what());
  }
  return 1;
}
