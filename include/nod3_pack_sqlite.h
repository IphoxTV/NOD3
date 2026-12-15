/* M14 capability pack: real SQLite over the system library.
 *
 * Included only when the program uses a try_sqlite_* builtin (normally
 * via std/sqlite.n3). Decision (docs/sqlite.md): NO vendored
 * amalgamation (9.8 MB sqlite3.c + ~38 s compile in every program
 * that touches a database is exactly the sad dependency this project
 * refuses) and NO home-grown SQL. The declared system library
 * "sqlite3" is loaded at runtime through nod3_pack_native.h:
 * libsqlite3.so.0 on Linux (present even without the -dev package),
 * libsqlite3.dylib on macOS (system), and on Windows only the
 * System32 winsqlite3.dll by absolute path (CI #25: no sqlite3.dll
 * candidate from cwd/PATH is ever loaded). Absent library =
 * defined error "sqlite_unavailable";
 * the binary still runs. Nothing is linked at build time.
 *
 * The declared surface is the stable SQLite C API (opaque sqlite3 /
 * sqlite3_stmt, unchanged for two decades); only the functions below
 * are resolved, each by name, and any missing one makes the whole
 * pack sqlite_unavailable rather than half-working.
 *
 * Contract (docs/sqlite.md): handles are generation-tagged ints (max
 * 16 open, use-after-close = invalid_handle). Parameters are ALWAYS
 * bound (sqlite3_bind_*), never concatenated: nil/bool/int/num/str,
 * plus list-of-bytes as BLOB. Query rows are maps column->value
 * (nil/num/str, BLOB as list of bytes), at most 10000 rows and 64
 * columns per query. exec with parameters runs exactly one statement;
 * exec without parameters may run several (DDL, BEGIN/COMMIT/
 * ROLLBACK: transactions are plain SQL through exec). In both paths
 * the parameter count must match the placeholder count exactly:
 * a mismatch either way is invalid_params, never a silent NULL bind.
 * SQL text at
 * most 65536 bytes, at most 128 parameters. "file:" URIs are
 * rejected (invalid_path); ":memory:" is allowed. Errors:
 * sqlite_unavailable, invalid_path, sqlite_open_failed,
 * invalid_handle, invalid_sql, invalid_params,
 * sqlite_multiple_statements, sqlite_too_many_rows,
 * sqlite_too_many_columns, sqlite_binary_text, and
 * "sqlite_error: <sqlite message>" for engine errors (constraint
 * violations, no such table, ...), and "sqlite_not_authorized"
 * for SQL that would leave the one opened database file: an
 * authorizer installed at open denies ATTACH, DETACH,
 * VACUUM INTO <file> (it authorizes as ATTACH with the target
 * name; plain VACUUM stays allowed) and load_extension, so SQL
 * text cannot reach files outside the capability roots that
 * governed sqlite_open (blocco C hostile audit: ATTACH and
 * VACUUM INTO wrote arbitrary paths before this). Requires
 * file_read + file_write
 * when capabilities are declared (a database file is read and
 * written; ":memory:" included, declared).
 */
#ifndef NOD3_PACK_SQLITE_H
#define NOD3_PACK_SQLITE_H

typedef struct n3g_sqlite3 n3g_sqlite3;
typedef struct n3g_sqlite3_stmt n3g_sqlite3_stmt;

/* Windows ABI: the only SQLite copy this pack ever loads there is
 * System32 winsqlite3.dll, and Microsoft builds it STDCALL
 * (SQLITE_STDCALL), unlike upstream sqlite3.dll (cdecl). On x64 the
 * keywords coincide, which hid this in CI; on x86 (the default
 * Developer Command Prompt) declaring these pointers cdecl made
 * caller AND callee clean the argument stack, corrupting the
 * return address on the first multi-argument call
 * (sqlite3_open_v2) -- Ledger/probe_sqlite died at sqlite_open
 * with 0xC0000005 at offset 0 in an unknown module, exactly a
 * jump through a corrupted/null target. Every API pointer and
 * the authorizer callback therefore carry the winsqlite3
 * convention explicitly; POSIX libsqlite3 is plain C. */
#if defined(_WIN32)
#define N3G_SQLITE_CALL __stdcall
#else
#define N3G_SQLITE_CALL
#endif

