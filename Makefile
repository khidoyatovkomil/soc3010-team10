# Team 10 - SOC 3010 term project. Owner: Xen Andrey (Operations & report).
#   make        builds server, worker, client in the root
#   make clean  removes them
#   make test   runs tests/run_rows.sh
# Recipe lines start with a TAB, not spaces.

CC      = gcc
CFLAGS  = -Wall -Wextra -g -pthread

SERVER_SRC = src/server.c src/srv_client.c src/scheduler.c src/jobs.c src/proto.c
WORKER_SRC = src/worker.c src/proto.c
CLIENT_SRC = src/client.c src/proto.c
HEADERS    = $(wildcard src/*.h)

all: server worker client

server: $(SERVER_SRC) $(HEADERS)
	$(CC) $(CFLAGS) -o server $(SERVER_SRC)

worker: $(WORKER_SRC) $(HEADERS)
	$(CC) $(CFLAGS) -o worker $(WORKER_SRC)

client: $(CLIENT_SRC) $(HEADERS)
	$(CC) $(CFLAGS) -o client $(CLIENT_SRC)

clean:
	rm -f server worker client

test: all
	./tests/run_rows.sh

.PHONY: all clean test
