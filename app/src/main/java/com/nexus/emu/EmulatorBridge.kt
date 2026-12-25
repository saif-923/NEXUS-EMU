package com.nexus.emu

object EmulatorBridge {
    init { System.loadLibrary("nexus_native") }
    external fun nativeVersion(): String
    external fun coreStatus(): String
    external fun nativeDiagnostics(): String
    external fun nativeLoadCore(path: String, systemDir: String, saveDir: String): Boolean
    external fun nativeLoadGame(path: String): Boolean
    external fun nativeRunFrame()
    external fun nativeSetSurface(surface: android.view.Surface?)
    external fun nativeSetButton(button: Int, pressed: Boolean)
    external fun nativeSaveState(path: String): Boolean
    external fun nativeLoadState(path: String): Boolean
    external fun nativeStop()
}
