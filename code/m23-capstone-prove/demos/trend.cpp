// Reads a soak record and answers for every column: is it level, or does it climb?
//   trend FILE.csv         the first line holds the names, the first column is the time in seconds
//   trend example          prints an invented record of 24 hours with one illness in it
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> cells;
  std::istringstream text(line);
  for (std::string cell; std::getline(text, cell, ',');) cells.push_back(cell);
  return cells;
}

// A healthy device, one line per minute, apart from this: every lost connection (every 45 minutes)
// leaves one descriptor open.
void example() {
  std::cout << "time_s,memory_kb,descriptors,cpu_c\n";
  for (int minute = 0; minute < 24 * 60; ++minute) {
    const int memory = 9800 + 400 * std::min(minute, 60) / 60 + minute % 7 * 8;   // warm-up, then level
    const int descriptors = 17 + minute / 45;
    const double cpu = 51 + 3 * std::sin(minute / 1440.0 * 6.283) + minute % 5 * 0.4;
    std::cout << minute * 60 << "," << memory << "," << descriptors << "," << cpu << "\n";
  }
}

struct Point {
  double time, value;
};

// The averages of time and value over points[from] to points[to - 1].
Point average(const std::vector<Point>& points, std::size_t from, std::size_t to) {
  Point sum{0, 0};
  for (std::size_t i = from; i < to; ++i) sum = {sum.time + points[i].time, sum.value + points[i].value};
  const double count = static_cast<double>(to - from);
  return {sum.time / count, sum.value / count};
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: trend FILE.csv | trend example\n";
    return 2;
  }
  if (std::string(argv[1]) == "example") return example(), 0;

  std::ifstream file(argv[1]);
  std::string line;
  if (!std::getline(file, line)) {
    std::cerr << "cannot read " << argv[1] << "\n";
    return 1;
  }
  const std::vector<std::string> names = split(line);
  std::vector<std::vector<Point>> columns(names.size());
  while (std::getline(file, line)) {
    const std::vector<std::string> cells = split(line);
    if (cells.size() != names.size()) continue;            // the power went off in this line
    for (std::size_t i = 1; i < cells.size(); ++i) {
      if (cells[i] == "-") continue;                       // there was no answer
      columns[i].push_back({std::atof(cells[0].c_str()), std::atof(cells[i].c_str())});
    }
  }

  std::cout << std::left << std::setw(13) << "column" << std::right << std::setw(9) << "lowest" << std::setw(9)
            << "highest" << std::setw(9) << "early" << std::setw(9) << "late" << std::setw(10) << "per day" << "\n"
            << std::fixed << std::setprecision(1);
  for (std::size_t i = 1; i < names.size(); ++i) {
    const std::vector<Point>& points = columns[i];
    std::cout << std::left << std::setw(13) << names[i] << std::right;
    const std::size_t quarter = points.size() / 4;
    if (quarter < 2) {
      std::cout << "  too few values\n";
      continue;
    }
    // The first quarter is warm-up. We compare the second quarter with the last one, because single
    // values jump and averages do not.
    const Point early = average(points, quarter, 2 * quarter);
    const Point late = average(points, points.size() - quarter, points.size());
    const auto [lowest, highest] = std::minmax_element(
        points.begin(), points.end(), [](const Point& a, const Point& b) { return a.value < b.value; });
    const double days = (late.time - early.time) / 86400;
    std::cout << std::setw(9) << lowest->value << std::setw(9) << highest->value << std::setw(9) << early.value
              << std::setw(9) << late.value << std::setw(10) << std::showpos << (late.value - early.value) / days
              << std::noshowpos << "\n";
  }
}
