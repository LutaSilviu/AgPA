#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

struct Options {
    int rows = 0;
    int cols = 0;
    int generations = 0;
    std::uint64_t seed = 0;
    std::string output_path;
    std::string pattern = "random";
};

struct Grid {
    int rows = 0;
    int cols = 0;
    std::vector<std::uint8_t> cells;

    Grid() = default;
    Grid(int row_count, int col_count);

    std::uint8_t &at(int row, int col);
    std::uint8_t at(int row, int col) const;
};

Options parse_options(int argc, char **argv);
void print_usage(const char *program, std::ostream &out);
void validate_options(const Options &options);

std::size_t index_2d(int row, int col, int cols);
int wrap_index(int value, int limit);
std::uint8_t next_cell_state(std::uint8_t alive, int live_neighbors);

Grid make_initial_grid(const Options &options);
void step_serial(const Grid &current, Grid &next);
void run_serial(Grid &grid, int generations);
void write_pgm(const Grid &grid, const std::string &path);

int local_row_count(int rank, int process_count, int rows);
int first_global_row(int rank, int process_count, int rows);
std::vector<int> scatter_counts(int process_count, int rows, int cols);
std::vector<int> displacements_from_counts(const std::vector<int> &counts);
