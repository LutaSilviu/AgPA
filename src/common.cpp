#include "common.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <climits>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>

namespace {

int parse_positive_int(std::string_view value, const char *name) {
    int parsed = 0;
    const auto *begin = value.data();
    const auto *end = value.data() + value.size();
    const auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end || parsed <= 0) {
        throw std::invalid_argument(std::string(name) + " must be a positive integer");
    }
    return parsed;
}

std::uint64_t parse_seed(std::string_view value) {
    std::uint64_t parsed = 0;
    const auto *begin = value.data();
    const auto *end = value.data() + value.size();
    const auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument("seed must be a non-negative integer");
    }
    return parsed;
}

void validate_cell_count(int rows, int cols) {
    const auto max_size = std::numeric_limits<std::size_t>::max();
    const auto row_count = static_cast<std::size_t>(rows);
    const auto col_count = static_cast<std::size_t>(cols);
    if (row_count != 0 && col_count > max_size / row_count) {
        throw std::overflow_error("grid is too large for this platform");
    }
}

void validate_mpi_count_range(int rows, int cols) {
    const auto cells = static_cast<long long>(rows) * static_cast<long long>(cols);
    if (cells > static_cast<long long>(INT_MAX)) {
        throw std::invalid_argument(
            "grid has more cells than this MPI example supports with int counts");
    }
}

bool is_supported_pattern(const std::string &pattern) {
    return pattern == "random" || pattern == "glider" || pattern == "blinker";
}

void set_wrapped(Grid &grid, int row, int col, std::uint8_t value) {
    grid.at(wrap_index(row, grid.rows), wrap_index(col, grid.cols)) = value;
}

void initialize_glider(Grid &grid) {
    set_wrapped(grid, 0, 1, 1);
    set_wrapped(grid, 1, 2, 1);
    set_wrapped(grid, 2, 0, 1);
    set_wrapped(grid, 2, 1, 1);
    set_wrapped(grid, 2, 2, 1);
}

void initialize_blinker(Grid &grid) {
    const int row = grid.rows / 2;
    const int col = grid.cols / 2;
    set_wrapped(grid, row, col - 1, 1);
    set_wrapped(grid, row, col, 1);
    set_wrapped(grid, row, col + 1, 1);
}

void initialize_random(Grid &grid, std::uint64_t seed) {
    std::mt19937_64 generator(seed);
    std::bernoulli_distribution live_cell(0.30);
    for (auto &cell : grid.cells) {
        cell = live_cell(generator) ? 1 : 0;
    }
}

} // namespace

Grid::Grid(int row_count, int col_count)
    : rows(row_count), cols(col_count),
      cells(static_cast<std::size_t>(row_count) * static_cast<std::size_t>(col_count),
            0) {}

std::uint8_t &Grid::at(int row, int col) {
    return cells[index_2d(row, col, cols)];
}

std::uint8_t Grid::at(int row, int col) const {
    return cells[index_2d(row, col, cols)];
}

Options parse_options(int argc, char **argv) {
    if (argc != 6 && argc != 7) {
        throw std::invalid_argument("invalid number of arguments");
    }

    Options options;
    options.rows = parse_positive_int(argv[1], "rows");
    options.cols = parse_positive_int(argv[2], "cols");
    options.generations = parse_positive_int(argv[3], "generations");
    options.seed = parse_seed(argv[4]);
    options.output_path = argv[5];
    if (argc == 7) {
        options.pattern = argv[6];
    }

    validate_options(options);
    return options;
}

void print_usage(const char *program, std::ostream &out) {
    out << "Usage: " << program
        << " rows cols generations seed output.pgm [random|glider|blinker]\n";
}

void validate_options(const Options &options) {
    validate_cell_count(options.rows, options.cols);
    validate_mpi_count_range(options.rows, options.cols);
    if (options.generations < 0) {
        throw std::invalid_argument("generations must be non-negative");
    }
    if (options.output_path.empty()) {
        throw std::invalid_argument("output path must not be empty");
    }
    if (!is_supported_pattern(options.pattern)) {
        throw std::invalid_argument("pattern must be random, glider, or blinker");
    }
}

