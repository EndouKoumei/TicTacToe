# Đặc tả Giao thức Ứng dụng — Tic-Tac-Toe Online

Tài liệu này mô tả chi tiết giao thức tầng ứng dụng giữa `TCP_Client` và `TCP_Server` theo quy trình thiết kế giao thức trong *LEC04 — Application Protocol Design* (định dạng bản tin, cơ chế đóng khung dữ liệu, máy trạng thái hữu hạn FSM và biểu đồ tuần tự Message Transaction Diagram).

---

## 1. Tổng quan Thiết kế Giao thức

- **Mô hình ứng dụng**: Client–Server tập trung (mọi giao tiếp giữa 2 người chơi đều đi qua Server để đảm bảo kiểm tra luật chơi, chấm điểm, xếp hạng và ghi log chính xác).
- **Giao thức tầng giao vận**: **TCP (`SOCK_STREAM`)** đảm bảo truyền tin cậy và đúng thứ tự.
- **Trạng thái giao thức**: **Stateful** — Server duy trì trạng thái phiên (`STATE_UNAUTH`, `STATE_IDLE`, `STATE_PENDING_OUT`, `STATE_PENDING_IN`, `STATE_IN_GAME`) cho từng kết nối.
- **Giải quyết Byte Stream Problem (*LEC04*)**:
  1. **Control Messages (Lệnh & Thông báo)**: Sử dụng **Delimiter `\r\n`** (mỗi bản tin kết thúc bằng `\r\n`). Cả Server và Client đều sử dụng bộ đệm đọc riêng để tách trọn vẹn từng dòng, không giả định 1 lần `recv()` nhận đúng 1 bản tin.
  2. **Multi-line List (`180 IDLE_LIST`, `181 RANK_LIST`)**: Dòng tiêu đề chứa số lượng bản ghi `<count>`, theo sau bởi đúng `<count>` dòng dữ liệu kết thúc bằng `\r\n`.
  3. **Data Transfer (File Log trận đấu `350 MATCH_LOG`)**: Sử dụng **Length-prefixing**: dòng header `350 MATCH_LOG <filename> <filesize>\r\n`, theo sau ngay bởi đúng `<filesize>` byte dữ liệu thô của file log. Cách này đảm bảo các ký tự xuống dòng trong nội dung file log không xung đột với delimiter của bản tin điều khiển.

---

## 2. Danh sách Bản tin Client → Server (Requests)

Mọi lệnh đều kết thúc bằng `\r\n`.

| Lệnh | Cú pháp | Trạng thái hợp lệ | Mô tả |
|---|---|---|---|
| `REGISTER` | `REGISTER <username> <password>\r\n` | Mọi trạng thái (thường `UNAUTH`) | Đăng ký tài khoản mới (không khoảng trắng, điểm khởi đầu `0`) |
| `LOGIN` | `LOGIN <username> <password>\r\n` | `UNAUTH` | Đăng nhập; nếu thành công server gửi `110 LOGIN_OK` kèm `180 IDLE_LIST` |
| `LOGOUT` | `LOGOUT\r\n` | `IDLE` | Đăng xuất phiên hiện tại |
| `LIST` | `LIST\r\n` | Mọi trạng thái | Lấy danh sách người chơi khác đang online và ở trạng thái `IDLE` (rỗi) |
| `RANK` | `RANK\r\n` | Mọi trạng thái | Lấy bảng xếp hạng toàn hệ thống |
| `CHALLENGE` | `CHALLENGE <target_user>\r\n` | `IDLE` | Gửi lời thách đấu tới `<target_user>` (yêu cầu `target` online, `IDLE`, `|rankA - rankB| <= 10`) |
| `CANCEL` | `CANCEL\r\n` | `PENDING_OUT` | Hủy lời thách đấu đang chờ đối thủ phản hồi |
| `ACCEPT` | `ACCEPT [challenger]\r\n` | `PENDING_IN` | Chấp nhận lời thách đấu và bắt đầu trận đấu |
| `DECLINE` | `DECLINE [challenger]\r\n` | `PENDING_IN` | Từ chối lời thách đấu |
| `MOVE` | `MOVE <row> <col>\r\n` | `IN_GAME` | Đánh nước cờ tại `(row, col)` với `0 <= row, col <= 2` *(tương thích ngược cú pháp cũ `MOVE match <id> row <r> col <c>`)* |
| `RESIGN` / `STOP` | `RESIGN\r\n` hoặc `STOP\r\n` | `IN_GAME` | Xin ngừng ván hiện tại (bị xử thua `-3`, đối thủ thắng `+3`, cả 2 về `IDLE`) |

