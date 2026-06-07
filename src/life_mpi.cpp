#include "common.hpp"

#define OMPI_SKIP_MPICXX 1
#include <mpi.h>

#include <algorithm>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int TagTop = 101;
constexpr int TagBottom = 202;

void check_mpi(int status, const char *operation) {
    if (status == MPI_SUCCESS) {
        return;
    }

    char message[MPI_MAX_ERROR_STRING] = {};
    int length = 0;
    MPI_Error_string(status, message, &length);
    throw std::runtime_error(std::string(operation) + " failed: " +
                             std::string(message, static_cast<std::size_t>(length)));
}

std::size_t local_index(int local_row_with_halo, int col, int cols) {
    return index_2d(local_row_with_halo, col, cols);
}

void compute_local_rows(const std::vector<std::uint8_t> &current,
                        std::vector<std::uint8_t> &next, int cols, int first_row,
                        int last_row) {
    if (first_row > last_row) {
        return;
    }

    for (int row = first_row; row <= last_row; ++row) {
        for (int col = 0; col < cols; ++col) {
            const int left = wrap_index(col - 1, cols);
            const int right = wrap_index(col + 1, cols);
            const int neighbors =
                current[local_index(row - 1, left, cols)] +
                current[local_index(row - 1, col, cols)] +
                current[local_index(row - 1, right, cols)] +
                current[local_index(row, left, cols)] +
                current[local_index(row, right, cols)] +
                current[local_index(row + 1, left, cols)] +
                current[local_index(row + 1, col, cols)] +
                current[local_index(row + 1, right, cols)];
            next[local_index(row, col, cols)] =
                next_cell_state(current[local_index(row, col, cols)], neighbors);
        }
    }
}

void print_timing_header_and_values(const Options &options, int process_count,
                                    double total_time, double comm_time,
                                    double compute_time) {
    std::cout << "rows,cols,generations,processes,total_time,comm_time,compute_time\n";
    std::cout << options.rows << ',' << options.cols << ',' << options.generations
              << ',' << process_count << ',' << total_time << ',' << comm_time
              << ',' << compute_time << '\n';
}

} // namespace

