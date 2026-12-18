#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>

/* Kích thước bàn cờ Tic-Tac-Toe 3x3 */
#define BOARD_N 3
#define MAX_MOVES (BOARD_N * BOARD_N)

/* Các giới hạn hệ thống */
#define BACKLOG 16
#define BUF_SIZE 4096
#define RX_BUF_SIZE 16384
#define MAX_USERNAME 64
#define MAX_PASSWORD 64
#define MAX_ONLINE_USERS 100
#define MAX_ACCOUNTS 1024
#define MAX_FILENAME 128

/* Quy tắc điểm số & thách đấu theo Đề tài 1 */
#define SCORE_WIN 3
#define SCORE_DRAW 0
#define SCORE_LOSE (-3)
#define MAX_RANK_DIFF 10
#define CHALLENGE_TIMEOUT_SEC 30

/* Trạng thái phiên người chơi (FSM) */
typedef enum {
    STATE_UNAUTH = 0,     /* Chưa đăng nhập */
    STATE_IDLE,           /* Đã đăng nhập, đang rỗi */
    STATE_PENDING_OUT,    /* Đã gửi lời thách đấu, chờ đối thủ phản hồi */
    STATE_PENDING_IN,     /* Nhận được lời thách đấu, chờ trả lời */
    STATE_IN_GAME         /* Đang trong ván đấu */
} user_state_t;

/* Mã trạng thái giao thức (Server -> Client) */
#define CODE_LOGIN_OK 110
#define CODE_REGISTER_OK 120
#define CODE_LOGOUT_OK 130
#define CODE_CHALLENGE_SENT 140
#define CODE_CHALLENGE_CANCELED 141
#define CODE_DECLINE_OK 142
#define CODE_MOVE_OK 150
#define CODE_STOP_OK 170
#define CODE_IDLE_LIST 180
#define CODE_RANK_LIST 181

#define CODE_AUTH_FAIL 210
#define CODE_REGISTER_FAIL 220
#define CODE_CHALLENGE_FAIL 230
#define CODE_CHALLENGE_RESP_FAIL 231
#define CODE_MOVE_FAIL 240
#define CODE_INVALID_STATE 250
#define CODE_BAD_COMMAND 251

#define CODE_CHALLENGE_FROM 310
#define CODE_CHALLENGE_DECLINED 311
#define CODE_CHALLENGE_CANCELED_EVT 312
#define CODE_CHALLENGE_TIMEOUT 313
#define CODE_MATCH_START 320
#define CODE_OPPONENT_MOVE 330
#define CODE_MATCH_END 340
#define CODE_MATCH_LOG 350

#define CODE_SERVER_ERROR 500

#endif /* PROTOCOL_H */
