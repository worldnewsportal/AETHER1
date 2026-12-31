# AETHER Standalone (C++20)

نسخة مستقلة تماماً من لغة **AETHER** تعمل كملف تنفيذي أصلي (`aether`) بدون الحاجة إلى Node.js أو TypeScript أو متصفح.

## المكونات
- `aether.cpp` — المحرك الكامل بدون أي مكتبات خارجية: Lexer، Parser، Bytecode Compiler، Stack VM، Builtins، Disassembler، و REPL تفاعلي.
- `aether` — الملف التنفيذي الجاهز لنظام Linux x86-64 (حجمه ~284 KB).
- `hello.ae` — برنامج تجريبي يشمل النصوص العربية، الدوال، الـ Closures، `struct`، `enum`، `match`، واختبار دقة `i64` الحقيقية.
- `Makefile` — لإعادة البناء بسهولة.

## الاستخدام
```sh
# تشغيل ملف AETHER
./aether hello.ae

# تشغيل كود مباشر
./aether -c 'print(2 ** 10)'

# عرض الـ Bytecode المترجم
./aether --disasm hello.ae

# بدء الوضع التفاعلي (REPL)
./aether
```

## إعادة البناء على أي نظام (Linux / macOS / Windows)
```sh
make
# أو مباشرة:
g++ -std=c++20 -O2 aether.cpp -o aether
```

## ما الذي تغيّر عن نسخة المتصفح؟
- **مستقلة عن Node.js و JavaScript:** تعمل مباشرة كبرنامج أصلي على نظام التشغيل.
- **أعداد `i64` حقيقية 64-bit:** بدون حد JavaScript ($\pm 2^{53}$).
- **بداية سريعة وذاكرة مستقلة:** تعتمد على C++20 `shared_ptr` والـ Bytecode VM.
- **ملاحظة:** هذه النسخة لا تتضمن دوال الرسم (`canvas`, `fill_rect`, إلخ) الخاصة باستوديو المتصفح، وتركز على اللغة نفسها وبرامج الطرفية (CLI)، مع قابلية التطوير لإضافة Backend يولّد كود آلة مباشر أو الاستضافة الذاتية لاحقاً.
