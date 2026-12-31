package com.alexbatalov.fallout2ce;

import java.util.HashSet;
import java.util.Set;

// Pure-Java bounds guard for iterative SAF folder traversal (FolderSource):
// prevents StackOverflowError from unbounded depth, infinite loops on cyclic
// document providers and OOM from unbounded entry accumulation.
final class FolderWalkGuard {
    static final int MAX_DEPTH = 64;
    static final int MAX_ENTRIES = 100000;

    private final Set<String> enteredFolders = new HashSet<>();
    private int fileCount;

    // Returns true only the first time [documentId] is entered within [0, MAX_DEPTH].
    boolean enterFolder(String documentId, int depth) {
        if (documentId == null || depth < 0 || depth > MAX_DEPTH) {
            return false;
        }
        return enteredFolders.add(documentId);
    }

    // Counts a file entry; returns false once MAX_ENTRIES is exceeded.
    boolean addFileEntry() {
        if (fileCount >= MAX_ENTRIES) {
            return false;
        }
        fileCount++;
        return true;
    }
}
