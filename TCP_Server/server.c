// server.c
// Compile: gcc server.c -o server -lpthread
// Usage: ./server <port>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <time.h>
#include <stdarg.h>

#define BACKLOG 10
#define BUF_SIZE 4096
#define USERS_FILE "users.txt"
#define BOARD_N 3
#define MAX_ONLINE 100

/* ================= LOG ================= */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *log_file = NULL;

static void log_message(const char *format, ...) {
    pthread_mutex_lock(&log_mutex);
    if (log_file) {
        time_t now = time(NULL);
        struct tm *ti = localtime(&now);
        char ts[32];
        strftime(ts,sizeof(ts),"%Y-%m-%d %H:%M:%S",ti);
        fprintf(log_file,"[%s] ",ts);
        va_list ap;
        va_start(ap,format);
        vfprintf(log_file,format,ap);
        va_end(ap);
        fprintf(log_file,"\n");
        fflush(log_file);
    }
    pthread_mutex_unlock(&log_mutex);
}

/* ================= USER ONLINE ================= */
typedef struct {
    char username[128];
    int sock;
    int logged_in;
} online_user_t;

static online_user_t online_users[MAX_ONLINE];
static int online_count = 0;
static pthread_mutex_t users_mutex = PTHREAD_MUTEX_INITIALIZER;

static online_user_t* find_online_by_sock(int sock) {
    for (int i=0;i<online_count;i++)
        if (online_users[i].sock==sock && online_users[i].logged_in)
            return &online_users[i];
    return NULL;
}

static online_user_t* find_online_by_name(const char *u) {
    for (int i=0;i<online_count;i++)
        if (!strcmp(online_users[i].username,u) && online_users[i].logged_in)
            return &online_users[i];
    return NULL;
}

/* ================= MATCH ================= */
typedef struct match_t {
    int id;
    int players[2];
    int board[BOARD_N][BOARD_N];
    int turn;
    int is_finished;
    int winner;
    struct match_t *next;
} match_t;

static match_t *matches = NULL;
static pthread_mutex_t matches_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ================= PROTOCOL ================= */
#define STR_LOGIN_OK "110 LOGIN_OK\r\n"
#define STR_REGISTER_OK "120 REGISTER_OK\r\n"
#define STR_LOGIN_FAIL_USERNAME "220 LOGIN_FAIL wrong_username\r\n"
#define STR_LOGIN_FAIL_PASSWORD "220 LOGIN_FAIL wrong_password\r\n"
#define STR_REGISTER_FAIL_EXISTS "221 REGISTER_FAIL user_exists\r\n"
#define STR_REGISTER_FAIL_EMPTY "222 REGISTER_FAIL empty_field\r\n"
#define STR_LOGOUT_OK "230 LOGOUT_OK\r\n"
#define STR_SERVER_ERROR "500 SERVER_ERROR\r\n"

/* ================= UTIL ================= */
static void trim_crlf(char *s){
    size_t n=strlen(s);
    while(n>0 && (s[n-1]=='\n'||s[n-1]=='\r')){s[n-1]='\0';n--;}
}

ssize_t send_all(int sock,const char *buf,size_t len){
    size_t t=0;
    while(t<len){
        ssize_t s=send(sock,buf+t,len-t,0);
        if(s<=0) return s;
        t+=s;
    }
    return t;
}

void send_status(int sock,const char *msg){
    send_all(sock,msg,strlen(msg));
}

/* ================= USER FILE ================= */
int user_exists(const char *u){
    FILE *f=fopen(USERS_FILE,"r");
    if(!f) return 0;
    char fu[128],fp[128];
    while(fscanf(f,"%s %s",fu,fp)!=EOF){
        if(!strcmp(fu,u)){fclose(f);return 1;}
    }
    fclose(f);
    return 0;
}

int check_user_pass(const char *u,const char *p){
    FILE *f=fopen(USERS_FILE,"r");
    if(!f) return 0;
    char fu[128],fp[128];
    while(fscanf(f,"%s %s",fu,fp)!=EOF){
        if(!strcmp(fu,u)){
            fclose(f);
            return strcmp(fp,p)==0 ? 1 : -1;
        }
    }
    fclose(f);
    return 0;
}

int register_user(const char *u,const char *p){
    if(strlen(u)==0||strlen(p)==0) return -2;
    pthread_mutex_lock(&users_mutex);
    if(user_exists(u)){pthread_mutex_unlock(&users_mutex);return 0;}
    FILE *f=fopen(USERS_FILE,"a");
    if(!f){pthread_mutex_unlock(&users_mutex);return -1;}
    fprintf(f,"%s %s\n",u,p);
    fclose(f);
    pthread_mutex_unlock(&users_mutex);
    log_message("REGISTER OK: %s",u);
    return 1;
}

