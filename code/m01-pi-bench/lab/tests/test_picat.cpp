// Runs the real picat program, the way your shell does, and looks at what comes back:
// standard output, standard error and the exit code.
#include <elf.h>  // NT_PRSTATUS
#include <fcntl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nktest.hpp>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Args = std::vector<std::string>;

const std::string kPicat = LAB_BIN_DIR "/lab_picat";
// A picat that never ends is stopped after this. Under Valgrind (SAN=1 on the Pi) all goes slower.
const bool kValgrind = std::string(std::getenv("LD_PRELOAD") ? std::getenv("LD_PRELOAD") : "").find("vgpreload") != std::string::npos;
const unsigned kMaxSeconds = kValgrind ? 10 : 3;
constexpr rlim_t kMaxOutput = 4 * 1024 * 1024;  // and one that writes without end, here

[[noreturn]] void fail(const std::string& message) { throw nktest::Failure{message}; }

// A fresh folder for each test, deleted afterwards.
struct TempDir {
  fs::path path;
  TempDir() {
    std::string name = (fs::temp_directory_path() / "picat-test-XXXXXX").string();
    if (mkdtemp(name.data()) == nullptr) fail("could not create a temporary folder");
    path = name;
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  std::string file(const std::string& name, const std::string& content) const {
    std::ofstream(path / name, std::ios::binary) << content;
    return (path / name).string();
  }
};

std::string read_back(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// ---- starting picat --------------------------------------------------------------------------

struct Options {
  std::string in = "/dev/null";
  std::string out = "";         // empty: a file whose content ends up in Result::out
  int max_open_files = 0;       // 0: leave the limit alone
  std::size_t max_write = 0;    // not 0: a write() to standard output accepts at most this much
};
struct Result {
  std::string out, err;
  int exit_code = -1;
};

// In the child process: become picat. Never returns.
[[noreturn]] void become_picat(const Args& args) {
  std::vector<char*> argv{const_cast<char*>(kPicat.c_str())};
  for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  alarm(kMaxSeconds);
  const rlimit limit{kMaxOutput, kMaxOutput};
  setrlimit(RLIMIT_FSIZE, &limit);
  execv(kPicat.c_str(), argv.data());
  _exit(127);
}

int exit_code_of(int status) {
  if (WIFEXITED(status)) {
    if (WEXITSTATUS(status) == 127) fail("could not start " + kPicat);
    return WEXITSTATUS(status);
  }
  const int sig = WTERMSIG(status);
  if (sig == SIGALRM) {
    fail("picat was still running after " + std::to_string(kMaxSeconds) +
         " s. Does a loop miss its way out? read() returning 0 means the end.");
  }
  if (sig == SIGXFSZ) {
    fail("picat kept on writing far more than it was given. "
         "Do you stop at read() == 0, and write only as many bytes as read() returned?");
  }
  if (sig == SIGPIPE) {
    fail("picat kept on writing after the test had read enough. "
         "Do you write only as many bytes as read() returned?");
  }
  fail(std::string("picat was killed: ") + strsignal(sig));
}

#if defined(__x86_64__)
unsigned long long& third_argument(user_regs_struct& r) { return r.rdx; }
#elif defined(__aarch64__)
unsigned long long& third_argument(user_regs_struct& r) { return r.regs[2]; }
#else
#error "this test knows 64-bit ARM and 64-bit x86 only"
#endif

// Plays the kernel on a bad day. picat is stopped before and after each of its system calls
// (strace works the same way); whenever it asks to write more than `max` bytes, we lower the
// number, so the real write() accepts only `max` and says so.
int run_with_short_writes(pid_t pid, std::size_t max) {
  int status = 0;
  waitpid(pid, &status, 0);  // stopped at the start of picat
  if (!WIFSTOPPED(status)) return status;  // it could not even start
  // TRACEEXEC: Valgrind starts itself once more on the way to picat. Without this option that
  // second start would look like a deadly signal.
  ptrace(PTRACE_SETOPTIONS, pid, 0,
         PTRACE_O_TRACESYSGOOD | PTRACE_O_EXITKILL | PTRACE_O_TRACEEXEC);
  bool lowered = false;
  unsigned long long wanted = 0;
  long deliver = 0;
  while (true) {
    ptrace(PTRACE_SYSCALL, pid, 0, deliver);
    deliver = 0;
    if (waitpid(pid, &status, 0) < 0) fail("lost track of picat");
    if (!WIFSTOPPED(status)) return status;  // it ended
    if (status >> 8 == (SIGTRAP | (PTRACE_EVENT_EXEC << 8))) continue;  // only news, no signal
    if (WSTOPSIG(status) != (SIGTRAP | 0x80)) {
      deliver = WSTOPSIG(status);  // an ordinary signal: pass it on
      continue;
    }
    __ptrace_syscall_info info{};
    ptrace(PTRACE_GET_SYSCALL_INFO, pid, sizeof info, &info);
    user_regs_struct regs{};
    iovec view{&regs, sizeof regs};
    if (info.op == PTRACE_SYSCALL_INFO_ENTRY && info.entry.nr == SYS_write &&
        info.entry.args[0] == 1 && info.entry.args[2] > max) {
      ptrace(PTRACE_GETREGSET, pid, NT_PRSTATUS, &view);
      wanted = third_argument(regs);
      third_argument(regs) = max;
      ptrace(PTRACE_SETREGSET, pid, NT_PRSTATUS, &view);
      lowered = true;
    } else if (info.op == PTRACE_SYSCALL_INFO_EXIT && lowered) {
      ptrace(PTRACE_GETREGSET, pid, NT_PRSTATUS, &view);
      third_argument(regs) = wanted;  // the program must not notice our meddling
      ptrace(PTRACE_SETREGSET, pid, NT_PRSTATUS, &view);
      lowered = false;
    }
  }
}

// Files, not pipes, carry the input and output, so big tests cannot get stuck.
Result picat(const Args& args, const Options& options = {}) {
  TempDir dir;
  const std::string out = options.out.empty() ? dir.file("out", "") : options.out;
  const std::string err = dir.file("err", "");

  const pid_t pid = fork();
  if (pid < 0) fail("fork failed");
  if (pid == 0) {
    const int in_fd = open(options.in.c_str(), O_RDONLY);
    const int out_fd = open(out.c_str(), O_WRONLY);
    const int err_fd = open(err.c_str(), O_WRONLY);
    if (in_fd < 0 || out_fd < 0 || err_fd < 0) _exit(127);
    dup2(in_fd, 0);
    dup2(out_fd, 1);
    dup2(err_fd, 2);
    close(in_fd);
    close(out_fd);
    close(err_fd);
    if (options.max_open_files > 0) {
      const auto n = static_cast<rlim_t>(options.max_open_files);
      const rlimit limit{n, n};
      setrlimit(RLIMIT_NOFILE, &limit);
    }
    if (options.max_write > 0) {
      setenv("ASAN_OPTIONS", "detect_leaks=0", 1);  // the leak checker cannot run while we trace
      ptrace(PTRACE_TRACEME, 0, 0, 0);
    }
    become_picat(args);
  }

  int status = 0;
  if (options.max_write > 0) status = run_with_short_writes(pid, options.max_write);
  else waitpid(pid, &status, 0);

  Result result;
  result.exit_code = exit_code_of(status);
  if (options.out.empty()) result.out = read_back(out);
  result.err = read_back(err);
  return result;
}

// ---- checks with messages you can act on -----------------------------------------------------

// Compares long outputs without printing them.
void expect_output(const Result& r, const std::string& expected) {
  if (r.out == expected) return;
  std::size_t at = 0;
  while (at < r.out.size() && at < expected.size() && r.out[at] == expected[at]) ++at;
  std::string message = "standard output is wrong from byte " + std::to_string(at) + " on: got " +
                        std::to_string(r.out.size()) + " bytes, expected " +
                        std::to_string(expected.size()) + ".";
  if (!r.err.empty()) message += "\n        standard error said: " + r.err.substr(0, 200);
  fail(message);
}

void expect_error(const Result& r, const std::string& expected) {
  if (r.err == expected) return;
  const auto shown = [](std::string s) {
    if (s.empty()) return std::string("(nothing)\n");
    if (s.size() > 300) s = s.substr(0, 300) + "...\n";
    for (std::size_t at = 0; (at = s.find('\n', at) + 1) != 0 && at < s.size();) s.insert(at, 8, ' ');
    return s;
  };
  fail("standard error is wrong. It said:\n        " + shown(r.err) + "        expected:\n        " +
       shown(expected));
}

void expect_exit(const Result& r, int expected) {
  if (r.exit_code == expected) return;
  fail("exit code was " + std::to_string(r.exit_code) + ", expected " + std::to_string(expected) +
       ". Standard error said: " + (r.err.empty() ? "(nothing)" : r.err.substr(0, 200)));
}

// Every byte value, in a pattern that does not repeat every 4096 bytes.
std::string binary_data(std::size_t size) {
  std::string data(size, '\0');
  for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<char>((i * 7 + i / 251) & 0xff);
  return data;
}

// ---- the tests -------------------------------------------------------------------------------

TEST_CASE("copies one small file and exits with 0") {
  TempDir dir;
  const Result r = picat({dir.file("a.txt", "hello from the Pi\n")});
  expect_output(r, "hello from the Pi\n");
  expect_error(r, "");
  expect_exit(r, 0);
}

TEST_CASE("copies an empty file: no output, exit code 0") {
  TempDir dir;
  const Result r = picat({dir.file("empty", "")});
  expect_output(r, "");
  expect_error(r, "");
  expect_exit(r, 0);
}

TEST_CASE("copies 300,000 bytes of binary data exactly, zero bytes included") {
  TempDir dir;
  const std::string data = binary_data(300'000);
  const Result r = picat({dir.file("data.bin", data)});
  expect_output(r, data);
  expect_exit(r, 0);
}

TEST_CASE("copies several files in the order given") {
  TempDir dir;
  const Result r = picat({dir.file("1", "one\n"), dir.file("2", "two\n"), dir.file("3", "three\n")});
  expect_output(r, "one\ntwo\nthree\n");
  expect_exit(r, 0);
}

TEST_CASE("without arguments, copies standard input") {
  TempDir dir;
  const Result r = picat({}, {.in = dir.file("in", "typed text\n")});
  expect_output(r, "typed text\n");
  expect_exit(r, 0);
}

TEST_CASE("'-' means standard input, and may appear twice") {
  TempDir dir;
  const Result r = picat({"-", dir.file("b", "file\n"), "-"}, {.in = dir.file("in", "input\n")});
  expect_error(r, "");  // the second '-' finds standard input at its end; that is not an error
  expect_output(r, "input\nfile\n");
  expect_exit(r, 0);
}

TEST_CASE("a short read is not the end: input that arrives in pieces is copied in full") {
  int to_picat[2], from_picat[2];
  if (pipe(to_picat) != 0 || pipe(from_picat) != 0) fail("pipe failed");
  const pid_t pid = fork();
  if (pid < 0) fail("fork failed");
  if (pid == 0) {
    dup2(to_picat[0], 0);
    dup2(from_picat[1], 1);
    for (int fd : {to_picat[0], to_picat[1], from_picat[0], from_picat[1]}) close(fd);
    become_picat({});
  }
  close(to_picat[0]);
  close(from_picat[1]);
  std::signal(SIGPIPE, SIG_IGN);  // if picat quits early we want to report it, not die

  // Send the second piece only after the first came out, so picat really sees two reads.
  std::string got;
  char buffer[256];
  for (const std::string piece : {"first piece, ", "second piece\n"}) {
    if (write(to_picat[1], piece.data(), piece.size()) < 0) break;
    const std::size_t target = got.size() + piece.size();
    while (got.size() < target) {
      const ssize_t n = read(from_picat[0], buffer, sizeof buffer);
      if (n <= 0) break;
      got.append(buffer, static_cast<std::size_t>(n));
    }
  }
  close(to_picat[1]);  // now the input really has ended
  close(from_picat[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  const int code = exit_code_of(status);
  CHECK_EQ(got, "first piece, second piece\n");
  CHECK_EQ(code, 0);
}

TEST_CASE("a short write is not a failure: the rest is written by further calls") {
  TempDir dir;
  const std::string data = binary_data(20'000);
  const Result r = picat({dir.file("data.bin", data)}, {.max_write = 1000});
  expect_output(r, data);
  expect_exit(r, 0);
}

TEST_CASE("a missing file is reported on standard error, the others are still copied, exit code 1") {
  TempDir dir;
  const std::string missing = (dir.path / "nothing-here").string();
  const Result r = picat({dir.file("a", "before\n"), missing, dir.file("b", "after\n")});
  expect_output(r, "before\nafter\n");
  expect_error(r, "picat: " + missing + ": No such file or directory\n");
  expect_exit(r, 1);
}

TEST_CASE("a folder opens but cannot be read: the read error is reported, exit code 1") {
  TempDir dir;
  const Result r = picat({dir.path.string(), dir.file("b", "after\n")});
  expect_output(r, "after\n");
  expect_error(r, "picat: " + dir.path.string() + ": Is a directory\n");
  expect_exit(r, 1);
}

TEST_CASE("a read error on standard input is reported under the name stdin") {
  TempDir dir;
  const Result r = picat({}, {.in = dir.path.string()});
  expect_error(r, "picat: stdin: Is a directory\n");
  expect_exit(r, 1);
}

TEST_CASE("when the output is full, says so once, stops at once, exit code 1") {
  TempDir dir;
  // /dev/full is a pretend disk with no space left: every write to it fails.
  const Result r = picat({dir.file("a", "one"), dir.file("b", "two")}, {.out = "/dev/full"});
  expect_error(r, "picat: stdout: No space left on device\n");
  expect_exit(r, 1);
}

TEST_CASE("an unknown option prints the usage line, copies nothing, exit code 2") {
  TempDir dir;
  const std::string a = dir.file("a", "must not appear\n");
  for (const std::string option : {"-n", "--", "-verbose"}) {
    const Result r = picat({a, option});
    expect_output(r, "");
    expect_error(r, "usage: picat [FILE...]\n");
    expect_exit(r, 2);
  }
}

TEST_CASE("closes every file it opens: 100 files with room for only 20 open at once") {
  TempDir dir;
  Args names;
  std::string expected;
  for (int i = 0; i < 100; ++i) {
    const std::string text = "file " + std::to_string(i) + "\n";
    names.push_back(dir.file(std::to_string(i), text));
    expected += text;
  }
  const Result r = picat(names, {.max_open_files = 20});
  expect_error(r, "");  // "Too many open files" here means a close() is missing
  expect_output(r, expected);
  expect_exit(r, 0);
}

TEST_MAIN()
