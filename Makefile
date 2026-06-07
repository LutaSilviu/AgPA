CXX := g++
MPICXX := mpic++
CXXFLAGS := -O3 -std=c++17 -Wall -Wextra

SERIAL_TARGET := life_serial
MPI_TARGET := life_mpi

COMMON_SRC := src/common.cpp
COMMON_HDR := src/common.hpp

.PHONY: all serial mpi clean

all: serial mpi

serial: $(SERIAL_TARGET)

mpi: $(MPI_TARGET)

$(SERIAL_TARGET): src/life_serial.cpp $(COMMON_SRC) $(COMMON_HDR)
	$(CXX) $(CXXFLAGS) src/life_serial.cpp $(COMMON_SRC) -o $@

$(MPI_TARGET): src/life_mpi.cpp $(COMMON_SRC) $(COMMON_HDR)
	$(MPICXX) $(CXXFLAGS) src/life_mpi.cpp $(COMMON_SRC) -o $@

clean:
	rm -f $(SERIAL_TARGET) $(MPI_TARGET)
