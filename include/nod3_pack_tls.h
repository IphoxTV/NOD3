/* M14 capability pack: HTTPS client transport over the system OpenSSL.
 *
 * Included only when the program uses try_https_request (normally via
 * std/https.n3). No home-grown cryptography, ever: TLS, certificate
 * chain verification and hostname verification are OpenSSL's, loaded
 * at runtime from the declared system library "ssl" (libssl.so.3 /
 * libssl.dylib / libssl-3-x64.dll) through nod3_pack_native.h. When
 * OpenSSL is absent the defined error is "https_unavailable" and the
 * program otherwise runs normally; nothing is linked at build time,
 * so the same binary works with or without OpenSSL installed.
 *
 * The declared OpenSSL surface below is the stable public ABI since
 * OpenSSL 1.1.0 (opaque SSL_CTX/SSL, versioned symbols); only these
 * functions are resolved, each by name, and any missing one makes the
 * whole pack https_unavailable rather than half-working.
 *
 * Contract (docs/https.md): one request/response exchange, raw
 * response bytes returned as str (std/https.n3 parses status/headers/
 * body with the same limits as std/http.n3). Certificate verification
 * is always on: ca_file "" uses the system default trust store, a
 * non-empty ca_file trusts exactly that PEM CA file (private CA /
 * local test server). Hostname is verified against the certificate
 * (SSL_set1_host) and sent as SNI. There is deliberately no way to
 * disable verification. Errors: https_unavailable, invalid_method,
 * invalid_host, invalid_port, invalid_path, invalid_timeout,
 * request_too_large, tls_ca_invalid, dns_failed, connect_failed,
 * timeout, tls_verify_failed, tls_handshake_failed, closed,
 * response_too_large, binary_unsupported, send_failed, recv_failed.
 * timeout_ms bounds each socket operation (connect/handshake/send/
 * each read), not DNS and not the whole exchange (declared, same as
 * the TCP builtins). Requires the network capability when declared.
 */
#ifndef NOD3_PACK_TLS_H
#define NOD3_PACK_TLS_H

typedef struct n3g_ssl_ctx_st n3g_ssl_ctx;
typedef struct n3g_ssl_st n3g_ssl;
typedef struct n3g_ssl_method_st n3g_ssl_method;

#define N3G_SSL_VERIFY_PEER 0x01
#define N3G_SSL_CTRL_SET_TLSEXT_HOSTNAME 55
#define N3G_TLSEXT_NAMETYPE_HOST_NAME 0
#define N3G_SSL_ERROR_ZERO_RETURN 6
#define N3G_SSL_ERROR_WANT_READ 2
#define N3G_SSL_ERROR_WANT_WRITE 3
#define N3G_HTTPS_MAX_RAW 294912 /* 32 KiB head + 256 KiB body, as http.n3 */
#define N3G_HTTPS_MAX_BODY 32768

typedef struct {
    const n3g_ssl_method* (*tls_client_method)(void);
    n3g_ssl_ctx* (*ctx_new)(const n3g_ssl_method*);
    void (*ctx_set_verify)(n3g_ssl_ctx*,int,void*);
    int (*ctx_set_default_verify_paths)(n3g_ssl_ctx*);
    int (*ctx_load_verify_locations)(n3g_ssl_ctx*,const char*,const char*);
    n3g_ssl* (*ssl_new)(n3g_ssl_ctx*);
    int (*ssl_set_fd)(n3g_ssl*,int);
    long (*ssl_ctrl)(n3g_ssl*,int,long,void*);
    int (*ssl_set1_host)(n3g_ssl*,const char*);
    int (*ssl_connect)(n3g_ssl*);
    long (*ssl_get_verify_result)(const n3g_ssl*);
    int (*ssl_write)(n3g_ssl*,const void*,int);
    int (*ssl_read)(n3g_ssl*,void*,int);
    int (*ssl_get_error)(const n3g_ssl*,int);
    int (*ssl_shutdown)(n3g_ssl*);
    void (*ssl_free)(n3g_ssl*);
    void (*ctx_free)(n3g_ssl_ctx*);
    int loaded; /* 0 untried, 1 ready, -1 unavailable */
} N3GOpenSSL;
static N3GOpenSSL n3g_openssl;

