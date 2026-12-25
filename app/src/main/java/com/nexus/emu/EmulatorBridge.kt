package com.nexus.emu

object EmulatorBridge {
    private var available = false
    init {
        try { System.loadLibrary("nexus_native"); available = true }
        catch (_: UnsatisfiedLinkError) { available = false }
    }

    fun isNativeAvailable(): Boolean = available
    external fun nativeVersion(): String
    external fun coreStatus(): String
}
