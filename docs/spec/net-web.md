# L1 net/web (append after L0; full: LLM_SPEC.md; caps: agent.md)
try_tcp_connect(host,port,t) try_tcp_send(h,s,t) try_tcp_recv(h,n,t) try_tcp_close(h)
try_tcp_listen(host,port) try_tcp_accept(h,t) try_tcp_send_bytes(h,list,t) try_tcp_recv_bytes(h,n,t)
 t=timeout_ms; *_bytes 0..255 NUL General-only; 64 slots forged/closed=invalid_handle <=32768B; listen0=ephemeral{handle,port}; no IPv6
try_poll(list,t) try_https_request(method,host,port,path,body,t,ca) // General-only; ca""=system else file_read root; verify always
http: http_get http_post http_serve_once // http redirects<=5 body<=262144 {status,headers,body}
https: https_get https_post https_get_ca https_post_ca https_request // verify on downgrade refused
web: web_app web_route web_static web_secret web_max_body web_text/html/json/error web_redirect
 web_template web_escape_html web_header(req,name) web_bearer web_ws_route web_stream
 web_serve web_serve_tasks // bool false=invalid/duplicate check it; headers lowercased;
 serve=network+file_read value{served,errors=#status>=400,port} handler crash kills
