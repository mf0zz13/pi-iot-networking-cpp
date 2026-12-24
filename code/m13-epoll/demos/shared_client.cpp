// The same client, repaired: whoever still needs the object holds a share of it.
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>

class Client : public std::enable_shared_from_this<Client> {
 public:
  using CloseHandler = std::function<void(int)>;

  Client(int number, CloseHandler on_close) : number_(number), on_close_(std::move(on_close)) {}
  ~Client() { std::cout << "  ~Client " << number_ << std::endl; }

  void on_line(const std::string& line) {
    const std::shared_ptr<Client> self = shared_from_this();   // our own share, until we return
    std::cout << "client " << number_ << " says " << line << ", owners: " << self.use_count() << std::endl;
    if (line == "quit") close();
    ++lines_;   // safe: `self` keeps this object alive
    std::cout << "  lines so far: " << lines_ << ", owners: " << self.use_count() << std::endl;
  }

  void close() { on_close_(number_); }

 private:
  int number_;
  int lines_ = 0;
  CloseHandler on_close_;
};

int main() {
  std::map<int, std::shared_ptr<Client>> clients;
  for (const int number : {5, 6}) {
    clients[number] = std::make_shared<Client>(number, [&clients](int gone) { clients.erase(gone); });
  }
  const std::weak_ptr<Client> watcher = clients.at(5);   // looks, but does not own

  clients.at(5)->on_line("hello");
  clients.at(5)->on_line("quit");
  std::cout << "client 5 is " << (watcher.expired() ? "gone" : "still there") << std::endl;

  // An event loop can be the owner: a stored handler that captures the shared_ptr is a share.
  std::function<void()> stored = [client = clients.at(6)] { client->on_line("from the loop"); };
  clients.clear();
  std::cout << "map is empty, the stored handler still works:" << std::endl;
  stored();
  stored = nullptr;   // the loop forgets the handler, and the last share goes with it
  std::cout << "end of main" << std::endl;
}
