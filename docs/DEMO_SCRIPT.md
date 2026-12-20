# Kịch bản Thuyết trình & Kiểm thử Báo cáo (Nhóm 3 Sinh viên)

Tài liệu hướng dẫn phân công trình bày, kịch bản demo kiểm thử trực tiếp (**đủ 9 yêu cầu Đề tài 1**) và bộ câu hỏi vấn đáp môn **Lập trình Mạng (SoICT, HUST)**.

---

## 1. Phân công Vai trò cho 3 Thành viên (~12–15 phút)

| Thành viên | Phần thuyết trình (Lý thuyết & Code) | Vai trò khi Demo Live | Kiến thức môn học nhấn mạnh |
|---|---|---|---|
| **Thành viên 1 (TV1)** — *Kiến trúc & Giao thức* | Giới thiệu bài toán (9 yêu cầu), kiến trúc tổng thể, cấu trúc thư mục, **Giao thức ứng dụng**, **FSM** và **Byte Stream Problem** (`docs/PROTOCOL.md`, `common/`) | Điều khiển **Terminal 1 (Server)**: khởi chạy server, giải thích `server.log`, `users.txt`, file log trận đấu trong `TCP_Server/match_logs/` | *LEC02, LEC03, LEC04*: TCP stream, Delimiter `\r\n`, Length-prefixing, `send_all()`, `getpeername()` + `inet_ntop()` |
| **Thành viên 2 (TV2)** — *TCP Server* | Giải thích **Multi-thread TCP Server** (`pthread` + `mutex`), chiến lược chống deadlock (4 nhóm mutex, lock ordering), thuật toán tính điểm/rank & kiểm tra ±10 bậc, timeout 30s (`TCP_Server/server.c`) | Điều khiển **Terminal 2 (Client A)** — người thách đấu chính | *LEC05, LEC07*: `pthread_create`/`pthread_detach`, `pthread_mutex_t`, `SO_REUSEADDR`, `SO_KEEPALIVE`, `SIGPIPE`, `EINTR` |
| **Thành viên 3 (TV3)** — *TCP Client & Kiểm thử* | Giải thích **I/O Multiplexing (`select()`)** trên `STDIN_FILENO` + `sockfd`, lý do dùng `read()` thay `fgets()`, bộ đệm 2 chế độ nhận dòng & nhận file log (`TCP_Client/client.c`) | Điều khiển **Terminal 3 (Client B)** & **Terminal 4 (Client C)** — đối thủ nhận thách đấu & kiểm thử các case biên | *LEC06, LEC04*: `select()`, `fd_set`, `inet_pton()`, framing buffer nhận file log, UI bàn cờ 3×3 |

---

## 2. Chuẩn bị Trước giờ Báo cáo (3 phút)

### 2.1. Biên dịch sạch dự án
```bash
make clean && make all
```

### 2.2. Chuẩn bị sẵn dữ liệu mẫu trong `TCP_Server/users.txt`
Để chứng minh được ngay quy tắc **chênh lệch > 10 bậc không được thách đấu** mà không phải đánh 11 trận tại chỗ, chuẩn bị sẵn 13 tài khoản trong `TCP_Server/users.txt` (mỗi bậc cách nhau 3 điểm):

