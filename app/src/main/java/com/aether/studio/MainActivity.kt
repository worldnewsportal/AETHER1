package com.aether.studio

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.net.Uri
import android.os.Bundle
import android.view.View
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import io.github.rosemoe.sora.event.SelectionChangeEvent
import io.github.rosemoe.sora.widget.CodeEditor
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors

class MainActivity : AppCompatActivity() {

    private lateinit var tvSubtitle: TextView
    private lateinit var codeEditor: CodeEditor
    private lateinit var tvCursorPos: TextView
    private lateinit var tvFileStats: TextView
    private lateinit var tvTermuxStatus: TextView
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
    private lateinit var symbolScroll: View

    private val executor = Executors.newSingleThreadExecutor()
    private val files = linkedMapOf<String, String>()
    private var activeFile = "main.ae"
    private lateinit var rootProjectsDir: File
    private lateinit var projectDir: File
    private var currentProjectName = "default"
    private var editorFontSp = 14f
    private var wordWrapEnabled = false
    private var lineNumbersEnabled = true
    private var themeIdx = 0
    private var lastErrorLine = 0

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        val prefs = getSharedPreferences("aether_studio", MODE_PRIVATE)
        currentProjectName = prefs.getString("project", "default") ?: "default"
        editorFontSp = prefs.getFloat("font_sp", 14f)
        wordWrapEnabled = prefs.getBoolean("word_wrap", false)
        lineNumbersEnabled = prefs.getBoolean("line_numbers", true)
        themeIdx = prefs.getInt("theme_idx", 0)

        rootProjectsDir = File(filesDir, "aether_projects").apply { mkdirs() }
        projectDir = File(rootProjectsDir, currentProjectName).apply { mkdirs() }
        AetherEngine.inputHandler = { prompt -> promptUserInput(prompt) }

        bindViews()
        setupSoraEditor()
        loadProjectFiles()
        applySavedTheme(themeIdx)
        setupToolbar()
        setupSymbolBar()
        setupBottomNav()
        populateInspector()
        renderTabs()
        switchFile(activeFile)
        switchPanel("code")
        updateTermuxBadge()

