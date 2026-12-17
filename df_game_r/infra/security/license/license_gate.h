#ifndef CN12_LICENSE_GATE_H
#define CN12_LICENSE_GATE_H

namespace cn12_license {
// Call only after daemon fork, before any game/database/network initialization.
// A fresh online signed lease is mandatory in a production build, except on
// hosts without a public IPv4 address (private/LAN VMs run unrestricted).
bool Start(const char* instance_id, unsigned channel_id);
// Nonblocking: only atomics and CLOCK_MONOTONIC, safe from the game main loop.
bool ShouldShutdown();
// Join the bounded-I/O verifier before process teardown.
void Stop();
}

#endif