/* ================= MATCH LOGIC ================= */
static match_t* find_match_locked(int id){
    for(match_t *m=matches;m;m=m->next)
        if(m->id==id) return m;
    return NULL;
}

static match_t* create_match_locked(int id){
    match_t *m=calloc(1,sizeof(match_t));
    m->id=id;
    m->players[0]=m->players[1]=0;
    m->turn=0;
    m->winner=-1;
    m->next=matches;
    matches=m;
    return m;
}

static int assign_player_to_match(int id,int sock){
    pthread_mutex_lock(&matches_mutex);
    match_t *m=find_match_locked(id);
    if(!m) m=create_match_locked(id);
    if(m->players[0]==sock){pthread_mutex_unlock(&matches_mutex);return 0;}
    if(m->players[1]==sock){pthread_mutex_unlock(&matches_mutex);return 1;}
    if(m->players[0]==0){m->players[0]=sock;pthread_mutex_unlock(&matches_mutex);return 0;}
    if(m->players[1]==0){m->players[1]=sock;pthread_mutex_unlock(&matches_mutex);return 1;}
    pthread_mutex_unlock(&matches_mutex);
    return -1;
}

static int check_win(match_t *m,int idx){
    int mark=idx+1;
    for(int i=0;i<BOARD_N;i++){
        int c=0;
        for(int j=0;j<BOARD_N;j++) if(m->board[i][j]==mark) c++;
        if(c==BOARD_N) return 1;
    }
    for(int j=0;j<BOARD_N;j++){
        int c=0;
        for(int i=0;i<BOARD_N;i++) if(m->board[i][j]==mark) c++;
        if(c==BOARD_N) return 1;
    }
    int c=0;
    for(int i=0;i<BOARD_N;i++) if(m->board[i][i]==mark) c++;
    if(c==BOARD_N) return 1;
    c=0;
    for(int i=0;i<BOARD_N;i++) if(m->board[i][BOARD_N-1-i]==mark) c++;
    return c==BOARD_N;
}

/* ================= COMMAND HANDLER ================= */
static int process_move(int sock,int match_id,int r,int c){
    pthread_mutex_lock(&matches_mutex);
    match_t *m=find_match_locked(match_id);
    if(!m){pthread_mutex_unlock(&matches_mutex);send_status(sock,"240 MOVE_FAIL not_in_match\r\n");return -1;}
    int idx = (m->players[0]==sock)?0:(m->players[1]==sock)?1:-1;
    if(idx==-1){pthread_mutex_unlock(&matches_mutex);send_status(sock,"240 MOVE_FAIL not_in_match\r\n");return -1;}
    if(m->turn!=idx){pthread_mutex_unlock(&matches_mutex);send_status(sock,"241 MOVE_FAIL not_your_turn\r\n");return 0;}
    if(r<0||r>=BOARD_N||c<0||c>=BOARD_N||m->board[r][c]!=0){
        pthread_mutex_unlock(&matches_mutex);
        send_status(sock,"243 MOVE_FAIL invalid\r\n");
        return 0;
    }
    m->board[r][c]=idx+1;
    int opp=m->players[1-idx];
    int win=check_win(m,idx);
    m->turn=1-m->turn;
    pthread_mutex_unlock(&matches_mutex);

    send_status(sock,"150 MOVE_OK\r\n");
    if(opp){
        char b[64];
        snprintf(b,sizeof(b),"OPPONENT_MOVE row %d col %d\r\n",r,c);
        send_status(opp,b);
    }
    if(win){
        char w[128],l[128];
        snprintf(w,sizeof(w),"160 MATCH_RESULT id %d result WIN\r\n",match_id);
        snprintf(l,sizeof(l),"160 MATCH_RESULT id %d result LOSE\r\n",match_id);
        send_status(sock,w);
        if(opp) send_status(opp,l);
    }
    return 1;
}

static int process_stop(int sock,int match_id){
    pthread_mutex_lock(&matches_mutex);
    match_t **pp=&matches;
    while(*pp){
        if((*pp)->id==match_id){
            match_t *m=*pp;
            int opp=(m->players[0]==sock)?m->players[1]:m->players[0];
            *pp=m->next;
            free(m);
            pthread_mutex_unlock(&matches_mutex);
            send_status(sock,"170 STOP_OK\r\n");
            if(opp){
                char b[64];
                snprintf(b,sizeof(b),"171 MATCH_STOPPED match %d\r\n",match_id);
                send_status(opp,b);
            }
            return 1;
        }
        pp=&(*pp)->next;
    }
    pthread_mutex_unlock(&matches_mutex);
    send_status(sock,"360 STOP_FAIL match_not_found\r\n");
    return -1;
}