---

## 3. Danh sách Bản tin Server → Client (Responses & Events)

Quy ước nhóm mã trạng thái (định nghĩa trong `common/protocol.h`):
- **`1xx`**: Phản hồi thành công cho lệnh client vừa gửi.
- **`2xx`**: Phản hồi lỗi nghiệp vụ / cú pháp / sai trạng thái.
- **`3xx`**: Sự kiện bất đồng bộ do Server chủ động đẩy tới Client (Server Push).
- **`5xx`**: Lỗi hệ thống máy chủ.

### 3.1. Nhóm `1xx` — Thành công

| Mã | Định dạng | Ý nghĩa |
|---|---|---|
| `110` | `110 LOGIN_OK <user> <score> <rank>\r\n` | Đăng nhập thành công kèm điểm số và bậc hiện tại |
| `120` | `120 REGISTER_OK\r\n` | Đăng ký tài khoản thành công |
| `130` | `130 LOGOUT_OK\r\n` | Đăng xuất thành công |
| `140` | `140 CHALLENGE_SENT <target>\r\n` | Đã chuyển lời thách đấu sang `<target>` |
| `141` | `141 CHALLENGE_CANCELED\r\n` | Đã hủy lời thách đấu đang chờ |
| `142` | `142 DECLINE_OK\r\n` | Đã từ chối lời thách đấu |
| `150` | `150 MOVE_OK <row> <col>\r\n` | Nước đi hợp lệ đã được ghi nhận |
| `170` | `170 STOP_OK\r\n` | Đã tiếp nhận yêu cầu xin ngừng ván đấu |
| `180` | `180 IDLE_LIST <count>\r\n` + `<count>` dòng `<user> <score> <rank>\r\n` | Danh sách người chơi khác đang online & rỗi |
| `181` | `181 RANK_LIST <count>\r\n` + `<count>` dòng `<rank> <user> <score> <wins> <draws> <losses>\r\n` | Bảng xếp hạng toàn hệ thống |

### 3.2. Nhóm `2xx` & `5xx` — Lỗi

| Mã | Định dạng | Các `<reason>` |
|---|---|---|
| `210` | `210 AUTH_FAIL <reason>\r\n` | `invalid_format`, `wrong_username`, `wrong_password`, `already_online`, `not_logged_in` |
| `220` | `220 REGISTER_FAIL <reason>\r\n` | `invalid_format`, `user_exists` |
| `230` | `230 CHALLENGE_FAIL <reason> [extra]\r\n` | `already_busy`, `self_challenge`, `user_offline`, `user_busy`, `rank_diff_exceeded <rankA> <rankB>` |
| `231` | `231 CHALLENGE_RESPONSE_FAIL <reason>\r\n` | `no_pending_challenge`, `challenger_mismatch` |
| `240` | `240 MOVE_FAIL <reason>\r\n` | `format_error`, `not_in_match`, `not_your_turn`, `out_of_range`, `cell_occupied` |
| `250` | `250 INVALID_STATE <reason>\r\n` | `already_logged_in`, `busy_or_in_game`, `no_outgoing_challenge`, `not_in_match` |
| `251` | `251 BAD_COMMAND\r\n` | Lệnh không nhận diện được hoặc sai số tham số |
| `500` | `500 SERVER_ERROR [reason]\r\n` | Lỗi cấp phát bộ nhớ / máy chủ đầy slot |

### 3.3. Nhóm `3xx` — Thông báo Bất đồng bộ (Server Push)

