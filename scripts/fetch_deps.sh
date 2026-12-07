#!/usr/bin/env bash
# Télécharge les dépendances listées dans scripts/deps.txt dans external/ (macOS, Linux, CI).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p external
grep -v '^#' scripts/deps.txt | while read -r name url tag; do
  [ -z "$name" ] && continue
  if [ ! -d "external/$name" ]; then
    git init -q "external/$name"
    git -C "external/$name" fetch -q --depth 1 "$url" "$tag"
    git -C "external/$name" -c advice.detachedHead=false checkout -q FETCH_HEAD
    git -C "external/$name" submodule update -q --init --recursive --depth 1
  fi
done
