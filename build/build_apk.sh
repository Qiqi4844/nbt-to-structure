#!/bin/bash
# 三端编译脚本 · 安卓 APK
#
# 需要：JDK 17+、Android build-tools（aapt2 / d8 / zipalign / apksigner）、android.jar
# 页面取自包根目录的 NBT文本互转结构文件.html，所以先跑一次 build_web.py
#
# 用法（三个路径用环境变量传，指到你自己的安装位置）：
#   JH=/path/to/jdk BT=/path/to/build-tools AJ=/path/to/android.jar bash build/build_apk.sh
#
# 例：JH=~/jdk-17 BT=~/Android/Sdk/build-tools/34.0.0 AJ=~/Android/Sdk/platforms/android-34/android.jar
set -e
cd "$(dirname "$0")"
ROOT=$(cd .. && pwd)
SRC="$ROOT/src"
HTML="$ROOT/NBT文本互转结构文件.html"
APK="$ROOT/NBT文本互转结构文件.apk"

: "${JH:?请设置 JH 指向 JDK 目录}"
: "${BT:?请设置 BT 指向 Android build-tools 目录}"
: "${AJ:?请设置 AJ 指向 android.jar}"

[ -f "$HTML" ] || { echo "缺少 $HTML，先跑：python3 build/build_web.py"; exit 1; }
[ -f "$SRC/icon.png" ] || { echo "缺少 src/icon.png"; exit 1; }
[ -f "$SRC/AndroidManifest.xml" ] || { echo "缺少 src/AndroidManifest.xml"; exit 1; }
[ -f "$SRC/MainActivity.java" ] || { echo "缺少 src/MainActivity.java"; exit 1; }
[ -f "$SRC/zhcai.keystore" ] || { echo "缺少 src/zhcai.keystore"; exit 1; }

OUT=.build
rm -rf "$OUT"
mkdir -p "$OUT/gen" "$OUT/classes" "$OUT/dex" "$OUT/assets" "$OUT/res/drawable-nodpi"

cp "$SRC/icon.png" "$OUT/res/drawable-nodpi/icon.png"
cp "$HTML" "$OUT/assets/index.html"

echo "[1/5] aapt2 compile"
"$BT/aapt2" compile --dir "$OUT/res" -o "$OUT/res.zip"
echo "[2/5] aapt2 link"
"$BT/aapt2" link -o "$OUT/base.apk" -I "$AJ" --manifest "$SRC/AndroidManifest.xml" \
  --java "$OUT/gen" --min-sdk-version 24 --target-sdk-version 34 \
  -A "$OUT/assets" "$OUT/res.zip"

echo "[3/5] javac"
"$JH/bin/javac" -source 8 -target 8 -classpath "$AJ" -d "$OUT/classes" \
  "$SRC/MainActivity.java" $(find "$OUT/gen" -name "*.java") 2>&1 | grep -v "^注\|warning" || true

echo "[4/5] d8 + zipalign"
"$BT/d8" --release --lib "$AJ" --min-api 24 --output "$OUT/dex" $(find "$OUT/classes" -name "*.class")
cp "$OUT/base.apk" "$OUT/unsigned.apk"
(cd "$OUT" && zip -q -j unsigned.apk dex/classes.dex)
"$BT/zipalign" -f 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"

echo "[5/5] apksigner"
"$BT/apksigner" sign --ks "$SRC/zhcai.keystore" --ks-pass pass:zhcai123 --ks-key-alias zhcai \
  --out "$APK" "$OUT/aligned.apk"
"$BT/apksigner" verify --print-certs "$APK" | head -3
rm -rf "$OUT"
ls -l "$APK"
echo "完成：NBT文本互转结构文件.apk"
