// TCP_Server/server.c
// Multi-thread TCP Server (pthread + mutex) cho game Tic-Tac-Toe truc tuyen (De tai 1)
// Compile: dung Makefile o thu muc goc (make server)
// Usage: ./TCP_Server/server <port>

#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "../common/net_utils.h"
#include "../common/protocol.h"

/* =================== DUONG DAN FILE DU LIEU =================== */
static char g_users_path[256] = "users.txt";
static char g_server_log_path[256] = "server.log";
static char g_match_logs_dir[256] = "match_logs";

static void init_data_paths(void) {
    if (access("TCP_Server", F_OK) == 0) {
        snprintf(g_users_path, sizeof(g_users_path), "TCP_Server/users.txt");
        snprintf(g_server_log_path, sizeof(g_server_log_path), "TCP_Server/server.log");
        snprintf(g_match_logs_dir, sizeof(g_match_logs_dir), "TCP_Server/match_logs");
    } else {
        snprintf(g_users_path, sizeof(g_users_path), "users.txt");
        snprintf(g_server_log_path, sizeof(g_server_log_path), "server.log");
        snprintf(g_match_logs_dir, sizeof(g_match_logs_dir), "match_logs");
    }
    ensure_dir(g_match_logs_dir);
}

/* =================== GHI LOG HE THONG SERVER =================== */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *log_file = NULL;

static void format_time_str(time_t t, char *buf, size_t len) {
    struct tm tm_val;
    localtime_r(&t, &tm_val);
    strftime(buf, len, "%Y-%m-%d %H:%M:%S", &tm_val);
}

static void log_message(const char *format, ...) {
    pthread_mutex_lock(&log_mutex);
    if (log_file) {
        char ts[32];
        format_time_str(time(NULL), ts, sizeof(ts));
        fprintf(log_file, "[%s] ", ts);
        va_list args;
        va_start(args, format);
        vfprintf(log_file, format, args);
        va_end(args);
        fprintf(log_file, "\n");
        fflush(log_file);
    }
    pthread_mutex_unlock(&log_mutex);
}

/* =================== QUAN LY TAI KHOAN & XEP HANG =================== */
typedef struct {
    char username[MAX_USERNAME];
    char password[MAX_PASSWORD];
    int score;
    int wins;
    int draws;
    int losses;
    int rank;
} account_t;

static account_t g_accounts[MAX_ACCOUNTS];
static int g_account_count = 0;
static pthread_mutex_t users_mutex = PTHREAD_MUTEX_INITIALIZER;

static int compare_account_idx(const void *a, const void *b) {
    int ia = *(const int *)a;
    int ib = *(const int *)b;
    const account_t *ua = &g_accounts[ia];
    const account_t *ub = &g_accounts[ib];
    if (ua->score != ub->score) return ub->score - ua->score;
    if (ua->wins != ub->wins) return ub->wins - ua->wins;
    return strcmp(ua->username, ub->username);
}

static void recompute_ranks_locked(void) {
    if (g_account_count <= 0) return;
    int indices[MAX_ACCOUNTS];
    for (int i = 0; i < g_account_count; i++) indices[i] = i;
    qsort(indices, (size_t)g_account_count, sizeof(int), compare_account_idx);

    /* Standard Competition Ranking: cung diem thi cung bac (vd: 1, 1, 3) */
    for (int pos = 0; pos < g_account_count; pos++) {
        int idx = indices[pos];
        if (pos == 0) {
            g_accounts[idx].rank = 1;
        } else {
            int prev_idx = indices[pos - 1];
            if (g_accounts[idx].score == g_accounts[prev_idx].score) {
                g_accounts[idx].rank = g_accounts[prev_idx].rank;
            } else {
                g_accounts[idx].rank = pos + 1;
            }
        }
    }
}

static int find_account_locked(const char *username) {
    for (int i = 0; i < g_account_count; i++) {
        if (strcmp(g_accounts[i].username, username) == 0) return i;
    }
    return -1;
}

static void save_accounts_locked(void) {
    char tmp_path[300];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_users_path);
    FILE *f = fopen(tmp_path, "w");
    if (!f) {
        log_message("ERROR: cannot write %s", tmp_path);
        return;
    }
    for (int i = 0; i < g_account_count; i++) {
        fprintf(f, "%s %s %d %d %d %d\n",
                g_accounts[i].username,
                g_accounts[i].password,
                g_accounts[i].score,
                g_accounts[i].wins,
                g_accounts[i].draws,
                g_accounts[i].losses);
    }
    fclose(f);
    rename(tmp_path, g_users_path);
}

static void load_accounts(void) {
    pthread_mutex_lock(&users_mutex);
    g_account_count = 0;
    FILE *f = fopen(g_users_path, "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof(line), f) && g_account_count < MAX_ACCOUNTS) {
            trim_crlf(line);
            if (line[0] == '\0') continue;
            account_t acc;
            memset(&acc, 0, sizeof(acc));
            int n = sscanf(line, "%63s %63s %d %d %d %d",
                           acc.username, acc.password,
                           &acc.score, &acc.wins, &acc.draws, &acc.losses);
            if (n >= 2) {
                if (n < 6) {
                    acc.score = 0;
                    acc.wins = 0;
                    acc.draws = 0;
                    acc.losses = 0;
                }
                if (find_account_locked(acc.username) < 0) {
                    g_accounts[g_account_count++] = acc;
                }
            }
        }
        fclose(f);
        recompute_ranks_locked();
    }
    pthread_mutex_unlock(&users_mutex);
}

/* Tra ve: 1 OK, 0 da ton tai, -1 loi he thong, -2 sai dinh dang */
static int register_account(const char *username, const char *password) {
    if (!is_valid_token(username, MAX_USERNAME) || !is_valid_token(password, MAX_PASSWORD)) {
        return -2;
    }
    pthread_mutex_lock(&users_mutex);
    if (find_account_locked(username) >= 0) {
        pthread_mutex_unlock(&users_mutex);
        log_message("REGISTER FAIL: user exists (%s)", username);
        return 0;
    }
    if (g_account_count >= MAX_ACCOUNTS) {
        pthread_mutex_unlock(&users_mutex);
        return -1;
    }
    account_t *acc = &g_accounts[g_account_count++];
    memset(acc, 0, sizeof(*acc));
    strncpy(acc->username, username, MAX_USERNAME - 1);
    strncpy(acc->password, password, MAX_PASSWORD - 1);
    recompute_ranks_locked();
    save_accounts_locked();
    pthread_mutex_unlock(&users_mutex);
    log_message("REGISTER OK: %s", username);
    return 1;
}

