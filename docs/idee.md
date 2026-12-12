# Idee batch mini-spec (import only what you use)
kit: url_encode/url_decode, hmac_sha256(key,msg)->hex,
  uuid_from_bytes(list16), ini_parse, template_render(tpl,data)
  ({{k}} escaped, {{{k}}} raw, missing=missing_key:k),
  stats_summary(list), set_of/set_has, queue_new/push/pop/len.
  All fallible -> result map. Entropy is caller-supplied data.
schema: schema_validate(schema,data)->{ok,value,error,repairs[]},
  schema_to_json/schema_from_json. Rule: "int|num|str|bool|list|map"
  or {type,required,default,min,max}. Unknown fields reported.
exact: exact_parse(str)->result, exact_format, exact_add/sub/mul/cmp,
  exact_neg. Exact decimal, arbitrary digits, no float error.
ui: ui_node(kind,x,y,w,h), ui_color, ui_label(node,text,id),
  ui_render(nodes,bg list)->result draw commands, ui_hit(nodes,x,y).
zone: zone_fixed(offset_min), zone_eu(), zone_offset_min(z,epoch),
  zone_local(z,epoch)->{civil,offset_min}.
tool: python3 tools/nod3fmt.py file.n3 [--write|--docs]
Example: examples/general/idee_demo.n3 (verified output in tests).
