// TCP_Client/client.c
// TCP Client dung I/O Multiplexing (select() tren STDIN + socket) cho game Tic-Tac-Toe
// Compile: dung Makefile o thu muc goc (make client)
// Usage: ./TCP_Client/client <server_ip> <port>

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../common/net_utils.h"
#include "../common/protocol.h"

/* =================== TRANG THAI CLIENT =================== */
typedef enum {
    PROMPT_MAIN = 0,
    PROMPT_REG_USER,
    PROMPT_REG_PASS,
    PROMPT_LOGIN_USER,
    PROMPT_LOGIN_PASS,
    PROMPT_CHALLENGE_TARGET
} input_prompt_t;

static int g_sock = -1;
static int g_running = 1;
static user_state_t g_state = STATE_UNAUTH;
static input_prompt_t g_prompt = PROMPT_MAIN;

static char g_username[MAX_USERNAME] = "";
static char g_tmp_user[MAX_USERNAME] = "";
static int g_score = 0;
static int g_rank = 0;

/* Thach dau */
static char g_challenge_peer[MAX_USERNAME] = "";
static int g_peer_score = 0;
static int g_peer_rank = 0;

/* Tran dau */
static int g_match_id = 0;
static char g_my_symbol = 'X';
static char g_opp_symbol = 'O';
static char g_opponent[MAX_USERNAME] = "";
static int g_my_turn = 0;
static char g_board[BOARD_N][BOARD_N];

/* File log tran gan nhat */
static char g_logs_dir[256] = "match_logs";
static char g_last_log_path[512] = "";

/* Bo dem doc STDIN khong dung stdio buffer (tranh xung dot voi select()) */
static char g_stdin_buf[BUF_SIZE];
static size_t g_stdin_len = 0;

/* Bo dem nhan & xu ly Byte Stream (Delimiter + Length-prefixing) */
static char g_rx_buf[RX_BUF_SIZE];
static size_t g_rx_len = 0;

/* Trang thai doc danh sach nhieu dong (180 IDLE_LIST / 181 RANK_LIST) */
static int g_list_mode = 0; /* 0: none, 1: IDLE_LIST, 2: RANK_LIST */
static int g_list_expected = 0;
static int g_list_received = 0;

/* Trang thai nhan file log (350 MATCH_LOG <filename> <filesize>) */
static int g_receiving_file = 0;
static size_t g_file_remaining = 0;
static FILE *g_file_fp = NULL;
static char g_recv_file_path[512] = "";

static void init_client_paths(void) {
    if (access("TCP_Client", F_OK) == 0) {
        snprintf(g_logs_dir, sizeof(g_logs_dir), "TCP_Client/match_logs");
    } else {
        snprintf(g_logs_dir, sizeof(g_logs_dir), "match_logs");
    }
    ensure_dir(g_logs_dir);
}

static void reset_board(void) {
    for (int r = 0; r < BOARD_N; r++) {
        for (int c = 0; c < BOARD_N; c++) {
            g_board[r][c] = '.';
        }
    }
}

static void print_board(void) {
    printf("\n   === BAN CO (Match #%d | Ban: %c vs %s: %c) ===\n",
           g_match_id, g_my_symbol, g_opponent, g_opp_symbol);
    printf("       0   1   2\n");
    for (int r = 0; r < BOARD_N; r++) {
        printf("    %d  %c | %c | %c\n", r, g_board[r][0], g_board[r][1], g_board[r][2]);
        if (r < BOARD_N - 1) {
            printf("      ---+---+---\n");
        }
    }
}

static void print_last_log_file(void) {
    if (g_last_log_path[0] == '\0') {
        printf("\n[CLIENT] Chua co file log tran dau nao duoc luu.\n");
        return;
    }
    FILE *f = fopen(g_last_log_path, "r");
    if (!f) {
        printf("\n[CLIENT] Khong the mo file log: %s\n", g_last_log_path);
        return;
    }
    printf("\n--- Noi dung file log: %s ---\n", g_last_log_path);
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        fputs(line, stdout);
    }
    printf("--- Het file log ---\n");
    fclose(f);
}

