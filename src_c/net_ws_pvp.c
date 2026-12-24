#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET rfx_sock_t;
#define RFX_INVALID_SOCKET INVALID_SOCKET
#define rfx_close_socket closesocket
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#define RFX_SEND_FLAGS 0
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <strings.h>
typedef int rfx_sock_t;
#define RFX_INVALID_SOCKET (-1)
#define rfx_close_socket close
#if defined(__APPLE__)
#define RFX_SEND_FLAGS 0
#else
#define RFX_SEND_FLAGS MSG_NOSIGNAL
#endif
#endif
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "rfx_platform.h"
#include "openreflux_bridge.h"
#if defined(__has_embed)
static const unsigned char rfx_femme_ctrl_html[] = {
#embed "../web_pvp/femme_ctrl.html"
};
#define rfx_femme_ctrl_html_len sizeof(rfx_femme_ctrl_html)
#else
#include "rfx_femme_ctrl_html.h"
#endif

enum { MAX_CLIENTS = 8, RX_SIZE = 2048, TX_SIZE = 4096, CMD_CAP = 256 };
typedef struct {
    rfx_sock_t fd;
    unsigned char rx_buf[RX_SIZE], tx_buf[TX_SIZE];
    size_t rx_len, tx_off, tx_len, http_body_off;
    uint64_t last_hash;
    int64_t connect_ms;
    size_t last_len;
    uint8_t seat_id, pending_seat;
    bool websocket, http_body, closing, authenticated, auth_pending, has_last_hash;
} client_t;
struct rfx_pvp_net_ctx {
    rfx_sock_t listen_fd;
    client_t clients[MAX_CLIENTS];
    rfx_pvp_cmd_t cmd_ring[CMD_CAP];
    size_t cmd_head, cmd_count;
    char json_buf[TX_SIZE - 4];
};
static_assert(sizeof(rfx_pvp_net_ctx_t) <= 192U * 1024U);
static rfx_pvp_net_ctx_t g_pvp_net_ctx;

rfx_pvp_net_ctx_t *rfx_pvp_net_static_ctx(void) { return &g_pvp_net_ctx; }
static bool enqueue(rfx_pvp_net_ctx_t *ctx, rfx_pvp_cmd_t cmd) {
    if (ctx->cmd_count == CMD_CAP) return false;
    ctx->cmd_ring[(ctx->cmd_head + ctx->cmd_count) % CMD_CAP] = cmd;
    ++ctx->cmd_count; return true;
}
static bool seat_owned(const rfx_pvp_net_ctx_t *ctx, size_t except, uint8_t seat) {
    for (size_t i = 0; i < MAX_CLIENTS; ++i)
        if (i != except && ctx->clients[i].fd != RFX_INVALID_SOCKET && ctx->clients[i].authenticated && ctx->clients[i].seat_id == seat) return true;
    return false;
}
static void close_client(rfx_pvp_net_ctx_t *ctx, size_t i) {
    client_t *c = &ctx->clients[i];
    if (c->fd == RFX_INVALID_SOCKET) return;
    bool notify = c->authenticated && !seat_owned(ctx, i, c->seat_id);
    bool notify_pending = c->auth_pending && !seat_owned(ctx, i, c->pending_seat);
    uint8_t seat = c->seat_id;
    uint8_t pending_seat = c->pending_seat;
    (void)rfx_close_socket(c->fd);
    memset(c, 0, sizeof *c); c->fd = RFX_INVALID_SOCKET;
    if (notify) (void)enqueue(ctx, (rfx_pvp_cmd_t){.msg_type = 5, .seat_id = seat});
    if (notify_pending && (!notify || pending_seat != seat))
        (void)enqueue(ctx, (rfx_pvp_cmd_t){.msg_type = 5, .seat_id = pending_seat});
}
static int64_t monotonic_ms(void) {
#if defined(_WIN32)
    LARGE_INTEGER counter, frequency;
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter)) return -1;
    return (counter.QuadPart / frequency.QuadPart) * 1000 +
           (counter.QuadPart % frequency.QuadPart) * 1000 / frequency.QuadPart;
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0) return -1;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}
static void expire_unauthenticated(rfx_pvp_net_ctx_t *ctx) {
    int64_t now = monotonic_ms();
    if (now < 0) return;
    for (size_t i = 0; i < MAX_CLIENTS; ++i) {
        client_t *c = &ctx->clients[i];
        if (c->fd != RFX_INVALID_SOCKET && !c->authenticated && !c->http_body && now - c->connect_ms > 10000)
            close_client(ctx, i);
    }
}
static bool socket_interrupted(void) {
#if defined(_WIN32)
    return WSAGetLastError() == WSAEINTR;
#else
    return errno == EINTR;
#endif
}
static bool socket_would_block(void) {
#if defined(_WIN32)
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
}
static bool prepare_socket(rfx_sock_t fd) {
#if defined(_WIN32)
    u_long mode = 1;
    return ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) return false;
