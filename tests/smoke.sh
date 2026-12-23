#!/bin/sh
set -eu

BIN="./mrgrep"
TARGET="src/main.mr"

echo "[1/6] Testing --help..."
"$BIN" --help | grep -q "mrgrep (mg)"

echo "[2/6] Testing text search..."
"$BIN" --no-color "walk_dir" "$TARGET" | grep -q "fn walk_dir"

echo "[3/6] Testing -l (files with matches)..."
"$BIN" -l "walk_dir" src | grep -q "src/main.mr"

echo "[4/6] Testing -c (count)..."
"$BIN" -c "walk_dir" "$TARGET" | grep -q ":3$"

echo "[5/6] Testing -i (ignore case)..."
"$BIN" -i --no-color "schema config" "$TARGET" | grep -q "schema Config"

echo "[6/6] Testing -x (hex/binary mode)..."
"$BIN" -x "77616c6b5f646972" "$TARGET" | grep -q "0x"

echo "All smoke tests passed!"
