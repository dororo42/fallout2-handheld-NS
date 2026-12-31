package com.alexbatalov.fallout2ce;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

public class InstallLaunchGateTest {
    @Test
    public void onlyFirstClaimWinsInEitherTimeoutOrder() {
        InstallLaunchGate uiFirst = new InstallLaunchGate();
        assertTrue(uiFirst.tryClaim());      // UI runnable claims before worker timeout
        assertFalse(uiFirst.tryClaim());     // timed-out worker must not launch PackageInstaller

        InstallLaunchGate timeoutFirst = new InstallLaunchGate();
        assertTrue(timeoutFirst.tryClaim()); // worker timeout claims fallback
        assertFalse(timeoutFirst.tryClaim()); // late UI runnable must not launch ACTION_VIEW
    }

    @Test
    public void concurrentClaimsHaveExactlyOneWinner() throws Exception {
        final int n = 16;
        final InstallLaunchGate gate = new InstallLaunchGate();
        final AtomicInteger winners = new AtomicInteger(0);
        final CountDownLatch ready = new CountDownLatch(n);
        final CountDownLatch start = new CountDownLatch(1);
        final CountDownLatch done = new CountDownLatch(n);
        List<Thread> threads = new ArrayList<>();
        for (int i = 0; i < n; i++) {
            Thread t = new Thread(() -> {
                ready.countDown();
                try {
                    start.await(5, TimeUnit.SECONDS);
                    if (gate.tryClaim()) {
                        winners.incrementAndGet();
                    }
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                } finally {
                    done.countDown();
                }
            });
            t.start();
            threads.add(t);
        }
        assertTrue(ready.await(5, TimeUnit.SECONDS));
        start.countDown();
        assertTrue(done.await(5, TimeUnit.SECONDS));
        for (Thread t : threads) {
            t.join(2000);
        }
        assertEquals(1, winners.get());
    }
}
