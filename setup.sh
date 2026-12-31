#!/bin/sh
# OpenNighthawk setup for Linux and macOS (experimental): builds the game on this computer from your own copy of F-117A.
#   sh setup.sh                      asks what it needs
#   sh setup.sh --help               every option
# The work is done by tools/setup_unix.py; this only finds Python 3.
cd "$(dirname "$0")" || exit 1
for p in python3 python; do
  if command -v "$p" >/dev/null 2>&1 && "$p" -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null; then
    exec "$p" tools/setup_unix.py "$@"
  fi
done
echo "Setup needs Python 3.9 or newer."
if [ "$(uname -s)" = Darwin ]; then echo "Install Apple's command line tools first: xcode-select --install"
else echo "Install it with your system's package manager (the package is called python3 or python)."; fi
exit 1