static void show_prompt(void) {
    if (g_list_mode != 0 || g_receiving_file) return;

    if (g_prompt == PROMPT_REG_USER || g_prompt == PROMPT_LOGIN_USER) {
        printf("Username: ");
        fflush(stdout);
        return;
    }
    if (g_prompt == PROMPT_REG_PASS || g_prompt == PROMPT_LOGIN_PASS) {
        printf("Password: ");
        fflush(stdout);
        return;
    }
    if (g_prompt == PROMPT_CHALLENGE_TARGET) {
        printf("Nhap username doi thu muon thach dau (hoac Enter de huy): ");
        fflush(stdout);
        return;
    }

    switch (g_state) {
        case STATE_UNAUTH:
            printf("\n=== MENU (CHUA DANG NHAP) ===\n"
                   "1. Dang ky (REGISTER)\n"
                   "2. Dang nhap (LOGIN)\n"
                   "3. Xem nguoi choi dang roi (LIST)\n"
                   "4. Thoat\n"
                   "Chon: ");
            break;
        case STATE_IDLE:
            printf("\n=== MENU CHINH [%s | Diem: %d | Hang: #%d] ===\n"
                   "1. Danh sach nguoi choi online & roi (LIST)\n"
                   "2. Bang xep hang (RANK)\n"
                   "3. Thach dau nguoi choi (CHALLENGE, chenh <= 10 bac)\n"
                   "4. Xem file log tran gan nhat\n"
                   "5. Dang xuat (LOGOUT)\n"
                   "6. Thoat\n"
                   "Chon (hoac go nhanh: challenge <user>): ",
                   g_username, g_score, g_rank);
            break;
        case STATE_PENDING_OUT:
            printf("\n[CHO PHAN HOI] Da gui loi thach dau toi '%s' (hieu luc %ds).\n"
                   "Go 'C' de huy loi thach dau: ",
                   g_challenge_peer, CHALLENGE_TIMEOUT_SEC);
            break;
        case STATE_PENDING_IN:
            printf("\n[LOI THACH DAU] '%s' (Diem: %d, Hang: #%d) thach dau ban!\n"
                   "Go 'Y' de chap nhan (ACCEPT) hoac 'N' de tu choi (DECLINE): ",
                   g_challenge_peer, g_peer_score, g_peer_rank);
            break;
        case STATE_IN_GAME:
            if (g_my_turn) {
                printf("\n[LUOT CUA BAN (%c)] Nhap <hang> <cot> (vd: 0 2), hoac 'S' de xin ngung (xu thua -3): ",
                       g_my_symbol);
            } else {
                printf("\n[CHO DOI THU (%s)] Dang doi doi thu di co... (hoac go 'S' de xin ngung): ",
                       g_opponent);
            }
            break;
    }
    fflush(stdout);
}

/* =================== XU LY BAN TIN TU SERVER =================== */
static void handle_list_entry(const char *line) {
    g_list_received++;
    if (g_list_mode == 1) {
        char u[MAX_USERNAME] = {0};
        int sc = 0, rk = 0;
        if (sscanf(line, "%63s %d %d", u, &sc, &rk) == 3) {
            const char *elig = "-";
            if (g_state != STATE_UNAUTH && g_rank > 0) {
                elig = (abs(g_rank - rk) <= MAX_RANK_DIFF) ? "Co the thach dau" : "Chenh >10 bac";
            }
            printf("  %-3d | %-18s | %-6d | #%-5d | %s\n", g_list_received, u, sc, rk, elig);
        }
    } else if (g_list_mode == 2) {
        int rk = 0, sc = 0, w = 0, d = 0, l = 0;
        char u[MAX_USERNAME] = {0};
        if (sscanf(line, "%d %63s %d %d %d %d", &rk, u, &sc, &w, &d, &l) == 6) {
            printf("  #%-4d | %-18s | %-6d | %-5d | %-5d | %-5d\n", rk, u, sc, w, d, l);
        }
    }

    if (g_list_received >= g_list_expected) {
        g_list_mode = 0;
        g_list_expected = 0;
        g_list_received = 0;
    }
}

