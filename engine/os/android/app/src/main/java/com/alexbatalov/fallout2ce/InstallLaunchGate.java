package com.alexbatalov.fallout2ce;

// Ensures exactly one installer launch path runs when UI ACTION_VIEW and the
// worker-thread PackageInstaller timeout fallback race each other.
final class InstallLaunchGate {
    private boolean claimed;

    synchronized boolean tryClaim() {
        if (claimed) {
            return false;
        }
        claimed = true;
        return true;
    }
}
