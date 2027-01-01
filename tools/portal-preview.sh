#!/usr/bin/env bash
# Pulls the provisioning portal's HTML out of the raw string literal in
# src/provision.cpp and writes it to build/, so the page can be looked at in a
# browser without flashing a device and joining its access point.
#
#   tools/portal-preview.sh && open build/portal.html
#
# The page asks /portal-info whether this is a first run or a reconnect. Opened
# as a file that request fails, the catch swallows it, and you get the first-run
# form -- which is the one that matters. Pass `reconfig` to get the other one:
# the flag is forced on in the copy rather than fetched.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
perl -0777 -ne 'print $1 if /R"rawhtml\((.*)\)rawhtml"/s' src/provision.cpp > build/portal.html

if [ "${1:-}" = "reconfig" ]; then
  perl -pi -e 's{fetch\(./portal-info.\).then\(r=>r.json\(\)\)}{Promise.resolve({reconfig:true})}' build/portal.html
  echo "build/portal.html (reconnect mode)"
else
  echo "build/portal.html (first run)"
fi
