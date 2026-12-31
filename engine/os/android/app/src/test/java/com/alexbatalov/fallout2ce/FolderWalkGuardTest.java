package com.alexbatalov.fallout2ce;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class FolderWalkGuardTest {
    @Test
    public void uniqueFolderTreeWithinDepthIsAllowed() {
        FolderWalkGuard guard = new FolderWalkGuard();
        assertTrue(guard.enterFolder("root", 0));
        for (int d = 1; d <= FolderWalkGuard.MAX_DEPTH; d++) {
            assertTrue(guard.enterFolder("folder-" + d, d));
        }
        for (int i = 0; i < 100; i++) {
            assertTrue(guard.addFileEntry());
        }
    }

    @Test
    public void cyclicOrDuplicateDocumentIdsAreRejected() {
        FolderWalkGuard guard = new FolderWalkGuard();
        assertTrue(guard.enterFolder("A", 0));
        assertTrue(guard.enterFolder("B", 1));
        assertFalse(guard.enterFolder("A", 2)); // cycle B -> A
        assertFalse(guard.enterFolder("B", 2)); // alias duplicate of B
        assertFalse(guard.enterFolder(null, 1));
    }

    @Test
    public void excessiveDepthIsRejected() {
        FolderWalkGuard guard = new FolderWalkGuard();
        assertFalse(guard.enterFolder("too-deep", FolderWalkGuard.MAX_DEPTH + 1));
        assertFalse(guard.enterFolder("negative", -1));
    }

    @Test
    public void unboundedFileEntriesAreRejected() {
        FolderWalkGuard guard = new FolderWalkGuard();
        for (int i = 0; i < FolderWalkGuard.MAX_ENTRIES; i++) {
            assertTrue(guard.addFileEntry());
        }
        assertFalse(guard.addFileEntry());
    }
}