        if (prefs.getBoolean("auto_update", true)) {
            checkForUpdates(silent = true)
        }
    }

    override fun onResume() {
        super.onResume()
        updateTermuxBadge()
    }

    override fun onPause() {
        super.onPause()
        saveCurrentFile(silent = true)
    }

    override fun onDestroy() {
        super.onDestroy()
        codeEditor.release()
        executor.shutdownNow()
    }

    private fun bindViews() {
        tvSubtitle = findViewById(R.id.tvSubtitle)
        codeEditor = findViewById(R.id.codeEditor)
        tvCursorPos = findViewById(R.id.tvCursorPos)
        tvFileStats = findViewById(R.id.tvFileStats)
        tvTermuxStatus = findViewById(R.id.tvTermuxStatus)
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
        symbolScroll = findViewById(R.id.symbolScroll)
    }

    private fun setupSoraEditor() {
        SoraEditorHelper.configureEditor(this, codeEditor, themeIdx, editorFontSp)
        codeEditor.isWordwrap = wordWrapEnabled
        codeEditor.isLineNumberEnabled = lineNumbersEnabled

        codeEditor.subscribeEvent(SelectionChangeEvent::class.java) { event, _ ->
            val ln = event.left.line + 1
            val col = event.left.column + 1
            val totalLines = codeEditor.lineCount
            runOnUiThread {
                tvCursorPos.text = "Ln $ln, Col $col"
                tvFileStats.text = "$activeFile • ${totalLines}L • UTF-8 • i64"
            }
        }
    }

    private fun updateTermuxBadge() {
        val ok = TermuxBridge.isInstalled(this)
        tvTermuxStatus.text = if (ok) "● Termux" else "○ Termux"
        tvTermuxStatus.setTextColor(
            ContextCompat.getColor(this, if (ok) R.color.teal else R.color.text_muted)
        )
    }

    private fun getCode(): String = codeEditor.text.toString()

    private fun setCode(text: String) {
        codeEditor.setText(text)
    }

    private fun insertAtCursor(text: String, cursorOffsetFromStart: Int = text.length) {
        val cur = codeEditor.cursor
        val line = cur.leftLine
        val col = cur.leftColumn
        codeEditor.text.insert(line, col, text)
        val safeOffset = cursorOffsetFromStart.coerceIn(0, text.length)
        val prefix = text.substring(0, safeOffset)
        val newLines = prefix.count { it == '\n' }
        val newCol = if (newLines == 0) col + prefix.length else prefix.substringAfterLast('\n').length
        codeEditor.setSelection(line + newLines, newCol)
        codeEditor.requestFocus()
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
        val code = getCode()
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
                    showTabOptionsDialog(name)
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

    private fun showTabOptionsDialog(name: String) {
        val opts = mutableListOf("إعادة تسمية $name")
        if (files.size > 1) opts.add("حذف $name")
        AlertDialog.Builder(this)
            .setTitle(name)
            .setItems(opts.toTypedArray()) { _, idx ->
                when (idx) {
                    0 -> showRenameFileDialog(name)
                    1 -> confirmDeleteFile(name)
                }
            }
            .show()
    }

    private fun switchFile(name: String) {
        activeFile = name
        tvSubtitle.text = if (name == "main.ae") "Sora Editor • AETHER" else name
        val content = files[name] ?: ""
        setCode(content)
        tvFileStats.text = "$activeFile • ${codeEditor.lineCount}L • UTF-8 • i64"
        tvCursorPos.text = "Ln 1, Col 1"
        renderTabs()
    }

    private fun setupToolbar() {
        findViewById<View>(R.id.btnRun).setOnClickListener { runProgram(false) }
        findViewById<View>(R.id.btnDebug).setOnClickListener { runProgram(true) }
        findViewById<View>(R.id.btnSave).setOnClickListener { saveCurrentFile(false) }
        findViewById<View>(R.id.btnExamples).setOnClickListener { showExamplesDialog() }
        findViewById<View>(R.id.btnFiles).setOnClickListener { showFilesDialog() }
        findViewById<View>(R.id.btnShare).setOnClickListener { shareCode() }
        findViewById<View>(R.id.btnOutline).setOnClickListener { showOutlineDialog() }
        findViewById<View>(R.id.btnMore).setOnClickListener { showMoreMenu() }
        findViewById<View>(R.id.btnClearOut).setOnClickListener { tvOutput.text = "" }
        tvCursorPos.setOnClickListener { showGoToLineDialog() }
        tvTermuxStatus.setOnClickListener { runInTermux() }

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
        findViewById<View>(R.id.kUndo).setOnClickListener { codeEditor.undo() }
        findViewById<View>(R.id.kRedo).setOnClickListener { codeEditor.redo() }
        findViewById<View>(R.id.kTab).setOnClickListener { insertAtCursor("    ") }
        findViewById<View>(R.id.kColon).setOnClickListener { insertAtCursor(":") }
        findViewById<View>(R.id.kParen).setOnClickListener { insertAtCursor("()", 1) }
        findViewById<View>(R.id.kQuote).setOnClickListener { insertAtCursor("\"\"", 1) }
        findViewById<View>(R.id.kFStr).setOnClickListener { insertAtCursor("f\"\"", 2) }
        findViewById<View>(R.id.kBracket).setOnClickListener { insertAtCursor("[]", 1) }
        findViewById<View>(R.id.kBrace).setOnClickListener { insertAtCursor("{}", 1) }
        findViewById<View>(R.id.kEq).setOnClickListener { insertAtCursor(" = ") }
        findViewById<View>(R.id.kArrow).setOnClickListener { insertAtCursor(" -> ") }
        findViewById<View>(R.id.kFatArrow).setOnClickListener { insertAtCursor(" => ") }
        findViewById<View>(R.id.kHash).setOnClickListener { insertAtCursor("# ") }
        findViewById<View>(R.id.kUnder).setOnClickListener { insertAtCursor("_") }
        findViewById<View>(R.id.kDot).setOnClickListener { insertAtCursor(".") }
        findViewById<View>(R.id.kComma).setOnClickListener { insertAtCursor(", ") }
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
        symbolScroll.visibility = if (name == "code") View.VISIBLE else View.GONE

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
        val code = getCode()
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
        TermuxBridge.showMenu(this, File(projectDir, activeFile))
    }


    private fun runStaticSafetyCheck() {
        val lines = getCode().split("\n")
        val immutable = mutableSetOf<String>()
        val moved = mutableSetOf<String>()
        val issues = mutableListOf<String>()
        var firstErrLine = 0
        var prevTerm = false
        val letRe = Regex("^\\s*let\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*=")
        val assignRe = Regex("^\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*(=|\\+=|-=|\\*=|/=)(?!=)")
        val moveRe = Regex("\\bmove\\s*\\(\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*\\)")
        val termRe = Regex("^\\s*(return|break|continue)\\b")
        for ((idx, raw) in lines.withIndex()) {
            val lineNum = idx + 1
            val trimmed = raw.trim()
            if (trimmed.isEmpty() || trimmed.startsWith("#")) continue
            if (prevTerm && raw.startsWith("    ")) {
                issues.add("⚠ تحذير (سطر $lineNum): كود غير قابل للوصول بعد return/break/continue")
                prevTerm = false
            }
            val lm = letRe.find(raw)
            if (lm != null) {
                immutable.add(lm.groupValues[1])
            } else {
                val am = assignRe.find(raw)
                if (am != null) {
                    val v = am.groupValues[1]
                    if (immutable.contains(v)) {
                        issues.add("✗ خطأ أمان (سطر $lineNum): لا يمكن تعديل المتغير الثابت let '$v'")
                        if (firstErrLine == 0) firstErrLine = lineNum
                    }
                    moved.remove(v)
                }
            }
            for (v in moved) {
                if (Regex("\\b" + Regex.escape(v) + "\\b").containsMatchIn(trimmed) && !trimmed.contains("move($v)")) {
                    issues.add("✗ خطأ ملكية (سطر $lineNum): استخدام القيمة المنقولة '$v' بعد move()")
                    if (firstErrLine == 0) firstErrLine = lineNum
                }
            }
            val mm = moveRe.find(raw)
            if (mm != null) {
                moved.add(mm.groupValues[1])
            }
            prevTerm = termRe.containsMatchIn(raw)
        }
        lastErrorLine = firstErrLine
        if (issues.isEmpty()) {
            tvProblems.setTextColor(ContextCompat.getColor(this, R.color.green))
            tvProblems.text = "✓ فحص الأمان الثابت لـ $activeFile: 0 أخطاء و0 تحذيرات"
        } else {
            tvProblems.setTextColor(ContextCompat.getColor(this, R.color.amber))
            tvProblems.text = "نتائج فحص الأمان الثابت ($activeFile):\n\n" + issues.joinToString("\n")
        }
        switchPanel("problems")
    }

    private fun showOutlineDialog() {
        val lines = getCode().split("\n")
        val symbols = mutableListOf<Pair<String, Int>>()
        val regex = Regex("^\\s*(fn|struct|enum|trait|impl)\\s+([A-Za-z_][A-Za-z0-9_]*)")
        for ((idx, line) in lines.withIndex()) {
            val m = regex.find(line)
            if (m != null) {
                val kind = m.groupValues[1]
                val name = m.groupValues[2]
                val icon = when (kind) {
                    "fn" -> "ƒ"
                    "struct" -> "◈"
                    "enum" -> "◇"
                    "trait" -> "◎"
                    else -> "▸"
                }
                symbols.add("$icon  $kind $name   (سطر ${idx + 1})" to (idx + 1))
            }
        }
        if (symbols.isEmpty()) {
            toast("لا توجد دوال أو هياكل في هذا الملف بعد")
            return
        }
        AlertDialog.Builder(this)
            .setTitle("هيكل الكود — $activeFile")
            .setItems(symbols.map { it.first }.toTypedArray()) { _, which ->
                jumpToLine(symbols[which].second)
            }
            .setNegativeButton("إغلاق", null)
            .show()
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
            .setTitle("ملفات المشروع ($currentProjectName)")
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

    private fun showRenameFileDialog(oldName: String) {
        val input = EditText(this).apply { setText(oldName) }
        AlertDialog.Builder(this)
            .setTitle("إعادة تسمية $oldName")
            .setView(input)
            .setPositiveButton("حفظ") { _, _ ->
                var newName = input.text.toString().trim()
                if (newName.isEmpty() || newName == oldName) return@setPositiveButton
                if (!newName.endsWith(".ae")) newName += ".ae"
                if (files.containsKey(newName)) {
                    toast("يوجد ملف بنفس الاسم")
                    return@setPositiveButton
                }
                val content = if (oldName == activeFile) getCode() else (files[oldName] ?: "")
                files.remove(oldName)
                File(projectDir, oldName).delete()
                files[newName] = content
                File(projectDir, newName).writeText(content)
                if (activeFile == oldName) activeFile = newName
                renderTabs()
                toast("تمت إعادة التسمية إلى $newName")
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
            putExtra(Intent.EXTRA_TEXT, getCode())
        }
        startActivity(Intent.createChooser(send, "مشاركة $activeFile"))
    }

    private fun showMoreMenu() {
        val termuxTag = if (TermuxBridge.isInstalled(this)) "✓" else "!"
        val wrapTag = if (wordWrapEnabled) "مفعّل" else "معطّل"
        val items = arrayOf(
            "Termux Linux Bridge [$termuxTag]",
            "فحص الأمان الثابت (Safety Check)",
            "هيكل الكود / الرموز (Outline)",
            "إدراج قالب كود (Snippets)",
            "تعليق / إلغاء تعليق السطر (#)",
            "تكرار السطر الحالي",
            "حذف السطر الحالي",
            "الانتقال إلى سطر (Go to Line)",
            "بحث / استبدال",
            "تنسيق الكود (Format)",
            "توليد كود C (Emit C)",
            "عرض Bytecode (Disasm)",
            "التفاف الأسطر (Word Wrap): $wrapTag",
            "تصدير كل ملفات المشروع",
            "إدارة المشاريع",
            "إعادة تسمية الملف الحالي",
            "تغيير ثيم Sora Editor",
            "تكبير الخط (A+)",
            "تصغير الخط (A-)",
            "ملف جديد",
            "الإعدادات والتحديثات (v${GitHubUpdater.CURRENT_VERSION})"
        )
        AlertDialog.Builder(this)
            .setTitle("AETHER Studio — لوحة الأوامر")
            .setItems(items) { _, i ->
                when (i) {
                    0 -> runInTermux()
                    1 -> runStaticSafetyCheck()
                    2 -> showOutlineDialog()
                    3 -> showSnippetsDialog()
                    4 -> toggleCommentCurrentLine()
                    5 -> duplicateCurrentLine()
                    6 -> deleteCurrentLine()
                    7 -> showGoToLineDialog()
                    8 -> showFindReplaceDialog()
                    9 -> formatCurrentCode()
                    10 -> emitCCode()
                    11 -> runProgram(true)
                    12 -> toggleWordWrap()
                    13 -> exportAllProject()
                    14 -> showProjectsDialog()
                    15 -> showRenameFileDialog(activeFile)
                    16 -> showThemeDialog()
                    17 -> applyFontSize((editorFontSp + 1.5f).coerceAtMost(26f))
                    18 -> applyFontSize((editorFontSp - 1.5f).coerceAtLeast(10f))
                    19 -> showNewFileDialog()
                    20 -> showSettingsDialog()
                }
            }
            .show()
    }

    private fun toggleWordWrap() {
        wordWrapEnabled = !wordWrapEnabled
        codeEditor.isWordwrap = wordWrapEnabled
        getSharedPreferences("aether_studio", MODE_PRIVATE).edit().putBoolean("word_wrap", wordWrapEnabled).apply()
        toast(if (wordWrapEnabled) "تم تفعيل التفاف الأسطر" else "تم تعطيل التفاف الأسطر")
    }

    private fun showSnippetsDialog() {
        val titles = Snippets.ALL.map { it.title }.toTypedArray()
        AlertDialog.Builder(this)
            .setTitle("إدراج قالب كود (Snippets)")
            .setItems(titles) { _, idx ->
                val code = Snippets.ALL[idx].code
                insertAtCursor(code)
                switchPanel("code")
            }
            .show()
    }

    private fun toggleCommentCurrentLine() {
        val lineIdx = codeEditor.cursor.leftLine
        val line = codeEditor.text.getLineString(lineIdx)
        val leading = line.takeWhile { it == ' ' }
        val rest = line.substring(leading.length)
        val updated = if (rest.startsWith("# ")) {
            leading + rest.removePrefix("# ")
        } else if (rest.startsWith("#")) {
            leading + rest.removePrefix("#")
        } else {
            "$leading# $rest"
        }
        codeEditor.text.replace(lineIdx, 0, lineIdx, line.length, updated)
    }

    private fun duplicateCurrentLine() {
        val lineIdx = codeEditor.cursor.leftLine
        val line = codeEditor.text.getLineString(lineIdx)
        codeEditor.text.insert(lineIdx, line.length, "\n$line")
    }

    private fun deleteCurrentLine() {
        val lineIdx = codeEditor.cursor.leftLine
        val total = codeEditor.lineCount
        if (total <= 1) {
            setCode("")
            return
        }
        if (lineIdx < total - 1) {
            codeEditor.text.delete(lineIdx, 0, lineIdx + 1, 0)
        } else {
            val prevLen = codeEditor.text.getLineString(lineIdx - 1).length
            codeEditor.text.delete(lineIdx - 1, prevLen, lineIdx, codeEditor.text.getLineString(lineIdx).length)
        }
    }

    private fun showGoToLineDialog() {
        val input = EditText(this).apply { hint = "رقم السطر (1..${codeEditor.lineCount})" }
        AlertDialog.Builder(this)
            .setTitle("الانتقال إلى سطر")
            .setView(input)
            .setPositiveButton("انتقال") { _, _ ->
                val ln = input.text.toString().trim().toIntOrNull()
                if (ln != null && ln > 0) jumpToLine(ln)
            }
            .setNegativeButton("إلغاء", null)
            .show()
    }

    private fun populateInspector() {
        tvInspector.text = """
            مرجع سريع للغة AETHER (Native C++20 + Sora Editor)

            • المحرر: Sora Editor 0.23.6
              - تلوين TextMate رسمي للغة AETHER
              - إكمال تلقائي ذكي (Keywords + Identifiers)
              - Sticky Scroll + تطابق الأقواس + خطوط الإزاحة
              - دعم ممتاز للنصوص المختلطة عربي + إنجليزي (RTL/LTR)
              - تكبير وتصغير باللمس (Pinch to Zoom)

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
        """.trimIndent()
    }

    private fun jumpToLine(lineNum: Int) {
        val target = (lineNum - 1).coerceIn(0, (codeEditor.lineCount - 1).coerceAtLeast(0))
        switchPanel("code")
        codeEditor.requestFocus()
        codeEditor.jumpToLine(target)
        codeEditor.setSelection(target, 0)
    }

    private fun formatCurrentCode() {
        val raw = getCode().replace("\r\n", "\n").replace("\t", "    ")
        val cleaned = raw.split("\n").joinToString("\n") { it.trimEnd() }.trimEnd() + "\n"
        setCode(cleaned)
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
                val cur = getCode()
                val count = cur.split(findStr).size - 1
                if (count > 0) {
                    setCode(cur.replace(findStr, repStr))
                    toast("تم استبدال $count موضع")
                } else {
                    toast("لم يُعثر على '$findStr'")
                }
            }
            .setNeutralButton("انتقال للأول") { _, _ ->
                val findStr = etFind.text.toString()
                if (findStr.isEmpty()) return@setNeutralButton
                val idx = getCode().indexOf(findStr)
                if (idx >= 0) {
                    val line = getCode().substring(0, idx).count { it == '\n' } + 1
                    jumpToLine(line)
                    toast("وُجد في السطر $line")
                } else {
                    toast("لم يُعثر على '$findStr'")
                }
            }
            .setNegativeButton("إلغاء", null)
            .show()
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
            putExtra(Intent.EXTRA_SUBJECT, "AETHER Studio Project Export ($currentProjectName)")
            putExtra(Intent.EXTRA_TEXT, sb.toString())
        }
        startActivity(Intent.createChooser(send, "تصدير المشروع"))
    }

    private fun applyFontSize(sp: Float) {
        editorFontSp = sp
        codeEditor.setTextSize(sp)
        getSharedPreferences("aether_studio", MODE_PRIVATE).edit().putFloat("font_sp", sp).apply()
        toast("حجم الخط: ${sp.toInt()}sp")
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
                        val name = input.text.toString().trim().replace(Regex("[^a-zA-Z0-9_-]"), "_")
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
        val code = getCode()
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
            .setTitle("اختر ثيم Sora Editor")
            .setItems(names) { _, idx ->
                themeIdx = idx
                getSharedPreferences("aether_studio", MODE_PRIVATE).edit().putInt("theme_idx", idx).apply()
                applySavedTheme(idx)
                toast("تم تطبيق: ${names[idx]}")
            }
            .show()
    }

    private fun applySavedTheme(idx: Int) {
        SoraEditorHelper.applyTheme(codeEditor, idx)
        val bg = when (idx) {
            1 -> Color.parseColor("#0D0A1A")
            2 -> Color.parseColor("#0E1726")
            else -> Color.parseColor("#0A0F1A")
        }
        panelOutput.setBackgroundColor(bg)
        panelDebug.setBackgroundColor(bg)
        panelProblems.setBackgroundColor(bg)
        panelInspector.setBackgroundColor(bg)
    }

    private fun showSettingsDialog() {
        val prefs = getSharedPreferences("aether_studio", MODE_PRIVATE)
        val autoCheck = prefs.getBoolean("auto_update", true)
        val items = arrayOf(
            "التحقق والتحديث لآخر إصدار (GitHub)",
            "التحقق التلقائي عند التشغيل: " + if (autoCheck) "مفعّل ✓" else "معطّل",
            "التفاف الأسطر (Word Wrap): " + if (wordWrapEnabled) "مفعّل ✓" else "معطّل",
            "أرقام الأسطر: " + if (lineNumbersEnabled) "مفعّل ✓" else "معطّل",
            "إعداد / اختبار Termux Linux Bridge",
            "فتح مستودع GitHub (AETHER1)"
        )
        AlertDialog.Builder(this)
            .setTitle("الإعدادات والتحديثات (v${GitHubUpdater.CURRENT_VERSION})")
            .setItems(items) { _, idx ->
                when (idx) {
                    0 -> checkForUpdates(silent = false)
                    1 -> {
                        val next = !autoCheck
                        prefs.edit().putBoolean("auto_update", next).apply()
                        toast(if (next) "تم تفعيل التحديث التلقائي" else "تم تعطيل التحديث التلقائي")
                    }
                    2 -> toggleWordWrap()
                    3 -> {
                        lineNumbersEnabled = !lineNumbersEnabled
                        codeEditor.isLineNumberEnabled = lineNumbersEnabled
                        prefs.edit().putBoolean("line_numbers", lineNumbersEnabled).apply()
                        toast(if (lineNumbersEnabled) "تم إظهار أرقام الأسطر" else "تم إخفاء أرقام الأسطر")
                    }
                    4 -> runInTermux()
                    5 -> startActivity(Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/${GitHubUpdater.REPO}")))
                }
            }
            .setNegativeButton("إغلاق", null)
            .show()
    }

    private fun checkForUpdates(silent: Boolean) {
        if (!silent) toast("جاري التحقق من أحدث إصدار على GitHub...")
        executor.execute {
            val info = GitHubUpdater.checkLatestRelease()
            runOnUiThread {
                if (info.error.isNotEmpty()) {
                    if (!silent) toast(info.error)
                } else if (info.hasUpdate) {
                    AlertDialog.Builder(this)
                        .setTitle("يتوفر تحديث جديد: ${info.latestTag}")
                        .setMessage("إصدارك الحالي: v${GitHubUpdater.CURRENT_VERSION}\n\n${info.notes.ifBlank { "تحسينات جديدة للغة AETHER و AETHER Studio." }}")
                        .setPositiveButton("تنزيل وتثبيت APK") { _, _ ->
                            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(info.downloadUrl)))
                        }
                        .setNegativeButton("لاحقاً", null)
                        .show()
                } else if (!silent) {
                    toast("أنت تستخدم أحدث إصدار بالفعل (v${GitHubUpdater.CURRENT_VERSION})")
                }
            }
        }
    }

    private fun toast(msg: String) {
        Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()
    }
}
