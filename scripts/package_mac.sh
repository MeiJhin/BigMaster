#!/usr/bin/env bash
# Fabrique le .pkg macOS (AU + VST3 + CLAP) à partir du build Release universel.
# Usage (sur un Mac, après la compilation) : scripts/package_mac.sh [dossier_build]
# Résultat : installer/Output/<Nom> <version> macOS.pkg
# Signature « ad hoc » seulement (pas de compte développeur Apple : usage privé).
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD="${1:-build}"
source "$BUILD/bm_info.sh"                      # BM_PRODUCT_NAME, BM_VERSION (depuis CMakeLists.txt)
ART="$BUILD/BigMaster_artefacts/Release"
WORK="$BUILD/pkg"
OUT="installer/Output"
ID="com.bigaudio.bigmaster"
rm -rf "$WORK" && mkdir -p "$WORK/au" "$WORK/vst3" "$WORK/clap" "$WORK/res" "$OUT"

cp -R "$ART/AU/$BM_PRODUCT_NAME.component"   "$WORK/au/"
cp -R "$ART/VST3/$BM_PRODUCT_NAME.vst3"      "$WORK/vst3/"
cp -R "$ART/CLAP/$BM_PRODUCT_NAME.clap"      "$WORK/clap/"
for b in "$WORK/au/$BM_PRODUCT_NAME.component" "$WORK/vst3/$BM_PRODUCT_NAME.vst3" "$WORK/clap/$BM_PRODUCT_NAME.clap"; do
  codesign --force --deep --sign - "$b"
done

pkgbuild --root "$WORK/au"   --identifier "$ID.au"   --version "$BM_VERSION" --install-location "/Library/Audio/Plug-Ins/Components" "$WORK/au.pkg"
pkgbuild --root "$WORK/vst3" --identifier "$ID.vst3" --version "$BM_VERSION" --install-location "/Library/Audio/Plug-Ins/VST3"       "$WORK/vst3.pkg"
pkgbuild --root "$WORK/clap" --identifier "$ID.clap" --version "$BM_VERSION" --install-location "/Library/Audio/Plug-Ins/CLAP"       "$WORK/clap.pkg"

cp LISEZMOI.txt "$WORK/res/LISEZMOI.txt"
cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>$BM_PRODUCT_NAME $BM_VERSION</title>
  <readme file="LISEZMOI.txt"/>
  <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <os-version min="11.0"/>
  <choices-outline>
    <line choice="au"/>
    <line choice="vst3"/>
    <line choice="clap"/>
  </choices-outline>
  <choice id="au"   title="Audio Unit (Logic Pro, GarageBand…)"><pkg-ref id="$ID.au"/></choice>
  <choice id="vst3" title="VST3"><pkg-ref id="$ID.vst3"/></choice>
  <choice id="clap" title="CLAP"><pkg-ref id="$ID.clap"/></choice>
  <pkg-ref id="$ID.au">au.pkg</pkg-ref>
  <pkg-ref id="$ID.vst3">vst3.pkg</pkg-ref>
  <pkg-ref id="$ID.clap">clap.pkg</pkg-ref>
</installer-gui-script>
EOF
productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" --resources "$WORK/res" \
  "$OUT/$BM_PRODUCT_NAME $BM_VERSION macOS.pkg"
echo "Paquet : $OUT/$BM_PRODUCT_NAME $BM_VERSION macOS.pkg"
