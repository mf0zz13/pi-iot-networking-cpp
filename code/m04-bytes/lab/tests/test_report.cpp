// Checks the given program, report.cpp, built with the header under test. It needs TODO 1 to 7.
#include <nktest.hpp>

#include <sys/wait.h>

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lamps.hpp"

namespace {

struct Result {
  int code;           // the exit code, or -1 if the program did not end normally
  std::string text;   // what reached the pipe
};

// Runs a line of shell. `lab_report` in it stands for the program.
Result shell(std::string line) {
  const std::string name = "lab_report";
  const std::size_t at = line.find(name);
  line.replace(at, name.size(), "'" LAB_BIN_DIR "/lab_report'");
  std::FILE* pipe = ::popen(line.c_str(), "r");
  if (pipe == nullptr) throw std::runtime_error("popen failed");
  Result result{-1, ""};
  for (int c = std::fgetc(pipe); c != EOF; c = std::fgetc(pipe)) result.text += static_cast<char>(c);
  const int status = ::pclose(pipe);
  if (WIFEXITED(status)) result.code = WEXITSTATUS(status);
  return result;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// An LED that writes down every request, and can fail when it is switched off.
class LoggedLed : public nk::OutputPin {
 public:
  LoggedLed(std::vector<bool>& log, bool stuck) : log_(log), stuck_(stuck) {}
  void set(bool on) override {
    log_.push_back(on);
    if (stuck_ && !on) throw std::runtime_error("stuck");
  }
  bool get() const override { return !log_.empty() && log_.back(); }

 private:
  std::vector<bool>& log_;
  bool stuck_;
};

}  // namespace

TEST_CASE("report: encode fails if its output is lost") {
  // Standard error goes to our pipe, and standard output to a pretend disk with no space left.
  const Result r = shell("lab_report encode 7 300 5 -200 porch 2>&1 >/dev/full");
  CHECK_EQ(r.text, "error: cannot write to standard output\n");
  CHECK_EQ(r.code, 1);
}

TEST_CASE("report: the length of a name counts bytes, not letters") {
  const Result one = shell("lab_report encode 7 300 5 -200 '\xC3\xA9' 2>&1");
  CHECK_EQ(one.code, 0);
  CHECK_EQ(one.text.size(), 9u);
  CHECK_EQ(int{static_cast<unsigned char>(one.text[6])}, 2);
  std::string letters;
  for (int i = 0; i < 128; ++i) letters += "\xC3\xA9";   // 128 letters, 256 bytes
  const Result many = shell("lab_report encode 7 300 5 -200 '" + letters + "' 2>&1");
  CHECK_EQ(many.text, "error: a name has at most 255 bytes\n");
  CHECK_EQ(many.code, 1);
}

TEST_CASE("report: decode prints a received name without its control bytes") {
  // The name is five bytes: h, ESC (hex 1b), i, c3, a9. No lamps, so nothing lights up.
  const Result r = shell("printf '\\007\\001\\054\\000\\011\\051\\005h\\033i\\303\\251' | lab_report decode 2>&1");
  CHECK(contains(r.text, "node 7 (h.i..), report 300, lamps 0, 23.45 C\n"));
  CHECK_EQ(r.code, 0);
}

TEST_CASE("report: decode stops reading after the largest possible report") {
  const Result r = shell("head -c 100000 /dev/zero | lab_report decode 2>&1");
  CHECK(contains(r.text, "bad report: "));
  CHECK_EQ(r.code, 1);
  CHECK(r.text.size() < 2000);   // 263 bytes make 17 lines of dump
}

TEST_CASE("lamps: off() asks every LED, also after one has failed, and then reports it") {
  std::vector<bool> red, yellow, green;
  Lamps lamps(std::make_unique<LoggedLed>(red, true), std::make_unique<LoggedLed>(yellow, false),
              std::make_unique<LoggedLed>(green, false));
  lamps.show(7);
  CHECK_THROWS(lamps.off(), std::runtime_error);
  CHECK((red == std::vector<bool>{true, false}));
  CHECK((yellow == std::vector<bool>{true, false}));
  CHECK((green == std::vector<bool>{true, false}));
}

TEST_CASE("lamps: the destructor asks every LED too, and never throws") {
  std::vector<bool> red, yellow, green;
  try {
    Lamps lamps(std::make_unique<LoggedLed>(red, true), std::make_unique<LoggedLed>(yellow, true),
                std::make_unique<LoggedLed>(green, false));
    lamps.show(7);
    throw std::logic_error("something else went wrong");
  } catch (const std::logic_error&) {
  }
  CHECK((red == std::vector<bool>{true, false}));
  CHECK((yellow == std::vector<bool>{true, false}));
  CHECK((green == std::vector<bool>{true, false}));
}

TEST_MAIN()
