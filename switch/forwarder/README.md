# Experimental: nx-hbloader derived NSP forwarder

Loads sdmc:/switch/fallout2-ce.nro and returns to HOME when the game exits.

**Status: NOT working on real hardware (2026-12-31).** Installed as an NSP it stays on a
black screen before the inner NRO main() runs. The verified ways to get a HOME-menu
icon are the standard generator (https://nsp-forwarder.n8.io, target
sdmc:/switch/fallout2-ce.nro) or Sphaira's forwarder. Kept for a future fix of the
same-process CodeMemory load path; see docs/SWITCH_PORT.md §5.
