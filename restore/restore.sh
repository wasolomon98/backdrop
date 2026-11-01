#!/bin/sh
while read -r k v; do gsettings set org.gnome.desktop.background "$k" "$v"; done < "$(dirname "$0")/original.settings"
