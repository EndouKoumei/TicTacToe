# Tài liệu Phần Server (`TCP_Server`)

Tài liệu mô tả kiến trúc, mô hình đồng thời, cấu trúc dữ liệu và các luồng xử lý chính của `TCP_Server/server.c`.

---

## 1. Mô hình Mạng & Kỹ thuật sử dụng

`TCP_Server` kế thừa và nâng cấp theo mô hình **Multi-threaded TCP Server (One thread per client)** từ *LEC05*, kết hợp các kỹ thuật xử lý kết nối và giao thức của *LEC03, LEC04, LEC07*:

1. **Luồng chính (`main`)**:
   - Khởi tạo socket `AF_INET / SOCK_STREAM`, bật `SO_REUSEADDR`, `bind()`, `listen()`.
   - Bỏ qua `SIGPIPE` (`signal(SIGPIPE, SIG_IGN)`) để không bị sập tiến trình khi ghi vào socket đã đóng.
   - Khởi chạy 1 luồng nền `timeout_monitor_thread` giám sát hết hạn lời thách đấu (30 giây).
   - Vòng lặp `accept()` (có xử lý `errno == EINTR`), bật `SO_KEEPALIVE`, lấy địa chỉ IP client qua `getpeername()` + `inet_ntop()`, cấp phát slot phiên và sinh luồng tách rời (`pthread_create` + `pthread_detach`) chạy `client_thread`.
2. **Luồng phục vụ Client (`client_thread`)**:
   - Ngay khi kết nối được thiết lập, tự động gửi `180 IDLE_LIST` (danh sách người chơi đang online & rỗi).
   - Đọc dữ liệu TCP bằng `recv()`, gom từng byte vào `linebuf` và tách dòng theo ký tự `\n` / `\r\n` (xử lý **Byte Stream Problem**).
   - Khi `recv() <= 0` (client đóng kết nối hoặc lỗi mạng), gọi `cleanup_client_disconnect()` để dọn dẹp an toàn.
3. **Luồng giám sát Timeout (`timeout_monitor_thread`)**:
   - Quét định kỳ mỗi 1 giây các phiên đang ở `STATE_PENDING_OUT` đã vượt quá `CHALLENGE_TIMEOUT_SEC` (30 giây), đưa cả 2 bên về `STATE_IDLE` và gửi `313 CHALLENGE_TIMEOUT`.

---

## 2. Cấu trúc Dữ liệu & Chiến lược Đồng bộ (Thread-Safety)

### 2.1. Cấu trúc dữ liệu chính
- **`account_t g_accounts[MAX_ACCOUNTS]`**: Lưu danh sách tài khoản trong bộ nhớ (đồng bộ với `users.txt`), gồm `username`, `password`, `score`, `wins`, `draws`, `losses`, `rank`.
- **`client_session_t g_sessions[MAX_ONLINE_USERS]`**: Mảng slot cố định quản lý tối đa 100 kết nối đồng thời, lưu `in_use`, `sockfd`, `username`, `ip`, `state` (FSM), `challenge_peer`, `challenge_peer_slot`, `challenge_time`, `match_id`. Dùng mảng slot giúp tránh hoàn toàn lỗi *use-after-free* khi nhiều thread tương tác đồng thời.
- **`match_t *g_matches`**: Danh sách liên kết các trận đấu đang diễn ra, lưu `id`, `slots[2]`, `socks[2]`, `usernames[2]`, `ips[2]`, bàn cờ `board[3][3]`, mảng `moves[9]` (kèm timestamp từng nước đi), `move_count`, `turn`, `start_time`, `end_time`.

### 2.2. Hệ thống Mutex & Quy tắc tránh Deadlock
Server sử dụng 4 nhóm khóa độc lập:
1. `g_state_mutex`: Bảo vệ `g_sessions[]` và `g_matches`.
2. `users_mutex`: Bảo vệ `g_accounts[]` và thao tác đọc/ghi atomic lên `users.txt` (ghi ra `users.txt.tmp` rồi `rename()`).
3. `g_send_mutex[slot]`: Khóa gửi riêng cho từng slot socket, đảm bảo các gói tin gửi từ nhiều thread tới cùng một client (đặc biệt cặp `340 MATCH_END` + `350 MATCH_LOG` + `<file bytes>`) không bao giờ bị trộn byte.
4. `log_mutex`: Bảo vệ việc ghi nhật ký hệ thống vào `server.log`.

