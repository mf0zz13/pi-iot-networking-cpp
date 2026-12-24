// BROKEN ON PURPOSE. A client object is destroyed while one of its own functions is running.
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>

class Client {
 public:
  using CloseHandler = std::function<void(int)>;

  Client(int number, CloseHandler on_close) : number_(number), on_close_(std::move(on_close)) {}
  ~Client() { std::cout << "  ~Client " << number_ << ": this object is gone" << std::endl; }

  void on_line(const std::string& line) {
    std::cout << "client " << number_ << " says " << line << std::endl;
    if (line == "quit") close();
    ++lines_;   // (2) ... and we come back here, into an object that no longer exists
    std::cout << "  lines so far: " << lines_ << std::endl;
  }

  void close() { on_close_(number_); }

 private:
  int number_;
  int lines_ = 0;
  CloseHandler on_close_;
};

int main() {
  std::map<int, std::unique_ptr<Client>> clients;   // the server owns its clients
  for (const int number : {5, 6}) {
    clients[number] = std::make_unique<Client>(number, [&clients](int gone) {
      clients.erase(gone);   // (1) the unique_ptr goes, and the Client with it
    });
  }
  clients.at(5)->on_line("hello");
  clients.at(5)->on_line("quit");
  std::cout << clients.size() << " client left" << std::endl;
}
