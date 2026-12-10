#!/bin/bash
# ==============================================================================
#  Superalloy 3 — macOS installer (wavRely Mastering Systems)
#
#  Installs both formats system-wide:
#    Superalloy 3.component  ->  /Library/Audio/Plug-Ins/Components/   (Logic Pro, AU hosts)
#    Superalloy 3.vst3       ->  /Library/Audio/Plug-Ins/VST3/         (Ableton, Cubase, Reaper, ...)
#  then clears the download quarantine flag, checks both signatures, refreshes the
#  Audio Unit cache and runs Apple's auval on the installed Audio Unit.
#
#  Run it in Terminal:  type  bash  and a space, drag this file into the window, press Return.
#  You will be asked for your Mac login password (needed to write to /Library).
# ==============================================================================
set -u

PRODUCT="Superalloy 3"
AU_TYPE="aufx"
AU_SUBTYPE="Sal3"
AU_MANUFACTURER="Wvry"

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC_AU="$HERE/$PRODUCT.component"
SRC_VST3="$HERE/$PRODUCT.vst3"
DEST_AU="/Library/Audio/Plug-Ins/Components"
DEST_VST3="/Library/Audio/Plug-Ins/VST3"

fail() { echo; echo "INSTALL FAILED: $1"; echo; exit 1; }

echo
echo "Superalloy 3 installer"
echo "----------------------"

[ -d "$SRC_AU" ]   || fail "\"$PRODUCT.component\" is not next to this script. Run it from the unzipped Superalloy3-macOS folder."
[ -d "$SRC_VST3" ] || fail "\"$PRODUCT.vst3\" is not next to this script. Run it from the unzipped Superalloy3-macOS folder."

echo "Your Mac login password is needed to install into /Library (nothing is shown while you type)."
sudo -v || fail "administrator password not accepted."

install_bundle() {
    local src="$1" destdir="$2" name dest
    name="$(basename "$src")"
    dest="$destdir/$name"
    sudo mkdir -p "$destdir"                         || fail "could not create $destdir"
    sudo rm -rf "$dest"                              || fail "could not remove the old $dest"
    sudo ditto "$src" "$dest"                        || fail "could not copy $name to $destdir"
    sudo xattr -dr com.apple.quarantine "$dest" 2>/dev/null
    if xattr -r "$dest" 2>/dev/null | grep -q com.apple.quarantine; then
        fail "the quarantine flag is still set on $dest"
    fi
    codesign --verify --deep --strict "$dest" 2>/dev/null || fail "signature check failed on $dest"
    echo "  installed  $dest"
}

install_bundle "$SRC_AU"   "$DEST_AU"
install_bundle "$SRC_VST3" "$DEST_VST3"

# Copies in the per-user folders would be found as well and could shadow this install.
for old in "$HOME/Library/Audio/Plug-Ins/Components/$PRODUCT.component" \
           "$HOME/Library/Audio/Plug-Ins/VST3/$PRODUCT.vst3" \
           "$DEST_AU/$PRODUCT.vst3" \
           "$DEST_VST3/$PRODUCT.component"; do
    if [ -e "$old" ]; then
        echo "  note: an extra copy exists at \"$old\" — delete it so hosts load the new one."
    fi
done

echo
echo "Refreshing the Audio Unit cache and validating with auval ..."
killall -9 AudioComponentRegistrar >/dev/null 2>&1
sleep 2
AUVAL_LOG="$(mktemp -t superalloy3_auval)"
if auval -v "$AU_TYPE" "$AU_SUBTYPE" "$AU_MANUFACTURER" >"$AUVAL_LOG" 2>&1 \
   && grep -q "AU VALIDATION SUCCEEDED" "$AUVAL_LOG"; then
    echo "  auval: AU VALIDATION SUCCEEDED"
    rm -f "$AUVAL_LOG"
else
    echo "  auval did not pass. Full log: $AUVAL_LOG"
    fail "Audio Unit validation failed — send the log above to wavRely."
fi

echo
echo "Done."
echo "  Logic Pro: open Settings > Plug-in Manager, select \"wavRely Mastering Systems\","
echo "             click \"Reset & Rescan Selection\". Superalloy 3 is under Audio Units > wavRely Mastering Systems."
echo "  VST3 hosts: rescan plug-ins."
echo
exit 0