int main(int argc, char **argv) {
    check_mpi(MPI_Init(&argc, &argv), "MPI_Init");

    int rank = 0;
    int process_count = 1;
    check_mpi(MPI_Comm_rank(MPI_COMM_WORLD, &rank), "MPI_Comm_rank");
    check_mpi(MPI_Comm_size(MPI_COMM_WORLD, &process_count), "MPI_Comm_size");

    try {
        const Options options = parse_options(argc, argv);
        if (process_count > options.rows) {
            throw std::invalid_argument("number of MPI processes cannot exceed rows");
        }

        const int local_rows = local_row_count(rank, process_count, options.rows);
        const int up_rank = (rank - 1 + process_count) % process_count;
        const int down_rank = (rank + 1) % process_count;

        std::vector<int> counts = scatter_counts(process_count, options.rows, options.cols);
        std::vector<int> displacements = displacements_from_counts(counts);

        Grid global_initial;
        if (rank == 0) {
            global_initial = make_initial_grid(options);
        }

        std::vector<std::uint8_t> current(
            static_cast<std::size_t>(local_rows + 2) *
                static_cast<std::size_t>(options.cols),
            0);
        std::vector<std::uint8_t> next(current.size(), 0);

        check_mpi(MPI_Scatterv(rank == 0 ? global_initial.cells.data() : nullptr,
                               counts.data(), displacements.data(), MPI_UNSIGNED_CHAR,
                               current.data() + local_index(1, 0, options.cols),
                               counts[rank], MPI_UNSIGNED_CHAR, 0, MPI_COMM_WORLD),
                  "MPI_Scatterv");

        check_mpi(MPI_Barrier(MPI_COMM_WORLD), "MPI_Barrier");
        const double total_start = MPI_Wtime();
        double local_comm_time = 0.0;
        double local_compute_time = 0.0;

        for (int generation = 0; generation < options.generations; ++generation) {
            MPI_Request requests[4] = {};

            const double comm_start = MPI_Wtime();
            check_mpi(MPI_Irecv(current.data() + local_index(0, 0, options.cols),
                                options.cols, MPI_UNSIGNED_CHAR, up_rank, TagBottom,
                                MPI_COMM_WORLD, &requests[0]),
                      "MPI_Irecv top halo");
            check_mpi(MPI_Irecv(current.data() +
                                    local_index(local_rows + 1, 0, options.cols),
                                options.cols, MPI_UNSIGNED_CHAR, down_rank, TagTop,
                                MPI_COMM_WORLD, &requests[1]),
                      "MPI_Irecv bottom halo");
            check_mpi(MPI_Isend(current.data() + local_index(1, 0, options.cols),
                                options.cols, MPI_UNSIGNED_CHAR, up_rank, TagTop,
                                MPI_COMM_WORLD, &requests[2]),
                      "MPI_Isend first local row");
            check_mpi(MPI_Isend(current.data() + local_index(local_rows, 0, options.cols),
                                options.cols, MPI_UNSIGNED_CHAR, down_rank, TagBottom,
                                MPI_COMM_WORLD, &requests[3]),
                      "MPI_Isend last local row");
            local_comm_time += MPI_Wtime() - comm_start;

            const double interior_compute_start = MPI_Wtime();
            compute_local_rows(current, next, options.cols, 2, local_rows - 1);
            local_compute_time += MPI_Wtime() - interior_compute_start;

            const double wait_start = MPI_Wtime();
            check_mpi(MPI_Waitall(4, requests, MPI_STATUSES_IGNORE), "MPI_Waitall");
            local_comm_time += MPI_Wtime() - wait_start;

            const double border_compute_start = MPI_Wtime();
            compute_local_rows(current, next, options.cols, 1, 1);
            if (local_rows > 1) {
                compute_local_rows(current, next, options.cols, local_rows, local_rows);
            }
            local_compute_time += MPI_Wtime() - border_compute_start;

            std::swap(current, next);
        }

        const double local_total_time = MPI_Wtime() - total_start;
        double total_time = 0.0;
        double comm_time = 0.0;
        double compute_time = 0.0;
        check_mpi(MPI_Reduce(&local_total_time, &total_time, 1, MPI_DOUBLE, MPI_MAX, 0,
                             MPI_COMM_WORLD),
                  "MPI_Reduce total_time");
        check_mpi(MPI_Reduce(&local_comm_time, &comm_time, 1, MPI_DOUBLE, MPI_MAX, 0,
                             MPI_COMM_WORLD),
                  "MPI_Reduce comm_time");
        check_mpi(MPI_Reduce(&local_compute_time, &compute_time, 1, MPI_DOUBLE,
                             MPI_MAX, 0, MPI_COMM_WORLD),
                  "MPI_Reduce compute_time");

        std::vector<std::uint8_t> global_result;
        if (rank == 0) {
            global_result.resize(static_cast<std::size_t>(options.rows) *
                                 static_cast<std::size_t>(options.cols));
        }

        check_mpi(MPI_Gatherv(current.data() + local_index(1, 0, options.cols),
                              counts[rank], MPI_UNSIGNED_CHAR,
                              rank == 0 ? global_result.data() : nullptr,
                              counts.data(), displacements.data(), MPI_UNSIGNED_CHAR, 0,
                              MPI_COMM_WORLD),
                  "MPI_Gatherv");

        if (rank == 0) {
            Grid output(options.rows, options.cols);
            output.cells = std::move(global_result);
            write_pgm(output, options.output_path);
            print_timing_header_and_values(options, process_count, total_time, comm_time,
                                           compute_time);
        }
    } catch (const std::exception &error) {
        if (rank == 0) {
            std::cerr << "error: " << error.what() << '\n';
            print_usage(argv[0], std::cerr);
        }
        MPI_Abort(MPI_COMM_WORLD, 1);
    }

    check_mpi(MPI_Finalize(), "MPI_Finalize");
    return 0;
}
