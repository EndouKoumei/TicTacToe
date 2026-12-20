# Tic-Tac-Toe Trực tuyến (Đề tài 1 — Lập trình Mạng)

Ứng dụng chơi cờ **Tic-Tac-Toe (3×3)** trực tuyến theo mô hình **TCP Client–Server** viết bằng ngôn ngữ C trên Linux, đáp ứng đầy đủ các yêu cầu của **Đề tài số 1** môn **Lập trình Mạng (SoICT, HUST)**.

---

## 1. Đối chiếu Yêu cầu Đề tài số 1

| # | Yêu cầu đề bài | Trạng thái | Cài đặt trong dự án |
|---|---|---|---|
| 1 | Đăng ký tài khoản mới | Hoàn thành | Lệnh `REGISTER <user> <pass>`, kiểm tra trùng, khởi tạo `0` điểm và lưu vào `TCP_Server/users.txt` |
| 2 | Đăng nhập vào tài khoản để chơi | Hoàn thành | Lệnh `LOGIN <user> <pass>`, xác thực tài khoản và chặn đăng nhập trùng đồng thời (`already_online`) |
| 3 | Tích lũy điểm số & phân hạng (Thắng `+3`, Hòa `0`, Thua `-3`) | Hoàn thành | Tự động cộng/trừ điểm, cập nhật thống kê Thắng/Hòa/Thua, tính thứ hạng (Standard Competition Ranking) và xem BXH (`RANK`) |
| 4 | Khi kết nối/đăng nhập, server gửi danh sách người chơi khác đang online & trạng thái `"rỗi"` | Hoàn thành | Server tự động gửi `180 IDLE_LIST` ngay khi kết nối và ngay khi đăng nhập thành công (chỉ gồm người chơi khác ở trạng thái `STATE_IDLE`), kèm lệnh `LIST` để làm mới |
| 5 | Tiếp nhận & chuyển lời thách đấu (chênh lệch ≤ 10 bậc BXH) | Hoàn thành | `CHALLENGE <user>` kiểm tra online, trạng thái rỗi và `|rank(A) - rank(B)| <= 10`; đối thủ trả lời `ACCEPT`/`DECLINE`, hỗ trợ `CANCEL` và tự hủy sau 30 giây timeout |
| 6 | Chuyển nước cờ qua lại giữa 2 user | Hoàn thành | `MOVE <row> <col>` kiểm tra lượt đi, tọa độ `0..2`, ô trống; gửi `150 MOVE_OK` và chuyển tiếp `330 OPPONENT_MOVE`; client vẽ lại bàn cờ 3×3 trực quan |
| 7 | Quyết định kết quả mỗi ván cờ | Hoàn thành | Server kiểm tra đầy đủ **Thắng** (3 ô thẳng hàng ngang/dọc/chéo), **Hòa** (đủ 9 ô không ai thắng) và **Thua** |
| 8 | Kết thúc ván, chuyển file log trận đấu cho 2 user (bắt đầu, kết thúc, IP 2 đối thủ, danh sách nước đi) | Hoàn thành | Server sinh file `.log` đầy đủ thời gian bắt đầu/kết thúc, IP 2 bên (lấy qua `getpeername()` + `inet_ntop()`), danh sách nước đi + bàn cờ cuối, truyền qua TCP bằng kỹ thuật **Length-prefixing** (`350 MATCH_LOG <name> <size>`) để cả 2 client tự lưu xuống `TCP_Client/match_logs/` |
| 9 | Cho phép xin ngừng ván hiện tại và chuyển sang ván mới; người xin ngừng bị xử thua | Hoàn thành | Lệnh `RESIGN` (hoặc `S` trong trận) xử thua `-3` cho người ngừng, xử thắng `+3` cho đối thủ, gửi file log và đưa cả 2 về `IDLE` để thách đấu ván mới (tương tự khi 1 bên ngắt kết nối đột ngột) |

---

## 2. Kỹ thuật Lập trình Mạng áp dụng (Theo bài giảng môn học)

- **TCP Stream Socket & Network APIs (*LEC03–LEC04*)**: `socket()`, `bind()`, `listen()`, `accept()`, `connect()`, `send()`, `recv()`, `inet_pton()`, `inet_ntop()`, `getpeername()`.
- **Concurrent Multi-threaded TCP Server (*LEC05*)**: Server sử dụng mô hình **One thread per client (`pthread_create` + `pthread_detach`)**, đồng bộ hóa tài nguyên dùng chung bằng **Mutex (`pthread_mutex_t`)** (tài khoản, trạng thái phiên/trận đấu, khóa gửi riêng theo slot socket, khóa log) và xử lý `EINTR` trên `accept()`.
- **I/O Multiplexing (*LEC06*)**: Client sử dụng **`select()`** giám sát đồng thời `STDIN_FILENO` và `sockfd`, kết hợp `read(STDIN_FILENO, ...)` (tránh xung đột stdio buffering của `fgets()` với `select()`) để nhận thông báo bất đồng bộ (lời thách đấu, nước cờ đối thủ, file log) tức thì.
- **Byte Stream Problem & Application Protocol Design (*LEC04*)**:
  - **Control Messages**: Phân tách dòng bằng **Delimiter `\r\n`** trên bộ đệm đọc riêng cho từng kết nối (cả Server lẫn Client).
  - **File Transfer (Match Log)**: Dùng **Length-prefixing** (`350 MATCH_LOG <filename> <filesize>\r\n` + đúng `<filesize>` bytes) kết hợp vòng lặp `send_all()` chống partial send.