N3G_COLD int n3g_openssl_load(void){
    if(n3g_openssl.loaded)return n3g_openssl.loaded>0;
    n3g_openssl.loaded=-1;
    void* lib=n3g_native_open("ssl");
    if(!lib)return 0;
#define N3G_SSL_SYM(field,name) \
    do{ void* fn=n3g_native_sym(lib,name); if(!fn)return 0; \
        memcpy(&n3g_openssl.field,&fn,sizeof(fn)); }while(0)
    N3G_SSL_SYM(tls_client_method,"TLS_client_method");
    N3G_SSL_SYM(ctx_new,"SSL_CTX_new");
    N3G_SSL_SYM(ctx_set_verify,"SSL_CTX_set_verify");
    N3G_SSL_SYM(ctx_set_default_verify_paths,"SSL_CTX_set_default_verify_paths");
    N3G_SSL_SYM(ctx_load_verify_locations,"SSL_CTX_load_verify_locations");
    N3G_SSL_SYM(ssl_new,"SSL_new");
    N3G_SSL_SYM(ssl_set_fd,"SSL_set_fd");
    N3G_SSL_SYM(ssl_ctrl,"SSL_ctrl");
    N3G_SSL_SYM(ssl_set1_host,"SSL_set1_host");
    N3G_SSL_SYM(ssl_connect,"SSL_connect");
    N3G_SSL_SYM(ssl_get_verify_result,"SSL_get_verify_result");
    N3G_SSL_SYM(ssl_write,"SSL_write");
    N3G_SSL_SYM(ssl_read,"SSL_read");
    N3G_SSL_SYM(ssl_get_error,"SSL_get_error");
    N3G_SSL_SYM(ssl_shutdown,"SSL_shutdown");
    N3G_SSL_SYM(ssl_free,"SSL_free");
    N3G_SSL_SYM(ctx_free,"SSL_CTX_free");
#undef N3G_SSL_SYM
    n3g_openssl.loaded=1;
    return 1;
}

N3G_COLD int n3g_https_method_valid(const char* method){
    static const char* ok[]={"GET","POST","PUT","DELETE","HEAD",NULL};
    for(int i=0;ok[i];++i)if(!strcmp(method,ok[i]))return 1;
    return 0;
}

/* Close a TCP handle value obtained from n3g_try_tcp_connect. */
N3G_COLD void n3g_https_close_handle(N3GValue handle_v){
    int slot=n3g_tcp_handle_slot(handle_v);
    if(slot<0)return;
    n3g_tcp_close_raw(n3g_tcp_table[slot].sock);
    n3g_tcp_table[slot].used=0;
    n3g_tcp_table[slot].gen+=1;
}