#define N3G_SQLITE_OK 0
#define N3G_SQLITE_ROW 100
#define N3G_SQLITE_DONE 101
#define N3G_SQLITE_INTEGER 1
#define N3G_SQLITE_FLOAT 2
#define N3G_SQLITE_TEXT 3
#define N3G_SQLITE_BLOB 4
#define N3G_SQLITE_NULL 5
#define N3G_SQLITE_OPEN_READWRITE 0x00000002
#define N3G_SQLITE_OPEN_CREATE 0x00000004
#define N3G_SQLITE_OPEN_FULLMUTEX 0x00010000
#define N3G_SQLITE_MAX_CONN 16
#define N3G_SQLITE_MAX_ROWS 10000
#define N3G_SQLITE_MAX_COLS 64
#define N3G_SQLITE_MAX_SQL 65536
#define N3G_SQLITE_MAX_PARAMS 128
#define N3G_SQLITE_MAX_BLOB 262144

typedef struct {
    const char* (N3G_SQLITE_CALL *libversion)(void);
    int (N3G_SQLITE_CALL *initialize)(void);
    int (N3G_SQLITE_CALL *open_v2)(const char*,n3g_sqlite3**,int,const char*);
    int (N3G_SQLITE_CALL *close)(n3g_sqlite3*);
    int (N3G_SQLITE_CALL *prepare_v2)(n3g_sqlite3*,const char*,int,
                      n3g_sqlite3_stmt**,const char**);
    int (N3G_SQLITE_CALL *step)(n3g_sqlite3_stmt*);
    int (N3G_SQLITE_CALL *reset)(n3g_sqlite3_stmt*);
    int (N3G_SQLITE_CALL *clear_bindings)(n3g_sqlite3_stmt*);
    int (N3G_SQLITE_CALL *finalize)(n3g_sqlite3_stmt*);
    int (N3G_SQLITE_CALL *exec)(n3g_sqlite3*,const char*,void*,void*,char**);
    void (N3G_SQLITE_CALL *free_fn)(void*);
    const char* (N3G_SQLITE_CALL *errmsg)(n3g_sqlite3*);
    int (N3G_SQLITE_CALL *busy_timeout)(n3g_sqlite3*,int);
    int (N3G_SQLITE_CALL *set_authorizer)(n3g_sqlite3*,
        int (N3G_SQLITE_CALL *)(void*,int,const char*,const char*,const char*,
                const char*),void*);
    int (N3G_SQLITE_CALL *changes)(n3g_sqlite3*);
    long long (N3G_SQLITE_CALL *last_insert_rowid)(n3g_sqlite3*);
    int (N3G_SQLITE_CALL *bind_parameter_count)(n3g_sqlite3_stmt*);
    int (N3G_SQLITE_CALL *bind_null)(n3g_sqlite3_stmt*,int);
    int (N3G_SQLITE_CALL *bind_int64)(n3g_sqlite3_stmt*,int,long long);
    int (N3G_SQLITE_CALL *bind_double)(n3g_sqlite3_stmt*,int,double);
    int (N3G_SQLITE_CALL *bind_text)(n3g_sqlite3_stmt*,int,const char*,int,void*);
    int (N3G_SQLITE_CALL *bind_blob)(n3g_sqlite3_stmt*,int,const void*,int,void*);
    int (N3G_SQLITE_CALL *column_count)(n3g_sqlite3_stmt*);
    const char* (N3G_SQLITE_CALL *column_name)(n3g_sqlite3_stmt*,int);
    int (N3G_SQLITE_CALL *column_type)(n3g_sqlite3_stmt*,int);
    long long (N3G_SQLITE_CALL *column_int64)(n3g_sqlite3_stmt*,int);
    double (N3G_SQLITE_CALL *column_double)(n3g_sqlite3_stmt*,int);
    const unsigned char* (N3G_SQLITE_CALL *column_text)(n3g_sqlite3_stmt*,int);
    const void* (N3G_SQLITE_CALL *column_blob)(n3g_sqlite3_stmt*,int);
    int (N3G_SQLITE_CALL *column_bytes)(n3g_sqlite3_stmt*,int);
    int loaded; /* 0 untried, 1 ready, -1 unavailable */
} N3GSqlite;
static N3GSqlite n3g_sqlite_api;
/* One cached prepared statement per handle (same SQL text): the
 * insert-in-a-loop case pays prepare once, like Python executemany.
 * Invalidated by close and by any parameterless exec (DDL may
 * change the schema under a cached statement). */