| Mã | Định dạng | Ý nghĩa |
|---|---|---|
| `310` | `310 CHALLENGE_FROM <challenger> <score> <rank>\r\n` | Nhận lời thách đấu mới (hiệu lực 30 giây) |
| `311` | `311 CHALLENGE_DECLINED <peer>\r\n` | Đối thủ đã từ chối lời thách đấu |
| `312` | `312 CHALLENGE_CANCELED <peer>\r\n` | Người thách đấu đã hủy lời mời |
| `313` | `313 CHALLENGE_TIMEOUT <peer>\r\n` | Lời thách đấu hết hạn 30 giây |
| `320` | `320 MATCH_START <match_id> <X\|O> <opponent> <opp_score> <opp_rank> <your_turn:1\|0>\r\n` | Bắt đầu ván đấu (`X` là người thách đấu đi trước) |
| `330` | `330 OPPONENT_MOVE <row> <col>\r\n` | Nước đi mới của đối thủ |
| `340` | `340 MATCH_END <match_id> <WIN\|LOSE\|DRAW> <reason> <delta> <new_score> <new_rank>\r\n` | Kết quả trận đấu (`reason`: `THREE_IN_A_ROW`, `BOARD_FULL`, `RESIGN`, `OPPONENT_RESIGN`, `OPPONENT_DISCONNECT`) |
| `350` | `350 MATCH_LOG <filename> <filesize>\r\n<raw filesize bytes>` | Header & nội dung file log trận đấu (Length-prefixing) |

---

## 4. Máy Trạng thái Hữu hạn (FSM)

```mermaid
stateDiagram-v2
    [*] --> UNAUTH : "TCP accept() / auto send 180 IDLE_LIST"

    UNAUTH --> UNAUTH : "REGISTER / LOGIN fail / LIST / RANK"
    UNAUTH --> IDLE : "LOGIN ok / 110 LOGIN_OK + 180 IDLE_LIST"

    IDLE --> IDLE : "LIST / RANK"
    IDLE --> UNAUTH : "LOGOUT / 130 LOGOUT_OK"
    IDLE --> PENDING_OUT : "CHALLENGE target valid / 140 CHALLENGE_SENT"
    IDLE --> PENDING_IN : "Peer challenges / 310 CHALLENGE_FROM"

    PENDING_OUT --> IDLE : "CANCEL / 311 DECLINED / 313 TIMEOUT (30s)"
    PENDING_OUT --> IN_GAME : "Peer ACCEPT / 320 MATCH_START"

    PENDING_IN --> IDLE : "DECLINE / 312 CANCELED / 313 TIMEOUT (30s)"
    PENDING_IN --> IN_GAME : "ACCEPT / 320 MATCH_START"

    IN_GAME --> IN_GAME : "MOVE valid (not finished) / 150 + 330"
    IN_GAME --> IDLE : "Win or Draw / 340 MATCH_END + 350 MATCH_LOG"
    IN_GAME --> IDLE : "RESIGN or Peer Disconnect / 340 + 350"

    UNAUTH --> [*] : "Disconnect"
    IDLE --> [*] : "Disconnect"
    PENDING_OUT --> [*] : "Disconnect (cancel challenge)"
    PENDING_IN --> [*] : "Disconnect (decline challenge)"
    IN_GAME --> [*] : "Disconnect (forfeit -3, peer +3 + 350)"
```

---

## 5. Biểu đồ Tuần tự (Message Transaction Diagrams)

### 5.1. Kết nối, Đăng nhập, Nhận danh sách rỗi & Thách đấu (±10 bậc)

```mermaid
sequenceDiagram
    participant A as "Client A (khanh)"
    participant S as "TCP_Server"
    participant B as "Client B (hoang)"

    B->>S: TCP connect()
    S-->>B: 180 IDLE_LIST 0
    B->>S: LOGIN hoang 5845
    S-->>B: 110 LOGIN_OK hoang 0 2 + 180 IDLE_LIST 0

    A->>S: TCP connect()
    S-->>A: 180 IDLE_LIST 1 (hoang 0 2)
    A->>S: LOGIN khanh 5865
    S-->>A: 110 LOGIN_OK khanh 6 1 + 180 IDLE_LIST 1 (hoang 0 2)

    A->>S: CHALLENGE hoang
    Note over S: Kiểm tra hoang ONLINE, IDLE và |1 - 2| <= 10
    S-->>A: 140 CHALLENGE_SENT hoang
    S-->>B: 310 CHALLENGE_FROM khanh 6 1

    B->>S: ACCEPT khanh
    Note over S: Tạo Match #1, lưu start_time & IP 2 bên (getpeername)
    S-->>A: 320 MATCH_START 1 X hoang 0 2 1
    S-->>B: 320 MATCH_START 1 O khanh 6 1 0
```

