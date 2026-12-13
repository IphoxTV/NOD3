# textkit 1.0.0

ASCII text helpers, pure NOD3, no dependencies.

```nod3
import "pkg:textkit";
tk_slug("Hello, World! 2026")   // "hello-world-2026"
tk_truncate("hello world", 8)   // "hello..."
tk_wrap("the quick brown fox", 10)  // ["the quick", "brown fox"]
tk_initials("ada lovelace")     // "AL"
tk_title("the quick BROWN fox") // "The Quick Brown Fox"
tk_pad_center("hi", 6)          // "  hi  "
```

Byte-string semantics: lengths are bytes, case folding ASCII-only.
Test: `python3 tools/nod3.py run libs/textkit/test.n3`.
