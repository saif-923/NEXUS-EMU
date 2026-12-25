package com.nexus.emu

import android.app.Activity
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.content.Intent
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.widget.Toast
import android.net.Uri
import android.graphics.Color
import android.graphics.Typeface
import android.view.Gravity
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.io.File
import java.io.FileOutputStream
import java.io.RandomAccessFile

class MainActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var status: TextView
    private lateinit var screen: SurfaceView
    private val handler = Handler(Looper.getMainLooper())
    private val pickGame = 101
    private val pickBios = 102
    private val ink = Color.rgb(7, 10, 18)
    private val blue = Color.rgb(35, 145, 255)
    private var gameReady = false
    private var corePath: String? = null
    private val frameTask = object : Runnable {
        override fun run() {
            if (gameReady) EmulatorBridge.nativeRunFrame()
            handler.postDelayed(this, 16L)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = ink
        window.navigationBarColor = ink

        val page = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(16, 22, 16, 12)
            setBackgroundColor(ink)
        }
        val brand = TextView(this).apply {
            text = "NEXUS  /  PS1  •  BUILD 44"
            textSize = 25f
            letterSpacing = .12f
            setTextColor(blue)
            typeface = Typeface.create("sans-serif-black", Typeface.BOLD)
            gravity = Gravity.CENTER
        }
        page.addView(brand, LinearLayout.LayoutParams(-1, -2))

        screen = SurfaceView(this)
        screen.keepScreenOn = true
        screen.holder.addCallback(this)
        screen.setBackgroundColor(Color.BLACK)
        val screenLp = LinearLayout.LayoutParams(-1, 0, 1f)
        screenLp.setMargins(0, 16, 0, 12)
        page.addView(screen, screenLp)

        val controlPanel = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER }
        val buttonLabels = listOf("◀", "▲", "▼", "▶", "SELECT", "START", "L1", "L2", "□", "×", "○", "△", "R1", "R2")
        buttonLabels.chunked(7).forEach { rowLabels ->
            val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER }
            rowLabels.forEach { symbol ->
                val index = buttonLabels.indexOf(symbol)
                val b = Button(this).apply {
                    text = symbol
                    textSize = if (symbol.length > 1) 9f else 15f
                    isAllCaps = false
                    setTextColor(Color.WHITE)
                    setBackgroundColor(Color.rgb(18, 55, 92))
                    setOnTouchListener { _, event ->
                        val down = event.action == MotionEvent.ACTION_DOWN || event.action == MotionEvent.ACTION_MOVE
                        val up = event.action == MotionEvent.ACTION_UP || event.action == MotionEvent.ACTION_CANCEL
                        if (down) EmulatorBridge.nativeSetButton(index, true)
                        if (up) EmulatorBridge.nativeSetButton(index, false)
                        true
                    }
                }
                row.addView(b, LinearLayout.LayoutParams(0, 42, 1f).apply { setMargins(2, 1, 2, 1) })
            }
            controlPanel.addView(row, LinearLayout.LayoutParams(-1, -2))
        }
        page.addView(controlPanel, LinearLayout.LayoutParams(-1, -2))

        val actions = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val importRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val game = actionButton("IMPORT GAME")
        game.setOnClickListener { chooseFile(pickGame) }
        val bios = actionButton("IMPORT BIOS")
        bios.setOnClickListener { chooseFile(pickBios) }
        importRow.addView(game, LinearLayout.LayoutParams(0, -2, 1f))
        importRow.addView(bios, LinearLayout.LayoutParams(0, -2, 1f))
        actions.addView(importRow, LinearLayout.LayoutParams(-1, -2))

        val stateRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val stateFile = File(File(File(filesDir, "nexus"), "saves"), "slot1.state")
        val save = actionButton("SAVE STATE")
        save.setOnClickListener {
            stateFile.parentFile?.mkdirs()
            val saved = EmulatorBridge.nativeSaveState(stateFile.absolutePath)
            status.text = if (saved) "STATE SAVED\nSlot 1" else "SAVE FAILED\n${EmulatorBridge.coreStatus()}"
        }
        val load = actionButton("LOAD STATE")
        load.setOnClickListener {
            val loaded = EmulatorBridge.nativeLoadState(stateFile.absolutePath)
            status.text = if (loaded) "STATE LOADED\nSlot 1" else "LOAD FAILED\n${EmulatorBridge.coreStatus()}"
        }
        stateRow.addView(save, LinearLayout.LayoutParams(0, -2, 1f))
        stateRow.addView(load, LinearLayout.LayoutParams(0, -2, 1f))
        actions.addView(stateRow, LinearLayout.LayoutParams(-1, -2))
        val diagnostic = actionButton("COPY DIAGNOSTICS")
        diagnostic.setOnClickListener {
            val root = File(filesDir, "nexus")
            val system = File(root, "system")
            val games = File(root, "games")
            val report = buildString {
                append(EmulatorBridge.nativeDiagnostics())
                append("\nBIOS FILES:\n")
                append(system.listFiles()?.joinToString("\n") { "${it.name} (${it.length()} bytes)" } ?: "(none)")
                append("\nGAME FILES:\n")
                append(games.listFiles()?.joinToString("\n") { "${it.name} (${it.length()} bytes)" } ?: "(none)")
            }
            val clipboard = getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            clipboard.setPrimaryClip(ClipData.newPlainText("NEXUS diagnostics", report))
            Toast.makeText(this, "Diagnostic log copied. Paste it into ChatGPT.", Toast.LENGTH_LONG).show()
        }
        actions.addView(diagnostic, LinearLayout.LayoutParams(-1, -2))
        page.addView(actions, LinearLayout.LayoutParams(-1, -2))

        status = TextView(this).apply {
            textSize = 12f
            setTextColor(0xFFB8C7D9.toInt())
            setPadding(10, 12, 10, 12)
            gravity = Gravity.CENTER
        }
        page.addView(status, LinearLayout.LayoutParams(-1, -2))
        setContentView(page)
        prepareCore()
        handler.post(frameTask)
    }

    private fun prepareCore() {
        val root = File(filesDir, "nexus").apply { mkdirs() }
        val system = File(root, "system").apply { mkdirs() }
        val saves = File(root, "saves").apply { mkdirs() }
        // Android may keep JNI libraries inside the APK when extractNativeLibs is disabled.
        // dlopen() needs a real filesystem path, so extract the core asset into app-private storage.
        val coreDir = File(root, "cores").apply { mkdirs() }
        val coreFile = File(coreDir, "libpcsx_rearmed_libretro.so")
        try {
            assets.open("cores/libpcsx_rearmed_libretro.so").use { input ->
                FileOutputStream(coreFile, false).use { output -> input.copyTo(output) }
            }
        } catch (e: Exception) {
            status.text = "CORE ASSET EXTRACTION FAILED\n${e.javaClass.simpleName}: ${e.message}\nExpected: assets/cores/libpcsx_rearmed_libretro.so"
            return
        }
        if (!coreFile.isFile || coreFile.length() < 100_000L) {
            status.text = "CORE FILE INVALID\nPath: ${coreFile.absolutePath}\nSize: ${coreFile.length()} bytes"
            return
        }
        corePath = coreFile.absolutePath
        val loaded = EmulatorBridge.nativeLoadCore(coreFile.absolutePath, system.absolutePath, saves.absolutePath)
        status.text = if (loaded) "CORE READY\n${EmulatorBridge.coreStatus()}\nImport a PS1 game you own." else "CORE ERROR\nPath: ${coreFile.absolutePath}\n${EmulatorBridge.coreStatus()}"
    }

    private fun chooseFile(code: Int) {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
            putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
        }
        startActivityForResult(intent, code)
    }

    @Deprecated("Handled for compatibility with the project shell")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK) return
        val uris = mutableListOf<Uri>()
        data?.clipData?.let { clip ->
            for (i in 0 until clip.itemCount) clip.getItemAt(i).uri?.let { uris.add(it) }
        }
        if (uris.isEmpty()) data?.data?.let { uris.add(it) }
        if (uris.isEmpty()) return
        try {
            val root = File(filesDir, "nexus")
            val targetDir = if (requestCode == pickBios) File(root, "system") else File(root, "games")
            targetDir.mkdirs()
            val copied = uris.map { uri ->
                val rawName = queryName(uri)
                val displayName = rawName.substringAfterLast('/').substringAfterLast('\\')
                val safeName = if (displayName.isBlank() || displayName == "." || displayName == "..") {
                    if (requestCode == pickBios) "bios.bin" else "game.bin"
                } else displayName
                val output = File(targetDir, safeName)
                contentResolver.openInputStream(uri)?.use { input ->
                    FileOutputStream(output).use { out -> input.copyTo(out) }
                } ?: throw IllegalStateException("Could not open selected file: $displayName")
                output
            }

            if (requestCode == pickBios) {
                val validBios = copied.filter { looksLikePcsxBios(it) }
                if (validBios.isEmpty()) {
                    status.text = "BIOS COPIED, BUT NOT RECOGNIZED\nPCSX-ReARMed expects a valid BIOS image (512 KB or 4 MB) with a PlayStation BIOS header.\nFiles: ${copied.joinToString { "${it.name} (${it.length()} bytes)" }}"
                    return
                }
                val loaded = reloadCore()
                status.text = if (loaded) "BIOS HEADER CHECK PASSED\n${validBios.joinToString { it.name }}\nCore: ${EmulatorBridge.coreStatus()}" else "BIOS COPIED, CORE RELOAD FAILED\n${EmulatorBridge.coreStatus()}"
            } else {
                // Prefer a CUE descriptor even when the user selected only its BIN.
                // This prevents loading a raw track when a matching disc layout is available.
                val selectedCue = copied.firstOrNull { it.extension.equals("cue", true) }
                val selectedChd = copied.firstOrNull { it.extension.equals("chd", true) }
                val selectedBin = copied.firstOrNull { it.extension.equals("bin", true) }
                val matchingCue = selectedBin?.let { findMatchingCue(it) }
                val gameFile = selectedCue ?: selectedChd ?: matchingCue ?: copied.first()
                if (gameFile.extension.equals("cue", true)) {
                    val missing = cueTrackFilesMissing(gameFile)
                    if (missing.isNotEmpty()) {
                        gameReady = false
                        status.text = "CUE TRACK FILES MISSING\n${missing.joinToString("\n")}\nImport the CUE and every referenced track file together."
                        return
                    }
                }
                val loaded = EmulatorBridge.nativeLoadGame(gameFile.absolutePath)
                gameReady = loaded
                status.text = if (loaded) "GAME LOADED\n${gameFile.name}\nDisc descriptor: ${if (gameFile.extension.equals("cue", true)) "CUE" else "not CUE"}\n${EmulatorBridge.coreStatus()}" else "GAME LOAD FAILED\n${EmulatorBridge.coreStatus()}\nImported: ${copied.joinToString { it.name }}"
            }
        } catch (e: Exception) {
            status.text = "IMPORT ERROR\n${e.message}"
        }
    }

    private fun reloadCore(): Boolean {
        val path = corePath ?: return false
        val root = File(filesDir, "nexus")
        val system = File(root, "system").apply { mkdirs() }
        val saves = File(root, "saves").apply { mkdirs() }
        // nativeLoadCore() already closes any existing core before opening it again.
        // Avoid a separate nativeStop() call during BIOS import.
        gameReady = false
        val loaded = EmulatorBridge.nativeLoadCore(path, system.absolutePath, saves.absolutePath)
        if (!loaded) {
            status.text = "CORE RELOAD FAILED\n${EmulatorBridge.coreStatus()}"
        }
        return loaded
    }

    private fun looksLikePcsxBios(file: File): Boolean {
        if (!file.isFile || (file.length() != 512L * 1024L && file.length() != 4L * 1024L * 1024L)) return false
        return try {
            RandomAccessFile(file, "r").use { input ->
                val header = ByteArray(0x12c + 13)
                input.readFully(header)
                val signatureAtOne = header[1] == 0.toByte() &&
                    header[2] == 0x08.toByte() && header[3] == 0x3c.toByte() &&
                    header[4] == 0x3f.toByte()
                val marker = "PS compatible".toByteArray(Charsets.US_ASCII)
                val signatureAtMarker = marker.indices.all { header[0x12c + it] == marker[it] }
                signatureAtOne || signatureAtMarker
            }
        } catch (_: Exception) {
            false
        }
    }

    private fun findMatchingCue(bin: File): File? {
        val parent = bin.parentFile ?: return null
        val cueFiles = parent.listFiles()?.filter {
            it.isFile && it.extension.equals("cue", true)
        } ?: return null

        // First use the conventional same-basename pair.
        val sameName = cueFiles.firstOrNull {
            it.nameWithoutExtension.equals(bin.nameWithoutExtension, ignoreCase = true)
        }
        if (sameName != null) return sameName

        // Disc dumps sometimes give the CUE and BIN different names.
        // Match the selected BIN against every FILE entry in each CUE.
        val fileLine = Regex("""(?im)^\\s*FILE\\s+(?:"([^"]+)"|(\\S+))""")
        return cueFiles.firstOrNull { cue ->
            val cueText = try {
                cue.readText(Charsets.ISO_8859_1)
            } catch (_: Exception) {
                return@firstOrNull false
            }
            fileLine.findAll(cueText).any { match ->
                val referenced = match.groups[1]?.value ?: match.groups[2]?.value.orEmpty()
                referenced.substringAfterLast('/').substringAfterLast('\\\\')
                    .equals(bin.name, ignoreCase = true)
            }
        }
    }

    private fun cueTrackFilesMissing(cue: File): List<String> {
        val text = try { cue.readText(Charsets.ISO_8859_1) } catch (_: Exception) { return listOf("Cannot read ${cue.name}") }
        val fileLine = Regex("""(?im)^\s*FILE\s+(?:"([^"]+)"|(\S+))""")
        val referenced = fileLine.findAll(text).mapNotNull { it.groups[1]?.value ?: it.groups[2]?.value }.toList()
        if (referenced.isEmpty()) return listOf("No FILE tracks found inside ${cue.name}")
        return referenced.filter { !File(cue.parentFile, it).isFile }.distinct()
    }

    private fun queryName(uri: Uri): String {
        var name = "imported.bin"
        contentResolver.query(uri, null, null, null, null)?.use { cursor ->
            val index = cursor.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME)
            if (index >= 0 && cursor.moveToFirst()) name = cursor.getString(index) ?: name
        }
        return name
    }

    private fun actionButton(value: String) = Button(this).apply {
        text = value
        isAllCaps = false
        textSize = 12f
        setTextColor(Color.WHITE)
        setBackgroundColor(Color.rgb(19, 75, 135))
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        EmulatorBridge.nativeSetSurface(holder.surface)
    }
    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        EmulatorBridge.nativeSetSurface(holder.surface)
    }
    override fun surfaceDestroyed(holder: SurfaceHolder) {
        EmulatorBridge.nativeSetSurface(null)
    }

    override fun onDestroy() {
        handler.removeCallbacks(frameTask)
        gameReady = false
        EmulatorBridge.nativeStop()
        super.onDestroy()
    }
}