static void handle_server_line(const char *line) {
    if (g_list_mode != 0) {
        handle_list_entry(line);
        return;
    }

    int code = 0;
    char tag[64] = {0};
    if (sscanf(line, "%d %63s", &code, tag) < 2) {
        printf("\n[SERVER] %s\n", line);
        return;
    }

    switch (code) {
        case CODE_LOGIN_OK: {
            char u[MAX_USERNAME] = {0};
            int sc = 0, rk = 0;
            if (sscanf(line, "%*d %*s %63s %d %d", u, &sc, &rk) == 3) {
                strncpy(g_username, u, MAX_USERNAME - 1);
                g_username[MAX_USERNAME - 1] = '\0';
                g_score = sc;
                g_rank = rk;
                g_state = STATE_IDLE;
                g_prompt = PROMPT_MAIN;
                printf("\n[OK] Dang nhap thanh cong! Xin chao %s (Diem: %d, Hang: #%d).\n",
                       g_username, g_score, g_rank);
            }
            break;
        }
        case CODE_REGISTER_OK:
            g_prompt = PROMPT_MAIN;
            printf("\n[OK] Dang ky tai khoan thanh cong! Ban co the dang nhap ngay.\n");
            break;

        case CODE_LOGOUT_OK:
            g_state = STATE_UNAUTH;
            g_prompt = PROMPT_MAIN;
            g_username[0] = '\0';
            g_score = 0;
            g_rank = 0;
            printf("\n[OK] Da dang xuat.\n");
            break;

        case CODE_IDLE_LIST: {
            int count = 0;
            sscanf(line, "%*d %*s %d", &count);
            printf("\n=== DANH SACH NGUOI CHOI ONLINE & DANG ROI (%d) ===\n", count);
            if (count == 0) {
                printf("  (Hien khong co nguoi choi nao khac dang roi)\n");
            } else {
                printf("  STT | Username           | Diem   | Hang   | Thach dau\n");
                printf("  ----+--------------------+--------+--------+------------------\n");
                g_list_mode = 1;
                g_list_expected = count;
                g_list_received = 0;
            }
            break;
        }
        case CODE_RANK_LIST: {
            int count = 0;
            sscanf(line, "%*d %*s %d", &count);
            printf("\n=== BANG XEP HANG (%d nguoi choi) ===\n", count);
            if (count == 0) {
                printf("  (Chua co du lieu xep hang)\n");
            } else {
                printf("  Hang  | Username           | Diem   | Thang | Hoa   | Thua\n");
                printf("  ------+--------------------+--------+-------+-------+------\n");
                g_list_mode = 2;
                g_list_expected = count;
                g_list_received = 0;
            }
            break;
        }
        case CODE_CHALLENGE_SENT: {
            char target[MAX_USERNAME] = {0};
            sscanf(line, "%*d %*s %63s", target);
            strncpy(g_challenge_peer, target, MAX_USERNAME - 1);
            g_challenge_peer[MAX_USERNAME - 1] = '\0';
            g_state = STATE_PENDING_OUT;
            g_prompt = PROMPT_MAIN;
            printf("\n[OK] Da gui loi thach dau toi '%s'.\n", g_challenge_peer);
            break;
        }
        case CODE_CHALLENGE_CANCELED:
            g_state = STATE_IDLE;
            g_prompt = PROMPT_MAIN;
            g_challenge_peer[0] = '\0';
            printf("\n[OK] Da huy loi thach dau.\n");
            break;

        case CODE_DECLINE_OK:
            g_state = STATE_IDLE;
            g_prompt = PROMPT_MAIN;
            g_challenge_peer[0] = '\0';
            printf("\n[OK] Da tu choi loi thach dau.\n");
            break;

        case CODE_CHALLENGE_FROM: {
            char challenger[MAX_USERNAME] = {0};
            int sc = 0, rk = 0;
            if (sscanf(line, "%*d %*s %63s %d %d", challenger, &sc, &rk) == 3) {
                strncpy(g_challenge_peer, challenger, MAX_USERNAME - 1);
                g_challenge_peer[MAX_USERNAME - 1] = '\0';
                g_peer_score = sc;
                g_peer_rank = rk;
                g_state = STATE_PENDING_IN;
                g_prompt = PROMPT_MAIN;
                printf("\n\n*** CO LOI THACH DAU MOI tu '%s' (Diem: %d, Hang: #%d) ***\n",
                       g_challenge_peer, g_peer_score, g_peer_rank);
            }
            break;
        }
        case CODE_CHALLENGE_DECLINED: {
            char peer[MAX_USERNAME] = {0};
            sscanf(line, "%*d %*s %63s", peer);
            g_state = STATE_IDLE;
            g_prompt = PROMPT_MAIN;
            g_challenge_peer[0] = '\0';
            printf("\n[THONG BAO] '%s' da tu choi loi thach dau cua ban.\n", peer);
            break;
        }
        case CODE_CHALLENGE_CANCELED_EVT: {
            char peer[MAX_USERNAME] = {0};
            sscanf(line, "%*d %*s %63s", peer);
            g_state = STATE_IDLE;
            g_prompt = PROMPT_MAIN;
            g_challenge_peer[0] = '\0';
            printf("\n[THONG BAO] '%s' da huy loi thach dau.\n", peer);
            break;
        }
        case CODE_CHALLENGE_TIMEOUT: {
            char peer[MAX_USERNAME] = {0};
            sscanf(line, "%*d %*s %63s", peer);
            g_state = STATE_IDLE;
            g_prompt = PROMPT_MAIN;
            g_challenge_peer[0] = '\0';
            printf("\n[THONG BAO] Loi thach dau voi '%s' da het han (%ds).\n",
                   peer, CHALLENGE_TIMEOUT_SEC);
            break;
        }
        case CODE_MATCH_START: {
            int mid = 0, osc = 0, ork = 0, turn = 0;
            char sym = 'X';
            char opp[MAX_USERNAME] = {0};
            if (sscanf(line, "%*d %*s %d %c %63s %d %d %d",
                       &mid, &sym, opp, &osc, &ork, &turn) == 6) {
                g_match_id = mid;
                g_my_symbol = sym;
                g_opp_symbol = (sym == 'X') ? 'O' : 'X';
                strncpy(g_opponent, opp, MAX_USERNAME - 1);
                g_opponent[MAX_USERNAME - 1] = '\0';
                g_my_turn = turn;
                g_state = STATE_IN_GAME;
                g_prompt = PROMPT_MAIN;
                g_challenge_peer[0] = '\0';
                reset_board();
                printf("\n==================================================\n");
                printf("  BAT DAU TRAN DAU #%d!\n", g_match_id);
                printf("  Doi thu: %s (Diem: %d, Hang: #%d) | Ban cam quan: %c\n",
                       g_opponent, osc, ork, g_my_symbol);
                printf("==================================================\n");
                print_board();
            }
            break;
        }
        case CODE_MOVE_OK: {
            int r = 0, c = 0;
            if (sscanf(line, "%*d %*s %d %d", &r, &c) == 2) {
                if (r >= 0 && r < BOARD_N && c >= 0 && c < BOARD_N) {
                    g_board[r][c] = g_my_symbol;
                }
                g_my_turn = 0;
                printf("\n[NUOC DI] Ban da danh (%d, %d).\n", r, c);
                print_board();
            }
            break;
        }
        case CODE_OPPONENT_MOVE: {
            int r = 0, c = 0;
            if (sscanf(line, "%*d %*s %d %d", &r, &c) == 2) {
                if (r >= 0 && r < BOARD_N && c >= 0 && c < BOARD_N) {
                    g_board[r][c] = g_opp_symbol;
                }
                g_my_turn = 1;
                printf("\n[DOI THU] %s da danh (%d, %d).\n", g_opponent, r, c);
                print_board();
            }
            break;
        }
        case CODE_STOP_OK:
            printf("\n[THONG BAO] Da gui yeu cau xin ngung van dau (xu thua -3 diem).\n");
            break;

        case CODE_MATCH_END: {
            int mid = 0, delta = 0, nsc = 0, nrk = 0;
            char res[16] = {0}, reason[64] = {0};
            if (sscanf(line, "%*d %*s %d %15s %63s %d %d %d",
                       &mid, res, reason, &delta, &nsc, &nrk) == 6) {
                g_score = nsc;
                g_rank = nrk;
                g_state = STATE_IDLE;
                g_prompt = PROMPT_MAIN;
                g_match_id = 0;
                g_my_turn = 0;
                printf("\n==================================================\n");
                printf("  KET THUC TRAN #%d: %s (Ly do: %s)\n", mid, res, reason);
                printf("  Diem thay doi: %+d | Diem moi: %d | Hang moi: #%d\n",
                       delta, g_score, g_rank);
                printf("==================================================\n");
            }
            break;
        }
        case CODE_MATCH_LOG: {
            char fname[MAX_FILENAME] = {0};
            unsigned long fsize = 0;
            if (sscanf(line, "%*d %*s %127s %lu", fname, &fsize) == 2) {
                /* Tranh path traversal: chi lay basename */
                const char *base = strrchr(fname, '/');
                base = base ? (base + 1) : fname;

                snprintf(g_recv_file_path, sizeof(g_recv_file_path), "%s/%s_%s",
                         g_logs_dir, g_username[0] ? g_username : "guest", base);
                g_file_fp = fopen(g_recv_file_path, "wb");
                g_file_remaining = (size_t)fsize;
                g_receiving_file = 1;

                if (g_file_remaining == 0) {
                    if (g_file_fp) {
                        fclose(g_file_fp);
                        g_file_fp = NULL;
                    }
                    g_receiving_file = 0;
                    strncpy(g_last_log_path, g_recv_file_path, sizeof(g_last_log_path) - 1);
                    printf("[LOG] Da nhan file log tran dau: %s (0 bytes)\n", g_last_log_path);
                }
            }
            break;
        }
        default: {
            /* Cac ma loi 2xx / 5xx */
            g_prompt = PROMPT_MAIN;
            printf("\n[SERVER] %s\n", line);
            break;
        }
    }
}

