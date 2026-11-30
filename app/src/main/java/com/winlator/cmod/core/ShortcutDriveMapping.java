package com.winlator.cmod.core;

import java.io.File;
import java.io.IOException;

/** Validates host directories that can be exposed as per-shortcut Wine drives. */
public final class ShortcutDriveMapping {
    private ShortcutDriveMapping() {}

    public static File resolveTarget(String configuredPath) {
        if (configuredPath == null || configuredPath.trim().isEmpty()) return null;

        File requested = new File(configuredPath.trim());
        if (!requested.isAbsolute()) return null;

        try {
            File target = requested.getCanonicalFile();
            return target.isDirectory() && target.canRead() ? target : null;
        } catch (IOException ignored) {
            return null;
        }
    }
}