- **Socket Options & Signal Handling (*LEC04, LEC07*)**: `SO_REUSEADDR`, `SO_KEEPALIVE`, `MSG_NOSIGNAL` + `signal(SIGPIPE, SIG_IGN)`, cùng thread giám sát **timeout 30s** cho lời thách đấu.

---

## 3. Cấu trúc Thư mục

Dự án kế thừa cấu trúc gốc (`TCP_Server/`, `TCP_Client/`, `Makefile`) và bổ sung module dùng chung (`common/`) cùng hệ thống tài liệu (`docs/`, `README.md`):

```text
TicTacToe/
├── Makefile                    # Biên dịch và chạy nhanh server / client
├── README.md                   # Tài liệu tổng quan toàn dự án (file này)
├── docs/
│   └── PROTOCOL.md             # Đặc tả giao thức ứng dụng, FSM & Sequence Diagrams
├── common/
│   ├── protocol.h              # Hằng số giao thức, mã trạng thái, enum FSM
│   ├── net_utils.h             # Khai báo các hàm tiện ích mạng dùng chung
│   └── net_utils.c             # send_all, get_peer_ip, socket options, trim_crlf, ensure_dir
├── TCP_Server/
│   ├── README.md               # Tài liệu thiết kế & vận hành phần Server
│   ├── server.c                # Mã nguồn Multi-thread TCP Server
│   ├── users.txt               # Lưu tài khoản & điểm số: user pass score wins draws losses
│   ├── server.log              # Nhật ký hoạt động server
│   └── match_logs/             # Bản sao file log từng trận đấu lưu phía server
└── TCP_Client/
    ├── README.md               # Tài liệu thiết kế & hướng dẫn sử dụng phần Client
    ├── client.c                # Mã nguồn TCP Client (I/O Multiplexing select())
    └── match_logs/             # File log trận đấu client nhận từ server và lưu về máy
```

### Danh mục tài liệu chi tiết
- [Đặc tả Giao thức, FSM & Sequence Diagrams](docs/PROTOCOL.md)
- [Kịch bản Thuyết trình & Kiểm thử Báo cáo (Nhóm 3 người)](docs/DEMO_SCRIPT.md)
- [Tài liệu chi tiết phần Server](TCP_Server/README.md)
- [Tài liệu chi tiết phần Client](TCP_Client/README.md)

---

## 4. Hướng dẫn Biên dịch & Chạy thử

### 4.1. Biên dịch
Từ thư mục gốc dự án:
```bash
make all
```
Để dọn file thực thi và biên dịch lại từ đầu:
```bash
make clean && make all
```
Để xóa các file log và file tạm sau khi demo (vẫn giữ nguyên `TCP_Server/users.txt`):
```bash
make clean-logs      # Chỉ xóa server.log, match_logs/*.log và file tạm (*.tmp, *.bak)
make clean-all       # Xóa cả file thực thi lẫn file log và file tạm
```

### 4.2. Khởi chạy Server
```bash
make run_server
# Hoặc chỉ định cổng tùy chọn:
./TCP_Server/server 8080
```

### 4.3. Khởi chạy Client (mở 2–3 terminal khác nhau để demo)
```bash
make run_client
# Hoặc chỉ định IP và cổng server:
./TCP_Client/client 127.0.0.1 8080
```

---

## 5. Kịch bản Demo nhanh

1. **Terminal 1 (Server)**: Chạy `make run_server`.
2. **Terminal 2 (Client A)**: Chạy `make run_client` → chọn `2` đăng nhập (ví dụ `khanh` / `5865`) hoặc chọn `1` đăng ký tài khoản mới.
3. **Terminal 3 (Client B)**: Chạy `make run_client` → ngay khi kết nối sẽ thấy danh sách người chơi online & rỗi; đăng nhập `hoang` / `5845` → thấy `khanh` đang rỗi cùng điểm và hạng.
4. **Thách đấu**: Trên Client A chọn `3` (hoặc gõ `challenge hoang`). Client B lập tức nhận thông báo lời thách đấu → gõ `Y` để chấp nhận (hoặc `N` để từ chối).
5. **Đánh cờ**: Lần lượt nhập tọa độ `<hàng> <cột>` (ví dụ `0 0`, `1 1`, `0 1`, `1 2`, `0 2`) và quan sát bàn cờ 3×3 cập nhật thời gian thực.
6. **Kết thúc & File log**: Khi có kết quả (Thắng/Thua/Hòa hoặc gõ `S` để xin ngừng), server tự động cập nhật điểm (`+3 / 0 / -3`), xếp hạng mới và gửi file log trận đấu về `TCP_Client/match_logs/`. Chọn mục `4` ở menu chính để xem trực tiếp nội dung file log vừa lưu.
