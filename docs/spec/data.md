# L1 data/text (append after L0; full: LLM_SPEC.md)
json: parse_json to_json read_json_file(p) write_json_atomic(p,v) // strict dup last-wins \u+surrogates
 depth>64 too_deep invalid_json/unsupported_byte; native parse both backends; file caps, atomic+NL
csv: parse_csv to_csv // RFC4180 subset str cells, LF join no trailing LF, invalid_csv
regex: regex_search regex_match regex_replace // .[][^]\d\D\w\W\s\S greedy *+?{n,m}|()(?:)^$ no lazy/backref/lookahead; search{start,end,text,groups}|nil $1..$9 $$ regex_limit
encoding: base64_encode base64_decode hex_encode hex_decode // result strict padded
hash: sha256 sha1 fnv1a32 // str->result hex/int[0,2^32) native both backends, unsupported_byte
schema: schema_validate schema_to_json schema_from_json // rule type|{type,required,default,min,max,values}
 ->{ok,value,error,errors:["f:problem"],repairs:[{field,problem,repair}]}
data: data_query(db,spec) data_col_ok data_col_seq data_col_frame data_col_join_groupby data_col_get data_col_close data_col_from_list data_dict_encode/decode data_groupby_agg data_agg_rows
 data_join_lookup // order_by/group_by LISTS order_desc bool unknown/wrong=invalid_spec
bytes: byte_value byte_char bytes_of string_of_bytes is_byte_list read_bytes_file write_bytes_file
 result_ok result_err type_code // 0nil1num2bool3str4list5map6fn7record
idiom-extra: pairs_sort_by_key extend_list diff_keys col group_sum group_count
 schema_of schema_check report_kv report_rows report_table stats_line
text-extra: repeat_str pad_left pad_right; list-extra: contains_value count_value
test: test_suite test_assert test_assert_eq test_assert_near test_summary test_exit // 0/1