std::size_t index_2d(int row, int col, int cols) {
    return static_cast<std::size_t>(row) * static_cast<std::size_t>(cols) +
           static_cast<std::size_t>(col);
}

int wrap_index(int value, int limit) {
    if (value < 0) {
        return limit - 1;
    }
    if (value >= limit) {
        return 0;
    }
    return value;
}

std::uint8_t next_cell_state(std::uint8_t alive, int live_neighbors) {
    return (live_neighbors == 3 || (alive != 0 && live_neighbors == 2)) ? 1 : 0;
}

Grid make_initial_grid(const Options &options) {
    Grid grid(options.rows, options.cols);
    if (options.pattern == "random") {
        initialize_random(grid, options.seed);
    } else if (options.pattern == "glider") {
        initialize_glider(grid);
    } else if (options.pattern == "blinker") {
        initialize_blinker(grid);
    } else {
        throw std::invalid_argument("unsupported initialization pattern");
    }
    return grid;
}

void step_serial(const Grid &current, Grid &next) {
    if (current.rows != next.rows || current.cols != next.cols ||
        current.cells.size() != next.cells.size()) {
        throw std::invalid_argument("serial buffers must have matching dimensions");
    }

    for (int row = 0; row < current.rows; ++row) {
        const int up = wrap_index(row - 1, current.rows);
        const int down = wrap_index(row + 1, current.rows);
        for (int col = 0; col < current.cols; ++col) {
            const int left = wrap_index(col - 1, current.cols);
            const int right = wrap_index(col + 1, current.cols);
            const int neighbors =
                current.at(up, left) + current.at(up, col) + current.at(up, right) +
                current.at(row, left) + current.at(row, right) +
                current.at(down, left) + current.at(down, col) +
                current.at(down, right);
            next.at(row, col) = next_cell_state(current.at(row, col), neighbors);
        }
    }
}

void run_serial(Grid &grid, int generations) {
    Grid next(grid.rows, grid.cols);
    for (int generation = 0; generation < generations; ++generation) {
        step_serial(grid, next);
        grid.cells.swap(next.cells);
    }
}

void write_pgm(const Grid &grid, const std::string &path) {
    std::ofstream output(path, std::ios::binary);
    if (!output) {
        throw std::runtime_error("failed to open output file: " + path);
    }

    output << "P5\n" << grid.cols << ' ' << grid.rows << "\n255\n";
    std::vector<std::uint8_t> pixels(grid.cells.size());
    std::transform(grid.cells.begin(), grid.cells.end(), pixels.begin(),
                   [](std::uint8_t cell) {
                       return static_cast<std::uint8_t>(cell != 0 ? 255 : 0);
                   });
    output.write(reinterpret_cast<const char *>(pixels.data()),
                 static_cast<std::streamsize>(pixels.size()));
    if (!output) {
        throw std::runtime_error("failed to write output file: " + path);
    }
}

int local_row_count(int rank, int process_count, int rows) {
    const int base = rows / process_count;
    const int remainder = rows % process_count;
    return base + (rank < remainder ? 1 : 0);
}

int first_global_row(int rank, int process_count, int rows) {
    const int base = rows / process_count;
    const int remainder = rows % process_count;
    return rank * base + std::min(rank, remainder);
}

std::vector<int> scatter_counts(int process_count, int rows, int cols) {
    std::vector<int> counts(process_count, 0);
    for (int rank = 0; rank < process_count; ++rank) {
        counts[rank] = local_row_count(rank, process_count, rows) * cols;
    }
    return counts;
}

std::vector<int> displacements_from_counts(const std::vector<int> &counts) {
    std::vector<int> displacements(counts.size(), 0);
    for (std::size_t index = 1; index < counts.size(); ++index) {
        displacements[index] = displacements[index - 1] + counts[index - 1];
    }
    return displacements;
}
