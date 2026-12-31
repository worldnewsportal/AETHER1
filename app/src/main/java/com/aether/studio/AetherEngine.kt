package com.aether.studio

import org.json.JSONObject

data class RunResult(
    val status: Int,   // 0 = ok, 1 = compile error, 2 = runtime error
    val output: String,
    val error: String,
    val line: Int,
    val col: Int,
    val canvasCommands: List<DrawCmd> = emptyList()
)

object AetherEngine {
    init {
        System.loadLibrary("aether")
    }

    var inputHandler: ((String) -> String)? = null

    private external fun nativeRun(code: String, baseDir: String, disasm: Boolean): String
    private external fun nativeEmitC(code: String, baseDir: String): String

    fun emitC(code: String, baseDir: String = "."): String {
        return try { nativeEmitC(code, baseDir) } catch (e: Throwable) { "/* Error: ${e.message} */" }
    }

    @Suppress("unused")
    fun onInputPrompt(prompt: String): String {
        return inputHandler?.invoke(prompt) ?: ""
    }

    fun run(code: String, baseDir: String = ".", disasm: Boolean = false): RunResult {
        return try {
            val raw = nativeRun(code, baseDir, disasm)
            val obj = JSONObject(raw)
            val cmds = mutableListOf<DrawCmd>()
            val arr = obj.optJSONArray("canvas")
            if (arr != null) {
                for (i in 0 until arr.length()) {
                    val c = arr.getJSONObject(i)
                    cmds.add(
                        DrawCmd(
                            op = c.optString("op", ""),
                            a = c.optDouble("a", 0.0).toFloat(),
                            b = c.optDouble("b", 0.0).toFloat(),
                            c = c.optDouble("c", 0.0).toFloat(),
                            d = c.optDouble("d", 0.0).toFloat(),
                            s = c.optString("s", ""),
                            color = c.optString("color", "")
                        )
                    )
                }
            }
            RunResult(
                status = obj.optInt("status", 0),
                output = obj.optString("output", ""),
                error = obj.optString("error", ""),
                line = obj.optInt("line", 0),
                col = obj.optInt("col", 0),
                canvasCommands = cmds
            )
        } catch (e: Throwable) {
            RunResult(2, "", e.message ?: "Native execution error", 0, 0)
        }
    }
}
