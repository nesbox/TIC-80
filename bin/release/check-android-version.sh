#!/bin/sh
# F-Droid reads the release from build/android/version.properties (#3082),
# so the file has to carry the tag being cut.
# Usage: check-android-version.sh vX.Y.Z
set -eu

TAG="${1:?usage: $0 vX.Y.Z}"
VER="${TAG#v}"
if ! printf '%s' "$VER" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "not a vX.Y.Z tag: $TAG" >&2
    exit 2
fi
FILE="$(dirname "$0")/../../build/android/version.properties"

NAME="$(sed -n 's/^versionName=//p' "$FILE")"
CODE="$(sed -n 's/^versionCode=//p' "$FILE")"

MAJOR="${VER%%.*}"
REST="${VER#*.}"
MINOR="${REST%%.*}"
PATCH="${REST#*.}"
if [ "$PATCH" -ge 100 ]; then PATCH=0; fi
WANT=$((MAJOR * 10000 + MINOR * 100 + PATCH))

if [ "$NAME" != "$VER" ] || [ "$CODE" != "$WANT" ]; then
    echo "$FILE says $NAME/$CODE, $TAG needs $VER/$WANT" >&2
    echo "Bump versionName and versionCode in the release commit." >&2
    exit 1
fi
