// Reads a soak record and answers for every column: is it level, or does it climb?
//   trend FILE.csv         the first line holds the names, the first column is the time in seconds
//   trend example          prints an invented record of 24 hours with one illness in it
#include <algorithm>
#include <cmath>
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

double average(const std::vector<double>& values, std::size_t from, std::size_t to) {
  double sum = 0;
  for (std::size_t i = from; i < to; ++i) sum += values[i];
  return sum / static_cast<double>(to - from);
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
  std::vector<std::vector<double>> columns(names.size());
  while (std::getline(file, line)) {
    const std::vector<std::string> cells = split(line);
    if (cells.size() != names.size()) continue;            // the power went off in this line
    std::vector<double> numbers;
    try {
      for (const std::string& cell : cells) numbers.push_back(std::stod(cell));
    } catch (const std::exception&) {
      continue;                                            // "-": there was no answer
    }
    for (std::size_t i = 0; i < numbers.size(); ++i) columns[i].push_back(numbers[i]);
  }
  const std::size_t rows = columns[0].size();
  if (rows < 8) {
    std::cerr << "too short: " << rows << " usable lines\n";
    return 1;
  }

  // The first quarter is warm-up. We compare the second quarter with the last one, because single
  // values jump and averages do not.
  const std::size_t quarter = rows / 4;
  const double days = (average(columns[0], rows - quarter, rows) - average(columns[0], quarter, 2 * quarter)) / 86400;
  std::cout << std::left << std::setw(13) << "column" << std::right << std::setw(9) << "lowest" << std::setw(9)
            << "highest" << std::setw(9) << "early" << std::setw(9) << "late" << std::setw(11) << "per day\n";
  for (std::size_t i = 1; i < names.size(); ++i) {
    const auto [lowest, highest] = std::minmax_element(columns[i].begin(), columns[i].end());
    const double early = average(columns[i], quarter, 2 * quarter), late = average(columns[i], rows - quarter, rows);
    std::cout << std::left << std::setw(13) << names[i] << std::right << std::fixed << std::setprecision(1)
              << std::setw(9) << *lowest << std::setw(9) << *highest << std::setw(9) << early << std::setw(9)
              << late << std::setw(10) << std::showpos << (late - early) / days << std::noshowpos << "\n";
  }
}
