# Makefile TCP Server/Client - Tic-Tac-Toe (De tai 1 - Lap trinh mang)

CC = gcc
CFLAGS = -Wall -Wextra -pthread -Icommon

# Thu muc (giu nguyen cau truc goc, bo sung common/)
COMMON_DIR = common
SERVER_DIR = TCP_Server
CLIENT_DIR = TCP_Client

COMMON_SRCS = $(COMMON_DIR)/net_utils.c
COMMON_HDRS = $(COMMON_DIR)/protocol.h $(COMMON_DIR)/net_utils.h

.PHONY: all server client run_server run_client clean clean-logs clean-all

# Targets
all: server client

# Build server
server: $(SERVER_DIR)/server.c $(COMMON_SRCS) $(COMMON_HDRS)
	$(CC) $(CFLAGS) $(SERVER_DIR)/server.c $(COMMON_SRCS) -o $(SERVER_DIR)/server

# Build client
client: $(CLIENT_DIR)/client.c $(COMMON_SRCS) $(COMMON_HDRS)
	$(CC) $(CFLAGS) $(CLIENT_DIR)/client.c $(COMMON_SRCS) -o $(CLIENT_DIR)/client

# Run server (mac dinh port 8080)
run_server: server
	@echo "Starting server on port 8080..."
	./$(SERVER_DIR)/server 8080

# Run client (mac dinh localhost:8080)
run_client: client
	@echo "Starting client connecting to 127.0.0.1:8080..."
	./$(CLIENT_DIR)/client 127.0.0.1 8080

# Xoa file thuc thi
clean:
	rm -f $(SERVER_DIR)/server
	rm -f $(CLIENT_DIR)/client
	rm -f *.o $(COMMON_DIR)/*.o $(SERVER_DIR)/*.o $(CLIENT_DIR)/*.o

# Xoa file log va file tam sau khi demo (giu nguyen users.txt)
clean-logs:
	rm -f $(SERVER_DIR)/server.log
	rm -f $(SERVER_DIR)/match_logs/*.log
	rm -f $(CLIENT_DIR)/match_logs/*.log
	rm -f *.tmp $(SERVER_DIR)/*.tmp $(CLIENT_DIR)/*.tmp *.bak

# Don sach toan bo file build, log va file tam
clean-all: clean clean-logs
