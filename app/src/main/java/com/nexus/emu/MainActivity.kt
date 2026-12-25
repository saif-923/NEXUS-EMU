package com.nexus.emu

import android.app.Activity
import android.os.Bundle
import android.content.Intent
import android.net.Uri
import android.graphics.Color
import android.graphics.Typeface
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

class MainActivity : Activity() {
    private lateinit var status: TextView
    private val pickGame = 101
    private val pickBios = 102
    private val ink = Color.rgb(7, 10, 18)
    private val blue = Color.rgb(35, 145, 255)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = ink
        window.navigationBarColor = ink

        val page = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 34, 24, 24)
            setBackgroundColor(ink)
        }
        val scroll = ScrollView(this)
        val content = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
        }
        val brand = TextView(this).apply {
            text = "NEXUS"
            textSize = 38f
            letterSpacing = .18f
            setTextColor(blue)
            typeface = Typeface.create("sans-serif-black", Typeface.BOLD)
            gravity = Gravity.CENTER
        }
        val sub = TextView(this).apply {
            text = "EMULATION SYSTEM  /  PLAYSTATION 1"
            textSize = 11f
            letterSpacing = .12f
            setTextColor(Color.LTGRAY)
            gravity = Gravity.CENTER
        }
        content.addView(brand, lp(-1, -2))
        content.addView(sub, lp(-1, -2))
        val line = View(this).apply { setBackgroundColor(blue) }
        val lineLp = lp(-1, 2); lineLp.setMargins(0, 24, 0, 24)
        content.addView(line, lineLp)

        val heading = label("YOUR LIBRARY", 17f, Color.WHITE, true)
        content.addView(heading, lp(-1, -2))
        val description = label("Import a game image you own to add it to your local library.", 14f, 0xFF9AA8BC.toInt())
        content.addView(description, lp(-1, -2))

        val game = actionButton("＋   IMPORT PS1 GAME")
        game.setOnClickListener { chooseFile(pickGame, "*/*") }
        content.addView(game, buttonLp())
        val bios = actionButton("＋   SELECT PLAYSTATION BIOS")
        bios.setOnClickListener { chooseFile(pickBios, "*/*") }
        content.addView(bios, buttonLp())

        status = label("", 13f, 0xFFB8C7D9.toInt())
        status.setPadding(16, 18, 16, 18)
        status.setBackgroundColor(Color.rgb(15, 23, 36))
        val statusLp = lp(-1, -2); statusLp.setMargins(0, 22, 0, 0)
        content.addView(status, statusLp)

        val note = label("EARLY DEVELOPMENT BUILD\nThe Android shell is being prepared. Game execution is not enabled until the real Libretro core and frontend are integrated.", 12f, 0xFF8291A6.toInt())
        note.gravity = Gravity.CENTER
        note.setPadding(10, 28, 10, 12)
        content.addView(note, lp(-1, -2))

        scroll.addView(content)
        page.addView(scroll, LinearLayout.LayoutParams(-1, 0, 1f))
        setContentView(page)
        refreshStatus()
    }

    private fun refreshStatus() {
        val native = if (EmulatorBridge.isNativeAvailable()) {
            try { EmulatorBridge.nativeVersion() + "\n" + EmulatorBridge.coreStatus() }
            catch (_: Throwable) { "Native bridge loaded; core not integrated." }
        } else "Native bridge unavailable."
        status.text = "SYSTEM STATUS\n$native\n\nPS1 CORE: NOT INTEGRATED"
    }

    private fun chooseFile(code: Int, mime: String) {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = mime
        }
        startActivityForResult(intent, code)
    }

    @Deprecated("Handled for compatibility with the initial project shell")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK) return
        val uri: Uri = data?.data ?: return
        contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        status.text = when (requestCode) {
            pickGame -> "GAME SELECTED\n$uri\n\nImport UI is ready; launching is pending Libretro integration."
            pickBios -> "BIOS SELECTED\n$uri\n\nBIOS access is saved; core validation is pending."
            else -> status.text
        }
    }

    private fun label(value: String, size: Float, color: Int, bold: Boolean = false) =
        TextView(this).apply {
            text = value; textSize = size; setTextColor(color)
            if (bold) typeface = Typeface.DEFAULT_BOLD
        }

    private fun actionButton(value: String) = Button(this).apply {
        text = value
        isAllCaps = false
        textSize = 14f
        setTextColor(Color.WHITE)
        setBackgroundColor(Color.rgb(19, 75, 135))
    }

    private fun lp(w: Int, h: Int) = LinearLayout.LayoutParams(w, h)
    private fun buttonLp() = lp(-1, -2).apply { setMargins(0, 12, 0, 0) }
}
