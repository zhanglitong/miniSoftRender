#!/usr/bin/env bash
# ============================================================================
#  miniSoftRender - local release build / package / publish  (Linux / WSL2 x64)
#
#  Zero Python dependency: only CMake >= 3.20, git and (optional) gh CLI.
#  Usage:
#    ./build_release.sh                  build Release, package, generate manifest
#    ./build_release.sh --publish        same as above + create/upload GitHub Release
#    ./build_release.sh --skip-build     package existing bin/LinuxReleasex64 only
#    ./build_release.sh --notes-only     only generate version + release notes
#    ./build_release.sh --version v0.2.0 override semantic version
#    ./build_release.sh --from-tag v0.1.0 count commits after an explicit tag
#    ./build_release.sh --repo owner/repo override GitHub repository for manifest
#    ./build_release.sh --jobs 4         parallel build jobs (default: min(nproc,8))
# ============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

PUBLISH=0
SKIP_BUILD=0
NOTES_ONLY=0
JOBS=0
VERSION_ARG=""
FROM_TAG_ARG=""
REPO_ARG=""

usage() {
    cat <<EOF
Usage: ./build_release.sh [options]
  --publish           create or update GitHub Release (requires gh auth login)
  --skip-build        package existing bin/LinuxReleasex64 only
  --notes-only        only generate version / RELEASE_NOTES.md / CHANGELOG.md
  --version vX.Y.Z    override auto-computed semantic version
  --from-tag TAG      start commit range from TAG instead of latest v* tag
  --repo owner/repo   GitHub repository used for manifest download URLs
  --jobs N            parallel build jobs (default: min(nproc,8))
  --help              show this help
EOF
    exit "${1:-1}"
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --publish)    PUBLISH=1; shift ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        --notes-only) NOTES_ONLY=1; shift ;;
        --version)    [[ $# -ge 2 ]] || { echo "[ERROR] --version requires a value"; exit 1; }
                      VERSION_ARG="$2"; shift 2 ;;
        --from-tag)   [[ $# -ge 2 ]] || { echo "[ERROR] --from-tag requires a value"; exit 1; }
                      FROM_TAG_ARG="$2"; shift 2 ;;
        --repo)       [[ $# -ge 2 ]] || { echo "[ERROR] --repo requires a value"; exit 1; }
                      REPO_ARG="$2"; shift 2 ;;
        --jobs)       [[ $# -ge 2 ]] || { echo "[ERROR] --jobs requires a value"; exit 1; }
                      JOBS="$2"; shift 2 ;;
        -h|--help)    usage 0 ;;
        *)            echo "[ERROR] Unknown option: $1"; usage 1 ;;
    esac
done

if [[ "$JOBS" == "0" ]]; then
    JOBS="$(nproc 2>/dev/null || echo 4)"
    (( JOBS > 8 )) && JOBS=8
fi

RELEASE_DIR="out/release"
PACKAGE_DIR="$RELEASE_DIR/packages"
NOTES_FILE="$RELEASE_DIR/RELEASE_NOTES.md"
CHANGELOG_FILE="$RELEASE_DIR/CHANGELOG.md"
VERSION_FILE="$RELEASE_DIR/version.env"
COMMITS_FILE="$RELEASE_DIR/commits.txt"
HTML_FILE="$RELEASE_DIR/CHANGELOG.html"
SOURCE_HTML="docs/CHANGELOG.html"
MANIFEST_FILE="$RELEASE_DIR/manifest.json"
BIN_DIR="bin/LinuxReleasex64"
DATA_DIR="bin/data"
REPO="${REPO_ARG:-zhanglitong/miniSoftRender}"

echo "=== miniSoftRender local release (Linux x64) ==="
echo "Root: $ROOT"

command -v cmake >/dev/null 2>&1 || { echo "[ERROR] cmake not found in PATH"; exit 1; }
command -v git   >/dev/null 2>&1 || { echo "[ERROR] git not found in PATH"; exit 1; }

mkdir -p "$PACKAGE_DIR"

# ---- 1. Version + release notes from git commits --------------------------
NOTES_ARGS=(-DREPO_ROOT=. "-DNOTES_FILE=$NOTES_FILE" "-DCHANGELOG_FILE=$CHANGELOG_FILE" "-DVERSION_FILE=$VERSION_FILE" "-DCOMMITS_FILE=$COMMITS_FILE")
[[ -n "$VERSION_ARG"  ]] && NOTES_ARGS+=("-DVERSION=$VERSION_ARG")
[[ -n "$FROM_TAG_ARG" ]] && NOTES_ARGS+=("-DFROM_TAG=$FROM_TAG_ARG")

cmake "${NOTES_ARGS[@]}" -P scripts/release_notes.cmake || {
    echo "[ERROR] Failed to generate release notes (no new commits since last tag?)"
    exit 1
}

VERSION="$(sed -n 's/^version=//p' "$VERSION_FILE" | tr -d '\r')"
DISPLAY_VERSION="$(sed -n 's/^display_version=//p' "$VERSION_FILE" | tr -d '\r')"
RELEASE_DATE="$(sed -n 's/^date=//p' "$VERSION_FILE" | tr -d '\r')"
[[ -n "$VERSION" ]] || { echo "[ERROR] Cannot read version from $VERSION_FILE"; exit 1; }
[[ -n "$DISPLAY_VERSION" ]] || DISPLAY_VERSION="$VERSION"
echo "Version: $VERSION (display: $DISPLAY_VERSION)"

if [[ "$NOTES_ONLY" == "1" ]]; then
    echo "=== Done. Output: $RELEASE_DIR ==="
    exit 0
fi

# ---- 2. Configure + build Release ----------------------------------------
if [[ "$SKIP_BUILD" == "0" ]]; then
    cmake --preset linux-release
    # tool.resource.cc generates .fers and built-in shaders; must precede core
    cmake --build --preset linux-release --target tool.resource.cc
    cmake --build --preset linux-release --parallel "$JOBS" --target \
        core rs.vulkan tool.optimize tool.convert tool.project.stats tool.las2pco
fi

[[ -d "$BIN_DIR" ]] || { echo "[ERROR] Output directory not found: $BIN_DIR"; exit 1; }

# ---- 3. Package + manifest -----------------------------------------------
PACKAGE="$PACKAGE_DIR/miniSoftRender-${VERSION}-linux64.tar.gz"
cmake "-DBIN_DIR=$BIN_DIR" "-DDATA_DIR=$DATA_DIR" "-DOUTPUT=$PACKAGE" \
    -P scripts/package_release.cmake

cmake "-DVERSION=$VERSION" "-DNOTES_FILE=$NOTES_FILE" "-DPACKAGE_DIR=$PACKAGE_DIR" \
    "-DOUTPUT=$MANIFEST_FILE" "-DREPO=$REPO" -P scripts/build_manifest.cmake

# ---- 4. Append HTML changelog (new version on top, collapsible) ----------
cmake "-DVERSION=$VERSION" "-DDISPLAY_VERSION=$DISPLAY_VERSION" "-DDATE=$RELEASE_DATE" \
    "-DCOMMITS_FILE=$COMMITS_FILE" "-DSOURCE_HTML=$SOURCE_HTML" "-DOUTPUT_HTML=$HTML_FILE" \
    -P scripts/changelog_html.cmake

# ---- 5. Optional publish to GitHub Releases ------------------------------
if [[ "$PUBLISH" == "1" ]]; then
    command -v gh >/dev/null 2>&1 || { echo "[ERROR] gh CLI not found. Install GitHub CLI and run: gh auth login"; exit 1; }
    if gh release view "$VERSION" >/dev/null 2>&1; then
        gh release upload "$VERSION" "$PACKAGE" "$CHANGELOG_FILE" "$HTML_FILE" "$MANIFEST_FILE" --clobber
    else
        gh release create "$VERSION" "$PACKAGE" "$CHANGELOG_FILE" "$HTML_FILE" "$MANIFEST_FILE" \
            --title "miniSoftRender $VERSION" --notes-file "$NOTES_FILE"
    fi
    echo "Published release: $VERSION"
fi

echo "=== Done. Output: $RELEASE_DIR ==="
echo "Package : $PACKAGE"
echo "Manifest: $MANIFEST_FILE"
