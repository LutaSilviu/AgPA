#include "common.hpp"

#include <chrono>
#include <exception>
#include <iostream>

int main(int argc, char **argv) {
    try {
        const Options options = parse_options(argc, argv);
        Grid grid = make_initial_grid(options);

        const auto start = std::chrono::steady_clock::now();
        run_serial(grid, options.generations);
        const auto end = std::chrono::steady_clock::now();

        write_pgm(grid, options.output_path);

        const std::chrono::duration<double> elapsed = end - start;
        std::cout << "rows,cols,generations,total_time\n";
        std::cout << options.rows << ',' << options.cols << ','
                  << options.generations << ',' << elapsed.count() << '\n';
    } catch (const std::exception &error) {
        std::cerr << "error: " << error.what() << '\n';
        print_usage(argv[0], std::cerr);
        return 1;
    }

    return 0;
}
