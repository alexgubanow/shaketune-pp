#!/bin/sh
set -eu

program=$1
repository=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
version=v$("$program" --version)
asset=shaketune-aarch64.zip
content=$(mktemp -d)
trap 'rm -rf "$content"' EXIT

strip "$program" -o "$content/shaketune"
"$program" licences >"$content/LICENCES.txt"
install -m 755 "$repository/package/install.sh" "$content/install.sh"
install -m 644 "$repository/klipper/shaketune.cfg" "$repository/README.md" "$content"
cat >"$content/release_info.json" <<JSON
{
  "project_name": "shaketune-pp",
  "project_owner": "alexgubanow",
  "version": "$version",
  "asset_name": "$asset"
}
JSON
chmod 755 "$content"
rm -f "$asset"
output=$PWD/$asset
(cd "$content" && zip -qX "$output" ./*)
echo "$asset $version"