/* Tra ve: 1 OK, -1 sai mat khau, 0 khong ton tai */
static int verify_account(const char *username, const char *password, int *out_score, int *out_rank) {
    pthread_mutex_lock(&users_mutex);
    int idx = find_account_locked(username);
    if (idx < 0) {
        pthread_mutex_unlock(&users_mutex);
        return 0;
    }
    if (strcmp(g_accounts[idx].password, password) != 0) {
        pthread_mutex_unlock(&users_mutex);
        return -1;
    }
    if (out_score) *out_score = g_accounts[idx].score;
    if (out_rank) *out_rank = g_accounts[idx].rank;
    pthread_mutex_unlock(&users_mutex);
    return 1;
}

static int get_account_stats(const char *username, int *out_score, int *out_rank) {
    pthread_mutex_lock(&users_mutex);
    int idx = find_account_locked(username);
    if (idx < 0) {
        pthread_mutex_unlock(&users_mutex);
        return 0;
    }
    if (out_score) *out_score = g_accounts[idx].score;
    if (out_rank) *out_rank = g_accounts[idx].rank;
    pthread_mutex_unlock(&users_mutex);
    return 1;
}

static void update_match_scores(const char *u0, const char *u1, int winner_idx,
                                int *old0, int *new0, int *rank0,
                                int *old1, int *new1, int *rank1) {
    pthread_mutex_lock(&users_mutex);
    int i0 = find_account_locked(u0);
    int i1 = find_account_locked(u1);

    int d0 = 0, d1 = 0;
    if (winner_idx == 0) {
        d0 = SCORE_WIN;
        d1 = SCORE_LOSE;
    } else if (winner_idx == 1) {
        d0 = SCORE_LOSE;
        d1 = SCORE_WIN;
    } else {
        d0 = SCORE_DRAW;
        d1 = SCORE_DRAW;
    }

    if (i0 >= 0) {
        if (old0) *old0 = g_accounts[i0].score;
        g_accounts[i0].score += d0;
        if (winner_idx == 0) g_accounts[i0].wins++;
        else if (winner_idx == 1) g_accounts[i0].losses++;
        else g_accounts[i0].draws++;
    }
    if (i1 >= 0) {
        if (old1) *old1 = g_accounts[i1].score;
        g_accounts[i1].score += d1;
        if (winner_idx == 1) g_accounts[i1].wins++;
        else if (winner_idx == 0) g_accounts[i1].losses++;
        else g_accounts[i1].draws++;
    }

    recompute_ranks_locked();
    save_accounts_locked();

    if (i0 >= 0) {
        if (new0) *new0 = g_accounts[i0].score;
        if (rank0) *rank0 = g_accounts[i0].rank;
    }
    if (i1 >= 0) {
        if (new1) *new1 = g_accounts[i1].score;
        if (rank1) *rank1 = g_accounts[i1].rank;
    }
    pthread_mutex_unlock(&users_mutex);
}

static void build_rank_list_msg(char *out, size_t out_size) {
    pthread_mutex_lock(&users_mutex);
    int indices[MAX_ACCOUNTS];
    for (int i = 0; i < g_account_count; i++) indices[i] = i;
    qsort(indices, (size_t)g_account_count, sizeof(int), compare_account_idx);

    size_t pos = 0;
    pos += (size_t)snprintf(out + pos, out_size - pos, "%d RANK_LIST %d\r\n",
                            CODE_RANK_LIST, g_account_count);
    for (int k = 0; k < g_account_count && pos < out_size - 128; k++) {
        const account_t *a = &g_accounts[indices[k]];
        pos += (size_t)snprintf(out + pos, out_size - pos, "%d %s %d %d %d %d\r\n",
                                a->rank, a->username, a->score, a->wins, a->draws, a->losses);
    }
    pthread_mutex_unlock(&users_mutex);
}

/* =================== QUAN LY PHIEN KET NOI & TRAN DAU =================== */
typedef struct {
    int in_use;
    int sockfd;
    char username[MAX_USERNAME];
    char ip[INET_ADDRSTRLEN];
    user_state_t state;
    char challenge_peer[MAX_USERNAME];
    int challenge_peer_slot;
    time_t challenge_time;
    int match_id;
} client_session_t;

typedef struct {
    int player_idx;
    int row;
    int col;
    time_t timestamp;
} move_record_t;

typedef struct match_t {
    int id;
    int slots[2];
    int socks[2];
    char usernames[2][MAX_USERNAME];
    char ips[2][INET_ADDRSTRLEN];
    int board[BOARD_N][BOARD_N];
    move_record_t moves[MAX_MOVES];
    int move_count;
    int turn; /* 0 = X (challenger), 1 = O (challenged) */
    time_t start_time;
    time_t end_time;
    struct match_t *next;
} match_t;

static client_session_t g_sessions[MAX_ONLINE_USERS];
static pthread_mutex_t g_send_mutex[MAX_ONLINE_USERS];
static pthread_mutex_t g_state_mutex = PTHREAD_MUTEX_INITIALIZER;
static match_t *g_matches = NULL;
static int g_next_match_id = 1;

static void init_sessions(void) {
    memset(g_sessions, 0, sizeof(g_sessions));
    for (int i = 0; i < MAX_ONLINE_USERS; i++) {
        g_sessions[i].sockfd = -1;
        g_sessions[i].challenge_peer_slot = -1;
        pthread_mutex_init(&g_send_mutex[i], NULL);
    }
}

static void send_to_slot(int slot, int sock, const char *msg) {
    if (slot < 0 || slot >= MAX_ONLINE_USERS || sock < 0 || !msg) return;
    pthread_mutex_lock(&g_send_mutex[slot]);
    send_str(sock, msg);
    pthread_mutex_unlock(&g_send_mutex[slot]);
}

static int alloc_session(int sockfd, const char *ip) {
    pthread_mutex_lock(&g_state_mutex);
    for (int i = 0; i < MAX_ONLINE_USERS; i++) {
        if (!g_sessions[i].in_use) {
            memset(&g_sessions[i], 0, sizeof(g_sessions[i]));
            g_sessions[i].in_use = 1;
            g_sessions[i].sockfd = sockfd;
            strncpy(g_sessions[i].ip, ip, sizeof(g_sessions[i].ip) - 1);
            g_sessions[i].state = STATE_UNAUTH;
            g_sessions[i].challenge_peer_slot = -1;
            pthread_mutex_unlock(&g_state_mutex);
            return i;
        }
    }
    pthread_mutex_unlock(&g_state_mutex);
    return -1;
}

static int find_online_slot_by_name_locked(const char *username) {
    for (int i = 0; i < MAX_ONLINE_USERS; i++) {
        if (g_sessions[i].in_use &&
            g_sessions[i].state != STATE_UNAUTH &&
            strcmp(g_sessions[i].username, username) == 0) {
            return i;
        }
    }
    return -1;
}

