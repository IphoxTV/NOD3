# L1 db/sqlite (append after L0; full: LLM_SPEC.md; caps: agent.md)
try_sqlite_available() try_sqlite_open(p) try_sqlite_exec(h,sql,params) try_sqlite_query(h,sql,params)
try_sqlite_close(h) // both backends (PE64 emulator-verified); bound params; ATTACH/VACUUM INTO/load_extension=sqlite_not_authorized
sqlite: sqlite_available sqlite_open sqlite_exec sqlite_query sqlite_close sqlite_begin/commit/rollback sqlite_version
db: db_open db_create_table db_insert db_select db_update db_delete db_count db_tables db_save
 db_begin db_commit db_rollback // tabular atomic NOT SQLite, where_value bound