#if defined(__APPLE__)
    int one = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one) < 0) return false;
#endif
    return true;
#endif
}
static bool queue_bytes(client_t *c, const void *buf, size_t len) {
    if (c->tx_off) {
        memmove(c->tx_buf, c->tx_buf + c->tx_off, c->tx_len - c->tx_off);
        c->tx_len -= c->tx_off; c->tx_off = 0;
    }
    if (len > sizeof c->tx_buf - c->tx_len) return false;
    memcpy(c->tx_buf + c->tx_len, buf, len); c->tx_len += len; return true;
}
static bool ws_frame(client_t *c, uint8_t opcode, const void *data, size_t len) {
    unsigned char hdr[4] = {(unsigned char)(0x80U | opcode), 0, 0, 0};
    size_t n = 2;
    if (len > 65535U) return false;
    if (len < 126) hdr[1] = (unsigned char)len;
    else { hdr[1] = 126; hdr[2] = (unsigned char)(len >> 8); hdr[3] = (unsigned char)len; n = 4; }
    if (len + n > sizeof c->tx_buf - (c->tx_len - c->tx_off)) return false;
    return queue_bytes(c, hdr, n) && queue_bytes(c, data, len);
}
static bool flush_client(rfx_pvp_net_ctx_t *ctx, size_t i) {
    client_t *c = &ctx->clients[i];
    for (;;) {
        const void *p; size_t len;
        if (c->tx_off < c->tx_len) { p = c->tx_buf + c->tx_off; len = c->tx_len - c->tx_off; }
        else if (c->http_body && c->http_body_off < rfx_femme_ctrl_html_len) {
            p = rfx_femme_ctrl_html + c->http_body_off; len = rfx_femme_ctrl_html_len - c->http_body_off;
        } else {
            c->tx_off = c->tx_len = 0; c->http_body = false;
            if (c->closing) { close_client(ctx, i); return false; }
            return true;
        }
        int n = send(c->fd, (const char *)p, (int)len, RFX_SEND_FLAGS);
        if (n > 0) { if (c->tx_off < c->tx_len) c->tx_off += (size_t)n; else c->http_body_off += (size_t)n; continue; }
        if (n < 0 && socket_interrupted()) continue;
        if (n < 0 && (socket_would_block())) {
            return true;
        }
        close_client(ctx, i); return false;
    }
}
/* SHA-1 for the fixed, short WebSocket handshake input. */
static uint32_t rol(uint32_t x, unsigned n) { return (x << n) | (x >> (32U - n)); }
static void sha1(const unsigned char *data, size_t len, unsigned char out[20]) {
    unsigned char block[128] = {0}; uint32_t h[5] = {0x67452301U,0xefcdab89U,0x98badcfeU,0x10325476U,0xc3d2e1f0U};
    memcpy(block, data, len); block[len] = 0x80; size_t total = len < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)len * 8U;
    for (unsigned i = 0; i < 8; ++i) block[total - 1U - i] = (unsigned char)(bits >> (i * 8U));
    for (size_t off = 0; off < total; off += 64) {
        uint32_t w[80];
        for (unsigned i = 0; i < 16; ++i) { const unsigned char *p = block + off + i * 4U; w[i] = (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
        for (unsigned i = 16; i < 80; ++i) w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
        uint32_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4];
        for (unsigned i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f=(b&c)|(~b&d); k=0x5a827999U; }
            else if (i < 40) { f=b^c^d; k=0x6ed9eba1U; }
            else if (i < 60) { f=(b&c)|(b&d)|(c&d); k=0x8f1bbcdcU; }
            else { f=b^c^d; k=0xca62c1d6U; }
            uint32_t t=rol(a,5)+f+e+k+w[i]; e=d; d=c; c=rol(b,30); b=a; a=t;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e;
    }
    for (unsigned i=0;i<20;++i) out[i]=(unsigned char)(h[i/4] >> (24U-8U*(i%4)));
}
static void accept_key(const char *key, size_t len, char out[29]) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned char input[100], digest[20];
    static const char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    memcpy(input,key,len); memcpy(input+len,guid,sizeof guid-1); sha1(input,len+sizeof guid-1,digest);
    for (size_t i=0,j=0;i<20;i+=3) {
        uint32_t v=(uint32_t)digest[i]<<16; if (i+1<20) v|=(uint32_t)digest[i+1]<<8; if (i+2<20) v|=digest[i+2];
        out[j++]=b64[(v>>18)&63]; out[j++]=b64[(v>>12)&63]; out[j++]=i+1<20?b64[(v>>6)&63]:'='; out[j++]=i+2<20?b64[v&63]:'=';
    }
    out[28]='\0';
}
static bool http_request(client_t *c, size_t end) {
    c->rx_buf[end] = 0; char *request=(char *)c->rx_buf, *line_end=strstr(request,"\r\n");
    if (!line_end) return false;
    *line_end=0; char method[8] = {0}, path[1024] = {0}, version[16] = {0}, extra;
    bool get = sscanf(request,"%7s %1023s %15s %c",method,path,version,&extra)==3 && strcmp(method,"GET")==0;
    bool upgrade=false; char *key=NULL; size_t key_len=0;
    for (char *p=line_end+2; *p;) {
        char *e=strstr(p,"\r\n"); if (!e || e==p) break; *e=0;
        char *colon=strchr(p,':');
        if (colon) {
            *colon=0; char *v=colon+1; while (*v==' ' || *v=='\t') ++v;
            char *tail=v+strlen(v); while (tail>v && (tail[-1]==' ' || tail[-1]=='\t')) *--tail=0;
            if (!strcasecmp(p,"Upgrade") && !strcasecmp(v,"websocket")) upgrade=true;
            if (!strcasecmp(p,"Sec-WebSocket-Key")) { key=v; key_len=strlen(v); }
        }
        p=e+2;
    }
    char response[512]; int n;
    if (get && upgrade && key && key_len && key_len <= 63) {
        char value[29]; accept_key(key,key_len,value);
        n=snprintf(response,sizeof response,"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",value);
        c->websocket=true;
    } else {
        char *query=strchr(path,'?'); if (query) *query=0;
        bool serve=get && (!strcmp(path,"/") || !strcmp(path,"/femme_ctrl.html"));
        if (serve) {
            n=snprintf(response,sizeof response,"HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",(size_t)rfx_femme_ctrl_html_len);
            c->http_body=true;
        } else n=snprintf(response,sizeof response,"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        c->closing=true;
    }
    return n >= 0 && (size_t)n < sizeof response && queue_bytes(c,response,(size_t)n);
}
/* Accept a flat JSON object, rejecting malformed or duplicate recognized fields. */
static void skip_space(const char **p, const char *end) { while (*p < end && (**p==' ' || **p=='\t' || **p=='\r' || **p=='\n')) ++*p; }
static bool json_string(const char **p, const char *end, const char **start, size_t *len) {
    if (*p == end || *(*p)++ != '"') return false;
    *start=*p;
    while (*p<end && **p!='"') { if ((unsigned char)**p < 0x20 || **p=='\\') return false; ++*p; }
    if (*p==end) return false;
    *len=(size_t)(*p-*start); ++*p; return true;
}
static bool number(const char *s, size_t len, uint32_t *out) {
    if (!len) return false;
    uint32_t v=0;
    for (size_t i=0;i<len;++i) {
        if (s[i]<'0' || s[i]>'9' || v > (UINT32_MAX-(uint32_t)(s[i]-'0'))/10U) return false;
        v=v*10U+(uint32_t)(s[i]-'0');
    }
    *out=v; return true;
}
static bool same(const char *s, size_t len, const char *v) { return strlen(v)==len && !memcmp(s,v,len); }
static void parse_ws_cmd(rfx_pvp_net_ctx_t *ctx, size_t idx, const char *p, size_t len) {
    client_t *c=&ctx->clients[idx]; const char *end=p+len, *type=NULL; size_t type_len=0;
    uint32_t pin=0, seat=1, pick=0, slot=0, emote=0, tok=0; unsigned seen=0;
    skip_space(&p,end); if (p==end || *p++!='{') return;
    for (;;) {
        skip_space(&p,end); if (p==end) return;
        if (*p=='}') { ++p; break; }
        const char *key,*value; size_t kl,vl; bool quoted=false;
        if (!json_string(&p,end,&key,&kl)) return;
        skip_space(&p,end); if (p==end || *p++!=':') return; skip_space(&p,end);
        if (p==end) return;
        if (*p=='"') { quoted=true; if (!json_string(&p,end,&value,&vl)) return; }
        else { value=p; while (p<end && *p>='0' && *p<='9') ++p; vl=(size_t)(p-value); if (!vl) return; }
        unsigned bit=0; uint32_t *dest=NULL;
        if (same(key,kl,"t")) { bit=1U; if (!quoted) return; type=value; type_len=vl; }
        else if (same(key,kl,"pin")) { bit=2U; dest=&pin; }
        else if (same(key,kl,"seat")) { bit=4U; dest=&seat; }
        else if (same(key,kl,"pick")) { bit=8U; dest=&pick; }
        else if (same(key,kl,"slot")) { bit=16U; dest=&slot; }
        else if (same(key,kl,"emote")) { bit=32U; dest=&emote; }
        else if (same(key,kl,"tok")) { bit=64U; dest=&tok; }
        if (bit && (seen&bit)) return;
        seen|=bit;
        if (dest && ((quoted && bit!=2U) || !number(value,vl,dest))) return;
        skip_space(&p,end); if (p==end) return;
        if (*p=='}') { ++p; break; }
        if (*p++!=',') return;
        skip_space(&p,end); if (p==end || *p=='}') return;
    }
    skip_space(&p,end); if (p!=end || !type || seat<1 || seat>4) return;
    rfx_pvp_cmd_t cmd={0};
    if (same(type,type_len,"JOIN")) {
        if (!(seen&2U) || pin>9999U || c->authenticated || c->auth_pending) return;
        bool busy = seat_owned(ctx,idx,(uint8_t)seat);
        for (size_t j=0;j<MAX_CLIENTS;++j)
            if (j!=idx && ctx->clients[j].fd!=RFX_INVALID_SOCKET && ctx->clients[j].auth_pending && ctx->clients[j].pending_seat==seat) busy=true;
        if (busy) {
            static const char error[]="{\"t\":\"ERR\",\"code\":\"SEAT_BUSY\"}";
            if (!ws_frame(c,1,error,sizeof error-1)) close_client(ctx,idx);
            return;
        }
        cmd=(rfx_pvp_cmd_t){.msg_type=1,.seat_id=(uint8_t)seat,.arg_primary=(uint8_t)(pin/100),.arg_secondary=(uint8_t)(pin%100),.session_token=pin};
        if (enqueue(ctx,cmd)) { c->auth_pending=true; c->pending_seat=(uint8_t)seat; }
    } else if (c->authenticated && (seen&64U)) {
        if (same(type,type_len,"RULE") && pick>=1 && pick<=3) { cmd.msg_type=2; cmd.arg_primary=(uint8_t)pick; }
        else if (same(type,type_len,"PICK") && slot>=1 && slot<=6) { cmd.msg_type=3; cmd.arg_primary=(uint8_t)slot; }
        else if (same(type,type_len,"BLUFF") && emote>=1 && emote<=4) { cmd.msg_type=4; cmd.arg_primary=(uint8_t)emote; }
        else if (same(type,type_len,"VOTE") && pick>=1 && pick<=3) { cmd.msg_type=6; cmd.arg_primary=(uint8_t)pick; }
        else return;
        cmd.seat_id=c->seat_id; cmd.session_token=tok; (void)enqueue(ctx,cmd);
    }
}
static bool process_rx(rfx_pvp_net_ctx_t *ctx, size_t i) {
    client_t *c=&ctx->clients[i];
    if (!c->websocket && !c->closing) {
        size_t end=0;
        for (size_t j=0;j+3<c->rx_len;++j) if (!memcmp(c->rx_buf+j,"\r\n\r\n",4)) { end=j+4; break; }
        if (!end) return c->rx_len<sizeof c->rx_buf;
        if (end==sizeof c->rx_buf) return false;
        unsigned char saved=c->rx_buf[end];
        if (!http_request(c,end)) return false;
        c->rx_buf[end]=saved; memmove(c->rx_buf,c->rx_buf+end,c->rx_len-end); c->rx_len-=end;
    }
    while (c->websocket && !c->closing && c->rx_len>=2 && ctx->cmd_count<CMD_CAP-MAX_CLIENTS) {
        unsigned char *b=c->rx_buf; uint8_t op=b[0]&15U;
        if ((b[0]&0xf0U)!=0x80U || !(b[1]&0x80U) || (op!=1 && op!=8 && op!=9 && op!=10)) return false;
        size_t h=2, n=b[1]&127U;
        if (n==127) return false;
        if (n==126) { if (c->rx_len<4) break; n=(size_t)b[2]*256U+b[3]; h=4; if (n<126) return false; }
        if ((op>=8 && n>125) || n>sizeof c->rx_buf-h-4) return false;
        if (c->rx_len<h+4+n) break;
        unsigned char *mask=b+h, *payload=b+h+4;
        for (size_t j=0;j<n;++j) payload[j]^=mask[j%4];
        if (op==1) parse_ws_cmd(ctx,i,(const char *)payload,n);
        else if (op==8) { if (n==1 || !ws_frame(c,8,payload,n)) return false; c->closing=true; }
        else if (op==9 && !ws_frame(c,10,payload,n)) return false;
        if (c->fd==RFX_INVALID_SOCKET) return false;
        size_t used=h+4+n; memmove(b,b+used,c->rx_len-used); c->rx_len-=used;
    }
    return true;
}
static void read_client(rfx_pvp_net_ctx_t *ctx, size_t i) {
    client_t *c=&ctx->clients[i];
    for (unsigned reads=0; reads<4 && !c->closing && ctx->cmd_count<CMD_CAP-MAX_CLIENTS; ++reads) {
        if (c->rx_len==sizeof c->rx_buf) { close_client(ctx,i); return; }
        int n=recv(c->fd,(char *)c->rx_buf+c->rx_len,(int)(sizeof c->rx_buf-c->rx_len),0);
        if (n>0) { c->rx_len+=(size_t)n; if (!process_rx(ctx,i)) { close_client(ctx,i); return; } continue; }
        if (n==0) { close_client(ctx,i); return; }
        if (socket_interrupted()) continue;
        if (socket_would_block()) break;
        close_client(ctx,i); return;
    }
    if (c->fd!=RFX_INVALID_SOCKET) (void)flush_client(ctx,i);
}
bool rfx_pvp_net_init(rfx_pvp_net_ctx_t *ctx, uint16_t port, bool headless) {
    (void)headless; if (!ctx) return false;
    memset(ctx,0,sizeof *ctx); ctx->listen_fd=RFX_INVALID_SOCKET;
    for (size_t i=0;i<MAX_CLIENTS;++i) ctx->clients[i].fd=RFX_INVALID_SOCKET;
#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
#endif
    ctx->listen_fd=socket(AF_INET,SOCK_STREAM,0);
    if (ctx->listen_fd==RFX_INVALID_SOCKET || !prepare_socket(ctx->listen_fd)) goto fail;
    int one=1;
#if defined(_WIN32)
    if (setsockopt(ctx->listen_fd,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,(const char *)&one,sizeof one)<0) goto fail;
#else
    if (setsockopt(ctx->listen_fd,SOL_SOCKET,SO_REUSEADDR,(const char *)&one,sizeof one)<0) goto fail;
#endif
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(port),.sin_addr={.s_addr=htonl(INADDR_ANY)}};
    if (bind(ctx->listen_fd,(struct sockaddr *)&addr,sizeof addr)<0 || listen(ctx->listen_fd,16)<0) goto fail;
    return true;
fail:
    if (ctx->listen_fd!=RFX_INVALID_SOCKET) rfx_close_socket(ctx->listen_fd);
    ctx->listen_fd=RFX_INVALID_SOCKET;
#if defined(_WIN32)
    WSACleanup();
#endif
    return false;
}
static void accept_clients(rfx_pvp_net_ctx_t *ctx) {
    for (unsigned accepted=0; accepted<8;) {
        rfx_sock_t fd=accept(ctx->listen_fd,NULL,NULL);
        if (fd==RFX_INVALID_SOCKET) { if (socket_interrupted()) continue; return; }
        ++accepted;
        int64_t connect_ms=monotonic_ms();
        if (connect_ms<0) { rfx_close_socket(fd); continue; }
        size_t i=0; while (i<MAX_CLIENTS && ctx->clients[i].fd!=RFX_INVALID_SOCKET) ++i;
        if (i==MAX_CLIENTS || !prepare_socket(fd)) { rfx_close_socket(fd); continue; }
        client_t *c=&ctx->clients[i]; memset(c,0,sizeof *c); c->fd=fd; c->connect_ms=connect_ms;
    }
}
bool rfx_pvp_net_poll(rfx_pvp_net_ctx_t *ctx, rfx_pvp_cmd_t *out_cmd) {
    if (!ctx || !out_cmd || ctx->listen_fd==RFX_INVALID_SOCKET) return false;
    expire_unauthenticated(ctx);
    if (!ctx->cmd_count) {
        for (size_t i=0;i<MAX_CLIENTS;++i) {
            client_t *c=&ctx->clients[i];
            if (c->fd!=RFX_INVALID_SOCKET && c->websocket && c->rx_len) {
                if (!process_rx(ctx,i)) close_client(ctx,i);
                else if (c->fd!=RFX_INVALID_SOCKET) (void)flush_client(ctx,i);
            }
        }
    }
    if (!ctx->cmd_count) {
        struct pollfd pfds[MAX_CLIENTS+1];
        pfds[0]=(struct pollfd){.fd=ctx->listen_fd,.events=POLLIN};
        for (size_t i=0;i<MAX_CLIENTS;++i) {
            client_t *c=&ctx->clients[i];
            pfds[i+1]=(struct pollfd){.fd=c->fd,.events=POLLIN};
            if (c->tx_off<c->tx_len || c->http_body) pfds[i+1].events|=POLLOUT;
        }
#if defined(_WIN32)
        int n=WSAPoll(pfds,MAX_CLIENTS+1,0);
#else
        int n=poll(pfds,MAX_CLIENTS+1,0);
#endif
        if (n>0) {
            /* Process the snapshot before accepting sockets that could reuse a slot. */
            for (size_t i=0;i<MAX_CLIENTS;++i) {
                short e=pfds[i+1].revents;
                if (ctx->clients[i].fd==RFX_INVALID_SOCKET) continue;
                if (e&(POLLERR|POLLHUP|POLLNVAL)) { close_client(ctx,i); continue; }
                if (e&POLLIN) read_client(ctx,i);
                if (ctx->clients[i].fd!=RFX_INVALID_SOCKET && (e&POLLOUT)) (void)flush_client(ctx,i);
            }
            if (pfds[0].revents&POLLIN) accept_clients(ctx);
        }
    }
    if (!ctx->cmd_count) return false;
    *out_cmd=ctx->cmd_ring[ctx->cmd_head]; ctx->cmd_head=(ctx->cmd_head+1)%CMD_CAP; --ctx->cmd_count; return true;
}
void rfx_pvp_net_broadcast_state(rfx_pvp_net_ctx_t *ctx, uint8_t connected_mask) {
    if (!ctx || ctx->listen_fd==RFX_INVALID_SOCKET) return;
    expire_unauthenticated(ctx);
    for (size_t i=0;i<MAX_CLIENTS;++i) {
        client_t *c=&ctx->clients[i]; if (c->fd==RFX_INVALID_SOCKET) continue;
        if (c->auth_pending) {
            if ((connected_mask & (1U<<(c->pending_seat-1U))) && !seat_owned(ctx,i,c->pending_seat)) {
                c->authenticated=true; c->seat_id=c->pending_seat; c->auth_pending=false; c->has_last_hash=false;
            } else {
                static const char error[]="{\"t\":\"ERR\",\"code\":\"BAD_PIN\"}";
                c->auth_pending=false; if (!ws_frame(c,1,error,sizeof error-1)) { close_client(ctx,i); continue; }
            }
        }
        if (c->authenticated && (connected_mask & (1U<<(c->seat_id-1U)))) {
            size_t len=0;
            if (openreflux_ada_build_pvp_json(c->seat_id,ctx->json_buf,sizeof ctx->json_buf,&len)==RFX_OK && len<=sizeof ctx->json_buf) {
                uint64_t h=UINT64_C(14695981039346656037);
                for (size_t j=0;j<len;++j) { h^=(unsigned char)ctx->json_buf[j]; h*=UINT64_C(1099511628211); }
                if (!c->has_last_hash || c->last_hash!=h || c->last_len!=len) {
                    if (ws_frame(c,1,ctx->json_buf,len)) { c->last_hash=h; c->last_len=len; c->has_last_hash=true; }
                }
            }
        }
        (void)flush_client(ctx,i);
    }
}
uint32_t rfx_pvp_net_active_clients(const rfx_pvp_net_ctx_t *ctx) {
    uint32_t n=0; if (ctx) for (size_t i=0;i<MAX_CLIENTS;++i) if (ctx->clients[i].fd!=RFX_INVALID_SOCKET) ++n; return n;
}
void rfx_pvp_net_shutdown(rfx_pvp_net_ctx_t *ctx) {
    if (!ctx) return;
    for (size_t i=0;i<MAX_CLIENTS;++i) close_client(ctx,i);
    if (ctx->listen_fd!=RFX_INVALID_SOCKET) {
        rfx_close_socket(ctx->listen_fd);
#if defined(_WIN32)
        WSACleanup();
#endif
    }
    ctx->listen_fd=RFX_INVALID_SOCKET; ctx->cmd_count=ctx->cmd_head=0;
}
