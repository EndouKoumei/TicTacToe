# Tài liệu Phần Client (`TCP_Client`)

Tài liệu mô tả kiến trúc mạng, cơ chế xử lý luồng byte, quản lý file log trận đấu và hướng dẫn sử dụng giao diện CLI của `TCP_Client/client.c`.

---

## 1. Mô hình Mạng & Kỹ thuật sử dụng

`TCP_Client` sử dụng kỹ thuật **I/O Multiplexing với `select()`** (*LEC06*) để giám sát đồng thời hai file descriptor trên cùng một luồng duy nhất:
- **`g_sock`**: Socket TCP kết nối tới Server (nhận phản hồi và các sự kiện bất đồng bộ như lời thách đấu `310`, nước đi đối thủ `330`, kết thúc ván `340`, file log `350`).
- **`STDIN_FILENO`**: Đầu vào bàn phím từ người dùng.

### Điểm kỹ thuật đáng chú ý
1. **Dùng `read(STDIN_FILENO, ...)` thay vì `fgets(..., stdin)` kết hợp `select()`**:
   - `fgets()` sử dụng bộ đệm nội bộ của thư viện `stdio`; nếu người dùng nhập/dán nhiều dòng cùng lúc, kernel không còn dữ liệu trên `STDIN_FILENO` dù buffer của `stdio` vẫn còn dòng chưa đọc, khiến `select()` bị treo chờ.
   - Client sử dụng trực tiếp `read(STDIN_FILENO, ...)` kết hợp bộ đệm tách dòng `g_stdin_buf` để loại bỏ hoàn toàn vấn đề này.
2. **Chuẩn hóa địa chỉ & tùy chọn socket**:
   - Dùng `inet_pton(AF_INET, ...)` thay cho `inet_addr()` đã cũ (*LEC03*).
   - Bật `SO_KEEPALIVE` và bỏ qua `SIGPIPE`.
3. **Xử lý Byte Stream Problem 2 chế độ (`drain_rx_buffer`)**:
   - **Chế độ dòng (Delimiter `\r\n`)**: Đọc từng dòng hoàn chỉnh cho lệnh điều khiển và danh sách nhiều dòng (`180 IDLE_LIST <count>`, `181 RANK_LIST <count>`).
   - **Chế độ nhận file (Length-prefixing)**: Khi nhận dòng `350 MATCH_LOG <filename> <filesize>`, Client chuyển sang đọc chính xác `<filesize>` byte tiếp theo từ bộ đệm `g_rx_buf` và ghi trực tiếp ra file trong `TCP_Client/match_logs/<username>_<filename>`. Sau khi đủ byte, Client tự động quay lại chế độ đọc dòng mà không làm thất lạc bản tin kế tiếp.

---

## 2. Máy Trạng thái Giao diện (UI FSM)

Client duy trì hai biến trạng thái:
- `g_state` (`STATE_UNAUTH`, `STATE_IDLE`, `STATE_PENDING_OUT`, `STATE_PENDING_IN`, `STATE_IN_GAME`) đồng bộ với trạng thái phiên trên Server.
- `g_prompt` (`PROMPT_MAIN`, `PROMPT_REG_USER`, `PROMPT_REG_PASS`, `PROMPT_LOGIN_USER`, `PROMPT_LOGIN_PASS`, `PROMPT_CHALLENGE_TARGET`) cho phép nhập liệu nhiều bước (ví dụ nhập Username rồi nhập Password) **mà không block vòng lặp `select()`**.

Nếu một sự kiện bất đồng bộ từ Server làm thay đổi `g_state` (ví dụ đang ở menu chọn đối thủ mà nhận được lời thách đấu `310 CHALLENGE_FROM`), `g_prompt` tự động đặt lại và hiển thị ngay thông báo tương ứng.

---

## 3. Hướng dẫn Sử dụng

### 3.1. Khởi chạy
```bash
# Biên dịch & chạy từ thư mục gốc (mặc định 127.0.0.1:8080)
make run_client

# Hoặc chỉ định địa chỉ IP và cổng server
./TCP_Client/client <server_ip> <port>
```

### 3.2. Các thao tác theo từng màn hình

1. **Màn hình Chưa đăng nhập (`STATE_UNAUTH`)**:
   - Ngay khi kết nối thành công, Client tự động hiển thị danh sách người chơi đang online & rỗi do Server gửi về.
   - `1`: Đăng ký tài khoản mới (`REGISTER`).
   - `2`: Đăng nhập (`LOGIN`).
   - `3`: Làm mới danh sách người chơi online & rỗi (`LIST`).
   - `4`: Thoát.

2. **Menu Chính (`STATE_IDLE`)**:
   - Hiển thị thông tin cá nhân: `[username | Diem: ... | Hang: #...]`.
   - `1` (hoặc `list`): Xem danh sách người chơi khác đang online & rỗi, kèm ghi chú khả năng thách đấu (`Co the thach dau` / `Chenh >10 bac`).
   - `2` (hoặc `rank`): Xem bảng xếp hạng toàn hệ thống (Hạng, Username, Điểm, Thắng, Hòa, Thua).
   - `3` (hoặc gõ nhanh `challenge <username>`): Gửi lời thách đấu.
   - `4` (hoặc `log`): Xem lại nội dung file log của trận đấu gần nhất đã lưu trên đĩa.
   - `5` (hoặc `logout`): Đăng xuất.
   - `6` (hoặc `quit`): Thoát chương trình.

3. **Khi đang Thách đấu (`STATE_PENDING_OUT` / `STATE_PENDING_IN`)**:
   - Người gửi lời mời: Chờ tối đa 30 giây hoặc gõ `C` (`cancel`) để hủy.
   - Người nhận lời mời: Gõ `Y` (`accept`) để vào trận hoặc `N` (`decline`) để từ chối.

4. **Khi đang Trong trận (`STATE_IN_GAME`)**:
   - Bàn cờ 3×3 được vẽ lại sau mỗi nước đi với tọa độ hàng `0..2`, cột `0..2`.
   - Đến lượt mình: nhập `<hàng> <cột>` (ví dụ `0 2`).
   - Bất kỳ lúc nào trong trận: gõ `S` (hoặc `resign` / `stop`) để xin ngừng ván (chịu xử thua `-3` điểm, nhận file log trận đấu và quay lại Menu Chính để chuyển sang ván mới với đối thủ khác).

---

## 4. Lưu trữ File Log Trận đấu

Khi ván đấu kết thúc (Thắng, Thua, Hòa, Xin ngừng hoặc Đối thủ mất kết nối), Client tự động nhận và lưu file log tại:
- `TCP_Client/match_logs/<username>_match_<id>_<timestamp>.log` (khi chạy từ thư mục gốc)
- `match_logs/<username>_match_<id>_<timestamp>.log` (khi chạy bên trong `TCP_Client/`)

Tên file được lọc basename trước khi ghi để tránh lỗi *path traversal*.