/* Xu ly du lieu trong g_rx_buf theo 2 che do: Delimiter (\r\n) va Length-prefixing (File log) */
static void drain_rx_buffer(void) {
    while (g_rx_len > 0) {
        if (g_receiving_file) {
            size_t take = (g_rx_len < g_file_remaining) ? g_rx_len : g_file_remaining;
            if (g_file_fp && take > 0) {
                fwrite(g_rx_buf, 1, take, g_file_fp);
            }
            g_file_remaining -= take;
            g_rx_len -= take;
            if (g_rx_len > 0) {
                memmove(g_rx_buf, g_rx_buf + take, g_rx_len);
            }
            if (g_file_remaining == 0) {
                if (g_file_fp) {
                    fclose(g_file_fp);
                    g_file_fp = NULL;
                }
                g_receiving_file = 0;
                strncpy(g_last_log_path, g_recv_file_path, sizeof(g_last_log_path) - 1);
                g_last_log_path[sizeof(g_last_log_path) - 1] = '\0';
                printf("[LOG] Da luu file log tran dau tai: %s\n", g_last_log_path);
                printf("[LOG] (Chon muc 4 o menu chinh de xem lai noi dung file log)\n");
            }
        } else {
            char *nl = memchr(g_rx_buf, '\n', g_rx_len);
            if (!nl) break;
            size_t line_len = (size_t)(nl - g_rx_buf) + 1;
            char line[BUF_SIZE];
            size_t copy_len = (line_len < sizeof(line) - 1) ? line_len : (sizeof(line) - 1);
            memcpy(line, g_rx_buf, copy_len);
            line[copy_len] = '\0';
            trim_crlf(line);

            g_rx_len -= line_len;
            if (g_rx_len > 0) {
                memmove(g_rx_buf, g_rx_buf + line_len, g_rx_len);
            }

            if (line[0] != '\0') {
                handle_server_line(line);
            }
        }
    }
}

