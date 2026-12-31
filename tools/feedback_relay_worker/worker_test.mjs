#!/usr/bin/env node
// Black-box tests for feedback_relay_worker/worker.js (no build step required).

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

const src = readFileSync(new URL("./worker.js", import.meta.url), "utf8");
const mod = await import("data:text/javascript;base64," + Buffer.from(src, "utf8").toString("base64"));
const worker = mod.default;
const internal = mod._internal;

function makeRequest({ origin, method = "POST", path = "/v1/feedback", ip = "203.0.113.10", body } = {}) {
  const headers = {
    "Content-Type": "application/json",
    "X-F2-App": "fallout2-handheld",
  };
  if (origin !== undefined) headers["Origin"] = origin;
  if (ip !== undefined) headers["CF-Connecting-IP"] = ip;
  const payload = body !== undefined ? JSON.stringify(body) : JSON.stringify({ text: "hello", report: "r", userNote: "u" });
  return new Request("https://feedback.example.workers.dev" + path, {
    method,
    headers,
    body: method === "GET" || method === "OPTIONS" ? undefined : payload,
  });
}

async function testBrowserCorsAndOriginBlocked() {
  internal.resetRateLimitsForTest();
  // Cross-origin preflight must NOT grant permissive CORS / X-F2-App header allowance.
  const preflight = await worker.fetch(
    makeRequest({ method: "OPTIONS", origin: "https://evil.example.com", path: "/v1/feedback" }),
    {}
  );
  assert.ok(preflight.status >= 400, `OPTIONS preflight should be rejected, got ${preflight.status}`);
  assert.notEqual(preflight.headers.get("Access-Control-Allow-Origin"), "*", "ACAO must not be *");

  // Cross-origin browser POST carrying Origin header must be refused before hitting GAS.
  let gasCalled = false;
  const oldFetch = globalThis.fetch;
  globalThis.fetch = async () => {
    gasCalled = true;
    return new Response('{"ok":true}', { status: 200 });
  };
  try {
    const res = await worker.fetch(
      makeRequest({ origin: "https://evil.example.com", ip: "203.0.113.11" }),
      { GAS_WEBHOOK_URL: "https://script.google.com/macros/s/fake/exec" }
    );
    assert.ok(res.status >= 400, `cross-origin POST should fail, got ${res.status}`);
    assert.equal(gasCalled, false, "cross-origin browser POST reached email backend");
  } finally {
    globalThis.fetch = oldFetch;
  }

  // Native Android HttpURLConnection request (no Origin header) succeeds.
  const oldFetch2 = globalThis.fetch;
  globalThis.fetch = async () => new Response('{"ok":true}', { status: 200 });
  try {
    const okRes = await worker.fetch(
      makeRequest({ origin: undefined, ip: "203.0.113.12" }),
      { GAS_WEBHOOK_URL: "https://script.google.com/macros/s/fake/exec" }
    );
    assert.equal(okRes.status, 200);
    const data = await okRes.json();
    assert.equal(data.ok, true);
  } finally {
    globalThis.fetch = oldFetch2;
  }
}

async function testGasDeliveryValidation() {
  const cases = [
    { name: "html login page 200", status: 200, body: "<html><title>Sign in - Google Accounts</title></html>", expectOk: false },
    { name: "empty body 200", status: 200, body: "", expectOk: false },
    { name: "json ok:false", status: 200, body: '{"ok":false,"error":"send_failed"}', expectOk: false },
    { name: "json ok:true", status: 200, body: '{"ok":true}', expectOk: true },
    { name: "plain text", status: 200, body: "OK", expectOk: false },
  ];
  let ipCounter = 20;
  for (const c of cases) {
    internal.resetRateLimitsForTest();
    const oldFetch = globalThis.fetch;
    globalThis.fetch = async (url) => {
      const s = String(url);
      if (s.includes("script.google.com")) {
        return new Response("", {
          status: 302,
          headers: { Location: "https://script.googleusercontent.com/macros/echo?userContent=test" },
        });
      }
      const r = new Response(c.body, { status: c.status });
      return r;
    };
    try {
      const res = await worker.fetch(
        makeRequest({ origin: undefined, ip: `203.0.113.${ipCounter++}` }),
        { GAS_WEBHOOK_URL: "https://script.google.com/macros/s/fake/exec" }
      );
      const data = await res.json();
      assert.equal(res.status === 200 && data.ok === true, c.expectOk, `GAS case "${c.name}" mismatch: got status=${res.status} body=${JSON.stringify(data)}`);
    } finally {
      globalThis.fetch = oldFetch;
    }
  }

  // Redirect to attacker domain must not be followed/fetched and must fail.
  internal.resetRateLimitsForTest();
  let evilFetched = false;
  const oldFetch = globalThis.fetch;
  globalThis.fetch = async (url) => {
    const s = String(url);
    if (s.startsWith("https://script.google.com/")) {
      return new Response("", { status: 302, headers: { Location: "https://evil.example.com/steal" } });
    }
    evilFetched = true;
    return new Response('{"ok":true}', { status: 200 });
  };
  try {
    const res = await worker.fetch(
      makeRequest({ origin: undefined, ip: "203.0.113.199" }),
      { GAS_WEBHOOK_URL: "https://script.google.com/macros/s/fake/exec" }
    );
    assert.ok(res.status >= 500, "untrusted redirect target must cause delivery failure");
    assert.equal(evilFetched, false, "worker fetched attacker-controlled redirect target");
  } finally {
    globalThis.fetch = oldFetch;
  }
}

const tests = [
  ["Browser CORS / Origin abuse blocked while native works", testBrowserCorsAndOriginBlocked],
  ["GAS delivery strictly validates JSON ok:true and Google hosts", testGasDeliveryValidation],
];

let failed = 0;
for (const [name, fn] of tests) {
  try {
    await fn();
    console.log(`PASS: ${name}`);
  } catch (err) {
    failed++;
    console.error(`FAIL: ${name}`);
    console.error(err && err.stack ? err.stack : String(err));
  }
}

if (failed > 0) {
  console.error(`${failed} worker test(s) failed`);
  process.exit(1);
}
console.log("All worker tests passed");