> **Quy tắc thứ tự khóa (Lock Ordering)**: Không bao giờ giữ `g_state_mutex` trong lúc gọi `send()` / khóa `g_send_mutex[slot]`. Mọi thao tác cập nhật trạng thái trong `g_state_mutex` đều trích xuất dữ liệu cần thiết rồi mở khóa trước khi gửi dữ liệu qua mạng hoặc ghi file log trận đấu.

---

## 3. Luồng Xử lý Các Chức năng Chính

1. **Đăng ký & Đăng nhập (`handle_register`, `handle_login`, `handle_logout`)**:
   - Kiểm tra định dạng token (không rỗng, không khoảng trắng).
   - Chặn đăng nhập trùng nếu tài khoản đang online ở slot khác (`210 AUTH_FAIL already_online`).
   - Khi `LOGIN` thành công, gửi gộp `110 LOGIN_OK <user> <score> <rank>` và `180 IDLE_LIST` (loại trừ chính người đăng nhập).
2. **Xếp hạng & Điểm số (`recompute_ranks_locked`, `update_match_scores`)**:
   - Sắp xếp theo `score` giảm dần → `wins` giảm dần → `username` tăng dần.
   - Gán thứ hạng theo **Standard Competition Ranking** (cùng điểm thì cùng bậc, ví dụ `1, 1, 3`).
   - Thắng `+3`, Hòa `0`, Thua `-3`.
3. **Thách đấu ±10 bậc (`handle_challenge`, `handle_accept`, `handle_decline`, `handle_cancel`)**:
   - Kiểm tra người gửi và đích đều ở trạng thái `STATE_IDLE`, khác nhau, và thỏa mãn `abs(self_rank - target_rank) <= 10`.
   - Khi `ACCEPT`, tạo `match_t` (người thách đấu cầm `X` đi trước, người được thách đấu cầm `O`), chuyển cả 2 sang `STATE_IN_GAME` và gửi `320 MATCH_START`.
4. **Đánh cờ & Kết thúc ván (`handle_move`, `check_win`, `handle_resign`, `finalize_match`)**:
   - `handle_move`: Kiểm tra đúng lượt, tọa độ `0..2`, ô trống → cập nhật bàn cờ & `moves[]` → gửi `150 MOVE_OK` và `330 OPPONENT_MOVE`.
   - Kiểm tra thắng (`check_win`) và hòa (`move_count == 9`).
   - `handle_resign` (lệnh `RESIGN` / `STOP`): Xử người xin ngừng thua (`-3`), đối thủ thắng (`+3`).
   - `cleanup_client_disconnect`: Nếu đang trong trận, xử người mất kết nối thua (`-3`), đối thủ thắng (`+3`); nếu đang chờ thách đấu, tự hủy và giải phóng đối phương về `STATE_IDLE`.
   - `finalize_match`: Cập nhật điểm/hạng, ghi file log vào `TCP_Server/match_logs/match_<id>_<timestamp>.log`, gửi `340 MATCH_END` và `350 MATCH_LOG <filename> <filesize>\r\n` + nội dung file cho các người chơi còn kết nối.

---

## 4. Đường dẫn Dữ liệu & Chạy Server

Server tự động nhận diện thư mục làm việc (`init_data_paths()`):
- Khi chạy từ thư mục gốc (`make run_server` hoặc `./TCP_Server/server 8080`): sử dụng `TCP_Server/users.txt`, `TCP_Server/server.log`, `TCP_Server/match_logs/`.
- Khi chạy bên trong thư mục `TCP_Server/` (`./server 8080`): sử dụng `users.txt`, `server.log`, `match_logs/`.

```bash
# Biên dịch & chạy từ thư mục gốc
make server
./TCP_Server/server 8080
```
