#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <ctype.h>

#define BUF_SIZE 4096

ssize_t send_all(int sock, const char *buf, size_t len) {
    size_t total = 0;
    while (total < len) {
        ssize_t s = send(sock, buf + total, len - total, 0);
        if (s <= 0) return s;
        total += s;
    }
    return total;
}

void trim_newline(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n-1]=='\n' || s[n-1]=='\r')) {
        s[n-1]='\0'; n--;
    }
}

void read_line(char *buf, size_t size) {
    if (fgets(buf, size, stdin)) trim_newline(buf);
    else buf[0] = '\0';
}

/* ===== Global states ===== */
volatile int logged_in = 0;
volatile int current_match_id = -1;
volatile int in_game = 0;
volatile int game_over = 0;

struct move { int row, col, player; };
struct move game_log[9];
int move_count = 0;

/* ===== Receiver thread ===== */
void *recv_thread(void *arg) {
    int sock = *(int*)arg;
    free(arg);

    char buf[BUF_SIZE];
    while (1) {
        ssize_t n = recv(sock, buf, sizeof(buf)-1, 0);
        if (n <= 0) {
            printf("\n[CLIENT] Disconnected\n");
            exit(0);
        }
        buf[n] = '\0';

        if (strstr(buf, "LOGIN_OK")) logged_in = 1;
        if (strstr(buf, "LOGOUT_OK")) {
            logged_in = 0;
            current_match_id = -1;
            move_count = 0;
            in_game = 0;
            game_over = 0;
        }
        if (strstr(buf, "MATCH_RESULT")) {
            game_over = 1;
            in_game = 0;
        }
        if (strstr(buf, "MATCH_STOPPED")) {
            current_match_id = -1;
            move_count = 0;
            in_game = 0;
            game_over = 0;
        }
        if (strstr(buf, "OPPONENT_MOVE")) {
            int r,c;
            if (sscanf(buf,"OPPONENT_MOVE row %d col %d",&r,&c)==2) {
                if (move_count<9) game_log[move_count++] = (struct move){r,c,1};
            }
        }

        printf("\n[SERVER] %s", buf);
        fflush(stdout);
    }
}

/* ===== Main ===== */
int main(int argc, char *argv[]) {
    if (argc<3) {
        printf("Usage: %s <ip> <port>\n", argv[0]);
        return 1;
    }

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(atoi(argv[2]));
    addr.sin_addr.s_addr = inet_addr(argv[1]);

    connect(sock, (struct sockaddr*)&addr, sizeof(addr));

    int *ps = malloc(sizeof(int));
    *ps = sock;
    pthread_t tid;
    pthread_create(&tid, NULL, recv_thread, ps);
    pthread_detach(tid);

    char input[128];

    while (1) {
        printf("\n=== MENU ===\n");

        if (!logged_in) {
            printf("1. REGISTER\n2. LOGIN\n3. QUIT\nChoice: ");
            read_line(input,sizeof(input));
            if (!strcmp(input,"3")) break;

            char u[64],p[64];
            printf("Username: "); read_line(u,sizeof(u));
            printf("Password: "); read_line(p,sizeof(p));

            char line[BUF_SIZE];
            snprintf(line,sizeof(line),"%s %s %s\r\n",
                !strcmp(input,"1")?"REGISTER":"LOGIN",u,p);
            send_all(sock,line,strlen(line));
        }
        else if (!in_game && !game_over) {
            printf("1. LOGOUT\n2. MAKE MOVE\n3. STOP\n4. LIST_PLAYERS\n5. QUIT\nChoice: ");
            read_line(input,sizeof(input));

            if (!strcmp(input,"1")) send_all(sock,"LOGOUT\r\n",8);
            else if (!strcmp(input,"2")) {
                printf("Match id: "); read_line(input,sizeof(input));
                current_match_id = atoi(input);
                in_game = 1;
            }
            else if (!strcmp(input,"3")) {
                printf("Match id: "); read_line(input,sizeof(input));
                char line[64];
                snprintf(line,sizeof(line),"STOP match %d\r\n",atoi(input));
                send_all(sock,line,strlen(line));
            }
            else if (!strcmp(input,"4")) {
                send_all(sock,"LIST_PLAYERS\r\n",14);
            }
            else if (!strcmp(input,"5")) break;
        }
        else if (in_game) {
            printf("Make move (col row), S to stop: ");
            read_line(input,sizeof(input));
            if (!strcasecmp(input,"S")) {
                char line[64];
                snprintf(line,sizeof(line),"STOP match %d\r\n",current_match_id);
                send_all(sock,line,strlen(line));
                in_game=0;
            } else {
                int c,r;
                if (sscanf(input,"%d %d",&c,&r)==2) {
                    char line[128];
                    snprintf(line,sizeof(line),
                        "MOVE match %d row %d col %d\r\n",
                        current_match_id,r,c);
                    send_all(sock,line,strlen(line));
                    if (move_count<9) game_log[move_count++] = (struct move){r,c,0};
                }
            }
        }
        else if (game_over) {
            printf("Game over! Q to menu: ");
            read_line(input,sizeof(input));
            if (!strcasecmp(input,"Q")) {
                game_over=0; move_count=0;
            }
        }
    }

    close(sock);
    return 0;
}