static match_t *find_match_locked(int id) {
    match_t *m = g_matches;
    while (m) {
        if (m->id == id) return m;
        m = m->next;
    }
    return NULL;
}

static match_t *unlink_match_locked(int id) {
    match_t **pp = &g_matches;
    while (*pp) {
        if ((*pp)->id == id) {
            match_t *found = *pp;
            *pp = found->next;
            found->next = NULL;
            return found;
        }
        pp = &(*pp)->next;
    }
    return NULL;
}

/* Xay dung chuoi danh sach nguoi choi KHAC dang online va o trang thai IDLE (roi) */
static size_t build_idle_list_msg(int exclude_slot, char *resp, size_t resp_size) {
    char idle_names[MAX_ONLINE_USERS][MAX_USERNAME];
    int count = 0;

    pthread_mutex_lock(&g_state_mutex);
    for (int i = 0; i < MAX_ONLINE_USERS; i++) {
        if (i == exclude_slot) continue;
        if (g_sessions[i].in_use && g_sessions[i].state == STATE_IDLE) {
            strncpy(idle_names[count], g_sessions[i].username, MAX_USERNAME - 1);
            idle_names[count][MAX_USERNAME - 1] = '\0';
            count++;
        }
    }
    pthread_mutex_unlock(&g_state_mutex);

    size_t pos = 0;
    pos += (size_t)snprintf(resp + pos, resp_size - pos, "%d IDLE_LIST %d\r\n",
                            CODE_IDLE_LIST, count);
    for (int i = 0; i < count && pos < resp_size - 128; i++) {
        int score = 0, rank = 0;
        get_account_stats(idle_names[i], &score, &rank);
        pos += (size_t)snprintf(resp + pos, resp_size - pos, "%s %d %d\r\n",
                                idle_names[i], score, rank);
    }
    return pos;
}

static void send_idle_list_to_slot(int slot, int sock) {
    char resp[BUF_SIZE * 2];
    build_idle_list_msg(slot, resp, sizeof(resp));
    send_to_slot(slot, sock, resp);
}

/* Kiem tra thang (3 lien tiep ngang / doc / cheo) */
static int check_win(const match_t *m, int player_idx) {
    int mark = player_idx + 1;
    for (int i = 0; i < BOARD_N; i++) {
        if (m->board[i][0] == mark && m->board[i][1] == mark && m->board[i][2] == mark) return 1;
        if (m->board[0][i] == mark && m->board[1][i] == mark && m->board[2][i] == mark) return 1;
    }
    if (m->board[0][0] == mark && m->board[1][1] == mark && m->board[2][2] == mark) return 1;
    if (m->board[0][2] == mark && m->board[1][1] == mark && m->board[2][0] == mark) return 1;
    return 0;
}

static char cell_char(int v) {
    if (v == 1) return 'X';
    if (v == 2) return 'O';
    return '.';
}

/* Ket thuc van dau: cap nhat diem/hang, luu file log, gui 340 MATCH_END + 350 MATCH_LOG cho 2 user */
static void finalize_match(match_t *m, int winner_idx,
                           const char *reason_winner, const char *reason_loser,
                           int skip_slot) {
    if (!m) return;
    m->end_time = time(NULL);

    int old0 = 0, new0 = 0, rank0 = 0;
    int old1 = 0, new1 = 0, rank1 = 0;
    update_match_scores(m->usernames[0], m->usernames[1], winner_idx,
                        &old0, &new0, &rank0, &old1, &new1, &rank1);

    int d0 = (winner_idx == 0) ? SCORE_WIN : (winner_idx == 1 ? SCORE_LOSE : SCORE_DRAW);
    int d1 = (winner_idx == 1) ? SCORE_WIN : (winner_idx == 0 ? SCORE_LOSE : SCORE_DRAW);

    char start_str[32], end_str[32];
    format_time_str(m->start_time, start_str, sizeof(start_str));
    format_time_str(m->end_time, end_str, sizeof(end_str));

    struct tm tm_end;
    localtime_r(&m->end_time, &tm_end);
    char fname[MAX_FILENAME];
    snprintf(fname, sizeof(fname), "match_%d_%04d%02d%02d_%02d%02d%02d.log",
             m->id,
             tm_end.tm_year + 1900, tm_end.tm_mon + 1, tm_end.tm_mday,
             tm_end.tm_hour, tm_end.tm_min, tm_end.tm_sec);

    /* Tao noi dung file log day du theo yeu cau de bai */
    char log_content[4096];
    size_t pos = 0;
    pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos,
                            "=== TIC-TAC-TOE MATCH LOG ===\n"
                            "Match ID    : %d\n"
                            "Start Time  : %s\n"
                            "End Time    : %s\n"
                            "Player X    : %s (IP: %s) | Score: %d -> %d (%+d) | Rank: #%d\n"
                            "Player O    : %s (IP: %s) | Score: %d -> %d (%+d) | Rank: #%d\n",
                            m->id, start_str, end_str,
                            m->usernames[0], m->ips[0], old0, new0, d0, rank0,
                            m->usernames[1], m->ips[1], old1, new1, d1, rank1);

    if (winner_idx == -1) {
        pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos,
                                "Result      : DRAW (Reason: %s)\n", reason_winner);
    } else {
        pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos,
                                "Result      : %s WINS (Reason: %s)\n",
                                m->usernames[winner_idx], reason_winner);
    }

    pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos,
                            "\n=== MOVES (%d) ===\n", m->move_count);
    if (m->move_count == 0) {
        pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos, "(No moves made)\n");
    } else {
        for (int i = 0; i < m->move_count; i++) {
            char mv_ts[32];
            format_time_str(m->moves[i].timestamp, mv_ts, sizeof(mv_ts));
            int p = m->moves[i].player_idx;
            pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos,
                                    "%d. [%s] %s (%c) -> row=%d, col=%d\n",
                                    i + 1, mv_ts, m->usernames[p],
                                    p == 0 ? 'X' : 'O',
                                    m->moves[i].row, m->moves[i].col);
        }
    }

    pos += (size_t)snprintf(log_content + pos, sizeof(log_content) - pos,
                            "\n=== FINAL BOARD ===\n"
                            " %c | %c | %c\n"
                            "---+---+---\n"
                            " %c | %c | %c\n"
                            "---+---+---\n"
                            " %c | %c | %c\n",
                            cell_char(m->board[0][0]), cell_char(m->board[0][1]), cell_char(m->board[0][2]),
                            cell_char(m->board[1][0]), cell_char(m->board[1][1]), cell_char(m->board[1][2]),
                            cell_char(m->board[2][0]), cell_char(m->board[2][1]), cell_char(m->board[2][2]));

    /* Luu ban sao file log phia server */
    char full_path[512];
    snprintf(full_path, sizeof(full_path), "%s/%s", g_match_logs_dir, fname);
    FILE *lf = fopen(full_path, "w");
    if (lf) {
        fwrite(log_content, 1, pos, lf);
        fclose(lf);
    }

    log_message("MATCH END: id=%d, X=%s, O=%s, winner=%s, reason=%s, log=%s",
                m->id, m->usernames[0], m->usernames[1],
                winner_idx == -1 ? "DRAW" : m->usernames[winner_idx],
                reason_winner, fname);

    /* Gui ket qua va file log (length-prefixed) cho tung nguoi choi con ket noi */
    for (int i = 0; i < 2; i++) {
        int slot = m->slots[i];
        int sock = m->socks[i];
        if (slot < 0 || sock < 0 || slot == skip_slot) continue;

        const char *res_str;
        const char *rsn;
        int delta, nscore, nrank;
        if (winner_idx == -1) {
            res_str = "DRAW";
            rsn = reason_winner;
            delta = SCORE_DRAW;
        } else if (winner_idx == i) {
            res_str = "WIN";
            rsn = reason_winner;
            delta = SCORE_WIN;
        } else {
            res_str = "LOSE";
            rsn = reason_loser;
            delta = SCORE_LOSE;
        }
        nscore = (i == 0) ? new0 : new1;
        nrank = (i == 0) ? rank0 : rank1;

        char end_msg[256];
        char log_hdr[256];
        snprintf(end_msg, sizeof(end_msg), "%d MATCH_END %d %s %s %+d %d %d\r\n",
                 CODE_MATCH_END, m->id, res_str, rsn, delta, nscore, nrank);
        snprintf(log_hdr, sizeof(log_hdr), "%d MATCH_LOG %s %zu\r\n",
                 CODE_MATCH_LOG, fname, pos);

        pthread_mutex_lock(&g_send_mutex[slot]);
        send_str(sock, end_msg);
        send_str(sock, log_hdr);
        send_all(sock, log_content, pos);
        pthread_mutex_unlock(&g_send_mutex[slot]);
    }

    free(m);
}