N3G_COLD N3GValue n3g_try_https_request(const char* method,
                                        const char* host,
                                        N3GValue port_v,const char* path,
                                        const char* body,
                                        N3GValue timeout_v,
                                        const char* ca_file){
    double port_d,timeout_ms;
    if(!n3g_https_method_valid(method))
        return n3g_io_result(0,n3g_nil(),"invalid_method");
    if(!n3g_tcp_host_valid(host))
        return n3g_io_result(0,n3g_nil(),"invalid_host");
    if(!n3g_tcp_int_param(port_v,1,65535,&port_d))
        return n3g_io_result(0,n3g_nil(),"invalid_port");
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    size_t path_len=strlen(path),body_len=strlen(body);
    if(!path_len||path[0]!='/'||path_len>8192)
        return n3g_io_result(0,n3g_nil(),"invalid_path");
    for(size_t i=0;i<path_len;++i){
        unsigned char ch=(unsigned char)path[i];
        if(ch<=32||ch==127)
            return n3g_io_result(0,n3g_nil(),"invalid_path");
    }
    int has_body=strcmp(method,"GET")&&strcmp(method,"HEAD");
    if(body_len>N3G_HTTPS_MAX_BODY)
        return n3g_io_result(0,n3g_nil(),"request_too_large");
    if(!has_body&&body_len)
        return n3g_io_result(0,n3g_nil(),"request_too_large");
#if defined(__wasi__)
    (void)ca_file;
    return n3g_io_result(0,n3g_nil(),"https_unavailable");
#else
    if(!n3g_openssl_load())
        return n3g_io_result(0,n3g_nil(),"https_unavailable");
    N3GOpenSSL* o=&n3g_openssl;
    /* CI #25 audit: never pass an unchecked loader result onward. */
    const n3g_ssl_method* ssl_method=o->tls_client_method();
    if(!ssl_method)return n3g_io_result(0,n3g_nil(),"https_unavailable");
    n3g_ssl_ctx* ctx=o->ctx_new(ssl_method);
    if(!ctx)return n3g_io_result(0,n3g_nil(),"https_unavailable");
    o->ctx_set_verify(ctx,N3G_SSL_VERIFY_PEER,NULL);
    int trust_ok;
    if(ca_file&&ca_file[0])
        trust_ok=o->ctx_load_verify_locations(ctx,ca_file,NULL)==1;
    else
        trust_ok=o->ctx_set_default_verify_paths(ctx)==1;
    if(!trust_ok){
        o->ctx_free(ctx);
        return n3g_io_result(0,n3g_nil(),"tls_ca_invalid");
    }
    /* Plain TCP connect first (same DNS/timeout/error contract as
     * try_tcp_connect), then upgrade the socket to TLS. */
    N3GValue conn=n3g_try_tcp_connect(host,port_v,timeout_v);
    /* conn is a result map; read ok/value back through the map. */
    N3GValue ok_v=n3g_get(conn,n3g_str("ok"));
    if(ok_v.kind!=N3G_BOOLEAN||!ok_v.as.boolean){
        o->ctx_free(ctx);
        return conn; /* dns_failed/connect_failed/timeout/... verbatim */
    }
    N3GValue handle_v=n3g_get(conn,n3g_str("value"));
    int slot=n3g_tcp_handle_slot_kind(handle_v,0);
    if(slot<0){
        o->ctx_free(ctx);
        return n3g_io_result(0,n3g_nil(),"network_failed");
    }
    n3g_socket_t sock=n3g_tcp_table[slot].sock;
    n3g_tcp_set_timeouts(sock,timeout_ms);
    n3g_ssl* ssl=o->ssl_new(ctx);
    if(!ssl){
        n3g_https_close_handle(handle_v);
        o->ctx_free(ctx);
        return n3g_io_result(0,n3g_nil(),"https_unavailable");
    }
    if(o->ssl_set_fd(ssl,(int)sock)!=1){
        o->ssl_free(ssl);
        n3g_https_close_handle(handle_v);
        o->ctx_free(ctx);
        return n3g_io_result(0,n3g_nil(),"https_unavailable");
    }
    /* SNI + hostname verification against the declared host. For an
     * IP literal OpenSSL checks IP SANs; SNI with an IP is skipped by
     * OpenSSL itself. */
    o->ssl_ctrl(ssl,N3G_SSL_CTRL_SET_TLSEXT_HOSTNAME,
                N3G_TLSEXT_NAMETYPE_HOST_NAME,(void*)host);
    /* Hostname verification must actually be armed: if set1_host
     * fails, refuse instead of silently verifying only the chain. */
    if(o->ssl_set1_host(ssl,host)!=1){
        o->ssl_free(ssl);
        n3g_https_close_handle(handle_v);
        o->ctx_free(ctx);
        return n3g_io_result(0,n3g_nil(),"tls_verify_failed");
    }
    const char* error=NULL;
    char* raw=NULL;
    size_t raw_len=0;
    if(o->ssl_connect(ssl)!=1){
        long verify=o->ssl_get_verify_result(ssl);
        error=verify!=0?"tls_verify_failed":"tls_handshake_failed";
        /* A socket timeout during handshake surfaces as a handshake
         * failure with verify==0; distinguish it when the OS says so. */
        if(verify==0&&n3g_tcp_is_timeout_err(n3g_tcp_last_error()))
            error="timeout";
        goto done;
    }
    if(o->ssl_get_verify_result(ssl)!=0){
        error="tls_verify_failed";
        goto done;
    }
    {
        /* Build and send the request head (+ body). */
        char head[10240];
        int head_len;
        if((int)port_d==443)
            head_len=snprintf(head,sizeof(head),
                "%s %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n"
                "Accept: */*\r\n",method,path,host);
        else
            head_len=snprintf(head,sizeof(head),
                "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n"
                "Accept: */*\r\n",method,path,host,(int)port_d);
        if(head_len<0||(size_t)head_len>=sizeof(head)){
            error="request_too_large";goto done;
        }
        if(has_body){
            int extra=snprintf(head+head_len,sizeof(head)-(size_t)head_len,
                "Content-Type: text/plain; charset=utf-8\r\n"
                "Content-Length: %zu\r\n",body_len);
            if(extra<0||(size_t)(head_len+extra)>=sizeof(head)){
                error="request_too_large";goto done;
            }
            head_len+=extra;
        }
        if((size_t)head_len+2>=sizeof(head)){
            error="request_too_large";goto done;
        }
        memcpy(head+head_len,"\r\n",2);head_len+=2;
        size_t sent=0;
        while(sent<(size_t)head_len){
            int n=o->ssl_write(ssl,head+sent,head_len-(int)sent);
            if(n<=0){error="send_failed";goto done;}
            sent+=(size_t)n;
        }
        sent=0;
        while(sent<body_len){
            int chunk=body_len-sent>16384?16384:(int)(body_len-sent);
            int n=o->ssl_write(ssl,body+sent,chunk);
            if(n<=0){error="send_failed";goto done;}
            sent+=(size_t)n;
        }
    }
    raw=(char*)n3g_malloc(N3G_HTTPS_MAX_RAW+1);
    for(;;){
        if(raw_len>=N3G_HTTPS_MAX_RAW){
            /* One more byte would exceed the declared cap. */
            char probe;
            int n=o->ssl_read(ssl,&probe,1);
            if(n>0)error="response_too_large";
            break;
        }
        size_t room=N3G_HTTPS_MAX_RAW-raw_len;
        int want=room>16384?16384:(int)room;
        int n=o->ssl_read(ssl,raw+raw_len,want);
        if(n>0){raw_len+=(size_t)n;continue;}
        int ssl_err=o->ssl_get_error(ssl,n);
        if(ssl_err==N3G_SSL_ERROR_ZERO_RETURN)break; /* clean close */
        if(ssl_err==N3G_SSL_ERROR_WANT_READ||
           ssl_err==N3G_SSL_ERROR_WANT_WRITE){
            error="timeout"; /* socket timeout expired mid-response */
            break;
        }
        /* SSL_ERROR_SYSCALL with n==0 is an abrupt EOF: many servers
         * close without close_notify after a complete response with
         * Connection: close. Accept what arrived; std/https.n3
         * validates framing (Content-Length/chunked) and reports
         * malformed_response when it is actually truncated. */
        if(raw_len==0)error="closed";
        break;
    }
    if(!error&&memchr(raw,'\0',raw_len))error="binary_unsupported";
done:
    o->ssl_shutdown(ssl);
    o->ssl_free(ssl);
    n3g_https_close_handle(handle_v);
    o->ctx_free(ctx);
    if(error)return n3g_io_result(0,n3g_nil(),error);
    raw[raw_len]=0;
    return n3g_io_result(1,n3g_str(raw),NULL);
#endif
}

#endif /* NOD3_PACK_TLS_H */