### 5.2. Đánh cờ, Kết thúc (Thắng/Hòa) & Truyền File Log (Length-prefixed)

```mermaid
sequenceDiagram
    participant A as "Client A (X)"
    participant S as "TCP_Server"
    participant B as "Client B (O)"

    A->>S: MOVE 0 0
    S-->>A: 150 MOVE_OK 0 0
    S-->>B: 330 OPPONENT_MOVE 0 0

    B->>S: MOVE 1 1
    S-->>B: 150 MOVE_OK 1 1
    S-->>A: 330 OPPONENT_MOVE 1 1

    Note over A,B: ... Các nước đi tiếp theo ...

    A->>S: MOVE 0 2
    S-->>A: 150 MOVE_OK 0 2
    S-->>B: 330 OPPONENT_MOVE 0 2
    Note over S: A thắng (+3), B thua (-3) -> cập nhật users.txt & tạo file log

    S-->>A: 340 MATCH_END 1 WIN THREE_IN_A_ROW +3 9 1
    S-->>A: 350 MATCH_LOG match_1_...log <N> + [N bytes]
    S-->>B: 340 MATCH_END 1 LOSE THREE_IN_A_ROW -3 -3 3
    S-->>B: 350 MATCH_LOG match_1_...log <N> + [N bytes]
    Note over A,B: Cả 2 lưu file log vào TCP_Client/match_logs/ và trở về IDLE
```

### 5.3. Xin ngừng ván hiện tại (`RESIGN`) & Chuyển sang ván mới

```mermaid
sequenceDiagram
    participant A as "Client A (Xin ngừng)"
    participant S as "TCP_Server"
    participant B as "Client B (Đối thủ)"

    A->>S: RESIGN
    Note over S: Xử A thua (-3), B thắng (+3), ghi end_time & sinh file log
    S-->>A: 170 STOP_OK
    S-->>A: 340 MATCH_END 1 LOSE RESIGN -3 ...
    S-->>A: 350 MATCH_LOG <file> <size> + [bytes]
    S-->>B: 340 MATCH_END 1 WIN OPPONENT_RESIGN +3 ...
    S-->>B: 350 MATCH_LOG <file> <size> + [bytes]
    Note over A,B: Cả 2 về IDLE -> có thể gọi LIST và CHALLENGE đối thủ mới
```

---

## 6. Định dạng Dữ liệu & File Log

### 6.1. File Tài khoản (`TCP_Server/users.txt`)
Mỗi dòng gồm 6 trường cách nhau bằng khoảng trắng:
```text
<username> <password> <score> <wins> <draws> <losses>
```
*(Tương thích ngược với định dạng cũ 2 trường `<username> <password>` — khi đọc sẽ tự khởi tạo `0 0 0 0`.)*

### 6.2. Mẫu File Log Trận đấu (`match_<id>_<YYYYMMDD_HHMMSS>.log`)
```text
=== TIC-TAC-TOE MATCH LOG ===
Match ID    : 1
Start Time  : 2026-12-18 16:30:05
End Time    : 2026-12-18 16:31:12
Player X    : khanh (IP: 127.0.0.1) | Score: 6 -> 9 (+3) | Rank: #1
Player O    : hoang (IP: 127.0.0.1) | Score: 0 -> -3 (-3) | Rank: #3
Result      : khanh WINS (Reason: THREE_IN_A_ROW)

=== MOVES (5) ===
1. [2026-12-18 16:30:10] khanh (X) -> row=0, col=0
2. [2026-12-18 16:30:15] hoang (O) -> row=1, col=0
3. [2026-12-18 16:30:20] khanh (X) -> row=0, col=1
4. [2026-12-18 16:30:25] hoang (O) -> row=1, col=1
5. [2026-12-18 16:30:30] khanh (X) -> row=0, col=2

=== FINAL BOARD ===
 X | X | X
---+---+---
 O | O | .
---+---+---
 . | . | .
```
