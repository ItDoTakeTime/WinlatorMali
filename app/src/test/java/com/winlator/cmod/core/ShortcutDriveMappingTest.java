package com.winlator.cmod.core;

import org.junit.Test;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

public class ShortcutDriveMappingTest {
    @Test
    public void rejectsNullBlankAndRelativePaths() {
        assertNull(ShortcutDriveMapping.resolveTarget(null));
        assertNull(ShortcutDriveMapping.resolveTarget(""));
        assertNull(ShortcutDriveMapping.resolveTarget("   "));
        assertNull(ShortcutDriveMapping.resolveTarget("Download/Game"));
    }

    @Test
    public void resolvesAnExistingAbsoluteDirectory() throws IOException {
        File directory = Files.createTempDirectory("winlator-drive-a").toFile();
        try {
            assertEquals(directory.getCanonicalFile(),
                    ShortcutDriveMapping.resolveTarget(directory.getAbsolutePath()));
        } finally {
            directory.delete();
        }
    }

    @Test
    public void rejectsARegularFile() throws IOException {
        File file = File.createTempFile("winlator-drive-a", ".tmp");
        try {
            assertNull(ShortcutDriveMapping.resolveTarget(file.getAbsolutePath()));
        } finally {
            file.delete();
        }
    }

    @Test
    public void rejectsAMissingDirectory() {
        File missing = new File(System.getProperty("java.io.tmpdir"),
                "winlator-drive-a-missing-" + System.nanoTime());
        assertNull(ShortcutDriveMapping.resolveTarget(missing.getAbsolutePath()));
    }
}