/* ================= LINE DISPATCH ================= */
void handle_line(int sock,const char *line){
    int mid,r,c;
    if(sscanf(line,"MOVE match %d row %d col %d",&mid,&r,&c)==3){
        assign_player_to_match(mid,sock);
        process_move(sock,mid,r,c);
        return;
    }
    if(sscanf(line,"STOP match %d",&mid)==1){
        process_stop(sock,mid);
        return;
    }

    char cmd[16],u[128],p[128];
    if(sscanf(line,"%15s %127s %127s",cmd,u,p)<1) return;

    if(!strcmp(cmd,"REGISTER")){
        int r=register_user(u,p);
        if(r==1) send_status(sock,STR_REGISTER_OK);
        else if(r==0) send_status(sock,STR_REGISTER_FAIL_EXISTS);
        else send_status(sock,STR_REGISTER_FAIL_EMPTY);
        return;
    }

    if(!strcmp(cmd,"LOGIN")){
        int r=check_user_pass(u,p);
        if(r==1){
            pthread_mutex_lock(&users_mutex);
            if(find_online_by_name(u)){
                pthread_mutex_unlock(&users_mutex);
                send_status(sock,"213 LOGIN_FAIL already_logged_in\r\n");
                return;
            }
            strcpy(online_users[online_count].username,u);
            online_users[online_count].sock=sock;
            online_users[online_count].logged_in=1;
            online_count++;
            pthread_mutex_unlock(&users_mutex);
            send_status(sock,STR_LOGIN_OK);
            return;
        }
        if(r==-1) send_status(sock,STR_LOGIN_FAIL_PASSWORD);
        else send_status(sock,STR_LOGIN_FAIL_USERNAME);
        return;
    }

    if(!strcmp(cmd,"LOGOUT")){
        pthread_mutex_lock(&users_mutex);
        online_user_t *ou=find_online_by_sock(sock);
        if(ou){ou->logged_in=0;ou->sock=-1;}
        pthread_mutex_unlock(&users_mutex);
        send_status(sock,STR_LOGOUT_OK);
        return;
    }

    if(!strcmp(cmd,"LIST_PLAYERS")){
        pthread_mutex_lock(&users_mutex);
        if(!find_online_by_sock(sock)){
            pthread_mutex_unlock(&users_mutex);
            send_status(sock,"221 LIST_FAIL not_logged_in\r\n");
            return;
        }
        char b[BUF_SIZE]="100 PLAYER_LIST [";
        int first=1;
        for(int i=0;i<online_count;i++){
            if(online_users[i].logged_in && online_users[i].sock!=sock){
                if(!first) strcat(b,",");
                strcat(b,online_users[i].username);
                first=0;
            }
        }
        strcat(b,"]\r\n");
        pthread_mutex_unlock(&users_mutex);
        if(first) send_status(sock,"101 PLAYER_LIST []\r\n");
        else send_status(sock,b);
        return;
    }

    send_status(sock,STR_SERVER_ERROR);
}

/* ================= CLIENT THREAD ================= */
void* client_thread(void *arg){
    int sock=*(int*)arg;
    free(arg);

    char buf[BUF_SIZE],line[BUF_SIZE];
    size_t pos=0;
    while(1){
        ssize_t n=recv(sock,buf,sizeof(buf),0);
        if(n<=0) break;
        for(ssize_t i=0;i<n;i++){
            if(pos<BUF_SIZE-1) line[pos++]=buf[i];
            if(pos>=2 && line[pos-2]=='\r' && line[pos-1]=='\n'){
                line[pos]='\0';
                trim_crlf(line);
                if(strlen(line)) handle_line(sock,line);
                pos=0;
            }
        }
    }

    pthread_mutex_lock(&users_mutex);
    online_user_t *ou=find_online_by_sock(sock);
    if(ou){ou->logged_in=0;ou->sock=-1;}
    pthread_mutex_unlock(&users_mutex);

    close(sock);
    return NULL;
}

/* ================= MAIN ================= */
int main(int argc,char *argv[]){
    if(argc<2){printf("Usage: %s <port>\n",argv[0]);return 1;}
    int port=atoi(argv[1]);

    log_file=fopen("server.log","a");
    log_message("SERVER STARTED on port %d",port);

    int s=socket(AF_INET,SOCK_STREAM,0);
    int opt=1;
    setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&opt,sizeof(opt));

    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_addr.s_addr=INADDR_ANY;
    addr.sin_port=htons(port);

    bind(s,(struct sockaddr*)&addr,sizeof(addr));
    listen(s,BACKLOG);

    printf("[SERVER] Listening on %d\n",port);

    while(1){
        int *cs=malloc(sizeof(int));
        *cs=accept(s,NULL,NULL);
        pthread_t th;
        pthread_create(&th,NULL,client_thread,cs);
        pthread_detach(th);
    }
}
