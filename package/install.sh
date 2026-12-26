#!/bin/sh
set -eu

folder=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
user=$(id -un)
printer_data=${PRINTER_DATA:-$HOME/printer_data}
moonraker_conf=$printer_data/config/moonraker.conf
allowed_services=$printer_data/moonraker.asvc

stop() {
    echo "error: $1" >&2
    exit 1
}

[ "$user" != root ] || stop "run this as the user of Klipper, without sudo"
[ "$folder" = "$HOME/shaketune" ] || stop "unpack the zip to $HOME/shaketune, this is $folder"
[ -d "$printer_data/config" ] || stop "$printer_data/config does not exist, set PRINTER_DATA"
chmod +x "$folder/shaketune"
version=$("$folder/shaketune" --version) || stop "the program needs a 64-bit ARM system, this one is $(uname -m)"
echo "Installing Shake&Tune++ $version"

old_service=shaketune@$user.service
if [ -e /etc/systemd/system/shaketune@.service ]; then
    echo "Removing the old service $old_service"
    sudo systemctl disable --now "$old_service"
    sudo rm /etc/systemd/system/shaketune@.service
fi

sudo tee /etc/systemd/system/shaketune.service >/dev/null <<UNIT
[Unit]
Description=Shake&Tune++ service for Klipper
After=klipper.service

[Service]
User=$user
ExecStart=$folder/shaketune serve --socket $printer_data/comms/klippy.sock --output-dir $printer_data/config/ShakeTune_results
Restart=always
RestartSec=5
Nice=5

[Install]
WantedBy=multi-user.target
UNIT
sudo systemctl daemon-reload
sudo systemctl enable shaketune.service
sudo systemctl restart shaketune.service

macros=$printer_data/config/shaketune.cfg
if [ -e "$macros" ] && [ ! -L "$macros" ]; then
    mv "$macros" "$macros.old"
    echo "Your previous shaketune.cfg is now $macros.old"
fi
ln -sfn "$folder/shaketune.cfg" "$macros"

if [ -f "$allowed_services" ] && ! grep -qx shaketune "$allowed_services"; then
    [ -z "$(tail -c 1 "$allowed_services")" ] || echo >>"$allowed_services"
    echo shaketune >>"$allowed_services"
fi
if [ -f "$moonraker_conf" ] && ! grep -q '^\[update_manager shaketune\]' "$moonraker_conf"; then
    cat >>"$moonraker_conf" <<CONF

[update_manager shaketune]
type: zip
channel: beta
repo: alexgubanow/shaketune-pp
path: $folder
managed_services: shaketune klipper
CONF
    echo "Added Shake&Tune++ to the update manager in $moonraker_conf"
    sudo systemctl restart moonraker || echo "Restart Moonraker yourself to see the updates"
fi

echo
echo "Installed. Now:"
if ! grep -qs '^\[include shaketune.cfg\]' "$printer_data/config/printer.cfg"; then
    echo "- Add [include shaketune.cfg] near the top of printer.cfg."
fi
if grep -qs '^\[shaketune\]' "$printer_data"/config/*.cfg; then
    echo "- Comment out [shaketune], the section of the original Shake&Tune: both have the same macros."
fi
echo "- Restart Klipper."
