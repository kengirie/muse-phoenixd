#!/bin/sh
# Start phoenixd (testnet or mainnet) with the CONNECT shim.
# Usage: ./run.sh [testnet|mainnet]
# Expects ./phoenixd and ./connect_shim.so next to this script,
# and https_proxy set in the environment.
set -eu
cd "$(dirname "$0")"
CHAIN="${1:-testnet}"
mkdir -p "home-$CHAIN"
chmod 700 "home-$CHAIN"
eval "$(python3 - <<'PY'
import os, socket, base64, shlex
from urllib.parse import urlparse
pu = urlparse(os.environ.get("https_proxy") or os.environ["HTTPS_PROXY"])
ip = socket.gethostbyname(pu.hostname)
auth = base64.b64encode(f"{pu.username}:{pu.password or ''}".encode()).decode() if pu.username else ""
print(f"export SHIM_PROXY_HOST={shlex.quote(ip)}")
print(f"export SHIM_PROXY_PORT={pu.port or 3128}")
print(f"export SHIM_PROXY_AUTH={shlex.quote(auth)}")
PY
)"
export HOME="$PWD/home-$CHAIN"
export LD_PRELOAD="$PWD/connect_shim.so"
exec ./phoenixd --chain="$CHAIN" --verbose