static struct { n3g_sqlite3* db; double gen; int used;
                n3g_sqlite3_stmt* cached_stmt; char* cached_sql; }
    n3g_sqlite_table[N3G_SQLITE_MAX_CONN];

N3G_COLD int n3g_sqlite_load(void){
    if(n3g_sqlite_api.loaded)return n3g_sqlite_api.loaded>0;
    n3g_sqlite_api.loaded=-1;
    void* lib=n3g_native_open("sqlite3");
    if(!lib)return 0;
    /* CI #25 audit: a partially resolved table must never be
     * callable. On any missing symbol the whole table is zeroed
     * again (loaded stays -1), so no later path can dereference a
     * half-filled function pointer. */
#define N3G_SQLITE_SYM(field,name) \
    do{ void* fn=n3g_native_sym(lib,name); \
        if(!fn){memset(&n3g_sqlite_api,0,sizeof(n3g_sqlite_api)); \
                n3g_sqlite_api.loaded=-1;return 0;} \
        memcpy(&n3g_sqlite_api.field,&fn,sizeof(fn)); }while(0)
    N3G_SQLITE_SYM(libversion,"sqlite3_libversion");
    N3G_SQLITE_SYM(initialize,"sqlite3_initialize");
    N3G_SQLITE_SYM(open_v2,"sqlite3_open_v2");
    N3G_SQLITE_SYM(close,"sqlite3_close");
    N3G_SQLITE_SYM(prepare_v2,"sqlite3_prepare_v2");
    N3G_SQLITE_SYM(step,"sqlite3_step");
    N3G_SQLITE_SYM(reset,"sqlite3_reset");
    N3G_SQLITE_SYM(clear_bindings,"sqlite3_clear_bindings");
    N3G_SQLITE_SYM(finalize,"sqlite3_finalize");
    N3G_SQLITE_SYM(exec,"sqlite3_exec");
    N3G_SQLITE_SYM(free_fn,"sqlite3_free");
    N3G_SQLITE_SYM(errmsg,"sqlite3_errmsg");
    N3G_SQLITE_SYM(busy_timeout,"sqlite3_busy_timeout");
    /* Required, not optional: without the authorizer the pack
     * cannot confine SQL to the opened file, so a library
     * missing it is sqlite_unavailable (fail closed). */
    N3G_SQLITE_SYM(set_authorizer,"sqlite3_set_authorizer");
    N3G_SQLITE_SYM(changes,"sqlite3_changes");
    N3G_SQLITE_SYM(last_insert_rowid,"sqlite3_last_insert_rowid");
    N3G_SQLITE_SYM(bind_parameter_count,"sqlite3_bind_parameter_count");
    N3G_SQLITE_SYM(bind_null,"sqlite3_bind_null");
    N3G_SQLITE_SYM(bind_int64,"sqlite3_bind_int64");
    N3G_SQLITE_SYM(bind_double,"sqlite3_bind_double");
    N3G_SQLITE_SYM(bind_text,"sqlite3_bind_text");
    N3G_SQLITE_SYM(bind_blob,"sqlite3_bind_blob");
    N3G_SQLITE_SYM(column_count,"sqlite3_column_count");
    N3G_SQLITE_SYM(column_name,"sqlite3_column_name");
    N3G_SQLITE_SYM(column_type,"sqlite3_column_type");
    N3G_SQLITE_SYM(column_int64,"sqlite3_column_int64");
    N3G_SQLITE_SYM(column_double,"sqlite3_column_double");
    N3G_SQLITE_SYM(column_text,"sqlite3_column_text");
    N3G_SQLITE_SYM(column_blob,"sqlite3_column_blob");
    N3G_SQLITE_SYM(column_bytes,"sqlite3_column_bytes");
#undef N3G_SQLITE_SYM
    /* ABI probe before any real call: a library that resolves the
     * names but is not SQLite (or is a broken/incompatible build)
     * must degrade to sqlite_unavailable here, not crash inside
     * sqlite3_open_v2. libversion is side-effect free and every
     * real SQLite returns a dotted version string. */
    const char* version=n3g_sqlite_api.libversion();
    if(!version||version[0]<'0'||version[0]>'9'||!strchr(version,'.')){
        memset(&n3g_sqlite_api,0,sizeof(n3g_sqlite_api));
        n3g_sqlite_api.loaded=-1;
        return 0;
    }
    /* Explicit initialization, checked: sqlite3_open_v2 would
     * auto-initialize, but a library whose initialize fails (or
     * is absent, above) must degrade here, before any handle
     * exists -- never halfway into Ledger. Idempotent per the
     * SQLite contract, so a second pack load is harmless. */
    if(n3g_sqlite_api.initialize()!=N3G_SQLITE_OK){
        memset(&n3g_sqlite_api,0,sizeof(n3g_sqlite_api));
        n3g_sqlite_api.loaded=-1;
        return 0;
    }
    n3g_sqlite_api.loaded=1;
    return 1;
}

