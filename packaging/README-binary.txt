MRTKLIB prebuilt binary for Linux
=================================

  ./mrtk --version
  ./mrtk --help
  ./mrtk <subcommand> --help

conf/ holds the sample configuration files. Documentation:
https://h-shiono.github.io/MRTKLIB/

The binary needs glibc 2.28 or later (Debian 10, Ubuntu 20.04, RHEL 8,
Raspberry Pi OS Bullseye and later) and nothing else. On a Raspberry Pi use
the aarch64 archive on a 64-bit OS. On Windows, run the x86_64 archive under
WSL2.

Licence: LICENSE (MRTKLIB) and THIRD_PARTY_NOTICES.txt (code linked into the
binary).