/* =================== XU LY CAC LENH GIAO THUC =================== */
static void handle_register(int slot, int sock, const char *line) {
    char cmd[16] = {0}, u[MAX_USERNAME] = {0}, p[MAX_PASSWORD] = {0};
    if (sscanf(line, "%15s %63s %63s", cmd, u, p) != 3) {
        send_to_slot(slot, sock, "220 REGISTER_FAIL invalid_format\r\n");
        return;
    }
    int r = register_account(u, p);
    if (r == 1) send_to_slot(slot, sock, "120 REGISTER_OK\r\n");
    else if (r == 0) send_to_slot(slot, sock, "220 REGISTER_FAIL user_exists\r\n");
    else if (r == -2) send_to_slot(slot, sock, "220 REGISTER_FAIL invalid_format\r\n");
    else send_to_slot(slot, sock, "500 SERVER_ERROR\r\n");
}

static void handle_login(int slot, int sock, const char *line) {
    char cmd[16] = {0}, u[MAX_USERNAME] = {0}, p[MAX_PASSWORD] = {0};
    if (sscanf(line, "%15s %63s %63s", cmd, u, p) != 3) {
        send_to_slot(slot, sock, "210 AUTH_FAIL invalid_format\r\n");
        return;
    }

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state != STATE_UNAUTH) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "250 INVALID_STATE already_logged_in\r\n");
        return;
    }
    if (find_online_slot_by_name_locked(u) >= 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "210 AUTH_FAIL already_online\r\n");
        return;
    }
    pthread_mutex_unlock(&g_state_mutex);

    int score = 0, rank = 0;
    int vr = verify_account(u, p, &score, &rank);
    if (vr == 0) {
        send_to_slot(slot, sock, "210 AUTH_FAIL wrong_username\r\n");
        log_message("LOGIN FAIL: wrong username (%s)", u);
        return;
    }
    if (vr == -1) {
        send_to_slot(slot, sock, "210 AUTH_FAIL wrong_password\r\n");
        log_message("LOGIN FAIL: wrong password (%s)", u);
        return;
    }

    pthread_mutex_lock(&g_state_mutex);
    if (find_online_slot_by_name_locked(u) >= 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "210 AUTH_FAIL already_online\r\n");
        return;
    }
    strncpy(g_sessions[slot].username, u, MAX_USERNAME - 1);
    g_sessions[slot].username[MAX_USERNAME - 1] = '\0';
    g_sessions[slot].state = STATE_IDLE;
    g_sessions[slot].match_id = 0;
    g_sessions[slot].challenge_peer[0] = '\0';
    g_sessions[slot].challenge_peer_slot = -1;
    pthread_mutex_unlock(&g_state_mutex);

    char combined[BUF_SIZE * 2 + 256];
    int n = snprintf(combined, sizeof(combined), "%d LOGIN_OK %s %d %d\r\n",
                     CODE_LOGIN_OK, u, score, rank);
    if (n > 0 && (size_t)n < sizeof(combined)) {
        build_idle_list_msg(slot, combined + n, sizeof(combined) - (size_t)n);
    }
    send_to_slot(slot, sock, combined);
    log_message("LOGIN OK: %s (sock=%d, score=%d, rank=%d)", u, sock, score, rank);
}

static void handle_logout(int slot, int sock) {
    char uname[MAX_USERNAME] = {0};
    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state == STATE_UNAUTH) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "210 AUTH_FAIL not_logged_in\r\n");
        return;
    }
    if (g_sessions[slot].state != STATE_IDLE) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "250 INVALID_STATE busy_or_in_game\r\n");
        return;
    }
    strncpy(uname, g_sessions[slot].username, MAX_USERNAME - 1);
    g_sessions[slot].username[0] = '\0';
    g_sessions[slot].state = STATE_UNAUTH;
    pthread_mutex_unlock(&g_state_mutex);

    send_to_slot(slot, sock, "130 LOGOUT_OK\r\n");
    log_message("LOGOUT OK: %s (sock=%d)", uname, sock);
}