/* Belt-and-braces guard for every entry point: loaded==1 is only
 * set after ALL symbols resolved, the version probe passed and
 * sqlite3_initialize succeeded, and any failure zeroes the whole
 * table -- but no call site may ever dereference the table on
 * trust. If this ever returns 0 with a live handle (it cannot by
 * construction), callers fail defined instead of jumping through
 * a null pointer (the offset-0 crash shape). */
static int n3g_sqlite_ready(void){
    return n3g_sqlite_api.loaded==1&&
        n3g_sqlite_api.libversion&&n3g_sqlite_api.initialize&&
        n3g_sqlite_api.open_v2&&n3g_sqlite_api.close&&
        n3g_sqlite_api.prepare_v2&&n3g_sqlite_api.step&&
        n3g_sqlite_api.reset&&n3g_sqlite_api.clear_bindings&&
        n3g_sqlite_api.finalize&&n3g_sqlite_api.exec&&
        n3g_sqlite_api.free_fn&&n3g_sqlite_api.errmsg&&
        n3g_sqlite_api.busy_timeout&&
        n3g_sqlite_api.set_authorizer&&n3g_sqlite_api.changes&&
        n3g_sqlite_api.last_insert_rowid&&
        n3g_sqlite_api.bind_parameter_count&&
        n3g_sqlite_api.bind_null&&n3g_sqlite_api.bind_int64&&
        n3g_sqlite_api.bind_double&&n3g_sqlite_api.bind_text&&
        n3g_sqlite_api.bind_blob&&n3g_sqlite_api.column_count&&
        n3g_sqlite_api.column_name&&n3g_sqlite_api.column_type&&
        n3g_sqlite_api.column_int64&&n3g_sqlite_api.column_double&&
        n3g_sqlite_api.column_text&&n3g_sqlite_api.column_blob&&
        n3g_sqlite_api.column_bytes;
}

/* Authorizer action codes (sqlite3.h, stable ABI):
 * SQLITE_ATTACH=24, SQLITE_DETACH=25, SQLITE_FUNCTION=31;
 * return SQLITE_DENY=1. ATTACH's first argument is the file
 * name (empty for plain VACUUM's internal attach). */
static int N3G_SQLITE_CALL n3g_sqlite_authorizer(void* unused,int action,
                                 const char* arg1,const char* arg2,
                                 const char* db_name,
                                 const char* trigger){
    (void)unused;(void)db_name;(void)trigger;
    if(action==24&&arg1&&arg1[0])return 1;      /* ATTACH/VACUUM INTO */
    if(action==25)return 1;                     /* DETACH */
    if(action==31&&arg2&&!strcmp(arg2,"load_extension"))return 1;
    return 0;                                   /* SQLITE_OK */
}

N3G_COLD N3GValue n3g_sqlite_error(n3g_sqlite3* db,const char* fallback){
    const char* message=(db&&n3g_sqlite_api.errmsg)
        ?n3g_sqlite_api.errmsg(db):NULL;
    if(message&&(strstr(message,"not authorized")||
                 strstr(message,"authorization denied")))
        return n3g_io_result(0,n3g_nil(),"sqlite_not_authorized");
    if(!message||!message[0])message=fallback;
    size_t n=strlen(message);
    if(n>400)n=400;
    char* text=(char*)n3g_malloc(n+16);
    snprintf(text,n+16,"sqlite_error: %.*s",(int)n,message);
    return n3g_io_result(0,n3g_nil(),text);
}

