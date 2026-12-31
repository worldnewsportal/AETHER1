package com.aether.studio

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.content.pm.PackageManager
import android.os.Bundle
import android.text.Editable
import android.text.TextWatcher
import android.view.View
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors

class MainActivity : AppCompatActivity() {

    private lateinit var tvSubtitle: TextView
    private lateinit var tvLineNumbers: TextView
    private lateinit var etCode: EditText
    private lateinit var tvOutput: TextView
    private lateinit var tvDebug: TextView
    private lateinit var tvProblems: TextView
    private lateinit var tvInspector: TextView
    private lateinit var aetherCanvas: AetherCanvasView
    private lateinit var tabsContainer: LinearLayout

    private lateinit var panelEditor: View
    private lateinit var panelOutput: View
    private lateinit var panelCanvas: View
    private lateinit var panelDebug: View
    private lateinit var panelProblems: View
    private lateinit var panelInspector: View
    private lateinit var symbolBar: View
    private lateinit var suggestScroll: View
    private lateinit var suggestContainer: LinearLayout

    private val executor = Executors.newSingleThreadExecutor()
    private val files = linkedMapOf<String, String>()
    private var activeFile = "main.ae"
    private lateinit var rootProjectsDir: File
    private lateinit var projectDir: File
    private var currentProjectName = "default"
    private var editorFontSp = 14f

    private var suppressWatch = false
    private val undoStack = ArrayDeque<String>()
    private val redoStack = ArrayDeque<String>()
    private var lastSnapshot = ""
    private var lastErrorLine = 0

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        val prefs = getSharedPreferences("aether_studio", MODE_PRIVATE)
        currentProjectName = prefs.getString("project", "default") ?: "default"
        editorFontSp = prefs.getFloat("font_sp", 14f)
        rootProjectsDir = File(filesDir, "aether_projects").apply { mkdirs() }
        projectDir = File(rootProjectsDir, currentProjectName).apply { mkdirs() }
        AetherEngine.inputHandler = { prompt -> promptUserInput(prompt) }