static void handle_challenge(int slot, int sock, const char *line) {
    char cmd[16] = {0}, target[MAX_USERNAME] = {0};
    if (sscanf(line, "%15s %63s", cmd, target) != 2) {
        send_to_slot(slot, sock, "251 BAD_COMMAND\r\n");
        return;
    }

    char self_name[MAX_USERNAME] = {0};
    int target_slot = -1;
    int target_sock = -1;

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state == STATE_UNAUTH) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "210 AUTH_FAIL not_logged_in\r\n");
        return;
    }
    if (g_sessions[slot].state != STATE_IDLE) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "230 CHALLENGE_FAIL already_busy\r\n");
        return;
    }
    strncpy(self_name, g_sessions[slot].username, MAX_USERNAME - 1);
    if (strcmp(self_name, target) == 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "230 CHALLENGE_FAIL self_challenge\r\n");
        return;
    }

    target_slot = find_online_slot_by_name_locked(target);
    if (target_slot < 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "230 CHALLENGE_FAIL user_offline\r\n");
        return;
    }
    if (g_sessions[target_slot].state != STATE_IDLE) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "230 CHALLENGE_FAIL user_busy\r\n");
        return;
    }

    /* Kiem tra dieu kien chenh lech <= 10 bac tren bang xep hang */
    int self_score = 0, self_rank = 0;
    int target_score = 0, target_rank = 0;
    get_account_stats(self_name, &self_score, &self_rank);
    get_account_stats(target, &target_score, &target_rank);

    if (abs(self_rank - target_rank) > MAX_RANK_DIFF) {
        pthread_mutex_unlock(&g_state_mutex);
        char err[160];
        snprintf(err, sizeof(err), "%d CHALLENGE_FAIL rank_diff_exceeded %d %d\r\n",
                 CODE_CHALLENGE_FAIL, self_rank, target_rank);
        send_to_slot(slot, sock, err);
        log_message("CHALLENGE FAIL (rank diff > 10): %s (#%d) -> %s (#%d)",
                    self_name, self_rank, target, target_rank);
        return;
    }

    time_t now = time(NULL);
    g_sessions[slot].state = STATE_PENDING_OUT;
    strncpy(g_sessions[slot].challenge_peer, target, MAX_USERNAME - 1);
    g_sessions[slot].challenge_peer_slot = target_slot;
    g_sessions[slot].challenge_time = now;

    g_sessions[target_slot].state = STATE_PENDING_IN;
    strncpy(g_sessions[target_slot].challenge_peer, self_name, MAX_USERNAME - 1);
    g_sessions[target_slot].challenge_peer_slot = slot;
    g_sessions[target_slot].challenge_time = now;
    target_sock = g_sessions[target_slot].sockfd;
    pthread_mutex_unlock(&g_state_mutex);

    char msg_self[160], msg_target[160];
    snprintf(msg_self, sizeof(msg_self), "%d CHALLENGE_SENT %s\r\n", CODE_CHALLENGE_SENT, target);
    snprintf(msg_target, sizeof(msg_target), "%d CHALLENGE_FROM %s %d %d\r\n",
             CODE_CHALLENGE_FROM, self_name, self_score, self_rank);
    send_to_slot(slot, sock, msg_self);
    send_to_slot(target_slot, target_sock, msg_target);
    log_message("CHALLENGE SENT: %s (#%d) -> %s (#%d)", self_name, self_rank, target, target_rank);
}

static void handle_accept(int slot, int sock, const char *line) {
    char cmd[16] = {0}, req_peer[MAX_USERNAME] = {0};
    int has_peer = (sscanf(line, "%15s %63s", cmd, req_peer) == 2);

    int chall_slot = -1, chall_sock = -1;
    char chall_name[MAX_USERNAME] = {0};
    char self_name[MAX_USERNAME] = {0};
    char ip0[INET_ADDRSTRLEN] = {0}, ip1[INET_ADDRSTRLEN] = {0};
    int match_id = 0;

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state != STATE_PENDING_IN) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "231 CHALLENGE_RESPONSE_FAIL no_pending_challenge\r\n");
        return;
    }
    if (has_peer && strcmp(g_sessions[slot].challenge_peer, req_peer) != 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "231 CHALLENGE_RESPONSE_FAIL challenger_mismatch\r\n");
        return;
    }

    chall_slot = g_sessions[slot].challenge_peer_slot;
    if (chall_slot < 0 || !g_sessions[chall_slot].in_use ||
        g_sessions[chall_slot].state != STATE_PENDING_OUT ||
        g_sessions[chall_slot].challenge_peer_slot != slot) {
        g_sessions[slot].state = STATE_IDLE;
        g_sessions[slot].challenge_peer[0] = '\0';
        g_sessions[slot].challenge_peer_slot = -1;
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "231 CHALLENGE_RESPONSE_FAIL no_pending_challenge\r\n");
        return;
    }

    match_t *m = calloc(1, sizeof(match_t));
    if (!m) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "500 SERVER_ERROR\r\n");
        return;
    }

    match_id = g_next_match_id++;
    m->id = match_id;
    m->slots[0] = chall_slot;
    m->slots[1] = slot;
    m->socks[0] = g_sessions[chall_slot].sockfd;
    m->socks[1] = sock;
    strncpy(m->usernames[0], g_sessions[chall_slot].username, MAX_USERNAME - 1);
    strncpy(m->usernames[1], g_sessions[slot].username, MAX_USERNAME - 1);
    strncpy(m->ips[0], g_sessions[chall_slot].ip, INET_ADDRSTRLEN - 1);
    strncpy(m->ips[1], g_sessions[slot].ip, INET_ADDRSTRLEN - 1);
    m->turn = 0; /* Nguoi thach dau (X) di truoc */
    m->start_time = time(NULL);
    m->next = g_matches;
    g_matches = m;

    g_sessions[chall_slot].state = STATE_IN_GAME;
    g_sessions[chall_slot].match_id = match_id;
    g_sessions[chall_slot].challenge_peer[0] = '\0';
    g_sessions[chall_slot].challenge_peer_slot = -1;

    g_sessions[slot].state = STATE_IN_GAME;
    g_sessions[slot].match_id = match_id;
    g_sessions[slot].challenge_peer[0] = '\0';
    g_sessions[slot].challenge_peer_slot = -1;

    chall_sock = m->socks[0];
    strncpy(chall_name, m->usernames[0], MAX_USERNAME - 1);
    strncpy(self_name, m->usernames[1], MAX_USERNAME - 1);
    strncpy(ip0, m->ips[0], sizeof(ip0) - 1);
    strncpy(ip1, m->ips[1], sizeof(ip1) - 1);
    pthread_mutex_unlock(&g_state_mutex);

    int sc0 = 0, rk0 = 0, sc1 = 0, rk1 = 0;
    get_account_stats(chall_name, &sc0, &rk0);
    get_account_stats(self_name, &sc1, &rk1);

    char start0[256], start1[256];
    snprintf(start0, sizeof(start0), "%d MATCH_START %d X %s %d %d 1\r\n",
             CODE_MATCH_START, match_id, self_name, sc1, rk1);
    snprintf(start1, sizeof(start1), "%d MATCH_START %d O %s %d %d 0\r\n",
             CODE_MATCH_START, match_id, chall_name, sc0, rk0);

    send_to_slot(chall_slot, chall_sock, start0);
    send_to_slot(slot, sock, start1);
    log_message("MATCH START: id=%d, X=%s (%s) vs O=%s (%s)",
                match_id, chall_name, ip0, self_name, ip1);
}

