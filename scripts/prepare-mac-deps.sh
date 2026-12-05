#!/bin/bash
# 打包 macOS 应用前：复制 free3d + OCCT dylib，改 rpath 为 @loader_path
set -e
SRC_DIR="/Users/louis/Mine/Free3D/build"
OCCT_LIB="/opt/homebrew/opt/opencascade/lib"
DEST_DIR="${1:-/Users/louis/Mine/Free3D/app/mac-resources}"

mkdir -p "$DEST_DIR"

# 1. 复制 free3d
cp "$SRC_DIR/free3d" "$DEST_DIR/free3d"

# 2. 复制所有 OCCT dylib
cp "$OCCT_LIB"/libTK*.dylib "$DEST_DIR/"

# 3. 改 free3d 的 OCCT 依赖为 @loader_path
for dylib in $(otool -L "$DEST_DIR/free3d" | grep 'opencascade/lib' | awk '{print $1}'); do
  base=$(basename "$dylib")
  install_name_tool -change "$dylib" "@loader_path/$base" "$DEST_DIR/free3d"
done

# 4. 改 dylib 之间的依赖（递归：每个 dylib 引用的 OCCT dylib 也改成 @loader_path）
for d in "$DEST_DIR"/libTK*.dylib; do
  base_d=$(basename "$d")
  # dylib 自身的 id 改成 @loader_path
  install_name_tool -id "@loader_path/$base_d" "$d" 2>/dev/null || true
  for dep in $(otool -L "$d" | grep 'opencascade/lib' | awk '{print $1}'); do
    dep_base=$(basename "$dep")
    install_name_tool -change "$dep" "@loader_path/$dep_base" "$d"
  done
done

echo "完成：free3d 和 $(ls "$DEST_DIR"/libTK*.dylib | wc -l) 个 OCCT dylib 已准备到 $DEST_DIR"