        bindViews()
        loadProjectFiles()
        applyFontSize(editorFontSp)
        applySavedTheme(prefs.getInt("theme_idx", 0))
        setupEditor()
        setupToolbar()
        setupSymbolBar()
        setupBottomNav()
        populateInspector()
        renderTabs()
        switchFile(activeFile)
        switchPanel("code")
    }

    private fun bindViews() {
        tvSubtitle = findViewById(R.id.tvSubtitle)
        tvLineNumbers = findViewById(R.id.tvLineNumbers)
        etCode = findViewById(R.id.etCode)
        tvOutput = findViewById(R.id.tvOutput)
        tvDebug = findViewById(R.id.tvDebug)
        tvProblems = findViewById(R.id.tvProblems)
        tvInspector = findViewById(R.id.tvInspector)
        aetherCanvas = findViewById(R.id.aetherCanvas)
        tabsContainer = findViewById(R.id.tabsContainer)

        panelEditor = findViewById(R.id.panelEditor)
        panelOutput = findViewById(R.id.panelOutput)
        panelCanvas = findViewById(R.id.panelCanvas)
        panelDebug = findViewById(R.id.panelDebug)
        panelProblems = findViewById(R.id.panelProblems)
        panelInspector = findViewById(R.id.panelInspector)
        symbolBar = findViewById(R.id.symbolBar)
        suggestScroll = findViewById(R.id.suggestScroll)
        suggestContainer = findViewById(R.id.suggestContainer)
    }

    private fun loadProjectFiles() {
        val existing = projectDir.listFiles { f -> f.isFile && f.name.endsWith(".ae") }
        if (existing.isNullOrEmpty()) {
            val first = Examples.ALL.first()
            files[first.fileName] = first.code
            File(projectDir, first.fileName).writeText(first.code)
            activeFile = first.fileName
        } else {
            existing.sortedBy { it.name }.forEach { f ->
                files[f.name] = f.readText()
            }
            activeFile = if (files.containsKey("main.ae")) "main.ae" else files.keys.first()
        }
    }

    private fun saveCurrentFile(silent: Boolean = true) {
        val code = etCode.text.toString()
        files[activeFile] = code
        File(projectDir, activeFile).writeText(code)
        if (!silent) toast("تم الحفظ: $activeFile")
    }

    private fun renderTabs() {
        tabsContainer.removeAllViews()
        for (name in files.keys) {
            val chip = TextView(this).apply {
                text = "📄 $name"
                textSize = 12.5f
                setPadding(24, 10, 24, 10)
                setBackgroundResource(R.drawable.bg_tab_chip)
                setTextColor(
                    ContextCompat.getColor(
                        context,
                        if (name == activeFile) R.color.text_primary else R.color.text_muted
                    )
                )
                setOnClickListener {
                    saveCurrentFile()
                    switchFile(name)
                }
                setOnLongClickListener {
                    if (files.size > 1) confirmDeleteFile(name)
                    true
                }
            }
            val lp = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).apply { marginEnd = 10 }
            tabsContainer.addView(chip, lp)
        }

        val addBtn = TextView(this).apply {
            text = "＋"
            textSize = 17f
            setPadding(20, 6, 20, 6)
            setTextColor(ContextCompat.getColor(context, R.color.text_dim))
            setOnClickListener { showNewFileDialog() }
        }
        tabsContainer.addView(addBtn)
    }

    private fun switchFile(name: String) {
        activeFile = name
        tvSubtitle.text = if (name == "main.ae") "الدوال كقيم" else name
        suppressWatch = true
        val content = files[name] ?: ""
        etCode.setText(content)
        AetherHighlighter.apply(etCode.text)
        updateLineNumbers(content)
        suppressWatch = false
        lastSnapshot = content
        undoStack.clear()
        redoStack.clear()
        renderTabs()
    }

    private fun applyFontSize(editorFontSp)
        applySavedTheme(prefs.getInt("theme_idx", 0))
        setupEditor() {
        etCode.addTextChangedListener(object : TextWatcher {
            private var insertedNewlineAt = -1
            private var autoIndentStr = ""
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {
                insertedNewlineAt = -1
                autoIndentStr = ""
            }
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                if (suppressWatch || s == null) return
                if (count == 1 && before == 0 && start < s.length && s[start] == '\n') {
                    val lineStart = s.lastIndexOf('\n', (start - 1).coerceAtLeast(0)) + 1
                    val prevLine = s.subSequence(if (start == 0) 0 else lineStart, start).toString()
                    val leading = prevLine.takeWhile { it == ' ' }
                    val trimmed = prevLine.trimEnd()
                    autoIndentStr = if (trimmed.endsWith(":")) "$leading    " else leading
                    if (autoIndentStr.isNotEmpty()) insertedNewlineAt = start + 1
                }
            }
            override fun afterTextChanged(s: Editable?) {
                if (suppressWatch || s == null) return
                val cur = s.toString()
                if (cur != lastSnapshot) {
                    undoStack.addLast(lastSnapshot)
                    if (undoStack.size > 60) undoStack.removeFirst()
                    redoStack.clear()
                    lastSnapshot = cur
                }
                suppressWatch = true
                val selStart = etCode.selectionStart
                val selEnd = etCode.selectionEnd
                if (insertedNewlineAt in 0..s.length && autoIndentStr.isNotEmpty()) {
                    val pos = insertedNewlineAt
                    val ind = autoIndentStr
                    insertedNewlineAt = -1
                    autoIndentStr = ""
                    s.insert(pos, ind)
                    AetherHighlighter.apply(s)
                    etCode.setSelection((pos + ind.length).coerceAtMost(s.length))
                } else {
                    AetherHighlighter.apply(s)
                    if (selStart >= 0 && selEnd <= s.length) etCode.setSelection(selStart, selEnd)
                }
                suppressWatch = false
                updateLineNumbers(cur)
                files[activeFile] = cur
                updateAutocomplete(s)
            }
        })
    }

    private fun updateLineNumbers(text: String) {
        val count = text.count { it == '\n' } + 1
        val sb = StringBuilder()
        for (i in 1..count) {
            if (i > 1) sb.append('\n')
            sb.append(i)
        }
        tvLineNumbers.text = sb.toString()
    }

    private fun setupToolbar() {
        findViewById<View>(R.id.btnRun).setOnClickListener { runProgram(false) }
        findViewById<View>(R.id.btnDebug).setOnClickListener { runProgram(true) }
        findViewById<View>(R.id.btnSave).setOnClickListener { saveCurrentFile(false) }
        findViewById<View>(R.id.btnExamples).setOnClickListener { showExamplesDialog() }
        findViewById<View>(R.id.btnFiles).setOnClickListener { showFilesDialog() }
        findViewById<View>(R.id.btnShare).setOnClickListener { shareCode() }
        findViewById<View>(R.id.btnMore).setOnClickListener { showMoreMenu() }
        findViewById<View>(R.id.btnClearOut).setOnClickListener { tvOutput.text = "" }
        findViewById<View>(R.id.btnCopyDebug).setOnClickListener {
            val cb = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            cb.setPrimaryClip(ClipData.newPlainText("AETHER Debug", tvDebug.text.toString()))
            toast("تم نسخ المصحح / كود C")
        }
        findViewById<View>(R.id.btnCopyOut).setOnClickListener {
            val cb = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            cb.setPrimaryClip(ClipData.newPlainText("AETHER Output", tvOutput.text.toString()))
            toast("تم نسخ المخرجات")
        }
        tvProblems.setOnClickListener {
            if (lastErrorLine > 0) jumpToLine(lastErrorLine)
        }
        findViewById<View>(R.id.btnRunTermux).setOnClickListener { runInTermux() }
        findViewById<View>(R.id.btnCanvasTermux).setOnClickListener { runInTermux() }
    }

    private fun setupSymbolBar() {
        fun insert(text: String, cursorOffset: Int = text.length) {
            val start = etCode.selectionStart.coerceAtLeast(0)
            val end = etCode.selectionEnd.coerceAtLeast(0)
            etCode.text.replace(minOf(start, end), maxOf(start, end), text)
            val pos = (minOf(start, end) + cursorOffset).coerceIn(0, etCode.text.length)
            etCode.setSelection(pos)
            etCode.requestFocus()
        }

        findViewById<View>(R.id.kUndo).setOnClickListener {
            if (undoStack.isNotEmpty()) {
                val prev = undoStack.removeLast()
                redoStack.addLast(etCode.text.toString())
                suppressWatch = true
                etCode.setText(prev)
                AetherHighlighter.apply(etCode.text)
                updateLineNumbers(prev)
                suppressWatch = false
                lastSnapshot = prev
            }
        }
        findViewById<View>(R.id.kRedo).setOnClickListener {
            if (redoStack.isNotEmpty()) {
                val next = redoStack.removeLast()
                undoStack.addLast(etCode.text.toString())
                suppressWatch = true
                etCode.setText(next)
                AetherHighlighter.apply(etCode.text)
                updateLineNumbers(next)
                suppressWatch = false
                lastSnapshot = next
            }
        }
        findViewById<View>(R.id.kTab).setOnClickListener { insert("    ") }
        findViewById<View>(R.id.kColon).setOnClickListener { insert(":") }
        findViewById<View>(R.id.kParen).setOnClickListener { insert("()", 1) }
        findViewById<View>(R.id.kQuote).setOnClickListener { insert("\"\"", 1) }
        findViewById<View>(R.id.kBracket).setOnClickListener { insert("[]", 1) }
        findViewById<View>(R.id.kEq).setOnClickListener { insert(" = ") }
        findViewById<View>(R.id.kArrow).setOnClickListener { insert(" -> ") }
    }

    private fun setupBottomNav() {
        findViewById<View>(R.id.navCode).setOnClickListener { switchPanel("code") }
        findViewById<View>(R.id.navOutput).setOnClickListener { switchPanel("output") }
        findViewById<View>(R.id.navCanvas).setOnClickListener { switchPanel("canvas") }
        findViewById<View>(R.id.navDebug).setOnClickListener { switchPanel("debug") }
        findViewById<View>(R.id.navProblems).setOnClickListener { switchPanel("problems") }
        findViewById<View>(R.id.navInspector).setOnClickListener { switchPanel("inspector") }
    }

    private fun switchPanel(name: String) {
        panelEditor.visibility = if (name == "code") View.VISIBLE else View.GONE
        panelOutput.visibility = if (name == "output") View.VISIBLE else View.GONE
        panelCanvas.visibility = if (name == "canvas") View.VISIBLE else View.GONE
        panelDebug.visibility = if (name == "debug") View.VISIBLE else View.GONE
        panelProblems.visibility = if (name == "problems") View.VISIBLE else View.GONE
        panelInspector.visibility = if (name == "inspector") View.VISIBLE else View.GONE
        symbolBar.visibility = if (name == "code") View.VISIBLE else View.GONE
        if (name != "code") suggestScroll.visibility = View.GONE

        val teal = ContextCompat.getColor(this, R.color.teal)
        val muted = ContextCompat.getColor(this, R.color.text_muted)
        val map = mapOf(
            "code" to R.id.lblCode,
            "output" to R.id.lblOutput,
            "canvas" to R.id.lblCanvas,
            "debug" to R.id.lblDebug,
            "problems" to R.id.lblProblems,
            "inspector" to R.id.lblInspector
        )
        for ((k, id) in map) {
            findViewById<TextView>(id).setTextColor(if (k == name) teal else muted)
        }
    }

    private fun runProgram(disasm: Boolean) {
        saveCurrentFile()
        val code = etCode.text.toString()
        if (disasm) {
            tvDebug.text = "جاري ترجمة الـ Bytecode..."
            switchPanel("debug")
        } else {
            tvOutput.setTextColor(ContextCompat.getColor(this, R.color.text_dim))
            tvOutput.text = "جاري التشغيل عبر محرك AETHER الأصلي (C++20)..."
            switchPanel("output")
        }

        executor.execute {
            val start = System.currentTimeMillis()
            val res = AetherEngine.run(code, projectDir.absolutePath, disasm)
            val ms = System.currentTimeMillis() - start
            runOnUiThread {
                if (res.status == 0) {
                    lastErrorLine = 0
                    tvProblems.setTextColor(ContextCompat.getColor(this, R.color.green))
                    tvProblems.text = "✓ لا توجد أخطاء في $activeFile ($ms ms)"
                    if (disasm) {
                        tvDebug.text = res.output.ifBlank { "(bytecode فارغ)" }
                    } else {
                        tvOutput.setTextColor(ContextCompat.getColor(this, R.color.green))
                        tvOutput.text = res.output.ifBlank { "(انتهى البرنامج بدون مخرجات — $ms ms)" }
                        if (res.canvasCommands.isNotEmpty()) {
                            aetherCanvas.setCommands(res.canvasCommands)
                            switchPanel("canvas")
                        }
                    }
                } else {
                    val kind = if (res.status == 1) "خطأ ترجمة" else "خطأ تشغيل"
                    val loc = if (res.line > 0) " (السطر ${res.line})" else ""
                    val msg = "$kind$loc:\n${res.error}"
                    lastErrorLine = res.line
                    tvProblems.setTextColor(ContextCompat.getColor(this, R.color.red))
                    tvProblems.text = if (res.line > 0) "$msg\n\n(اضغط هنا للانتقال إلى السطر ${res.line})" else msg
                    if (disasm) {
                        tvDebug.text = msg
                    } else {
                        tvOutput.setTextColor(ContextCompat.getColor(this, R.color.red))
                        tvOutput.text = (if (res.output.isNotBlank()) res.output + "\n" else "") + msg
                    }
                }
            }
        }
    }

    private fun runInTermux() {
        saveCurrentFile()
        val installed = try {
            packageManager.getPackageInfo("com.termux", 0)
            true
        } catch (_: PackageManager.NameNotFoundException) {
            false
        }
        if (!installed) {
            AlertDialog.Builder(this)
                .setTitle("Termux غير مثبت")
                .setMessage(
                    "محرك AETHER الأصلي مدمج بالفعل داخل التطبيق ويعمل مباشرة بدون Termux!\n\n" +
                    "وإذا أردت أيضاً تشغيل الملفات في طرفية خارجية، ثبّت Termux من F-Droid وفعّل:\n" +
                    "allow-external-apps = true\n" +
                    "داخل ~/.termux/termux.properties"
                )
                .setPositiveButton("حسناً", null)
                .show()
            return
        }
        try {
            val filePath = File(projectDir, activeFile).absolutePath
            val intent = Intent("com.termux.RUN_COMMAND").apply {
                setClassName("com.termux", "com.termux.app.RunCommandService")
                putExtra("com.termux.RUN_COMMAND_PATH", "/data/data/com.termux/files/usr/bin/bash")
                putExtra(
                    "com.termux.RUN_COMMAND_ARGUMENTS",
                    arrayOf("-lc", "echo '=== Running $activeFile in Termux ==='; if command -v aether >/dev/null; then aether '$filePath'; else echo 'Install aether CLI or run inside AETHER Studio directly'; fi; read -p 'Enter...'")
                )
                putExtra("com.termux.RUN_COMMAND_BACKGROUND", false)
            }
            startService(intent)
            toast("تم إرسال الأمر إلى Termux")
        } catch (e: Exception) {
            toast("تعذر الاتصال بـ Termux: ${e.message}")
        }
    }

    private fun showExamplesDialog() {
        val names = Examples.ALL.map { it.title }.toTypedArray()
        AlertDialog.Builder(this)
            .setTitle("أمثلة AETHER الجاهزة")
            .setItems(names) { _, which ->
                val ex = Examples.ALL[which]
                files[ex.fileName] = ex.code
                File(projectDir, ex.fileName).writeText(ex.code)
                switchFile(ex.fileName)
                tvSubtitle.text = ex.title
                switchPanel("code")
            }
            .show()
    }

    private fun showFilesDialog() {
        val list = files.keys.toTypedArray()
        AlertDialog.Builder(this)
            .setTitle("ملفات المشروع")
            .setItems(list) { _, which ->
                saveCurrentFile()
                switchFile(list[which])
                switchPanel("code")
            }
            .setPositiveButton("ملف جديد") { _, _ -> showNewFileDialog() }
            .setNegativeButton("إغلاق", null)
            .show()
    }

    private fun showNewFileDialog() {
        val input = EditText(this).apply { hint = "app.ae" }
        AlertDialog.Builder(this)
            .setTitle("إنشاء ملف .ae جديد")
            .setView(input)
            .setPositiveButton("إنشاء") { _, _ ->
                var name = input.text.toString().trim()
                if (name.isEmpty()) return@setPositiveButton
                if (!name.endsWith(".ae")) name += ".ae"
                if (!files.containsKey(name)) {
                    files[name] = "fn main():\n    print(\"مرحباً من $name\")\n"
                    File(projectDir, name).writeText(files[name]!!)
                }
                switchFile(name)
                switchPanel("code")
            }
            .setNegativeButton("إلغاء", null)
            .show()
    }

    private fun confirmDeleteFile(name: String) {
        AlertDialog.Builder(this)
            .setTitle("حذف $name؟")
            .setPositiveButton("حذف") { _, _ ->
                files.remove(name)
                File(projectDir, name).delete()
                switchFile(files.keys.first())
            }
            .setNegativeButton("إلغاء", null)
            .show()
    }

    private fun shareCode() {
        val send = Intent(Intent.ACTION_SEND).apply {
            type = "text/plain"
            putExtra(Intent.EXTRA_SUBJECT, activeFile)
            putExtra(Intent.EXTRA_TEXT, etCode.text.toString())
        }
        startActivity(Intent.createChooser(send, "مشاركة $activeFile"))
    }

    private fun showMoreMenu() {
        val items = arrayOf("تشغيل في Termux", "بحث / استبدال", "تنسيق الكود (Format)", "تصدير كل ملفات المشروع", "إدارة المشاريع", "تكبير الخط (A+)", "تصغير الخط (A-)", "تغيير الثيم", "توليد كود C (Emit C)", "عرض Bytecode (Disasm)", "إضافة ملف جديد", "حول AETHER Studio")
        AlertDialog.Builder(this)
            .setItems(items) { _, i ->
                when (i) {
                    0 -> runInTermux()
                    1 -> showFindReplaceDialog()
                    2 -> formatCurrentCode()
                    3 -> exportAllProject()
                    4 -> showProjectsDialog()
                    5 -> applyFontSize((editorFontSp + 1.5f).coerceAtMost(24f))
                    6 -> applyFontSize((editorFontSp - 1.5f).coerceAtLeast(10f))
                    7 -> showThemeDialog()
                    8 -> emitCCode()
                    9 -> runProgram(true)
                    10 -> showNewFileDialog()
                    11 -> AlertDialog.Builder(this)
                        .setTitle("AETHER Studio 1.7")
                        .setMessage("بيئة تطوير متكاملة للغة AETHER مع محرك C++20 أصلي مدمج (Native NDK) ودعم اختياري لـ Termux.\nدقة أعداد i64 كاملة بدون حدود JavaScript.")
                        .setPositiveButton("حسناً", null)
                        .show()
                }
            }
            .show()
    }

    private fun populateInspector() {
        tvInspector.text = """
            مرجع سريع للغة AETHER (Native C++20)

            • المتغيرات:
              let x = 10      (ثابت لا يتغير)
              var y = 0       (قابل للتعديل)

            • الدوال و Lambdas:
              fn add(a: i64, b: i64) -> i64:
                  return a + b
              let sq = fn(x) => x * x

            • الهياكل والتعدادات:
              struct Point:
                  x: i64
                  y: i64
              enum Status:
                  Ok(i64)
                  Empty
              match s:
                  Ok(v): print(v)
                  Empty: print("none")

            • الدوال المدمجة:
              print, write, input, len, push, pop, insert,
              sum, type_of, int, float, str, abs, min, max,
              sqrt, floor, ceil, round, range, rand_int,
              map, filter, reverse, sort, split, join, replace, upper, lower

            • دوال الرسم (Native Canvas):
              canvas, clear, fill_rect, fill_circle, draw_line,
              draw_text, present

            • دوال الملفات:
              read_file, write_file, append_file

            • دوال القواميس (Maps):
              keys, values, has_key, remove
              import "helper.ae"

            • دوال الوقت و JSON:
              now_ms, sleep, json_stringify, json_parse

            • دوال الرياضيات:
              sin, cos, tan, pow, log, sqrt, abs, min, max

            • المزايا التقنية:
              - محرك C++20 مدمج داخل التطبيق (libaether.so)
              - دقة كاملة لأعداد i64 (64-bit signed)
              - دعم النصوص العربية و f-strings
              - دعم اختياري للتشغيل عبر Termux
        """.trimIndent()
    }

    private fun jumpToLine(lineNum: Int) {
        val text = etCode.text.toString()
        val lines = text.split('\n')
        val targetIdx = (lineNum - 1).coerceIn(0, (lines.size - 1).coerceAtLeast(0))
        var offset = 0
        for (i in 0 until targetIdx) offset += lines[i].length + 1
        switchPanel("code")
        etCode.requestFocus()
        etCode.setSelection(offset.coerceIn(0, text.length))
    }

    private fun formatCurrentCode() {
        val raw = etCode.text.toString().replace("\r\n", "\n").replace("\t", "    ")
        val cleaned = raw.split("\n").joinToString("\n") { it.trimEnd() }.trimEnd() + "\n"
        suppressWatch = true
        etCode.setText(cleaned)
        AetherHighlighter.apply(etCode.text)
        updateLineNumbers(cleaned)
        suppressWatch = false
        lastSnapshot = cleaned
        saveCurrentFile(true)
        toast("تم تنسيق الكود")
    }

    private fun promptUserInput(prompt: String): String {
        val latch = CountDownLatch(1)
        var answer = ""
        runOnUiThread {
            val input = EditText(this).apply { hint = prompt.ifBlank { "أدخل القيمة..." } }
            AlertDialog.Builder(this)
                .setTitle(prompt.ifBlank { "إدخال" })
                .setView(input)
                .setCancelable(false)
                .setPositiveButton("إرسال") { _, _ ->
                    answer = input.text.toString()
                    latch.countDown()
                }
                .setNegativeButton("إلغاء") { _, _ ->
                    answer = ""
                    latch.countDown()
                }
                .show()
        }
        try { latch.await() } catch (_: InterruptedException) {}
        return answer
    }

    private fun showFindReplaceDialog() {
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(48, 24, 48, 0)
        }
        val etFind = EditText(this).apply { hint = "بحث عن..." }
        val etReplace = EditText(this).apply { hint = "استبدال بـ..." }
        layout.addView(etFind)
        layout.addView(etReplace)
        AlertDialog.Builder(this)
            .setTitle("بحث واستبدال")
            .setView(layout)
            .setPositiveButton("استبدال الكل") { _, _ ->
                val findStr = etFind.text.toString()
                if (findStr.isEmpty()) return@setPositiveButton
                val repStr = etReplace.text.toString()
                val cur = etCode.text.toString()
                val count = cur.split(findStr).size - 1
                if (count > 0) {
                    val updated = cur.replace(findStr, repStr)
                    suppressWatch = true
                    etCode.setText(updated)
                    AetherHighlighter.apply(etCode.text)
                    updateLineNumbers(updated)
                    suppressWatch = false
                    lastSnapshot = updated
                    toast("تم استبدال $count موضع")
                } else {
                    toast("لم يُعثر على '$findStr'")
                }
            }
            .setNegativeButton("إلغاء", null)
            .show()
    }

    private val completions = listOf(
        "fn", "let", "var", "return", "if", "elif", "else", "while", "for", "in",
        "and", "or", "not", "true", "false", "struct", "enum", "trait", "impl",
        "match", "import", "pass", "break", "continue",
        "i64", "f64", "bool", "string", "List", "Map",
        "print", "write", "input", "len", "push", "pop", "insert", "sum",
        "type_of", "int", "float", "str", "abs", "min", "max", "sqrt", "sin", "cos", "tan", "pow", "log",
        "floor", "ceil", "round", "range", "rand_int", "map", "filter",
        "reverse", "sort", "split", "join", "replace", "upper", "lower",
        "keys", "values", "has_key", "remove", "read_file", "write_file",
        "append_file", "now_ms", "sleep", "json_stringify", "json_parse",
        "canvas", "clear", "fill_rect", "fill_circle", "draw_line", "draw_text", "present"
    )

    private fun updateAutocomplete(editable: Editable) {
        val cursor = etCode.selectionStart.coerceIn(0, editable.length)
        var start = cursor
        while (start > 0 && (editable[start - 1].isLetterOrDigit() || editable[start - 1] == '_')) {
            start--
        }
        val prefix = editable.subSequence(start, cursor).toString()
        if (prefix.length < 2) {
            suggestScroll.visibility = View.GONE
            return
        }
        val matches = completions.filter { it.startsWith(prefix) && it != prefix }.take(8)
        if (matches.isEmpty()) {
            suggestScroll.visibility = View.GONE
            return
        }
        suggestContainer.removeAllViews()
        for (word in matches) {
            val chip = TextView(this).apply {
                text = word
                textSize = 12f
                setPadding(20, 6, 20, 6)
                setBackgroundResource(R.drawable.bg_tab_chip)
                setTextColor(ContextCompat.getColor(context, R.color.teal))
                setOnClickListener {
                    val cur = etCode.selectionStart.coerceIn(0, etCode.text.length)
                    var ws = cur
                    while (ws > 0 && (etCode.text[ws - 1].isLetterOrDigit() || etCode.text[ws - 1] == '_')) ws--
                    etCode.text.replace(ws, cur, word)
                    etCode.setSelection((ws + word.length).coerceAtMost(etCode.text.length))
                    suggestScroll.visibility = View.GONE
                }
            }
            val lp = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            ).apply { marginEnd = 8 }
            suggestContainer.addView(chip, lp)
        }
        suggestScroll.visibility = View.VISIBLE
    }

    private fun exportAllProject() {
        saveCurrentFile()
        val sb = StringBuilder()
        for ((name, content) in files) {
            sb.append("# ===== ").append(name).append(" =====\n")
            sb.append(content).append("\n\n")
        }
        val send = Intent(Intent.ACTION_SEND).apply {
            type = "text/plain"
            putExtra(Intent.EXTRA_SUBJECT, "AETHER Studio Project Export")
            putExtra(Intent.EXTRA_TEXT, sb.toString())
        }
        startActivity(Intent.createChooser(send, "تصدير المشروع"))
    }

    private fun applyFontSize(sp: Float) {
        editorFontSp = sp
        etCode.textSize = sp
        tvLineNumbers.textSize = sp
        getSharedPreferences("aether_studio", MODE_PRIVATE).edit().putFloat("font_sp", sp).apply()
    }

    private fun showProjectsDialog() {
        val dirs = rootProjectsDir.listFiles { f -> f.isDirectory }?.map { it.name }?.sorted()?.toMutableList() ?: mutableListOf()
        if (!dirs.contains(currentProjectName)) dirs.add(0, currentProjectName)
        val arr = dirs.toTypedArray()
        AlertDialog.Builder(this)
            .setTitle("المشاريع (الحالي: $currentProjectName)")
            .setItems(arr) { _, which ->
                saveCurrentFile()
                switchProject(arr[which])
            }
            .setPositiveButton("مشروع جديد") { _, _ ->
                val input = EditText(this).apply { hint = "my_app" }
                AlertDialog.Builder(this)
                    .setTitle("إنشاء مشروع جديد")
                    .setView(input)
                    .setPositiveButton("إنشاء") { _, _ ->
                        val name = input.text.toString().trim().replace(Regex("[^a-zA-Z0-9_\-]"), "_")
                        if (name.isNotEmpty()) {
                            saveCurrentFile()
                            switchProject(name)
                        }
                    }
                    .setNegativeButton("إلغاء", null)
                    .show()
            }
            .setNegativeButton("إغلاق", null)
            .show()
    }

    private fun switchProject(name: String) {
        currentProjectName = name
        getSharedPreferences("aether_studio", MODE_PRIVATE).edit().putString("project", name).apply()
        projectDir = File(rootProjectsDir, name).apply { mkdirs() }
        files.clear()
        loadProjectFiles()
        switchFile(activeFile)
        toast("تم فتح المشروع: $name")
    }

    private fun emitCCode() {
        saveCurrentFile()
        val code = etCode.text.toString()
        tvDebug.text = "جاري توليد كود C الأصلي..."
        switchPanel("debug")
        executor.execute {
            val cOut = AetherEngine.emitC(code, projectDir.absolutePath)
            runOnUiThread {
                tvDebug.text = cOut
            }
        }
    }

    private fun showThemeDialog() {
        val names = arrayOf("AETHER الداكن (الافتراضي)", "Cyber Purple", "Nord Slate")
        AlertDialog.Builder(this)
            .setTitle("اختر ثيم المحرر")
            .setItems(names) { _, idx ->
                getSharedPreferences("aether_studio", MODE_PRIVATE).edit().putInt("theme_idx", idx).apply()
                applySavedTheme(idx)
                toast("تم تطبيق: ${names[idx]}")
            }
            .show()
    }

    private fun applySavedTheme(idx: Int) {
        val bg = when (idx) {
            1 -> Color.parseColor("#0D0A1A")
            2 -> Color.parseColor("#0E1726")
            else -> Color.parseColor("#0A0F1A")
        }
        panelEditor.setBackgroundColor(bg)
        panelOutput.setBackgroundColor(bg)
        panelDebug.setBackgroundColor(bg)
        panelProblems.setBackgroundColor(bg)
        panelInspector.setBackgroundColor(bg)
    }

    private fun toast(msg: String) {
        Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()
    }

    override fun onDestroy() {
        super.onDestroy()
        executor.shutdownNow()
    }
}
