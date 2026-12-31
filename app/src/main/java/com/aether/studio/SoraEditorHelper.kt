package com.aether.studio

import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import io.github.rosemoe.sora.langs.textmate.TextMateColorScheme
import io.github.rosemoe.sora.langs.textmate.TextMateLanguage
import io.github.rosemoe.sora.langs.textmate.registry.FileProviderRegistry
import io.github.rosemoe.sora.langs.textmate.registry.GrammarRegistry
import io.github.rosemoe.sora.langs.textmate.registry.ThemeRegistry
import io.github.rosemoe.sora.langs.textmate.registry.model.ThemeModel
import io.github.rosemoe.sora.langs.textmate.registry.provider.AssetsFileResolver
import io.github.rosemoe.sora.widget.CodeEditor
import org.eclipse.tm4e.core.registry.IThemeSource

object SoraEditorHelper {

    private var initialized = false
    private val themeNames = arrayOf("aether_dark", "cyber_purple", "nord_slate")

    fun ensureInitialized(context: Context) {
        if (initialized) return
        try {
            FileProviderRegistry.getInstance().addFileProvider(
                AssetsFileResolver(context.applicationContext.assets)
            )
            val themeRegistry = ThemeRegistry.getInstance()
            for (name in themeNames) {
                val path = "textmate/themes/$name.json"
                val stream = FileProviderRegistry.getInstance().tryGetInputStream(path)
                if (stream != null) {
                    val model = ThemeModel(
                        IThemeSource.fromInputStream(stream, path, null),
                        name
                    ).apply {
                        isDark = true
                    }
                    themeRegistry.loadTheme(model)
                }
            }
            themeRegistry.setTheme("aether_dark")
            GrammarRegistry.getInstance().loadGrammars("textmate/languages.json")
            initialized = true
        } catch (_: Throwable) {
            // Keep editor usable even if TextMate initialization encounters an unexpected error.
        }
    }

    fun configureEditor(context: Context, editor: CodeEditor, themeIdx: Int, fontSp: Float) {
        ensureInitialized(context)
        editor.typefaceText = Typeface.MONOSPACE
        editor.typefaceLineNumber = Typeface.MONOSPACE
        editor.setTextSize(fontSp)
        editor.setLineSpacing(2f, 1.25f)
        editor.setTabWidth(4)
        editor.isLineNumberEnabled = true
        editor.setPinLineNumber(true)
        editor.isWordwrap = false
        editor.isBlockLineEnabled = true
        editor.isHighlightCurrentBlock = true
        editor.isHighlightCurrentLine = true
        editor.isHighlightBracketPair = true
        editor.props.stickyScroll = true
        editor.props.autoCompletionOnComposing = true
        editor.props.symbolPairAutoCompletion = true

        applyTheme(editor, themeIdx)
        try {
            editor.setEditorLanguage(TextMateLanguage.create("source.aether", true))
        } catch (_: Throwable) {
            // Fallback gracefully to EmptyLanguage if grammar loading failed.
        }
    }

    fun applyTheme(editor: CodeEditor, themeIdx: Int) {
        val name = themeNames.getOrElse(themeIdx) { "aether_dark" }
        try {
            val themeRegistry = ThemeRegistry.getInstance()
            themeRegistry.setTheme(name)
            editor.colorScheme = TextMateColorScheme.create(themeRegistry)
        } catch (_: Throwable) {
            val bg = when (themeIdx) {
                1 -> Color.parseColor("#0D0A1A")
                2 -> Color.parseColor("#0E1726")
                else -> Color.parseColor("#0A0F1A")
            }
            editor.setBackgroundColor(bg)
        }
    }
}
