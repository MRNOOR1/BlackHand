package com.blackhand.os

object NativeBridge {
    @Volatile
    private var loaded = false

    fun load() {
        if (!loaded) {
            System.loadLibrary("blackhand_core")
            loaded = true
        }
    }

    external fun ping(): String
}