/* =================== XU LY INPUT TU BAN PHIM =================== */
static void handle_user_input(const char *input) {
    char cmd_buf[BUF_SIZE];

    /* Xu ly cac buoc nhap lieu dang do */
    if (g_prompt == PROMPT_REG_USER || g_prompt == PROMPT_LOGIN_USER) {
        if (!is_valid_token(input, MAX_USERNAME)) {
            printf("[LOI] Username khong hop le (khong rong, khong khoang trang).\n");
            g_prompt = PROMPT_MAIN;
            show_prompt();
            return;
        }
        strncpy(g_tmp_user, input, MAX_USERNAME - 1);
        g_tmp_user[MAX_USERNAME - 1] = '\0';
        g_prompt = (g_prompt == PROMPT_REG_USER) ? PROMPT_REG_PASS : PROMPT_LOGIN_PASS;
        show_prompt();
        return;
    }

    if (g_prompt == PROMPT_REG_PASS || g_prompt == PROMPT_LOGIN_PASS) {
        if (!is_valid_token(input, MAX_PASSWORD)) {
            printf("[LOI] Password khong hop le (khong rong, khong khoang trang).\n");
            g_prompt = PROMPT_MAIN;
            show_prompt();
            return;
        }
        snprintf(cmd_buf, sizeof(cmd_buf), "%s %s %s\r\n",
                 (g_prompt == PROMPT_REG_PASS) ? "REGISTER" : "LOGIN",
                 g_tmp_user, input);
        g_prompt = PROMPT_MAIN;
        send_str(g_sock, cmd_buf);
        return;
    }

    if (g_prompt == PROMPT_CHALLENGE_TARGET) {
        g_prompt = PROMPT_MAIN;
        if (input[0] == '\0') {
            show_prompt();
            return;
        }
        if (!is_valid_token(input, MAX_USERNAME)) {
            printf("[LOI] Username khong hop le.\n");
            show_prompt();
            return;
        }
        snprintf(cmd_buf, sizeof(cmd_buf), "CHALLENGE %s\r\n", input);
        send_str(g_sock, cmd_buf);
        return;
    }

    /* Xu ly lenh theo trang thai hien tai (FSM) */
    switch (g_state) {
        case STATE_UNAUTH:
            if (strcmp(input, "1") == 0 || strcasecmp(input, "register") == 0) {
                g_prompt = PROMPT_REG_USER;
                show_prompt();
            } else if (strcmp(input, "2") == 0 || strcasecmp(input, "login") == 0) {
                g_prompt = PROMPT_LOGIN_USER;
                show_prompt();
            } else if (strcmp(input, "3") == 0 || strcasecmp(input, "list") == 0) {
                send_str(g_sock, "LIST\r\n");
            } else if (strcmp(input, "4") == 0 || strcasecmp(input, "quit") == 0) {
                g_running = 0;
            } else {
                printf("[LOI] Lua chon khong hop le.\n");
                show_prompt();
            }
            break;

        case STATE_IDLE: {
            char target[MAX_USERNAME] = {0};
            if (strcmp(input, "1") == 0 || strcasecmp(input, "list") == 0) {
                send_str(g_sock, "LIST\r\n");
            } else if (strcmp(input, "2") == 0 || strcasecmp(input, "rank") == 0) {
                send_str(g_sock, "RANK\r\n");
            } else if (strcmp(input, "3") == 0) {
                g_prompt = PROMPT_CHALLENGE_TARGET;
                show_prompt();
            } else if (strncasecmp(input, "challenge ", 10) == 0 &&
                       sscanf(input + 10, "%63s", target) == 1) {
                snprintf(cmd_buf, sizeof(cmd_buf), "CHALLENGE %s\r\n", target);
                send_str(g_sock, cmd_buf);
            } else if (strcmp(input, "4") == 0 || strcasecmp(input, "log") == 0) {
                print_last_log_file();
                show_prompt();
            } else if (strcmp(input, "5") == 0 || strcasecmp(input, "logout") == 0) {
                send_str(g_sock, "LOGOUT\r\n");
            } else if (strcmp(input, "6") == 0 || strcasecmp(input, "quit") == 0) {
                g_running = 0;
            } else {
                printf("[LOI] Lua chon khong hop le.\n");
                show_prompt();
            }
            break;
        }
        case STATE_PENDING_OUT:
            if (strcasecmp(input, "c") == 0 || strcasecmp(input, "cancel") == 0) {
                send_str(g_sock, "CANCEL\r\n");
            } else {
                printf("[INFO] Dang cho '%s' tra loi. Go 'C' de huy.\n", g_challenge_peer);
                show_prompt();
            }
            break;

        case STATE_PENDING_IN:
            if (strcasecmp(input, "y") == 0 || strcasecmp(input, "accept") == 0) {
                snprintf(cmd_buf, sizeof(cmd_buf), "ACCEPT %s\r\n", g_challenge_peer);
                send_str(g_sock, cmd_buf);
            } else if (strcasecmp(input, "n") == 0 || strcasecmp(input, "decline") == 0) {
                snprintf(cmd_buf, sizeof(cmd_buf), "DECLINE %s\r\n", g_challenge_peer);
                send_str(g_sock, cmd_buf);
            } else {
                printf("[LOI] Vui long go 'Y' (chap nhan) hoac 'N' (tu choi).\n");
                show_prompt();
            }
            break;

        case STATE_IN_GAME:
            if (strcasecmp(input, "s") == 0 || strcasecmp(input, "stop") == 0 ||
                strcasecmp(input, "resign") == 0) {
                send_str(g_sock, "RESIGN\r\n");
            } else {
                int r = -1, c = -1;
                if (sscanf(input, "%d %d", &r, &c) == 2 ||
                    sscanf(input, "move %d %d", &r, &c) == 2 ||
                    sscanf(input, "MOVE %d %d", &r, &c) == 2) {
                    snprintf(cmd_buf, sizeof(cmd_buf), "MOVE %d %d\r\n", r, c);
                    send_str(g_sock, cmd_buf);
                } else {
                    printf("[LOI] Nhap '<hang> <cot>' (0..2) hoac 'S' de xin ngung.\n");
                    show_prompt();
                }
            }
            break;
    }
}

