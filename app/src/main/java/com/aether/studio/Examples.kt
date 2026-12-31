package com.aether.studio

data class AetherExample(val title: String, val fileName: String, val code: String)

object Examples {
    val ALL = listOf(
        AetherExample(
            "محلل معجمي مكتوب بـ AETHER (Self-hosted)",
            "aether_lexer.ae",
            """fn is_ws(c: string) -> bool:
    return c == " " or c == "\t" or c == "\n"

fn is_digit(c: string) -> bool:
    return c in "0123456789"

fn is_alpha(c: string) -> bool:
    return c in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_"

fn tokenize(src: string) -> List<Map>:
    let kw = ["fn", "let", "var", "return", "if", "else", "while", "for", "in"]
    var tokens = []
    var i = 0
    while i < len(src):
        let c = src[i]
        if is_ws(c):
            i += 1
            continue
        if is_alpha(c):
            var w = ""
            while i < len(src) and (is_alpha(src[i]) or is_digit(src[i])):
                w = w + src[i]
                i += 1
            var k = "IDENT"
            if w in kw:
                k = "KW"
            push(tokens, {"kind": k, "text": w})
            continue
        if is_digit(c):
            var num = ""
            while i < len(src) and is_digit(src[i]):
                num = num + src[i]
                i += 1
            push(tokens, {"kind": "INT", "text": num})
            continue
        push(tokens, {"kind": "OP", "text": c})
        i += 1
    return tokens

fn main():
    for t in tokenize("fn add(a, b): return a + 42"):
        print(t["kind"], "->", t["text"])"""
        ),
        AetherExample(
            "حلزون رياضي (sin / cos Canvas)",
            "spiral.ae",
            """fn main():
    canvas(400, 400)
    clear("#0b1020")
    for i in 0..160:
        let angle = float(i) * 0.22
        let r = float(i) * 1.05
        let x = 200.0 + cos(angle) * r
        let y = 200.0 + sin(angle) * r
        let col = "#2dd4bf"
        if i % 3 == 0:
            col = "#c084fc"
        elif i % 3 == 1:
            col = "#f472b6"
        fill_circle(x, y, 4.5, col)
    draw_text(118, 378, "AETHER Spiral", "#e2e8f0", 20)
    present()"""
        ),
        AetherExample(
            "قواميس وإدخال تفاعلي (Maps + input)",
            "interactive.ae",
            """fn main():
    let name = input("ما اسمك؟")
    var user = {"name": name, "score": 95}
    user["city"] = "النجف"
    print(f"مرحباً {user[\"name\"]} من {user[\"city\"]}!")
    print("المفاتيح:", keys(user))
    print("هل يوجد score؟", has_key(user, "score"))"""
        ),
        AetherExample(
            "رسم هندسي (Canvas الأصلي)",
            "draw.ae",
            """# يرسم مباشرة على اللوحة المدمجة داخل التطبيق!
fn main():
    canvas(400, 400)
    clear("#0b1020")
    for i in 0..8:
        let x = 40 + i * 45
        fill_rect(x, 260 - i * 20, 32, i * 20 + 60, "#2dd4bf")
    fill_circle(110, 110, 48, "#c084fc")
    fill_circle(110, 110, 28, "#0b1020")
    draw_line(30, 340, 370, 340, "#f472b6")
    draw_text(130, 375, "AETHER Canvas!", "#e2e8f0", 22)
    present()
    print("تم الرسم على اللوحة بنجاح!")"""
        ),
        AetherExample(
            "الدوال كقيم (الأعداد الأولية)",
            "main.ae",
            """fn is_prime(n: i64) -> bool:
    if n < 2:
        return false
    var d = 2
    while d * d <= n:
        if n % d == 0:
            return false
        d += 1
    return true

fn main():
    let primes = filter(range(1, 100), is_prime)
    print("الأعداد الأولية:", primes)

    let squares = primes.map(fn(x) => x * x)
    print("عددها:", len(primes))
    print("أول 5 مربعات:", squares[0], squares[1], squares[2], squares[3], squares[4])"""
        ),
        AetherExample(
            "مرحباً بالعالم",
            "hello.ae",
            """# أول برنامج بلغة AETHER
fn greet(name: string) -> string:
    return f"مرحباً يا {name}!"

fn main():
    let names = ["سارة", "علي", "نور"]
    for name in names:
        print(greet(name))

    var total = 0
    for i in 1..11:
        total += i
    print(f"مجموع 1 إلى 10 = {total}")"""
        ),
        AetherExample(
            "الأنواع و match و struct",
            "types.ae",
            """struct Box<T>:
    value: T

enum Status:
    Ok(i64)
    Empty

fn main():
    let b = Box(42)
    let s = Ok(b.value)
    match s:
        Ok(v): print(f"نجاح! القيمة = {v}")
        Empty: print("فارغ")"""
        ),
        AetherExample(
            "دقة i64 الحقيقية (فوق حد JS)",
            "bigint.ae",
            """# AETHER Native C++20 يدعم 64-bit كاملة
fn main():
    let a = 9007199254740993
    let b = a + 1
    print(f"a     = {a}")
    print(f"a + 1 = {b}")
    print("هل تختلف القيمتان؟", a != b)"""
        ),
        AetherExample(
            "Closures (دوال تعيد دوال)",
            "closures.ae",
            """fn make_adder(n: i64) -> fn(i64) -> i64:
    return fn(x) => x + n

fn main():
    let add5 = make_adder(5)
    let add10 = make_adder(10)
    print(add5(7), add10(7))"""
        )
    )
}
