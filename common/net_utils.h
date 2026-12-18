#ifndef NET_UTILS_H
#define NET_UTILS_H

#include <stddef.h>
#include <sys/types.h>

/* Cắt ký tự \r và \n ở cuối chuỗi */
void trim_crlf(char *s);

/* Kiểm tra chuỗi có hợp lệ cho username/password (không rỗng, không chứa khoảng trắng) */
int is_valid_token(const char *s, size_t max_len);

/* Gửi toàn bộ len bytes trên TCP stream socket (xử lý partial send & tránh SIGPIPE) */
ssize_t send_all(int sock, const void *buf, size_t len);

/* Gửi chuỗi văn bản kết thúc bằng null */
ssize_t send_str(int sock, const char *s);

/* Lấy địa chỉ IPv4 của đầu xa qua getpeername() + inet_ntop() */
int get_peer_ip(int sock, char *ip_buf, size_t ip_len);

/* Cấu hình các tùy chọn socket (SO_KEEPALIVE, SO_RCVTIMEO) */
int set_socket_keepalive(int sock);
int set_socket_recv_timeout(int sock, int timeout_sec);

/* Đảm bảo thư mục tồn tại (tạo mới nếu chưa có) */
int ensure_dir(const char *path);

#endif /* NET_UTILS_H */