static void handle_decline(int slot, int sock, const char *line) {
    char cmd[16] = {0}, req_peer[MAX_USERNAME] = {0};
    int has_peer = (sscanf(line, "%15s %63s", cmd, req_peer) == 2);

    int chall_slot = -1, chall_sock = -1;
    char self_name[MAX_USERNAME] = {0};

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state != STATE_PENDING_IN) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "231 CHALLENGE_RESPONSE_FAIL no_pending_challenge\r\n");
        return;
    }
    if (has_peer && strcmp(g_sessions[slot].challenge_peer, req_peer) != 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "231 CHALLENGE_RESPONSE_FAIL challenger_mismatch\r\n");
        return;
    }

    strncpy(self_name, g_sessions[slot].username, MAX_USERNAME - 1);
    chall_slot = g_sessions[slot].challenge_peer_slot;
    g_sessions[slot].state = STATE_IDLE;
    g_sessions[slot].challenge_peer[0] = '\0';
    g_sessions[slot].challenge_peer_slot = -1;

    if (chall_slot >= 0 && g_sessions[chall_slot].in_use &&
        g_sessions[chall_slot].state == STATE_PENDING_OUT &&
        g_sessions[chall_slot].challenge_peer_slot == slot) {
        g_sessions[chall_slot].state = STATE_IDLE;
        g_sessions[chall_slot].challenge_peer[0] = '\0';
        g_sessions[chall_slot].challenge_peer_slot = -1;
        chall_sock = g_sessions[chall_slot].sockfd;
    } else {
        chall_slot = -1;
    }
    pthread_mutex_unlock(&g_state_mutex);

    send_to_slot(slot, sock, "142 DECLINE_OK\r\n");
    if (chall_slot >= 0 && chall_sock >= 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%d CHALLENGE_DECLINED %s\r\n", CODE_CHALLENGE_DECLINED, self_name);
        send_to_slot(chall_slot, chall_sock, msg);
    }
}

static void handle_cancel(int slot, int sock) {
    int target_slot = -1, target_sock = -1;
    char self_name[MAX_USERNAME] = {0};

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state != STATE_PENDING_OUT) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "250 INVALID_STATE no_outgoing_challenge\r\n");
        return;
    }
    strncpy(self_name, g_sessions[slot].username, MAX_USERNAME - 1);
    target_slot = g_sessions[slot].challenge_peer_slot;
    g_sessions[slot].state = STATE_IDLE;
    g_sessions[slot].challenge_peer[0] = '\0';
    g_sessions[slot].challenge_peer_slot = -1;

    if (target_slot >= 0 && g_sessions[target_slot].in_use &&
        g_sessions[target_slot].state == STATE_PENDING_IN &&
        g_sessions[target_slot].challenge_peer_slot == slot) {
        g_sessions[target_slot].state = STATE_IDLE;
        g_sessions[target_slot].challenge_peer[0] = '\0';
        g_sessions[target_slot].challenge_peer_slot = -1;
        target_sock = g_sessions[target_slot].sockfd;
    } else {
        target_slot = -1;
    }
    pthread_mutex_unlock(&g_state_mutex);

    send_to_slot(slot, sock, "141 CHALLENGE_CANCELED\r\n");
    if (target_slot >= 0 && target_sock >= 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%d CHALLENGE_CANCELED %s\r\n",
                 CODE_CHALLENGE_CANCELED_EVT, self_name);
        send_to_slot(target_slot, target_sock, msg);
    }
}

static void handle_move(int slot, int sock, const char *line) {
    int r = -1, c = -1, dummy_id = 0;
    if (sscanf(line, "MOVE %d %d", &r, &c) != 2 &&
        sscanf(line, "MOVE match %d row %d col %d", &dummy_id, &r, &c) != 3) {
        send_to_slot(slot, sock, "240 MOVE_FAIL format_error\r\n");
        return;
    }

    int opp_slot = -1, opp_sock = -1;
    int is_win = 0, is_draw = 0;
    int player_idx = -1;
    match_t *finished_match = NULL;

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state != STATE_IN_GAME || g_sessions[slot].match_id <= 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "240 MOVE_FAIL not_in_match\r\n");
        return;
    }

    match_t *m = find_match_locked(g_sessions[slot].match_id);
    if (!m) {
        g_sessions[slot].state = STATE_IDLE;
        g_sessions[slot].match_id = 0;
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "240 MOVE_FAIL not_in_match\r\n");
        return;
    }

    if (m->slots[0] == slot) player_idx = 0;
    else if (m->slots[1] == slot) player_idx = 1;
    else {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "240 MOVE_FAIL not_in_match\r\n");
        return;
    }

    if (m->turn != player_idx) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "240 MOVE_FAIL not_your_turn\r\n");
        return;
    }
    if (r < 0 || r >= BOARD_N || c < 0 || c >= BOARD_N) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "240 MOVE_FAIL out_of_range\r\n");
        return;
    }
    if (m->board[r][c] != 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "240 MOVE_FAIL cell_occupied\r\n");
        return;
    }

    m->board[r][c] = player_idx + 1;
    if (m->move_count < MAX_MOVES) {
        m->moves[m->move_count].player_idx = player_idx;
        m->moves[m->move_count].row = r;
        m->moves[m->move_count].col = c;
        m->moves[m->move_count].timestamp = time(NULL);
        m->move_count++;
    }

    opp_slot = m->slots[1 - player_idx];
    opp_sock = m->socks[1 - player_idx];

    is_win = check_win(m, player_idx);
    if (!is_win && m->move_count >= MAX_MOVES) {
        is_draw = 1;
    }

    if (is_win || is_draw) {
        finished_match = unlink_match_locked(m->id);
        for (int i = 0; i < 2; i++) {
            int ps = m->slots[i];
            if (ps >= 0 && g_sessions[ps].in_use && g_sessions[ps].match_id == m->id) {
                g_sessions[ps].state = STATE_IDLE;
                g_sessions[ps].match_id = 0;
            }
        }
    } else {
        m->turn = 1 - m->turn;
    }
    pthread_mutex_unlock(&g_state_mutex);

    char ok_msg[64], opp_msg[64];
    snprintf(ok_msg, sizeof(ok_msg), "%d MOVE_OK %d %d\r\n", CODE_MOVE_OK, r, c);
    snprintf(opp_msg, sizeof(opp_msg), "%d OPPONENT_MOVE %d %d\r\n", CODE_OPPONENT_MOVE, r, c);
    send_to_slot(slot, sock, ok_msg);
    if (opp_slot >= 0 && opp_sock >= 0) {
        send_to_slot(opp_slot, opp_sock, opp_msg);
    }

    if (finished_match) {
        if (is_win) {
            finalize_match(finished_match, player_idx, "THREE_IN_A_ROW", "THREE_IN_A_ROW", -1);
        } else {
            finalize_match(finished_match, -1, "BOARD_FULL", "BOARD_FULL", -1);
        }
    }
}

