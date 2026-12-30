# TLS on Classic Mac OS

Weststar embeds the PEM roots from `WESTSTAR_CA_BUNDLE` at build time.
The default is `/etc/ssl/certs/ca-certificates.crt` on the build host.
Inspect that trust store before distributing a build, especially any local
roots. Rebuild to update it. Set the Mac's date, time and time zone
correctly for certificate validity checks.

## Private installation

1. On a trusted host, in a private directory, run
   `python3 /path/to/ports/classic/tls/seed.py Weststar.seed`.
2. Transfer the file as a binary data fork beside the Weststar application
   on a private, writable volume. Keep it out of source control, release
   images and logs. Discard the host copy after transfer.
3. Generate a **new** file for every installation, copied disk or restored
   backup. Shut down the application first. Never resume a snapshot
   containing a running instance. Use a fresh installation after a suspected
   compromise.

The seed contains 64 bytes from the host's system random source and a
SHA-256 checksum. On first use the application initializes Mbed TLS
HMAC_DRBG, adds any available guest `getentropy` output, then writes and
flushes the next seed before supplying random bytes. An absent, damaged
or unwritable seed causes initialization to fail. Reprovision in that case.

The checksum detects accidental corruption. Anyone able to read or replace
the seed, restore disk state or inspect process memory can compromise
future randomness. The design depends on a trusted host, isolated guest
and private storage. Do not use this experimental port for credentials.
