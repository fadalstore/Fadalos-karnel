/* TLS client interop: tcp_* are replaced by real sockets to a local `openssl s_server`.
 * usage: tlstest PORT HOSTNAME TRUST.der PATH   (HOSTNAME is what we verify the certificate against) */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <fadal/kernel.h>
#include <fadal/crypto.h>
#include <fadal/netstack.h>
#include <fadal/tls.h>
static int fds[4];
int tcp_send(int h, const void *d, u32 n){ const u8 *p = d; while(n){ ssize_t w = send(fds[h], p, n, 0); if(w <= 0) return -1; p += w; n -= (u32)w; } return 0; }
int tcp_recv(int h, void *b, u32 max, u32 to){ struct pollfd pf = { fds[h], POLLIN, 0 }; if(poll(&pf, 1, (int)to) <= 0) return -2; ssize_t r = recv(fds[h], b, max, 0); return r < 0 ? -1 : (int)r; }
int tcp_close(int h){ close(fds[h]); return 0; }
void tcp_abort(int h){ close(fds[h]); }
static u8 *slurp(const char *p, u32 *n){ FILE *f = fopen(p, "rb"); if(!f) return NULL; fseek(f, 0, SEEK_END); *n = (u32)ftell(f); fseek(f, 0, SEEK_SET); u8 *b = malloc(*n); if(fread(b, 1, *n, f) != *n) return NULL; fclose(f); return b; }
int main(int argc, char **argv){
    if(argc < 5) return 2;
    u32 n = 0; x509_trust_clear();
    if(strcmp(argv[3], "-")){ u8 *t = slurp(argv[3], &n); if(!t || x509_trust_add_cert(t, n)){ printf("bad trust cert\n"); return 2; } }
    int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((u16)atoi(argv[1])) };
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if(connect(s, (struct sockaddr*)&a, sizeof a)){ printf("connect failed\n"); return 2; }
    fds[0] = s; char err[96] = "";
    struct tls *tl = tls_connect(0, argv[2], err, sizeof err);
    if(!tl){ printf("HANDSHAKE-FAIL %s\n", err); return 0; }
    char req[256]; int rl = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\n\r\n", argv[4]);
    if(tls_send(tl, req, (u32)rl)){ printf("SEND-FAIL\n"); return 0; }
    static u8 buf[1 << 16]; static u8 all[3 << 20]; u32 total = 0; int r;
    while((r = tls_recv(tl, buf, sizeof buf, 5000)) > 0){ if(total + (u32)r <= sizeof all){ memcpy(all + total, buf, (usize)r); } total += (u32)r; }
    u32 hdr = 0; for(u32 i=0;i+3<total && i<2000;i++) if(!memcmp(all + i, "\r\n\r\n", 4)){ hdr = i + 4; break; }
    u8 sum[32]; sha256(all + hdr, total - hdr, sum);
    printf("OK status=%.12s body=%u sha=", (char*)all, total - hdr);
    for(int i=0;i<32;i++) printf("%02x", sum[i]);
    printf(" end=%d\n", r);
    tls_close(tl); return 0;
}