static void handle_resign(int slot, int sock) {
    int player_idx = -1;
    match_t *finished_match = NULL;

    pthread_mutex_lock(&g_state_mutex);
    if (g_sessions[slot].state != STATE_IN_GAME || g_sessions[slot].match_id <= 0) {
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "250 INVALID_STATE not_in_match\r\n");
        return;
    }

    match_t *m = find_match_locked(g_sessions[slot].match_id);
    if (!m) {
        g_sessions[slot].state = STATE_IDLE;
        g_sessions[slot].match_id = 0;
        pthread_mutex_unlock(&g_state_mutex);
        send_to_slot(slot, sock, "250 INVALID_STATE not_in_match\r\n");
        return;
    }

    if (m->slots[0] == slot) player_idx = 0;
    else if (m->slots[1] == slot) player_idx = 1;

    finished_match = unlink_match_locked(m->id);
    for (int i = 0; i < 2; i++) {
        int ps = m->slots[i];
        if (ps >= 0 && g_sessions[ps].in_use && g_sessions[ps].match_id == m->id) {
            g_sessions[ps].state = STATE_IDLE;
            g_sessions[ps].match_id = 0;
        }
    }
    pthread_mutex_unlock(&g_state_mutex);

    send_to_slot(slot, sock, "170 STOP_OK\r\n");
    if (finished_match && player_idx >= 0) {
        /* User xin ngung van dau bi xu thua (-3), doi thu thang (+3) */
        finalize_match(finished_match, 1 - player_idx, "OPPONENT_RESIGN", "RESIGN", -1);
    }
}

static void handle_line(int slot, int sock, const char *line) {
    char cmd[16] = {0};
    if (sscanf(line, "%15s", cmd) != 1) {
        send_to_slot(slot, sock, "251 BAD_COMMAND\r\n");
        return;
    }

    if (strcmp(cmd, "REGISTER") == 0) {
        handle_register(slot, sock, line);
    } else if (strcmp(cmd, "LOGIN") == 0) {
        handle_login(slot, sock, line);
    } else if (strcmp(cmd, "LOGOUT") == 0) {
        handle_logout(slot, sock);
    } else if (strcmp(cmd, "LIST") == 0) {
        send_idle_list_to_slot(slot, sock);
    } else if (strcmp(cmd, "RANK") == 0) {
        char resp[BUF_SIZE * 4];
        build_rank_list_msg(resp, sizeof(resp));
        send_to_slot(slot, sock, resp);
    } else if (strcmp(cmd, "CHALLENGE") == 0) {
        handle_challenge(slot, sock, line);
    } else if (strcmp(cmd, "ACCEPT") == 0) {
        handle_accept(slot, sock, line);
    } else if (strcmp(cmd, "DECLINE") == 0) {
        handle_decline(slot, sock, line);
    } else if (strcmp(cmd, "CANCEL") == 0) {
        handle_cancel(slot, sock);
    } else if (strcmp(cmd, "MOVE") == 0) {
        handle_move(slot, sock, line);
    } else if (strcmp(cmd, "RESIGN") == 0 || strcmp(cmd, "STOP") == 0) {
        handle_resign(slot, sock);
    } else {
        send_to_slot(slot, sock, "251 BAD_COMMAND\r\n");
    }
}

/* Don dep khi client ngat ket noi dot ngot (xu thua neu dang choi, huy thach dau neu dang cho) */
static void cleanup_client_disconnect(int slot) {
    match_t *aborted_match = NULL;
    int winner_idx = -1;
    int peer_slot = -1, peer_sock = -1;
    int notify_code = 0;
    char self_name[MAX_USERNAME] = {0};

    pthread_mutex_lock(&g_state_mutex);
    if (!g_sessions[slot].in_use) {
        pthread_mutex_unlock(&g_state_mutex);
        return;
    }
    strncpy(self_name, g_sessions[slot].username, MAX_USERNAME - 1);
    user_state_t st = g_sessions[slot].state;

    if (st == STATE_PENDING_OUT || st == STATE_PENDING_IN) {
        peer_slot = g_sessions[slot].challenge_peer_slot;
        if (peer_slot >= 0 && g_sessions[peer_slot].in_use &&
            g_sessions[peer_slot].challenge_peer_slot == slot) {
            g_sessions[peer_slot].state = STATE_IDLE;
            g_sessions[peer_slot].challenge_peer[0] = '\0';
            g_sessions[peer_slot].challenge_peer_slot = -1;
            peer_sock = g_sessions[peer_slot].sockfd;
            notify_code = (st == STATE_PENDING_OUT) ? CODE_CHALLENGE_CANCELED_EVT : CODE_CHALLENGE_DECLINED;
        } else {
            peer_slot = -1;
        }
    } else if (st == STATE_IN_GAME && g_sessions[slot].match_id > 0) {
        match_t *m = find_match_locked(g_sessions[slot].match_id);
        if (m) {
            int p_idx = (m->slots[0] == slot) ? 0 : 1;
            winner_idx = 1 - p_idx;
            aborted_match = unlink_match_locked(m->id);
            int opp = m->slots[winner_idx];
            if (opp >= 0 && g_sessions[opp].in_use && g_sessions[opp].match_id == m->id) {
                g_sessions[opp].state = STATE_IDLE;
                g_sessions[opp].match_id = 0;
            }
        }
    }

    int fd = g_sessions[slot].sockfd;
    g_sessions[slot].in_use = 0;
    g_sessions[slot].sockfd = -1;
    g_sessions[slot].username[0] = '\0';
    g_sessions[slot].state = STATE_UNAUTH;
    g_sessions[slot].match_id = 0;
    g_sessions[slot].challenge_peer[0] = '\0';
    g_sessions[slot].challenge_peer_slot = -1;
    pthread_mutex_unlock(&g_state_mutex);

    if (peer_slot >= 0 && peer_sock >= 0) {
        char msg[160];
        if (notify_code == CODE_CHALLENGE_CANCELED_EVT) {
            snprintf(msg, sizeof(msg), "%d CHALLENGE_CANCELED %s\r\n", notify_code, self_name);
        } else {
            snprintf(msg, sizeof(msg), "%d CHALLENGE_DECLINED %s\r\n", notify_code, self_name);
        }
        send_to_slot(peer_slot, peer_sock, msg);
    }

    if (aborted_match && winner_idx >= 0) {
        finalize_match(aborted_match, winner_idx, "OPPONENT_DISCONNECT", "DISCONNECT", slot);
    }

    if (fd >= 0) close(fd);
    log_message("CLIENT DISCONNECTED: user=%s (slot=%d, sock=%d)",
                self_name[0] ? self_name : "(guest)", slot, fd);
    printf("[SERVER] Client disconnected: %s (sock=%d)\n",
           self_name[0] ? self_name : "guest", fd);
}