N3G_COLD int n3g_sqlite_handle_slot(N3GValue v){
    if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
       v.as.number<1)return -1;
    double h=v.as.number;
    int slot=(int)fmod(h-1,N3G_SQLITE_MAX_CONN);
    double gen=floor((h-1)/N3G_SQLITE_MAX_CONN);
    if(slot<0||slot>=N3G_SQLITE_MAX_CONN)return -1;
    if(!n3g_sqlite_table[slot].used||n3g_sqlite_table[slot].gen!=gen)
        return -1;
    return slot;
}

N3G_COLD int n3g_sqlite_available(void){
    return n3g_sqlite_load()&&n3g_sqlite_ready();
}

N3G_COLD N3GValue n3g_try_sqlite_open(const char* path){
    if(!path[0]||strlen(path)>1024||
       (strlen(path)>=5&&!strncmp(path,"file:",5)))
        return n3g_io_result(0,n3g_nil(),"invalid_path");
    if(!n3g_sqlite_load()||!n3g_sqlite_ready())
        return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
    int slot=-1;
    for(int i=0;i<N3G_SQLITE_MAX_CONN;++i)
        if(!n3g_sqlite_table[i].used){slot=i;break;}
    if(slot<0)return n3g_io_result(0,n3g_nil(),"too_many_connections");
    n3g_sqlite3* db=NULL;
    int rc=n3g_sqlite_api.open_v2(path,&db,
        N3G_SQLITE_OPEN_READWRITE|N3G_SQLITE_OPEN_CREATE|
        N3G_SQLITE_OPEN_FULLMUTEX,NULL);
    if(rc!=N3G_SQLITE_OK||!db){
        N3GValue result=db?n3g_sqlite_error(db,"open failed")
            :n3g_io_result(0,n3g_nil(),"sqlite_open_failed");
        if(db)n3g_sqlite_api.close(db);
        return result;
    }
    if(n3g_sqlite_api.set_authorizer(db,n3g_sqlite_authorizer,NULL)
           !=N3G_SQLITE_OK){
        n3g_sqlite_api.close(db);
        return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
    }
    n3g_sqlite_api.busy_timeout(db,5000);
    n3g_sqlite_table[slot].db=db;
    n3g_sqlite_table[slot].used=1;
    double handle=n3g_sqlite_table[slot].gen*N3G_SQLITE_MAX_CONN+slot+1;
    return n3g_io_result(1,n3g_num(handle),NULL);
}

N3G_COLD void n3g_sqlite_cache_clear(int slot){
    if(n3g_sqlite_table[slot].cached_stmt&&n3g_sqlite_api.finalize)
        n3g_sqlite_api.finalize(n3g_sqlite_table[slot].cached_stmt);
    n3g_sqlite_table[slot].cached_stmt=NULL;
    /* cached_sql is malloc-owned by the pack, never GC memory:
     * a GC copy here is unrooted (the table holds a bare char*,
     * invisible to the collector), so the next collection freed
     * it and the strcmp on the following exec read freed heap --
     * heap-use-after-free, reproduced under ASan with gc() between
     * two identical INSERTs; on Windows this was the Ledger
     * 0xC0000005 (seed inserts + auto-GC + heap reuse). */
    free(n3g_sqlite_table[slot].cached_sql);
    n3g_sqlite_table[slot].cached_sql=NULL;
}
N3G_COLD N3GValue n3g_try_sqlite_close(N3GValue handle_v){
    if(!n3g_sqlite_ready())
        return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
    int slot=n3g_sqlite_handle_slot(handle_v);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    n3g_sqlite_cache_clear(slot);
    if(n3g_sqlite_api.close)
        n3g_sqlite_api.close(n3g_sqlite_table[slot].db);
    n3g_sqlite_table[slot].db=NULL;
    n3g_sqlite_table[slot].used=0;
    n3g_sqlite_table[slot].gen+=1;
    return n3g_io_result(1,n3g_nil(),NULL);
}

/* Validate + bind params. Returns NULL on success, error code else.
 * Every value is bound; SQL text is never built from values. */
