CC = gcc
CFLAGS = -Wall -Wextra -O2 -Iinclude -pthread
LDFLAGS = -pthread

BIN_DIR = bin
SRC_DIR = src

all: directories $(BIN_DIR)/source_migrator $(BIN_DIR)/dest_daemon

directories:
	mkdir -p $(BIN_DIR) results

$(BIN_DIR)/source_migrator: $(SRC_DIR)/source_migrator.c $(SRC_DIR)/guest_workload.c include/common.h include/guest_workload.h
	$(CC) $(CFLAGS) $(SRC_DIR)/source_migrator.c $(SRC_DIR)/guest_workload.c -o $@ $(LDFLAGS)

$(BIN_DIR)/dest_daemon: $(SRC_DIR)/dest_daemon.c $(SRC_DIR)/telemetry.c include/common.h
	$(CC) $(CFLAGS) $(SRC_DIR)/dest_daemon.c $(SRC_DIR)/telemetry.c -o $@ $(LDFLAGS)

clean:
	rm -rf $(BIN_DIR) *.o results/*.csv

.PHONY: all directories clean
