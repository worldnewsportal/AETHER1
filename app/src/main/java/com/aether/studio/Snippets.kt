package com.aether.studio

data class CodeSnippet(val title: String, val code: String)

object Snippets {
    val ALL = listOf(
        CodeSnippet("دالة جديدة (fn)", "fn my_func(x: i64) -> i64:\n    return x * 2\n"),
        CodeSnippet("هيكل (struct + method)", "struct Item:\n    name: string\n    value: i64\n\n    fn show(self):\n        print(f\"{self.name}: {self.value}\")\n"),
        CodeSnippet("تعداد و match", "enum Result:\n    Ok(i64)\n    Err(string)\n\nmatch r:\n    Ok(v): print(v)\n    Err(e): print(e)\n"),
        CodeSnippet("حلقة for على نطاق", "for i in 0..10:\n    print(i)\n"),
        CodeSnippet("قاموس JSON", "let data = {\"key\": \"value\", \"num\": 42}\nlet raw = json_stringify(data)\nprint(raw)\n"),
        CodeSnippet("رسم Canvas", "canvas(400, 400)\nclear(\"#0b1020\")\nfill_circle(200, 200, 60, \"#2dd4bf\")\npresent()\n"),
        CodeSnippet("Result / Option (safe_div)", "fn safe_div(a: i64, b: i64) -> Map:\n    if b == 0:\n        return err(\"division by zero\")\n    return ok(a / b)\n"),
        CodeSnippet("Ownership move()", "let owned = move(data)\n")
    )
}