```text
u1 123 39 13 0 0
u2 123 36 12 0 0
u3 123 33 11 0 0
u4 123 30 10 0 0
u5 123 27 9 0 0
u6 123 24 8 0 0
u7 123 21 7 0 0
u8 123 18 6 0 0
u9 123 15 5 0 0
u10 123 12 4 0 0
u11 123 9 3 0 0
u12 123 6 2 0 0
u13 123 3 1 0 0
```
*(Khi đó `u1` đang **Hạng #1**, `u11` đang **Hạng #11** — chênh đúng 10 bậc → **được phép**, còn `u13` đang **Hạng #13** — chênh 12 bậc → **bị chặn**.)*

### 2.3. Bố trí 4 cửa sổ Terminal trên màn hình chia tư
- **Terminal 1 (TV1 — Server)**: Chạy `./TCP_Server/server 8080`
- **Terminal 2 (TV2 — Client A)**: Chạy `./TCP_Client/client 127.0.0.1 8080`
- **Terminal 3 (TV3 — Client B)**: Chạy `./TCP_Client/client 127.0.0.1 8080`
- **Terminal 4 (TV3 — Client C / Terminal phụ)**: Chạy `./TCP_Client/client 127.0.0.1 8080` (dùng test đăng nhập trùng, ẩn người bận, chuyển sang ván mới với đối thủ khác)

---

## 3. Kịch bản Thuyết trình (6 phút)

### Phần 1 — TV1 (2 phút): Tổng quan & Giao thức
1. Mở [README.md](../README.md) lướt nhanh 9 yêu cầu và cấu trúc thư mục (`common/`, `TCP_Server/`, `TCP_Client/`, `docs/`).
2. Mở [docs/PROTOCOL.md](PROTOCOL.md) trình bày:
   - Quy ước mã trạng thái: `1xx` (OK), `2xx` (Lỗi), `3xx` (Server push bất đồng bộ), `5xx` (Lỗi server).
   - **Cách giải quyết Byte Stream Problem (*LEC04*)**: Dùng Delimiter `\r\n` cho lệnh điều khiển và **Length-prefixing** (`350 MATCH_LOG <filename> <filesize>\r\n` + đúng `<filesize>` bytes) khi truyền file log trận đấu.
   - Chỉ nhanh trên sơ đồ **FSM** 5 trạng thái (`UNAUTH` → `IDLE` → `PENDING_OUT`/`PENDING_IN` → `IN_GAME`).

### Phần 2 — TV2 (2 phút): Kiến trúc Server
1. Mở [TCP_Server/server.c](../TCP_Server/server.c) chỉ các điểm kỹ thuật:
   - `socket()` → `setsockopt(SO_REUSEADDR)` → `bind()` → `listen()` → vòng lặp `accept()` xử lý `EINTR`, bật `SO_KEEPALIVE`, lấy IP bằng `getpeername()` + `inet_ntop()`.
   - Mô hình **Multi-thread (`pthread_create` + `pthread_detach`)** kết hợp luồng nền `timeout_monitor_thread` kiểm tra hết hạn thách đấu 30s.
   - Cơ chế đồng bộ bằng 4 mutex (`g_state_mutex`, `users_mutex`, `g_send_mutex[slot]`, `log_mutex`) và quy tắc **không giữ `g_state_mutex` khi gọi `send()`** để tránh deadlock.
   - Ghi atomic `users.txt` (`users.txt.tmp` → `rename()`).

### Phần 3 — TV3 (2 phút): Kiến trúc Client
1. Mở [TCP_Client/client.c](../TCP_Client/client.c) chỉ các điểm kỹ thuật:
   - Vòng lặp **I/O Multiplexing `select()`** theo dõi đồng thời `g_sock` và `STDIN_FILENO`.
   - Giải thích vì sao dùng `read(STDIN_FILENO, ...)` thay vì `fgets()` (tránh xung đột stdio buffer với `select()`).
   - Cơ chế `drain_rx_buffer()` chuyển đổi linh hoạt giữa chế độ tách dòng `\r\n` và chế độ ghi đúng `<filesize>` byte file log xuống `TCP_Client/match_logs/`.

---

## 4. Kịch bản Kiểm thử Live Đủ 9 Yêu cầu (7–8 phút)

Thực hiện lần lượt 8 ca kiểm thử (mỗi ca gắn rõ yêu cầu đề bài để thầy/cô dễ chấm điểm):

### Test 1 — Đăng ký, Đăng nhập & Tự động gửi danh sách "rỗi" *(Yêu cầu 1, 2, 4)*
1. **TV1** khởi chạy Server trên Terminal 1: `make run_server`.
2. **TV2 (Client A)** kết nối → chỉ cho thầy/cô thấy Client tự động nhận `DANH SACH NGUOI CHOI ONLINE & DANG ROI (0)`.
   - Chọn `1` (REGISTER) → tạo tài khoản `sv_moi` / `123456` → nhận `[OK] Dang ky tai khoan thanh cong!`.
   - Thử đăng ký lại `sv_moi` → nhận `220 REGISTER_FAIL user_exists`.
   - Chọn `2` (LOGIN) → nhập sai mật khẩu → nhận `210 AUTH_FAIL wrong_password`.
   - Đăng nhập đúng `u1` / `123` → nhận `LOGIN_OK u1 (Diem: 39, Hang: #1)`.
3. **TV3 (Client B)** kết nối → **ngay khi kết nối** tự động hiện `u1 | Diem: 39 | Hang: #1`.
   - Đăng nhập thử `u1` / `123` → bị chặn `210 AUTH_FAIL already_online` (chống đăng nhập trùng).
   - Đăng nhập đúng `u13` / `123` → nhận `LOGIN_OK u13 (Diem: 3, Hang: #13)` kèm tự động danh sách người chơi rỗi có `u1 (Chenh >10 bac)`.

### Test 2 — Kiểm tra giới hạn thách đấu ±10 bậc *(Yêu cầu 5)*
1. **TV2 (Client A — `u1`, Hạng #1)** gõ `challenge u13` (Hạng #13, chênh 12 bậc):
   - Kết quả: Server từ chối `230 CHALLENGE_FAIL rank_diff_exceeded 1 13`.
2. **TV3 (Terminal 4 — Client C)** kết nối và đăng nhập `u11` / `123` (Hạng #11, chênh đúng 10 bậc với `u1`):
   - **TV2 (`u1`)** gõ `challenge u11` → thành công (`140 CHALLENGE_SENT u11`).
   - **TV3 (`u11`)** lập tức hiện thông báo thách đấu nhờ `select()` → thử gõ `N` (từ chối) → cả 2 về `IDLE`, `u1` nhận thông báo bị từ chối.

### Test 3 — Chấp nhận thách đấu, ẩn người bận, kiểm tra luật đi cờ & Thắng/Thua *(Yêu cầu 3, 4, 5, 6, 7)*
1. **TV2 (`u1`)** gửi lại `challenge u11`; **TV3 (`u11`)** gõ `Y` (chấp nhận) → cả 2 vào trận, hiện bàn cờ 3×3 (`u1` cầm `X` đi trước, `u11` cầm `O`).
2. **TV3 (Client B — `u13`)** bấm `1` (`LIST`) → chứng minh `u1` và `u11` **không còn xuất hiện** trong danh sách người chơi rỗi; thử `challenge u1` → báo `230 CHALLENGE_FAIL user_busy`.
3. Kiểm tra bắt lỗi nước đi:
   - **TV3 (`u11`)** đánh trước `0 0` → bị chặn `240 MOVE_FAIL not_your_turn`.
   - **TV2 (`u1`)** đánh `5 5` → bị chặn `240 MOVE_FAIL out_of_range`.
4. Chơi tới khi `u1` thắng:
   - `u1`: `0 0` → `u11`: `1 0` → `u1`: `0 1` → `u11`: `1 1` (thử `u1` đánh đè `1 1` → báo `cell_occupied`) → `u1`: `0 2` (**Thắng hàng ngang!**).
5. **TV1** chỉ kết quả:
   - `u1`: `WIN (+3)` → điểm `39 -> 42`.
   - `u11`: `LOSE (-3)` → điểm `9 -> 6`.
   - Cả 2 Client tự động báo `Da luu file log tran dau tai: TCP_Client/match_logs/...`.

### Test 4 — Kiểm tra File Log Trận đấu *(Yêu cầu 8)*
1. **TV2 (`u1`)** chọn mục `4` trên menu chính để xem trực tiếp file log vừa nhận từ Server.
2. **TV1** đối chiếu đủ 4 thông tin bắt buộc trong đề bài:
   - Thời gian bắt đầu (`Start Time`)
   - Thời gian kết thúc (`End Time`)
   - Địa chỉ IP của 2 đối thủ (`IP: 127.0.0.1` — lấy bằng `getpeername()`)
   - Danh sách các nước đi kèm timestamp và bàn cờ cuối cùng.

### Test 5 — Kịch bản Hòa (`+0` điểm) *(Yêu cầu 3, 7, 8)*
1. **TV3** cho `u11` thách đấu `u13` → `u13` bấm `Y`.
2. Đánh kín 9 ô không ai thắng theo thứ tự:
   - `u11`: `0 0` → `u13`: `0 1` → `u11`: `0 2`
   - `u13`: `1 1` → `u11`: `1 0` → `u13`: `2 0`
   - `u11`: `2 1` → `u13`: `1 2` → `u11`: `2 2`
3. Kết quả: Cả 2 nhận `DRAW (BOARD_FULL, +0)`, điểm giữ nguyên, cả 2 nhận file log trận hòa.

### Test 6 — Xin ngừng ván hiện tại (xử thua) & Chuyển sang ván mới với đối thủ khác *(Yêu cầu 9)*
1. `u11` thách đấu `u13` → `u13` bấm `Y` → `u11` đi `0 0`.
2. **TV3 (trên `u11`)** gõ `S` để xin ngừng ván:
   - `u11` bị **xử thua** (`LOSE RESIGN -3`, điểm `6 -> 3`).
   - `u13` được **xử thắng** (`WIN OPPONENT_RESIGN +3`, điểm `3 -> 6`).
   - Cả 2 nhận file log trận đấu và trở về `IDLE`.
3. Ngay sau đó, `u13` (đã lên hạng nhờ `+3` điểm) hoặc `u11` bấm `1` (`LIST`) và gửi thách đấu sang **đối thủ khác** (ví dụ `u13` đấu `u1` nếu đủ hạng, hoặc TV2 đăng xuất `u1` / đăng nhập `u10` để đấu với `u11`) → chứng minh chuyển sang ván mới mượt mà.

### Test 7 — Ngắt kết nối đột ngột giữa trận & Bảng xếp hạng *(Điểm cộng độ bền hệ thống)*
1. Đang trong ván mới, **TV3** nhấn `Ctrl+C` tắt đột ngột 1 client.
2. Chỉ trên màn hình đối thủ còn lại: Server phát hiện `recv() == 0` → xử người thoát thua `-3`, đối thủ thắng `WIN OPPONENT_DISCONNECT +3`, gửi file log và trả đối thủ về `IDLE` không bị treo.
3. Gõ `2` (`RANK`) để hiển thị bảng xếp hạng cập nhật mới nhất và **TV1** mở `TCP_Server/users.txt` + `TCP_Server/server.log` chứng minh dữ liệu đã lưu bền vững xuống đĩa.

---

## 5. Bộ Câu hỏi Vấn đáp Thường gặp & Gợi ý Trả lời

1. **Hỏi: TCP là giao thức hướng dòng byte (Byte Stream), làm sao nhóm tránh bị dính gói (nhiều bản tin gộp vào 1 `recv()`) hoặc cắt gói khi truyền lệnh và truyền file log?** *(TV1 / TV3)*
   - **Trả lời**: Áp dụng đúng bài *LEC04*:
     - Với lệnh điều khiển dùng **Delimiter `\r\n`**: mỗi kết nối có bộ đệm đọc riêng (`linebuf` ở Server, `g_rx_buf` ở Client), chỉ xử lý khi nhận đủ ký tự `\n` và giữ lại phần byte dư cho vòng lặp sau.
     - Với file log dùng **Length-prefixing**: gửi header `350 MATCH_LOG <filename> <filesize>\r\n`, sau đó Client chuyển chế độ đọc đúng `<filesize>` byte để ghi file, tránh việc ký tự `\n` trong file log bị hiểu nhầm là kết thúc lệnh.
     - Phía gửi dùng vòng lặp `send_all()` đảm bảo gửi đủ toàn bộ byte khi gặp partial send.

2. **Hỏi: Server dùng Multi-thread, làm sao tránh Race Condition và Deadlock khi nhiều client thao tác đồng thời?** *(TV2)*
   - **Trả lời**:
     - Dùng `g_state_mutex` bảo vệ danh sách phiên (`g_sessions[]`) và trận đấu (`g_matches`); `users_mutex` bảo vệ bảng tài khoản & file `users.txt`; `log_mutex` cho `server.log`.
     - Dùng mảng slot cố định `g_sessions[MAX_ONLINE_USERS]` kèm `g_send_mutex[slot]` cho từng socket, đảm bảo 2 thread gửi tin cho cùng 1 client (ví dụ `MATCH_END` + `MATCH_LOG` + nội dung file) không bị trộn byte và không gặp lỗi *use-after-free* khi client thoát.
     - Không bao giờ giữ `g_state_mutex` trong khi gọi `send()` hay khóa `g_send_mutex[slot]` nên không tạo chu trình khóa gây deadlock.

3. **Hỏi: Tại sao phía Client dùng `select()` mà lại gọi `read(STDIN_FILENO, ...)` thay vì `fgets(..., stdin)`?** *(TV3)*
   - **Trả lời**: `select()` kiểm tra độ sẵn sàng ở tầng **kernel file descriptor**, còn `fgets()` sử dụng bộ đệm nội bộ của thư viện `stdio`. Nếu nhiều dòng dữ liệu đến cùng lúc, `fgets()` đọc cả khối vào buffer của `stdio` làm kernel FD rỗng → các dòng sau không kích hoạt `select()` nữa. Dùng `read()` trực tiếp trên `STDIN_FILENO` kết hợp buffer tách dòng giải quyết triệt để vấn đề này.

4. **Hỏi: Nếu một client rút dây mạng / `Ctrl+C` đột ngột lúc Server đang gửi dữ liệu thì sao?** *(TV2)*
   - **Trả lời**: Server bỏ qua tín hiệu `SIGPIPE` (`signal(SIGPIPE, SIG_IGN)`) và dùng cờ `MSG_NOSIGNAL` trong `send()` nên không bị crash tiến trình; đồng thời bật `SO_KEEPALIVE` và xử lý dọn dẹp phiên trong `cleanup_client_disconnect()` để xử thua người thoát (`-3`), cộng điểm đối thủ (`+3`) và gửi file log.

5. **Hỏi: Server lấy địa chỉ IP của 2 đối thủ ghi vào file log bằng cách nào?** *(TV1)*
   - **Trả lời**: Ngay sau `accept()`, gọi `getpeername()` kết hợp `inet_ntop(AF_INET, ...)` (trong `common/net_utils.c:get_peer_ip()`) để lấy địa chỉ IPv4 của mỗi socket, lưu vào phiên `client_session_t` và chép vào `match_t` khi tạo trận.

6. **Hỏi: Khi nhiều người bằng điểm nhau thì tính bậc xếp hạng (rank) và điều kiện ±10 bậc như thế nào?** *(TV2)*
   - **Trả lời**: Sắp xếp giảm dần theo `score` (rồi `wins`, `username`) và đánh hạng theo **Standard Competition Ranking** (cùng điểm thì cùng bậc, ví dụ `1, 1, 3`). Điều này đảm bảo người chơi mới cùng `0` điểm có cùng bậc và luôn thách đấu được nhau. Khi `CHALLENGE`, server kiểm tra `abs(rank_a - rank_b) <= 10`.