N3G_COLD const char* n3g_sqlite_bind(n3g_sqlite3_stmt* stmt,
                                     N3GValue params){
    if(params.kind!=N3G_LIST)return "invalid_params";
    if(params.as.list->len>N3G_SQLITE_MAX_PARAMS)return "invalid_params";
    int expected=n3g_sqlite_api.bind_parameter_count(stmt);
    if(expected!=(int)params.as.list->len)return "invalid_params";
    void* transient=(void*)(intptr_t)-1; /* SQLITE_TRANSIENT */
    for(size_t i=0;i<params.as.list->len;++i){
        N3GValue v=params.as.list->data[i];
        int at=(int)i+1,rc;
        switch(v.kind){
        case N3G_NIL:
            rc=n3g_sqlite_api.bind_null(stmt,at);break;
        case N3G_BOOLEAN:
            rc=n3g_sqlite_api.bind_int64(stmt,at,v.as.boolean?1:0);break;
        case N3G_NUMBER:
            if(floor(v.as.number)==v.as.number&&
               fabs(v.as.number)<=9007199254740991.0)
                rc=n3g_sqlite_api.bind_int64(stmt,at,(long long)v.as.number);
            else
                rc=n3g_sqlite_api.bind_double(stmt,at,v.as.number);
            break;
        case N3G_STRING:
            rc=n3g_sqlite_api.bind_text(stmt,at,n3g_str_flat_c(v.as.str),
                                        (int)n3g_str_len_c(v.as.str),transient);
            break;
        case N3G_LIST: {
            size_t n=v.as.list->len;
            if(n>N3G_SQLITE_MAX_BLOB)return "invalid_params";
            unsigned char* bytes=(unsigned char*)n3g_malloc(n?n:1);
            for(size_t j=0;j<n;++j){
                N3GValue b=v.as.list->data[j];
                if(b.kind!=N3G_NUMBER||floor(b.as.number)!=b.as.number||
                   b.as.number<0||b.as.number>255)
                    return "invalid_params";
                bytes[j]=(unsigned char)b.as.number;
            }
            rc=n3g_sqlite_api.bind_blob(stmt,at,bytes,(int)n,transient);
            break;
        }
        default:
            return "invalid_params";
        }
        if(rc!=N3G_SQLITE_OK)return "sqlite_error";
    }
    return NULL;
}

/* Prepare exactly one statement. On success *stmt_out set (may be
 * NULL for empty SQL); trailing non-space SQL is an error here. */
N3G_COLD N3GValue n3g_sqlite_prepare(n3g_sqlite3* db,const char* sql,
                                     n3g_sqlite3_stmt** stmt_out){
    *stmt_out=NULL;
    if(strlen(sql)>N3G_SQLITE_MAX_SQL)
        return n3g_io_result(0,n3g_nil(),"invalid_sql");
    const char* tail=NULL;
    int rc=n3g_sqlite_api.prepare_v2(db,sql,-1,stmt_out,&tail);
    if(rc!=N3G_SQLITE_OK){
        if(*stmt_out)n3g_sqlite_api.finalize(*stmt_out);
        *stmt_out=NULL;
        return n3g_sqlite_error(db,"prepare failed");
    }
    if(tail){
        while(*tail==' '||*tail=='\t'||*tail=='\n'||*tail=='\r'||*tail==';')
            tail++;
        if(*tail){
            if(*stmt_out)n3g_sqlite_api.finalize(*stmt_out);
            *stmt_out=NULL;
            return n3g_io_result(0,n3g_nil(),"sqlite_multiple_statements");
        }
    }
    return n3g_io_result(1,n3g_nil(),NULL);
}