int main(int argc, char *argv[]) {
    if (argc < 3) {
        printf("Usage: %s <server_ip> <port>\n", argv[0]);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);
    init_client_paths();
    reset_board();

    g_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (g_sock < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)atoi(argv[2]));
    if (inet_pton(AF_INET, argv[1], &addr.sin_addr) <= 0) {
        fprintf(stderr, "Invalid server IP address: %s\n", argv[1]);
        close(g_sock);
        return 1;
    }

    if (connect(g_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(g_sock);
        return 1;
    }

    set_socket_keepalive(g_sock);
    printf("[CLIENT] Da ket noi toi server %s:%s\n", argv[1], argv[2]);

    /* Vong lap I/O Multiplexing dung select() giam sat dong thoi STDIN va socket (LEC06) */
    int stdin_eof = 0;
    while (g_running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(g_sock, &rfds);
        int maxfd = g_sock;
        if (!stdin_eof) {
            FD_SET(STDIN_FILENO, &rfds);
            if (STDIN_FILENO > maxfd) maxfd = STDIN_FILENO;
        }

        int rv = select(maxfd + 1, &rfds, NULL, NULL, NULL);
        if (rv < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        }

        /* 1. Du lieu tu server den */
        if (FD_ISSET(g_sock, &rfds)) {
            if (g_rx_len >= sizeof(g_rx_buf)) {
                fprintf(stderr, "\n[CLIENT] Receive buffer overflow.\n");
                break;
            }
            ssize_t n = recv(g_sock, g_rx_buf + g_rx_len, sizeof(g_rx_buf) - g_rx_len, 0);
            if (n <= 0) {
                printf("\n[CLIENT] Mat ket noi voi server.\n");
                break;
            }
            g_rx_len += (size_t)n;
            drain_rx_buffer();
            if (g_running) show_prompt();
        }

        /* 2. Du lieu nguoi dung nhap tu ban phim (dung read() de tranh xung dot stdio buffer voi select()) */
        if (!stdin_eof && FD_ISSET(STDIN_FILENO, &rfds)) {
            if (g_stdin_len >= sizeof(g_stdin_buf)) {
                g_stdin_len = 0;
            }
            ssize_t n = read(STDIN_FILENO, g_stdin_buf + g_stdin_len,
                             sizeof(g_stdin_buf) - g_stdin_len);
            if (n < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (n == 0) {
                stdin_eof = 1;
                g_running = 0;
                break;
            }
            g_stdin_len += (size_t)n;
            while (g_running && g_stdin_len > 0) {
                char *nl = memchr(g_stdin_buf, '\n', g_stdin_len);
                if (!nl) break;
                size_t line_len = (size_t)(nl - g_stdin_buf) + 1;
                char input[BUF_SIZE];
                size_t copy_len = (line_len < sizeof(input) - 1) ? line_len : (sizeof(input) - 1);
                memcpy(input, g_stdin_buf, copy_len);
                input[copy_len] = '\0';
                trim_crlf(input);

                g_stdin_len -= line_len;
                if (g_stdin_len > 0) {
                    memmove(g_stdin_buf, g_stdin_buf + line_len, g_stdin_len);
                }
                handle_user_input(input);
            }
        }
    }

    if (g_file_fp) fclose(g_file_fp);
    close(g_sock);
    printf("\n[CLIENT] Da thoat.\n");
    return 0;
}
