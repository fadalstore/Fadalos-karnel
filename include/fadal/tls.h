#ifndef FADAL_TLS_H
#define FADAL_TLS_H
#include <fadal/types.h>
struct tls;
/* TLS 1.3 client (TLS_AES_128_GCM_SHA256, X25519). Handshake runs over an established TCP handle.
 * The server certificate chain, host name and CertificateVerify signature are verified. */
struct tls *tls_connect(int tcp, const char *host, char *err, usize errsz);
int  tls_send(struct tls *t, const void *d, u32 len);                    /* 0 ok, -1 error */
int  tls_recv(struct tls *t, void *buf, u32 max, u32 timeout_ms);        /* n, 0 EOF, -1 error, -2 timeout */
void tls_abort(struct tls *t);                                           /* drop without close_notify */
void tls_close(struct tls *t);                                           /* close_notify + TCP close */
#endif
