package com.aether.studio

import android.graphics.Color
import android.text.Editable
import android.text.Spannable
import android.text.style.ForegroundColorSpan
import java.util.regex.Pattern

object AetherHighlighter {
    private val COLOR_KEYWORD = Color.parseColor("#C084FC") // purple
    private val COLOR_TYPE    = Color.parseColor("#7DD3FC") // sky blue
    private val COLOR_FN      = Color.parseColor("#2DD4BF") // teal
    private val COLOR_STRING  = Color.parseColor("#86EFAC") // green
    private val COLOR_NUMBER  = Color.parseColor("#FBBF24") // amber
    private val COLOR_OP      = Color.parseColor("#F472B6") // pink
    private val COLOR_COMMENT = Color.parseColor("#64748B") // muted slate

    private val PAT_COMMENT = Pattern.compile("#[^\\n]*")
    private val PAT_STRING  = Pattern.compile("f?\"(\\\\.|[^\"\\\\])*\"")
    private val PAT_KEYWORD = Pattern.compile("\\b(fn|let|var|return|if|elif|else|while|for|in|and|or|not|struct|enum|trait|impl|match|pass|break|continue|import|class|as)\\b")
    private val PAT_BOOL    = Pattern.compile("\\b(true|false)\\b")
    private val PAT_TYPE    = Pattern.compile("\\b(i64|f64|bool|string|List|Map|Option|Result|Box)\\b")
    private val PAT_BUILTIN = Pattern.compile("\\b(print|write|input|len|push|pop|insert|sum|type_of|int|float|str|abs|min|max|sqrt|sin|cos|tan|pow|log|floor|ceil|round|range|rand_int|map|filter|canvas|clear|fill_rect|fill_circle|draw_line|draw_text|present|reverse|sort|split|join|replace|upper|lower|read_file|write_file|append_file|keys|values|has_key|remove|now_ms|sleep|json_stringify|json_parse)\\b")
    private val PAT_NUMBER  = Pattern.compile("\\b\\d[\\d_]*(\\.\\d+)?\\b")
    private val PAT_OP      = Pattern.compile("(->|=>|<=|>=|==|!=|\\+=|-=|\\*=|/=|%=|\\*\\*|\\.\\.)")

    fun apply(editable: Editable) {
        val oldSpans = editable.getSpans(0, editable.length, ForegroundColorSpan::class.java)
        for (s in oldSpans) editable.removeSpan(s)

        val text = editable.toString()
        fun colorize(p: Pattern, color: Int) {
            val m = p.matcher(text)
            while (m.find()) {
                editable.setSpan(
                    ForegroundColorSpan(color),
                    m.start(),
                    m.end(),
                    Spannable.SPAN_EXCLUSIVE_EXCLUSIVE
                )
            }
        }

        colorize(PAT_NUMBER, COLOR_NUMBER)
        colorize(PAT_BOOL, COLOR_NUMBER)
        colorize(PAT_TYPE, COLOR_TYPE)
        colorize(PAT_BUILTIN, COLOR_FN)
        colorize(PAT_KEYWORD, COLOR_KEYWORD)
        colorize(PAT_OP, COLOR_OP)
        colorize(PAT_STRING, COLOR_STRING)
        colorize(PAT_COMMENT, COLOR_COMMENT)
    }
}