/* Thread giam sat het han loi thach dau (30s) */
static void *timeout_monitor_thread(void *arg) {
    (void)arg;
    while (1) {
        sleep(1);
        time_t now = time(NULL);

        typedef struct {
            int s0, fd0;
            int s1, fd1;
            char n0[MAX_USERNAME], n1[MAX_USERNAME];
        } expired_pair_t;

        expired_pair_t expired[MAX_ONLINE_USERS / 2];
        int exp_count = 0;

        pthread_mutex_lock(&g_state_mutex);
        for (int i = 0; i < MAX_ONLINE_USERS; i++) {
            if (g_sessions[i].in_use &&
                g_sessions[i].state == STATE_PENDING_OUT &&
                (now - g_sessions[i].challenge_time) >= CHALLENGE_TIMEOUT_SEC) {
                int j = g_sessions[i].challenge_peer_slot;
                expired_pair_t *ep = &expired[exp_count++];
                ep->s0 = i;
                ep->fd0 = g_sessions[i].sockfd;
                strncpy(ep->n0, g_sessions[i].username, MAX_USERNAME - 1);
                ep->n0[MAX_USERNAME - 1] = '\0';

                g_sessions[i].state = STATE_IDLE;
                g_sessions[i].challenge_peer[0] = '\0';
                g_sessions[i].challenge_peer_slot = -1;

                if (j >= 0 && g_sessions[j].in_use &&
                    g_sessions[j].state == STATE_PENDING_IN &&
                    g_sessions[j].challenge_peer_slot == i) {
                    ep->s1 = j;
                    ep->fd1 = g_sessions[j].sockfd;
                    strncpy(ep->n1, g_sessions[j].username, MAX_USERNAME - 1);
                    ep->n1[MAX_USERNAME - 1] = '\0';
                    g_sessions[j].state = STATE_IDLE;
                    g_sessions[j].challenge_peer[0] = '\0';
                    g_sessions[j].challenge_peer_slot = -1;
                } else {
                    ep->s1 = -1;
                    ep->fd1 = -1;
                    ep->n1[0] = '\0';
                }
            }
        }
        pthread_mutex_unlock(&g_state_mutex);

        for (int k = 0; k < exp_count; k++) {
            char m0[160], m1[160];
            snprintf(m0, sizeof(m0), "%d CHALLENGE_TIMEOUT %s\r\n",
                     CODE_CHALLENGE_TIMEOUT, expired[k].n1[0] ? expired[k].n1 : "unknown");
            send_to_slot(expired[k].s0, expired[k].fd0, m0);
            if (expired[k].s1 >= 0 && expired[k].fd1 >= 0) {
                snprintf(m1, sizeof(m1), "%d CHALLENGE_TIMEOUT %s\r\n",
                         CODE_CHALLENGE_TIMEOUT, expired[k].n0);
                send_to_slot(expired[k].s1, expired[k].fd1, m1);
            }
            log_message("CHALLENGE TIMEOUT: %s <-> %s", expired[k].n0, expired[k].n1);
        }
    }
    return NULL;
}

/* Thread xu ly tung client (One thread per client - LEC05) */
static void *client_thread(void *arg) {
    int slot = *(int *)arg;
    free(arg);

    int client_sock = g_sessions[slot].sockfd;

    /* Khi client ket noi toi, gui ngay danh sach nguoi choi dang online & o trang thai "roi" */
    send_idle_list_to_slot(slot, client_sock);

    char buf[BUF_SIZE];
    char linebuf[BUF_SIZE];
    size_t linepos = 0;

    while (1) {
        ssize_t n = recv(client_sock, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;

        for (ssize_t i = 0; i < n; i++) {
            if (linepos < BUF_SIZE - 1) {
                linebuf[linepos++] = buf[i];
            }
            if (buf[i] == '\n') {
                linebuf[linepos] = '\0';
                trim_crlf(linebuf);
                if (linebuf[0] != '\0') {
                    handle_line(slot, client_sock, linebuf);
                }
                linepos = 0;
            }
        }
    }

    cleanup_client_disconnect(slot);
    return NULL;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return 1;
    }
    int port = atoi(argv[1]);
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "Invalid port: %s\n", argv[1]);
        return 1;
    }

    /* Bo qua SIGPIPE de tranh server dung dot ngot khi gui vao socket da dong */
    signal(SIGPIPE, SIG_IGN);

    init_data_paths();
    init_sessions();
    load_accounts();

    log_file = fopen(g_server_log_path, "a");
    if (log_file) {
        log_message("SERVER STARTED on port %d (accounts=%d)", port, g_account_count);
    } else {
        fprintf(stderr, "Warning: cannot open log file %s\n", g_server_log_path);
    }

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(server_fd);
        return 1;
    }

    if (listen(server_fd, BACKLOG) < 0) {
        perror("listen");
        close(server_fd);
        return 1;
    }

    /* Khoi chay thread giam sat timeout thach dau */
    pthread_t mon_th;
    if (pthread_create(&mon_th, NULL, timeout_monitor_thread, NULL) == 0) {
        pthread_detach(mon_th);
    }

    log_message("SERVER LISTENING on port %d", port);
    printf("[SERVER] Listening on port %d (users: %s, logs: %s)\n",
           port, g_users_path, g_match_logs_dir);

    while (1) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int client_sock = accept(server_fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (client_sock < 0) {
            if (errno == EINTR) continue; /* Xu ly EINTR (LEC05) */
            perror("accept");
            continue;
        }

        set_socket_keepalive(client_sock);

        char ipstr[INET_ADDRSTRLEN];
        get_peer_ip(client_sock, ipstr, sizeof(ipstr));

        int slot = alloc_session(client_sock, ipstr);
        if (slot < 0) {
            send_str(client_sock, "500 SERVER_ERROR server_full\r\n");
            close(client_sock);
            continue;
        }

        log_message("CLIENT CONNECTED: %s:%d (slot=%d, sock=%d)",
                    ipstr, ntohs(cli_addr.sin_port), slot, client_sock);
        printf("[SERVER] Client connected: %s:%d (slot=%d)\n",
               ipstr, ntohs(cli_addr.sin_port), slot);

        int *arg = malloc(sizeof(int));
        if (!arg) {
            cleanup_client_disconnect(slot);
            continue;
        }
        *arg = slot;

        pthread_t th;
        if (pthread_create(&th, NULL, client_thread, arg) != 0) {
            free(arg);
            cleanup_client_disconnect(slot);
            continue;
        }
        pthread_detach(th);
    }

    close(server_fd);
    if (log_file) {
        log_message("SERVER STOPPED");
        fclose(log_file);
    }
    return 0;
}
