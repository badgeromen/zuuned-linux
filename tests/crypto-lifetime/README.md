# Qt crypto provider lifetime regression

Run `bash tests/crypto-lifetime/run.sh`. Needs the C++20 compiler, Qt Core/Network
development packages and OpenSSL CLI. No network, application profile or device
is accessed. A throwaway certificate is generated locally; its private key is
deleted before testing, and the temporary directory is removed on exit.

Forty fresh processes retain a SHA256 `QCryptographicHash` before constructing
`QCoreApplication`, matching the application's provider lifetime guard. Each
process races two temporary MD5/SHA256 hashing workers against two certificate
decoder workers, including Qt's initial default TLS configuration. It verifies
known digest values and decoded public keys. All threads join before the guard
is destroyed. Each process has a 15-second timeout; core dumps are disabled.
Set `ZUUNED_CRYPTO_RUNS=100` for a longer run (supported range 1–100).

This covers the startup pattern seen with Arch's Qt OpenSSL hash backend and
OpenSSL 3.6.4. Qt's EVP hash state retains a default-provider reference until its
destruction, preventing temporary hashes from dropping its activation count to
zero during decoder enumeration. It does not establish that every OpenSSL
version is free from concurrency defects.

References: [Qt 6.11.2 hash implementation](https://github.com/qt/qtbase/blob/v6.11.2/src/corelib/tools/qcryptographichash.cpp),
[OpenSSL concurrency report](https://github.com/openssl/openssl/issues/33002).
For isolated diagnosis only, passing `--unanchored` omits the guard. A failure
is timing-dependent and is never required for the regression gate to pass.

October 21 host evidence: the isolated unanchored fixture exited with SIGSEGV
(139), while the guarded fixture passed 40 fresh processes. This executable
links only Qt Core/Network and the C++ runtime, so the reproduction does not
depend on app discovery, image preparation or libzune. Linux `PR_SET_DUMPABLE=0`
also suppresses piped core handlers for subsequent diagnostic runs. After that
fixture-only safeguard, a 100-process guarded run passed 40,000 certificate
decodes and 2,000,000 temporary hashes.
