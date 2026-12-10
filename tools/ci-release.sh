#!/usr/bin/env bash
# Create (or update) the GitHub release for $VERSION with the built .nro.
#
# Env:  GH_TOKEN   a token with contents:write (Actions provides github.token)
#       GH_REPO    owner/repo (Actions sets this to ${{ github.repository }})
#       VERSION    the release version, with or without a leading v
#       PUBLISH    "true" to publish now, anything else makes a draft
# Arg:  the file to attach (e.g. release-files/speed7.nro)
#
# New version  -> tag v<version> at $GITHUB_SHA and a release holding the file.
# Existing tag -> the file is uploaded to that release (replacing a same-named
#                 asset), so a fix can be rebuilt onto the same version.
set -euo pipefail

file="${1:?usage: ci-release.sh <file>}"
version="${VERSION:?set VERSION}"
version="${version#v}"
tag="v$version"
title="Speed7 $version"

if gh release view "$tag" > /dev/null 2>&1; then
  echo "release $tag already exists; uploading $file"
  gh release upload "$tag" "$file" --clobber
  exit 0
fi

args=(--title "$title" --generate-notes)
[[ "${PUBLISH:-false}" == "true" ]] || args+=(--draft)
[[ -n "${GITHUB_SHA:-}" ]] && args+=(--target "$GITHUB_SHA")

echo "creating release $tag"
gh release create "$tag" "$file" "${args[@]}"
