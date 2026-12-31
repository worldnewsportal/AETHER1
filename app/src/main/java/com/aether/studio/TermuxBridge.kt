package com.aether.studio

import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.widget.EditText
import android.widget.Toast
import java.io.File

object TermuxBridge {
    private const val TERMUX_PKG = "com.termux"
    private const val TERMUX_SERVICE = "com.termux.app.RunCommandService"
    private const val TERMUX_ACTION = "com.termux.RUN_COMMAND"
    private const val TERMUX_BASH = "/data/data/com.termux/files/usr/bin/bash"

    fun isInstalled(context: Context): Boolean {
        return try {
            context.packageManager.getPackageInfo(TERMUX_PKG, 0)
            true
        } catch (_: PackageManager.NameNotFoundException) {
            false
        }
    }

    fun sendCommand(context: Context, script: String, background: Boolean = false) {
        if (!isInstalled(context)) {
            showSetupDialog(context)
            return
        }
        try {
            val intent = Intent(TERMUX_ACTION).apply {
                setClassName(TERMUX_PKG, TERMUX_SERVICE)
                putExtra("com.termux.RUN_COMMAND_PATH", TERMUX_BASH)
                putExtra("com.termux.RUN_COMMAND_ARGUMENTS", arrayOf("-lc", script))
                putExtra("com.termux.RUN_COMMAND_BACKGROUND", background)
            }
            context.startService(intent)
            Toast.makeText(context, "تم إرسال الأمر إلى Termux", Toast.LENGTH_SHORT).show()
        } catch (e: Exception) {
            AlertDialog.Builder(context)
                .setTitle("تفعيل صلاحية Termux")
                .setMessage(
                    "تعذر تشغيل الأمر تلقائياً (${e.message}).\n\n" +
                    "افتح Termux ونفّذ:\n" +
                    "mkdir -p ~/.termux\n" +
                    "echo 'allow-external-apps = true' >> ~/.termux/termux.properties\n" +
                    "termux-reload-settings"
                )
                .setPositiveButton("حسناً", null)
                .show()
        }
    }

    fun runFile(context: Context, file: File) {
        val p = file.absolutePath
        sendCommand(
            context,
            "echo '=== AETHER in Termux (Linux) ==='; " +
            "if command -v aether >/dev/null 2>&1; then " +
            "aether '$p'; " +
            "else echo 'ملاحظة: لتثبيت aether CLI اختر (إعداد بيئة Linux) من قائمة Termux'; fi; " +
            "echo ''; read -p 'اضغط Enter للإغلاق...'"
        )
    }

    fun compileNativeInTermux(context: Context, file: File) {
        val p = file.absolutePath
        val outBin = "/data/data/com.termux/files/home/${file.nameWithoutExtension}_bin"
        val outC = "/data/data/com.termux/files/home/${file.nameWithoutExtension}.c"
        sendCommand(
            context,
            "echo '=== Compiling ${file.name} -> Native ARM64 Binary ==='; " +
            "if command -v aether >/dev/null 2>&1 && command -v gcc >/dev/null 2>&1; then " +
            "aether --emit-c '$p' > '$outC' && gcc -O2 '$outC' -lm -o '$outBin' && echo 'Built: $outBin' && '$outBin'; " +
            "else echo 'يلزم تثبيت aether CLI و gcc أولاً من (إعداد بيئة Linux)'; fi; " +
            "echo ''; read -p 'اضغط Enter للإغلاق...'"
        )
    }

    fun setupLinuxEnv(context: Context) {
        sendCommand(
            context,
            "echo '=== Setting up AETHER + Linux C/C++ Toolchain ==='; " +
            "pkg update -y && pkg install -y clang gcc git unzip curl; " +
            "mkdir -p ~/.termux; grep -q 'allow-external-apps' ~/.termux/termux.properties 2>/dev/null || echo 'allow-external-apps = true' >> ~/.termux/termux.properties; " +
            "termux-reload-settings 2>/dev/null || true; " +
            "echo '=== Done! You can now compile AETHER & C++ natively on ARM64 ==='; " +
            "read -p 'اضغط Enter للإغلاق...'"
        )
    }

    fun promptCustomCommand(context: Context) {
        val input = EditText(context).apply { hint = "ls -la && uname -a" }
        AlertDialog.Builder(context)
            .setTitle("تشغيل أمر Linux في Termux")
            .setView(input)
            .setPositiveButton("تشغيل") { _, _ ->
                val cmd = input.text.toString().trim()
                if (cmd.isNotEmpty()) {
                    sendCommand(context, "$cmd; echo ''; read -p 'اضغط Enter للإغلاق...'")
                }
            }
            .setNegativeButton("إلغاء", null)
            .show()
    }

    fun showMenu(context: Context, activeFile: File) {
        val status = if (isInstalled(context)) "متصل ✓" else "غير مثبت"
        val items = arrayOf(
            "تشغيل الملف في Termux (${activeFile.name})",
            "ترجمة إلى ملف تنفيذي ARM64 (emit-c + gcc)",
            "تشغيل أمر Linux مخصّص",
            "إعداد بيئة Linux (clang/gcc/git)",
            "فتح طرفية Termux"
        )
        AlertDialog.Builder(context)
            .setTitle("Termux Linux Bridge ($status)")
            .setItems(items) { _, idx ->
                when (idx) {
                    0 -> runFile(context, activeFile)
                    1 -> compileNativeInTermux(context, activeFile)
                    2 -> promptCustomCommand(context)
                    3 -> setupLinuxEnv(context)
                    4 -> sendCommand(context, "cd '${activeFile.parent}' 2>/dev/null || cd ~; exec bash")
                }
            }
            .setNegativeButton("إغلاق", null)
            .show()
    }

    private fun showSetupDialog(context: Context) {
        AlertDialog.Builder(context)
            .setTitle("Termux غير مثبت")
            .setMessage(
                "للاستفادة من بيئة Linux الكاملة (gcc / clang / git / native ARM64):\n" +
                "1) ثبّت Termux من F-Droid.\n" +
                "2) نفّذ:\n" +
                "   echo 'allow-external-apps = true' >> ~/.termux/termux.properties\n" +
                "   termux-reload-settings\n\n" +
                "ملاحظة: محرك AETHER الأصلي مدمج ويعمل داخل التطبيق مباشرة حتى بدون Termux."
            )
            .setPositiveButton("حسناً", null)
            .show()
    }
}