N3G_COLD N3GValue n3g_try_sqlite_exec(N3GValue handle_v,const char* sql,
                                      N3GValue params){
    if(!n3g_sqlite_ready())
        return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
    int slot=n3g_sqlite_handle_slot(handle_v);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    if(params.kind!=N3G_LIST)
        return n3g_io_result(0,n3g_nil(),"invalid_params");
    if(strlen(sql)>N3G_SQLITE_MAX_SQL)
        return n3g_io_result(0,n3g_nil(),"invalid_sql");
    n3g_sqlite3* db=n3g_sqlite_table[slot].db;
    if(params.as.list->len==0){
        n3g_sqlite_cache_clear(slot);
        /* No values to bind: run the whole script (DDL,
         * BEGIN/COMMIT/ROLLBACK, several statements) one prepared
         * statement at a time, NOT via sqlite3_exec. sqlite3_exec
         * binds NULL to every placeholder it finds, so a parameter
         * list that is short by mistake (the common misalignment)
         * silently inserted NULL rows and reported ok. Preparing
         * each statement lets bind_parameter_count reject any
         * placeholder as invalid_params before that statement runs,
         * exactly like the parameterized path and sqlite_query.
         * Statements run in order, so a script may create a table
         * and then use it; if a later statement is rejected or
         * fails, earlier ones have already run (same partial-script
         * semantics sqlite3_exec had on error). */
        const char* rest=sql;
        for(;;){
            while(*rest==' '||*rest=='\t'||*rest=='\n'||*rest=='\r'||
                  *rest==';')
                rest++;
            if(!*rest)break;
            n3g_sqlite3_stmt* stmt=NULL;
            const char* tail=NULL;
            int rc=n3g_sqlite_api.prepare_v2(db,rest,-1,&stmt,&tail);
            if(rc!=N3G_SQLITE_OK){
                if(stmt)n3g_sqlite_api.finalize(stmt);
                return n3g_sqlite_error(db,"exec failed");
            }
            if(stmt){
                if(n3g_sqlite_api.bind_parameter_count(stmt)!=0){
                    n3g_sqlite_api.finalize(stmt);
                    return n3g_io_result(0,n3g_nil(),"invalid_params");
                }
                do{ rc=n3g_sqlite_api.step(stmt); }
                while(rc==N3G_SQLITE_ROW);
                n3g_sqlite_api.finalize(stmt);
                if(rc!=N3G_SQLITE_DONE)
                    return n3g_sqlite_error(db,"exec failed");
            }
            if(!tail||tail<=rest)break;
            rest=tail;
        }
    }else{
        n3g_sqlite3_stmt* stmt=NULL;
        if(n3g_sqlite_table[slot].cached_stmt&&
           n3g_sqlite_table[slot].cached_sql&&
           !strcmp(n3g_sqlite_table[slot].cached_sql,sql)){
            stmt=n3g_sqlite_table[slot].cached_stmt;
            n3g_sqlite_api.reset(stmt);
            n3g_sqlite_api.clear_bindings(stmt);
        }else{
            n3g_sqlite_cache_clear(slot);
            N3GValue prepared=n3g_sqlite_prepare(db,sql,&stmt);
            if(!n3g_get(prepared,n3g_str("ok")).as.boolean)
                return prepared;
            if(!stmt)return n3g_io_result(0,n3g_nil(),"invalid_sql");
            /* Pack-owned copy (malloc), not n3g_copy: see
             * n3g_sqlite_cache_clear. On allocation failure the
             * statement is finalized and the exec fails defined,
             * never cached with a dangling or missing key. */
            size_t sql_len=strlen(sql)+1;
            char* sql_copy=(char*)malloc(sql_len);
            if(!sql_copy){
                n3g_sqlite_api.finalize(stmt);
                return n3g_io_result(0,n3g_nil(),"out_of_memory");
            }
            memcpy(sql_copy,sql,sql_len);
            n3g_sqlite_table[slot].cached_stmt=stmt;
            n3g_sqlite_table[slot].cached_sql=sql_copy;
        }
        const char* bind_error=n3g_sqlite_bind(stmt,params);
        if(bind_error){
            n3g_sqlite_api.reset(stmt);
            if(!strcmp(bind_error,"sqlite_error"))
                return n3g_sqlite_error(db,"bind failed");
            return n3g_io_result(0,n3g_nil(),bind_error);
        }
        int rc;
        do{ rc=n3g_sqlite_api.step(stmt); }while(rc==N3G_SQLITE_ROW);
        n3g_sqlite_api.reset(stmt);
        if(rc!=N3G_SQLITE_DONE)
            return n3g_sqlite_error(db,"exec failed");
    }
    N3GValue value=n3g_map();
    n3g_set(value,n3g_str("changes"),
            n3g_num((double)n3g_sqlite_api.changes(db)));
    n3g_set(value,n3g_str("last_insert_rowid"),
            n3g_num((double)n3g_sqlite_api.last_insert_rowid(db)));
    return n3g_io_result(1,value,NULL);
}

N3G_COLD N3GValue n3g_try_sqlite_query(N3GValue handle_v,const char* sql,
                                       N3GValue params){
    if(!n3g_sqlite_ready())
        return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
    int slot=n3g_sqlite_handle_slot(handle_v);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    if(params.kind!=N3G_LIST)
        return n3g_io_result(0,n3g_nil(),"invalid_params");
    n3g_sqlite3* db=n3g_sqlite_table[slot].db;
    n3g_sqlite3_stmt* stmt=NULL;
    N3GValue prepared=n3g_sqlite_prepare(db,sql,&stmt);
    if(!n3g_get(prepared,n3g_str("ok")).as.boolean)return prepared;
    if(!stmt)return n3g_io_result(0,n3g_nil(),"invalid_sql");
    const char* bind_error=n3g_sqlite_bind(stmt,params);
    if(bind_error){
        n3g_sqlite_api.finalize(stmt);
        if(!strcmp(bind_error,"sqlite_error"))
            return n3g_sqlite_error(db,"bind failed");
        return n3g_io_result(0,n3g_nil(),bind_error);
    }
    int cols=n3g_sqlite_api.column_count(stmt);
    if(cols>N3G_SQLITE_MAX_COLS){
        n3g_sqlite_api.finalize(stmt);
        return n3g_io_result(0,n3g_nil(),"sqlite_too_many_columns");
    }
    N3GValue rows=n3g_list();
    const char* error=NULL;
    for(;;){
        int rc=n3g_sqlite_api.step(stmt);
        if(rc==N3G_SQLITE_DONE)break;
        if(rc!=N3G_SQLITE_ROW){
            n3g_sqlite_api.finalize(stmt);
            return n3g_sqlite_error(db,"query failed");
        }
        if(rows.as.list->len>=N3G_SQLITE_MAX_ROWS){
            error="sqlite_too_many_rows";break;
        }
        N3GValue row=n3g_map();
        for(int c=0;c<cols&&!error;++c){
            const char* name=n3g_sqlite_api.column_name(stmt,c);
            if(!name)name="?";
            N3GValue cell=n3g_nil();
            switch(n3g_sqlite_api.column_type(stmt,c)){
            case N3G_SQLITE_NULL:
                cell=n3g_nil();break;
            case N3G_SQLITE_INTEGER:
                cell=n3g_num((double)n3g_sqlite_api.column_int64(stmt,c));
                break;
            case N3G_SQLITE_FLOAT: {
                double d=n3g_sqlite_api.column_double(stmt,c);
                if(!isfinite(d)){error="sqlite_nonfinite";break;}
                cell=n3g_num(d);break;
            }
            case N3G_SQLITE_TEXT: {
                const unsigned char* text=
                    n3g_sqlite_api.column_text(stmt,c);
                int bytes=n3g_sqlite_api.column_bytes(stmt,c);
                if(bytes<0||(bytes>0&&!text)){error="sqlite_error";break;}
                if(bytes>0&&memchr(text,'\0',(size_t)bytes)){
                    error="sqlite_binary_text";break;
                }
                char* copy=(char*)n3g_malloc((size_t)bytes+1);
                if(bytes>0)memcpy(copy,text,(size_t)bytes);
                copy[bytes]=0;
                cell=n3g_str(copy);break;
            }
            case N3G_SQLITE_BLOB: {
                const unsigned char* blob=(const unsigned char*)
                    n3g_sqlite_api.column_blob(stmt,c);
                int bytes=n3g_sqlite_api.column_bytes(stmt,c);
                if(bytes<0||bytes>N3G_SQLITE_MAX_BLOB){
                    error="sqlite_too_many_rows";break;
                }
                cell=n3g_list();
                for(int j=0;j<bytes;++j)
                    n3g_push(cell,n3g_num(blob?blob[j]:0));
                break;
            }
            default:
                error="sqlite_error";break;
            }
            if(!error)n3g_set(row,n3g_str(n3g_copy(name)),cell);
        }
        if(error)break;
        n3g_push(rows,row);
    }
    n3g_sqlite_api.finalize(stmt);
    if(error)return n3g_io_result(0,n3g_nil(),error);
    return n3g_io_result(1,rows,NULL);
}

#endif /* NOD3_PACK_SQLITE_H */
